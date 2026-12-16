#!/usr/bin/env python3
"""Converte um checkpoint BS-RoFormer (PyTorch) para o formato .msep que o Milion lê.

Uso:
    python converter_modelo.py modelo.ckpt saida.msep [--f32]

O formato .msep:
    8 bytes   "MILSEP01"
    4 bytes   tamanho do cabeçalho JSON (uint32, little-endian)
    N bytes   cabeçalho JSON (UTF-8): configuração do modelo e lista de tensores
    ...       zeros até alinhar em 64 bytes
    dados     tensores em float16 (ou float32 com --f32), little-endian, na ordem da lista

O checkpoint é lido com weights_only=True (não executa código do arquivo).
Configuração padrão: model_bs_roformer_ep_317_sdr_12.9755 (voz, 44,1 kHz, estéreo).
"""
import argparse
import json
import struct

import numpy as np

FREQS_PER_BANDS = [2] * 24 + [4] * 12 + [12] * 8 + [24] * 8 + [48] * 8 + [128, 129]

DEFAULT_CONFIG = {
    "model": "bs_roformer", "stems": ["voz"],
    "dim": 512, "depth": 12, "heads": 8, "dimHead": 64,
    "freqsPerBand": FREQS_PER_BANDS, "nfft": 2048, "hop": 441,
    "chunk": 352800, "sampleRate": 44100, "stereo": True,
}


def write_msep(path, config, tensors, f32=False):
    dtype = np.float32 if f32 else np.float16
    entries, blobs, offset = [], [], 0
    for name, arr in tensors.items():
        a = np.ascontiguousarray(np.asarray(arr, dtype=np.float32).astype(dtype))
        entries.append({"name": name, "shape": list(a.shape), "offset": offset})
        blobs.append(a.tobytes())
        offset += len(blobs[-1])
    header = dict(config, dtype="f32" if f32 else "f16", tensors=entries)
    hb = json.dumps(header, ensure_ascii=False).encode("utf-8")
    pad = (-(8 + 4 + len(hb))) % 64
    with open(path, "wb") as f:
        f.write(b"MILSEP01")
        f.write(struct.pack("<I", len(hb)))
        f.write(hb)
        f.write(b"\0" * pad)
        for b in blobs:
            f.write(b)


def main():
    import torch

    ap = argparse.ArgumentParser()
    ap.add_argument("ckpt")
    ap.add_argument("out")
    ap.add_argument("--f32", action="store_true")
    a = ap.parse_args()
    sd = torch.load(a.ckpt, map_location="cpu", weights_only=True)
    if "state_dict" in sd:
        sd = sd["state_dict"]
    tensors = {k: v.float().numpy() for k, v in sd.items()}
    write_msep(a.out, DEFAULT_CONFIG, tensors, a.f32)
    print(f"{a.out}: {len(tensors)} tensores")


if __name__ == "__main__":
    main()
