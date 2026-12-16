#!/usr/bin/env python3
"""Gera Tests/SeparationFixture.h: um BS-RoFormer minúsculo com pesos aleatórios e a saída esperada,
calculada com uma implementação de referência em PyTorch (independente da do Milion), para o teste
"Separação: rede e emendas iguais à referência".

Uso (precisa de torch e numpy):  python gerar_fixture_teste.py ../../Tests/SeparationFixture.h
"""
import base64
import io
import math
import sys

import numpy as np
import torch
import torch.nn.functional as F

sys.path.insert(0, __import__("os").path.dirname(__import__("os").path.abspath(__file__)))
from converter_modelo import write_msep  # noqa: E402

D, DEPTH, HEADS, DH, NFFT, HOP, CHUNK = 8, 1, 2, 4, 32, 8, 128
FPB = [2, 2, 4, 9]  # soma 17 = NFFT/2 + 1
N = 700             # amostras do sinal de teste (vários trechos)


def rms(x, g):
    return F.normalize(x, dim=-1) * (x.shape[-1] ** 0.5) * g


def rope(t, freqs):
    n = t.shape[-2]
    ang = (torch.arange(n, dtype=torch.float32)[:, None] * freqs[None, :]).repeat_interleave(2, dim=-1)
    tr = t.reshape(*t.shape[:-1], -1, 2)
    rot = torch.stack((-tr[..., 1], tr[..., 0]), dim=-1).reshape(t.shape)
    return t * ang.cos() + rot * ang.sin()


def transformer(x, sd, p):
    a, f = p + 'layers.0.0.', p + 'layers.0.1.'
    h = rms(x, sd[a + 'norm.gamma'])
    B, n, _ = h.shape
    q, k, v = F.linear(h, sd[a + 'to_qkv.weight']).reshape(B, n, 3, HEADS, -1).permute(2, 0, 3, 1, 4)
    q, k = rope(q, sd[a + 'rotary_embed.freqs']), rope(k, sd[a + 'rotary_embed.freqs'])
    o = F.scaled_dot_product_attention(q, k, v)
    o = o * F.linear(h, sd[a + 'to_gates.weight'], sd[a + 'to_gates.bias']).sigmoid().permute(0, 2, 1)[..., None]
    x = F.linear(o.permute(0, 2, 1, 3).reshape(B, n, -1), sd[a + 'to_out.0.weight']) + x
    h = F.gelu(F.linear(rms(x, sd[f + 'net.0.gamma']), sd[f + 'net.1.weight'], sd[f + 'net.1.bias']))
    return F.linear(h, sd[f + 'net.4.weight'], sd[f + 'net.4.bias']) + x


def separate_chunk(sd, seg):
    win = torch.hann_window(NFFT)
    S = torch.view_as_real(torch.stft(seg, NFFT, HOP, NFFT, window=win, return_complex=True))  # s f t c
    Sr = S.permute(1, 0, 2, 3).reshape(-1, S.shape[2], 2)  # (f s) t c
    x = Sr.permute(1, 0, 2).reshape(Sr.shape[1], -1)
    parts = x.split([4 * f for f in FPB], dim=-1)
    x = torch.stack([F.linear(rms(pp, sd[f'band_split.to_features.{i}.0.gamma']), sd[f'band_split.to_features.{i}.1.weight'],
                              sd[f'band_split.to_features.{i}.1.bias']) for i, pp in enumerate(parts)], dim=-2)
    for i in range(DEPTH):
        x = transformer(x.transpose(0, 1), sd, f'layers.{i}.0.').transpose(0, 1)
        x = transformer(x, sd, f'layers.{i}.1.')
    x = rms(x, sd['final_norm.gamma'])
    outs = []
    for i in range(len(FPB)):
        p = f'mask_estimators.0.to_freqs.{i}.0.'
        h = F.linear(torch.tanh(F.linear(x[:, i], sd[p + '0.weight'], sd[p + '0.bias'])), sd[p + '2.weight'], sd[p + '2.bias'])
        outs.append(F.glu(h, dim=-1))
    mask = torch.cat(outs, dim=-1).reshape(x.shape[0], -1, 2).permute(1, 0, 2)
    Y = torch.view_as_complex(Sr.contiguous()) * torch.view_as_complex(mask.contiguous())
    Y = Y.reshape(-1, 2, Y.shape[-1]).permute(1, 0, 2).clone()
    Y[:, 0] = 0
    return torch.istft(Y, NFFT, HOP, NFFT, window=win, length=seg.shape[-1])


def test_signal():
    i = np.arange(N, dtype=np.float64)
    return np.stack([0.3 * np.sin(2 * math.pi * 440 * (c + 1) * i / 44100) + 0.2 * np.sin(0.37 * i + c) for c in range(2)]).astype(np.float32)


def main():
    torch.manual_seed(0)
    hid = 4 * D
    sd = {}
    for bi, f in enumerate(FPB):
        w = 4 * f
        sd[f'band_split.to_features.{bi}.0.gamma'] = 1 + 0.1 * torch.randn(w)
        sd[f'band_split.to_features.{bi}.1.weight'] = 0.3 * torch.randn(D, w)
        sd[f'band_split.to_features.{bi}.1.bias'] = 0.1 * torch.randn(D)
        p = f'mask_estimators.0.to_freqs.{bi}.0.'
        sd[p + '0.weight'] = 0.3 * torch.randn(hid, D); sd[p + '0.bias'] = 0.1 * torch.randn(hid)
        sd[p + '2.weight'] = 0.3 * torch.randn(2 * w, hid); sd[p + '2.bias'] = 0.1 * torch.randn(2 * w)
    freqs = 1.0 / (10000 ** (torch.arange(0, DH, 2).float() / DH))
    for i in range(DEPTH):
        for j in range(2):
            a, f = f'layers.{i}.{j}.layers.0.0.', f'layers.{i}.{j}.layers.0.1.'
            sd[a + 'rotary_embed.freqs'] = freqs.clone()
            sd[a + 'norm.gamma'] = 1 + 0.1 * torch.randn(D)
            sd[a + 'to_qkv.weight'] = 0.3 * torch.randn(3 * HEADS * DH, D)
            sd[a + 'to_gates.weight'] = 0.3 * torch.randn(HEADS, D); sd[a + 'to_gates.bias'] = 0.1 * torch.randn(HEADS)
            sd[a + 'to_out.0.weight'] = 0.3 * torch.randn(D, HEADS * DH)
            sd[f + 'net.0.gamma'] = 1 + 0.1 * torch.randn(D)
            sd[f + 'net.1.weight'] = 0.3 * torch.randn(hid, D); sd[f + 'net.1.bias'] = 0.1 * torch.randn(hid)
            sd[f + 'net.4.weight'] = 0.3 * torch.randn(D, hid); sd[f + 'net.4.bias'] = 0.1 * torch.randn(D)
    sd['final_norm.gamma'] = 1 + 0.1 * torch.randn(D)
    cfg = dict(model='bs_roformer', stems=['voz'], dim=D, depth=DEPTH, heads=HEADS, dimHead=DH, freqsPerBand=FPB,
               nfft=NFFT, hop=HOP, chunk=CHUNK, sampleRate=44100, stereo=True)
    import tempfile, os
    with tempfile.TemporaryDirectory() as td:
        path = os.path.join(td, 'tiny.msep')
        write_msep(path, cfg, {k: v.numpy() for k, v in sd.items()}, f32=True)
        model_bytes = open(path, 'rb').read()

    # Mesma emenda do Milion (qualidade máxima): rampas seno² de CHUNK/2, começando CHUNK/2 antes.
    mix = torch.from_numpy(test_signal())
    Fd = CHUNK // 2
    step = CHUNK - Fd
    nchunks = (N + Fd + step - 1) // step
    fade = np.ones(CHUNK)
    for i in range(Fd):
        s = math.sin(0.5 * math.pi * (i + 0.5) / Fd) ** 2
        fade[i] = s; fade[CHUNK - 1 - i] = s
    acc = np.zeros((2, N)); wsum = np.zeros(N)
    with torch.no_grad():
        for k in range(nchunks):
            start = -Fd + k * step
            seg = torch.zeros(2, CHUNK)
            a, b = max(0, start), min(N, start + CHUNK)
            seg[:, a - start:b - start] = mix[:, a:b]
            y = separate_chunk(sd, seg).numpy()
            acc[:, a:b] += y[:, a - start:b - start] * fade[a - start:b - start]
            wsum[a:b] += fade[a - start:b - start]
    voice = (acc / wsum).astype(np.float32)

    out = io.StringIO()
    out.write('#pragma once\n// Gerado por Tools/separacao/gerar_fixture_teste.py: não editar à mão.\n')
    out.write('namespace sepfixture\n{\n')
    out.write(f'constexpr int kSamples = {N};\n')
    b64 = base64.b64encode(model_bytes).decode()
    out.write('// Modelo minúsculo (.msep, float32) em base64.\nconst char* const kModelBase64 =\n')
    for i in range(0, len(b64), 100):
        out.write(f'    "{b64[i:i + 100]}"\n')
    out.write(';\n// Voz esperada (2 canais x kSamples), pela referência em PyTorch.\nconst float kVoice[2][kSamples] = {\n')
    for c in range(2):
        out.write('    {\n')
        vals = [f'{v:.8e}f' for v in voice[c]]
        for i in range(0, len(vals), 8):
            out.write('        ' + ', '.join(vals[i:i + 8]) + ',\n')
        out.write('    },\n')
    out.write('};\n} // namespace sepfixture\n')
    open(sys.argv[1], 'w').write(out.getvalue())
    print(sys.argv[1], len(model_bytes), 'bytes de modelo,', nchunks, 'trechos')


if __name__ == '__main__':
    main()
