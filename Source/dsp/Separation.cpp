#include "Separation.h"
#include "SeparationKernel.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <thread>

#if JUCE_MAC || JUCE_IOS
 #include <Accelerate/Accelerate.h>
 #define MILION_SEP_ACCELERATE 1
#else
 #define MILION_SEP_ACCELERATE 0
#endif

#if ! MILION_SEP_ACCELERATE && (defined(__aarch64__) || defined(_M_ARM64))
 #define MILION_SEP_NEON 1
#else
 #define MILION_SEP_NEON 0
#endif

namespace milion::sep
{
namespace
{
// ---------------------------------------------------------------------------------------------
// Paralelismo simples: divide [0, n) entre os núcleos.
int numWorkers()
{
    return (int) juce::jlimit (1u, 16u, std::thread::hardware_concurrency());
}

template <typename Fn>
void parallelFor (int n, Fn&& fn)
{
    const int workers = std::min (numWorkers(), n);
    if (workers <= 1) { for (int i = 0; i < n; ++i) fn (i); return; }
    std::atomic<int> next { 0 };
    auto run = [&] { for (int i; (i = next.fetch_add (1)) < n;) fn (i); };
    std::vector<std::thread> pool;
    pool.reserve ((size_t) workers - 1);
    for (int t = 1; t < workers; ++t) pool.emplace_back (run);
    run();
    for (auto& th : pool) th.join();
}

// Começo de C = bias (ou zero), ou C + bias se accumulate.
void initOutput (int M, int N, float* C, int ldc, const float* bias, bool accumulate)
{
    for (int i = 0; i < M; ++i)
    {
        float* c = C + (size_t) i * (size_t) ldc;
        if (accumulate) { if (bias != nullptr) for (int j = 0; j < N; ++j) c[j] += bias[j]; }
        else if (bias != nullptr) std::memcpy (c, bias, sizeof (float) * (size_t) N);
        else std::fill (c, c + N, 0.f);
    }
}

// ---------------------------------------------------------------------------------------------
// C[M x N] = A[M x K] * B[K x N] (+ bias) (+ C se accumulate). Tudo por linhas, com "ld" de cada um.
void gemm (int M, int N, int K, const float* A, int lda, const float* B, int ldb,
           float* C, int ldc, const float* bias, bool accumulate)
{
    if (M <= 0 || N <= 0) return;
    initOutput (M, N, C, ldc, bias, accumulate);
    if (K <= 0) return;
#if MILION_SEP_ACCELERATE
    cblas_sgemm (CblasRowMajor, CblasNoTrans, CblasNoTrans, M, N, K, 1.0f, A, lda, B, ldb, 1.0f, C, ldc);
#elif MILION_SEP_NEON
    kernel::gemmNeon (M, N, K, A, lda, B, ldb, C, ldc);
#else
 #if MILION_SEP_AVX2
    // Processadores com AVX2/FMA (quase todos desde 2013) usam a versão compilada para eles.
    static const bool avx2 = juce::SystemStats::hasAVX2() && juce::SystemStats::hasFMA3();
    if (avx2) { kernel::gemmAvx2 (M, N, K, A, lda, B, ldb, C, ldc); return; }
 #endif
    kernel::gemmGeneric (M, N, K, A, lda, B, ldb, C, ldc);
#endif
}

void linear (const Linear& L, int rows, const float* x, int ldx, float* y, int ldy, bool accumulate = false)
{
    if (L.wh.empty())
    {
        gemm (rows, L.out, L.in, x, ldx, L.w.data(), L.out, y, ldy, L.b.empty() ? nullptr : L.b.data(), accumulate);
        return;
    }
    // Pesos em meia precisão (celular): convertidos aos pedaços dentro do núcleo.
    if (rows <= 0) return;
    initOutput (rows, L.out, y, ldy, L.b.empty() ? nullptr : L.b.data(), accumulate);
 #if MILION_SEP_NEON
    kernel::gemmNeonHalf (rows, L.out, L.in, x, ldx, L.wh.data(), L.out, y, ldy);
 #else
    kernel::gemmGenericHalf (rows, L.out, L.in, x, ldx, L.wh.data(), L.out, y, ldy);
 #endif
}

// RMSNorm do BS-RoFormer: x / max(|x|, 1e-12) * sqrt(dim) * gamma.
void rmsNorm (const float* x, float* y, int n, const float* gamma)
{
    double ss = 0;
    for (int i = 0; i < n; ++i) ss += (double) x[i] * x[i];
    const float s = std::sqrt ((float) n) / std::max ((float) std::sqrt (ss), 1.0e-12f);
    for (int i = 0; i < n; ++i) y[i] = x[i] * s * gamma[i];
}

inline float sigmoid (float x) { return 1.0f / (1.0f + std::exp (-x)); }
inline float gelu (float x) { return 0.5f * x * (1.0f + std::erf (x * 0.70710678118654752f)); }

// ---------------------------------------------------------------------------------------------
// Leitura do arquivo .msep.
using kernel::halfToFloat;

// Um tensor dentro do arquivo (lido só quando a camada é montada).
struct RawTensor
{
    std::vector<int> shape;
    const uint8_t* bytes = nullptr;
    size_t count = 0;
    bool f16 = true;
    float at (size_t i) const
    {
        if (f16) { uint16_t h; std::memcpy (&h, bytes + 2 * i, 2); return halfToFloat (h); }
        float f; std::memcpy (&f, bytes + 4 * i, 4); return f;
    }
    uint16_t halfAt (size_t i) const { uint16_t h; std::memcpy (&h, bytes + 2 * i, 2); return h; }
};
} // namespace

bool Model::defaultHalfWeights()
{
   #if MILION_SEP_NEON
    return true;   // celular: metade da memória, mesma conta (os pesos já vêm em float16)
   #else
    return false;
   #endif
}

bool Model::load (const juce::File& file, juce::String& error)
{
    // Mapeado na memória: o sistema lê só o que for usado, sem uma cópia de 320 MB a mais.
    juce::MemoryMappedFile mapped (file, juce::MemoryMappedFile::readOnly);
    if (! file.existsAsFile() || mapped.getData() == nullptr || mapped.getSize() == 0)
    {
        juce::MemoryBlock mb;
        if (! file.existsAsFile() || ! file.loadFileAsData (mb))
        {
            error = juce::String::fromUTF8 ("Não consegui ler o arquivo do modelo.");
            return false;
        }
        return loadFromMemory (mb.getData(), mb.getSize(), error);
    }
    return loadFromMemory (mapped.getData(), mapped.getSize(), error);
}

bool Model::loadFromMemory (const void* data, size_t size, juce::String& error)
{
    loaded = false;
    const auto* bytes = static_cast<const uint8_t*> (data);
    auto fail = [&] (const char* msg) { error = juce::String::fromUTF8 (msg); return false; };
    if (size < 12 || std::memcmp (bytes, "MILSEP01", 8) != 0) return fail ("Arquivo de modelo inválido.");
    uint32_t hlen = 0;
    std::memcpy (&hlen, bytes + 8, 4);
    if (12 + (size_t) hlen > size) return fail ("Arquivo de modelo incompleto.");
    const auto header = juce::JSON::parse (juce::String::fromUTF8 ((const char*) bytes + 12, (int) hlen));
    if (! header.isObject() || header["model"].toString() != "bs_roformer") return fail ("Modelo de separação desconhecido.");
    const size_t dataStart = (12 + (size_t) hlen + 63) / 64 * 64;
    const bool f16 = header["dtype"].toString() == "f16";

    sampleRate = (int) header["sampleRate"]; nfft = (int) header["nfft"]; hop = (int) header["hop"];
    chunk = (int) header["chunk"]; dim = (int) header["dim"]; depth = (int) header["depth"];
    heads = (int) header["heads"]; dimHead = (int) header["dimHead"];
    channels = (bool) header["stereo"] ? 2 : 1;
    if (nfft <= 0 || hop <= 0 || chunk <= 0 || dim <= 0 || depth <= 0 || heads <= 0 || dimHead <= 0 || ! juce::isPowerOfTwo (nfft))
        return fail ("Configuração do modelo inválida.");

    std::map<juce::String, RawTensor> raw;
    if (auto* list = header["tensors"].getArray())
    {
        for (auto& t : *list)
        {
            RawTensor rt;
            size_t count = 1;
            if (auto* sh = t["shape"].getArray()) for (auto& d : *sh) { rt.shape.push_back ((int) d); count *= (size_t) (int) d; }
            const size_t off = dataStart + (size_t) (juce::int64) t["offset"];
            const size_t nbytes = count * (f16 ? 2 : 4);
            if (off + nbytes > size) return fail ("Arquivo de modelo incompleto.");
            rt.bytes = bytes + off;
            rt.count = count;
            rt.f16 = f16;
            raw[t["name"].toString()] = std::move (rt);
        }
    }

    bool ok = true;
    auto take = [&] (const juce::String& name) -> RawTensor*
    {
        auto it = raw.find (name);
        if (it == raw.end()) { ok = false; return nullptr; }
        return &it->second;
    };
    auto vec = [&] (const juce::String& name) -> std::vector<float>
    {
        std::vector<float> v;
        if (auto* t = take (name))
        {
            v.resize (t->count);
            for (size_t i = 0; i < t->count; ++i) v[i] = t->at (i);
        }
        return v;
    };
    // nn.Linear guarda (saída x entrada): transpõe para (entrada x saída).
    const bool keepHalf = halfWeights && f16;
    auto lin = [&] (const juce::String& prefix, bool withBias) -> Linear
    {
        Linear L;
        auto* w = take (prefix + ".weight");
        if (w == nullptr || w->shape.size() != 2) { ok = false; return L; }
        L.out = w->shape[0]; L.in = w->shape[1];
        const size_t n = (size_t) L.in * (size_t) L.out;
        if (keepHalf)
        {
            L.wh.resize (n);
            for (int o = 0; o < L.out; ++o)
                for (int i = 0; i < L.in; ++i) L.wh[(size_t) i * (size_t) L.out + (size_t) o] = w->halfAt ((size_t) o * (size_t) L.in + (size_t) i);
        }
        else
        {
            L.w.resize (n);
            for (int o = 0; o < L.out; ++o)
                for (int i = 0; i < L.in; ++i) L.w[(size_t) i * (size_t) L.out + (size_t) o] = w->at ((size_t) o * (size_t) L.in + (size_t) i);
        }
        if (withBias) L.b = vec (prefix + ".bias");
        return L;
    };

    bands.clear();
    if (auto* fpb = header["freqsPerBand"].getArray())
    {
        int offset = 0;
        for (int i = 0; i < fpb->size(); ++i)
        {
            Band b;
            b.width = 2 * channels * (int) (*fpb)[i];
            b.offset = offset; offset += b.width;
            const juce::String bi (i);
            b.normIn = vec ("band_split.to_features." + bi + ".0.gamma");
            b.in = lin ("band_split.to_features." + bi + ".1", true);
            b.mask1 = lin ("mask_estimators.0.to_freqs." + bi + ".0.0", true);
            b.mask2 = lin ("mask_estimators.0.to_freqs." + bi + ".0.2", true);
            bands.push_back (std::move (b));
        }
        if (offset != rowWidth()) return fail ("As bandas do modelo não batem com a STFT.");
    }
    if (bands.empty()) return fail ("Modelo sem bandas.");

    auto layer = [&] (const juce::String& p) -> TransformerLayer
    {
        TransformerLayer L;
        L.rotaryFreqs = vec (p + "layers.0.0.rotary_embed.freqs");
        L.norm1 = vec (p + "layers.0.0.norm.gamma");
        L.qkv = lin (p + "layers.0.0.to_qkv", false);
        L.gates = lin (p + "layers.0.0.to_gates", true);
        L.out = lin (p + "layers.0.0.to_out.0", false);
        L.norm2 = vec (p + "layers.0.1.net.0.gamma");
        L.ff1 = lin (p + "layers.0.1.net.1", true);
        L.ff2 = lin (p + "layers.0.1.net.4", true);
        return L;
    };
    timeLayers.clear(); freqLayers.clear();
    for (int i = 0; i < depth; ++i)
    {
        timeLayers.push_back (layer ("layers." + juce::String (i) + ".0."));
        freqLayers.push_back (layer ("layers." + juce::String (i) + ".1."));
    }
    finalNorm = vec ("final_norm.gamma");
    if (! ok) return fail ("O arquivo do modelo está faltando pesos.");
    for (auto& L : timeLayers)
        if ((int) L.rotaryFreqs.size() * 2 != dimHead || L.qkv.out != 3 * heads * dimHead || L.qkv.in != dim) return fail ("Pesos do modelo com tamanho inesperado.");
    loaded = true;
    return true;
}

// Um bloco do transformer (atenção + feed-forward) em numSeq sequências de seqLen vetores.
// x: numSeq * seqLen linhas de "dim" floats, alteradas no lugar.
void Model::transformer (float* x, int numSeq, int seqLen, const TransformerLayer& L) const
{
    const int inner = heads * dimHead;
    const int hidden = L.ff1.out;
    const float scale = 1.0f / std::sqrt ((float) dimHead);
    // Tabela do RoPE (posição dentro da sequência, pares intercalados).
    const int half = dimHead / 2;
    std::vector<float> cosT ((size_t) seqLen * (size_t) half), sinT (cosT.size());
    for (int p = 0; p < seqLen; ++p)
        for (int j = 0; j < half; ++j)
        {
            const double a = (double) p * (double) L.rotaryFreqs[(size_t) j];
            cosT[(size_t) p * (size_t) half + (size_t) j] = (float) std::cos (a);
            sinT[(size_t) p * (size_t) half + (size_t) j] = (float) std::sin (a);
        }
    auto rope = [&] (float* v, int pos)
    {
        const float* c = cosT.data() + (size_t) pos * (size_t) half;
        const float* s = sinT.data() + (size_t) pos * (size_t) half;
        for (int j = 0; j < half; ++j)
        {
            const float a = v[2 * j], b = v[2 * j + 1];
            v[2 * j] = a * c[j] - b * s[j];
            v[2 * j + 1] = b * c[j] + a * s[j];
        }
    };

    // Junta sequências curtas em grupos de ~256 linhas (multiplicações maiores rendem mais).
    const int seqPerGroup = std::max (1, 256 / std::max (1, seqLen));
    const int groups = (numSeq + seqPerGroup - 1) / seqPerGroup;
    parallelFor (groups, [&] (int g)
    {
        const int s0 = g * seqPerGroup, s1 = std::min (numSeq, s0 + seqPerGroup);
        const int rows = (s1 - s0) * seqLen;
        float* xg = x + (size_t) s0 * (size_t) seqLen * (size_t) dim;
        std::vector<float> h ((size_t) rows * (size_t) dim), qkv ((size_t) rows * (size_t) (3 * inner)),
                           gate ((size_t) rows * (size_t) heads), o ((size_t) rows * (size_t) inner),
                           kt ((size_t) dimHead * (size_t) seqLen), sc ((size_t) seqLen * (size_t) seqLen),
                           ff ((size_t) rows * (size_t) hidden);
        // Atenção
        for (int r = 0; r < rows; ++r) rmsNorm (xg + (size_t) r * (size_t) dim, h.data() + (size_t) r * (size_t) dim, dim, L.norm1.data());
        linear (L.qkv, rows, h.data(), dim, qkv.data(), 3 * inner);
        linear (L.gates, rows, h.data(), dim, gate.data(), heads);
        for (auto& v : gate) v = sigmoid (v);
        for (int s = 0; s < s1 - s0; ++s)
        {
            float* base = qkv.data() + (size_t) s * (size_t) seqLen * (size_t) (3 * inner);
            for (int p = 0; p < seqLen; ++p)
                for (int hd = 0; hd < heads; ++hd)
                {
                    float* row = base + (size_t) p * (size_t) (3 * inner);
                    rope (row + hd * dimHead, p);          // q
                    rope (row + inner + hd * dimHead, p);  // k
                }
            for (int hd = 0; hd < heads; ++hd)
            {
                const float* q = base + hd * dimHead;
                const float* k = base + inner + hd * dimHead;
                const float* v = base + 2 * inner + hd * dimHead;
                for (int p = 0; p < seqLen; ++p)
                    for (int d = 0; d < dimHead; ++d) kt[(size_t) d * (size_t) seqLen + (size_t) p] = k[(size_t) p * (size_t) (3 * inner) + (size_t) d];
                gemm (seqLen, seqLen, dimHead, q, 3 * inner, kt.data(), seqLen, sc.data(), seqLen, nullptr, false);
                for (int p = 0; p < seqLen; ++p)
                {
                    float* row = sc.data() + (size_t) p * (size_t) seqLen;
                    float mx = -1.0e30f;
                    for (int j = 0; j < seqLen; ++j) { row[j] *= scale; mx = std::max (mx, row[j]); }
                    float sum = 0;
                    for (int j = 0; j < seqLen; ++j) { row[j] = std::exp (row[j] - mx); sum += row[j]; }
                    const float inv = 1.0f / sum;
                    for (int j = 0; j < seqLen; ++j) row[j] *= inv;
                }
                float* oh = o.data() + (size_t) s * (size_t) seqLen * (size_t) inner + (size_t) hd * (size_t) dimHead;
                gemm (seqLen, dimHead, seqLen, sc.data(), seqLen, v, 3 * inner, oh, inner, nullptr, false);
                for (int p = 0; p < seqLen; ++p)
                {
                    const float gv = gate[((size_t) s * (size_t) seqLen + (size_t) p) * (size_t) heads + (size_t) hd];
                    float* orow = oh + (size_t) p * (size_t) inner;
                    for (int d = 0; d < dimHead; ++d) orow[d] *= gv;
                }
            }
        }
        linear (L.out, rows, o.data(), inner, xg, dim, true);
        // Feed-forward
        for (int r = 0; r < rows; ++r) rmsNorm (xg + (size_t) r * (size_t) dim, h.data() + (size_t) r * (size_t) dim, dim, L.norm2.data());
        linear (L.ff1, rows, h.data(), dim, ff.data(), hidden);
        for (auto& v : ff) v = gelu (v);
        linear (L.ff2, rows, ff.data(), hidden, xg, dim, true);
    });
}

bool Model::forward (const float* spec, int frames, float* mask, const std::function<bool (float)>& progress) const
{
    if (! loaded || frames <= 0) return false;
    const int nb = (int) bands.size();
    const int W = rowWidth();
    // x: quadros x bandas x dim
    std::vector<float> x ((size_t) frames * (size_t) nb * (size_t) dim), tmp (x.size());

    parallelFor (nb, [&] (int bi)
    {
        const Band& b = bands[(size_t) bi];
        std::vector<float> in ((size_t) frames * (size_t) b.width);
        for (int t = 0; t < frames; ++t)
            rmsNorm (spec + (size_t) t * (size_t) W + (size_t) b.offset, in.data() + (size_t) t * (size_t) b.width, b.width, b.normIn.data());
        linear (b.in, frames, in.data(), b.width, x.data() + (size_t) bi * (size_t) dim, nb * dim);
    });

    const int steps = 2 * depth + 1;
    for (int i = 0; i < depth; ++i)
    {
        // Atenção no tempo: uma sequência por banda.
        for (int t = 0; t < frames; ++t)
            for (int bi = 0; bi < nb; ++bi)
                std::memcpy (tmp.data() + ((size_t) bi * (size_t) frames + (size_t) t) * (size_t) dim,
                             x.data() + ((size_t) t * (size_t) nb + (size_t) bi) * (size_t) dim, sizeof (float) * (size_t) dim);
        transformer (tmp.data(), nb, frames, timeLayers[(size_t) i]);
        for (int t = 0; t < frames; ++t)
            for (int bi = 0; bi < nb; ++bi)
                std::memcpy (x.data() + ((size_t) t * (size_t) nb + (size_t) bi) * (size_t) dim,
                             tmp.data() + ((size_t) bi * (size_t) frames + (size_t) t) * (size_t) dim, sizeof (float) * (size_t) dim);
        if (progress && ! progress ((float) (2 * i + 1) / (float) steps)) return false;
        // Atenção na frequência: uma sequência por quadro.
        transformer (x.data(), frames, nb, freqLayers[(size_t) i]);
        if (progress && ! progress ((float) (2 * i + 2) / (float) steps)) return false;
    }
    for (size_t r = 0; r < (size_t) frames * (size_t) nb; ++r) rmsNorm (x.data() + r * (size_t) dim, x.data() + r * (size_t) dim, dim, finalNorm.data());

    parallelFor (nb, [&] (int bi)
    {
        const Band& b = bands[(size_t) bi];
        std::vector<float> hid ((size_t) frames * (size_t) b.mask1.out), out ((size_t) frames * (size_t) b.mask2.out);
        linear (b.mask1, frames, x.data() + (size_t) bi * (size_t) dim, nb * dim, hid.data(), b.mask1.out);
        for (auto& v : hid) v = std::tanh (v);
        linear (b.mask2, frames, hid.data(), b.mask1.out, out.data(), b.mask2.out);
        for (int t = 0; t < frames; ++t)
        {
            const float* o = out.data() + (size_t) t * (size_t) b.mask2.out;
            float* m = mask + (size_t) t * (size_t) W + (size_t) b.offset;
            for (int j = 0; j < b.width; ++j) m[j] = o[j] * sigmoid (o[j + b.width]); // GLU
        }
    });
    if (progress) progress (1.0f);
    return true;
}

// ---------------------------------------------------------------------------------------------
namespace detail
{
namespace
{
std::vector<float> hann (int n)
{
    std::vector<float> w ((size_t) n);
    for (int i = 0; i < n; ++i) w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * i / n));
    return w;
}
int order (int n) { int o = 0; while ((1 << o) < n) ++o; return o; }
} // namespace

void stft (const float* const* x, int numChannels, int length, int nfft, int hop, std::vector<float>& spec, int& frames)
{
    const int pad = nfft / 2;
    const int nb = nfft / 2 + 1;
    frames = 1 + length / hop;
    const int W = nb * numChannels * 2;
    spec.assign ((size_t) frames * (size_t) W, 0.f);
    const auto win = hann (nfft);
    // Reflexão nas pontas (como torch.stft com pad_mode="reflect").
    auto sample = [&] (const float* s, int i) -> float
    {
        if (length <= 1) return length == 1 ? s[0] : 0.f;
        while (i < 0 || i >= length) { if (i < 0) i = -i; if (i >= length) i = 2 * (length - 1) - i; }
        return s[i];
    };
    parallelFor (frames, [&] (int t)
    {
        thread_local std::unique_ptr<juce::dsp::FFT> fft;
        if (fft == nullptr || fft->getSize() != nfft) fft = std::make_unique<juce::dsp::FFT> (order (nfft));
        std::vector<float> buf ((size_t) nfft * 2);
        for (int c = 0; c < numChannels; ++c)
        {
            std::fill (buf.begin(), buf.end(), 0.f);
            const int start = t * hop - pad;
            for (int i = 0; i < nfft; ++i) buf[(size_t) i] = sample (x[c], start + i) * win[(size_t) i];
            fft->performRealOnlyForwardTransform (buf.data(), true);
            float* row = spec.data() + (size_t) t * (size_t) W;
            for (int f = 0; f < nb; ++f)
            {
                row[(f * numChannels + c) * 2] = buf[(size_t) (2 * f)];
                row[(f * numChannels + c) * 2 + 1] = buf[(size_t) (2 * f + 1)];
            }
        }
    });
}

void istft (const float* spec, int frames, int numChannels, int nfft, int hop, int length, float* const* out)
{
    const int pad = nfft / 2;
    const int nb = nfft / 2 + 1;
    const int W = nb * numChannels * 2;
    const int total = nfft + hop * (frames - 1);
    const auto win = hann (nfft);
    std::vector<float> env ((size_t) total, 0.f);
    for (int t = 0; t < frames; ++t)
        for (int i = 0; i < nfft; ++i) env[(size_t) (t * hop + i)] += win[(size_t) i] * win[(size_t) i];
    parallelFor (numChannels, [&] (int c)
    {
        juce::dsp::FFT fft (order (nfft));
        std::vector<float> acc ((size_t) total, 0.f), buf ((size_t) nfft * 2);
        for (int t = 0; t < frames; ++t)
        {
            std::fill (buf.begin(), buf.end(), 0.f);
            const float* row = spec + (size_t) t * (size_t) W;
            for (int f = 0; f < nb; ++f)
            {
                buf[(size_t) (2 * f)] = row[(f * numChannels + c) * 2];
                buf[(size_t) (2 * f + 1)] = row[(f * numChannels + c) * 2 + 1];
            }
            // Completa o espectro (simetria conjugada) para a inversa.
            for (int f = nb; f < nfft; ++f)
            {
                buf[(size_t) (2 * f)] = buf[(size_t) (2 * (nfft - f))];
                buf[(size_t) (2 * f + 1)] = -buf[(size_t) (2 * (nfft - f) + 1)];
            }
            fft.performRealOnlyInverseTransform (buf.data());
            for (int i = 0; i < nfft; ++i) acc[(size_t) (t * hop + i)] += buf[(size_t) i] * win[(size_t) i];
        }
        for (int i = 0; i < length; ++i)
        {
            const int k = i + pad;
            out[c][i] = (k < total && env[(size_t) k] > 1.0e-11f) ? acc[(size_t) k] / env[(size_t) k] : 0.f;
        }
    });
}

juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in, double fromSr, double toSr, int outLength)
{
    const int inLen = in.getNumSamples();
    if (outLength < 0) outLength = (int) std::llround ((double) inLen * toSr / fromSr);
    juce::AudioBuffer<float> out (in.getNumChannels(), outLength);
    out.clear();
    if (std::abs (fromSr - toSr) < 1.0e-6)
    {
        for (int c = 0; c < in.getNumChannels(); ++c) out.copyFrom (c, 0, in, c, 0, std::min (inLen, outLength));
        return out;
    }
    // Sinc com janela de Kaiser, sem atraso: y[k] = soma x[j] h(k * ratio - j). Ao reduzir a taxa,
    // o corte desce junto (anti-aliasing).
    const double ratio = fromSr / toSr;
    const double cutoff = std::min (1.0, 1.0 / ratio) * 0.97;
    const int halfTaps = (int) std::ceil (32.0 / cutoff);
    const double beta = 8.6;
    auto bessel0 = [] (double x)
    {
        double sum = 1, term = 1;
        for (int k = 1; k < 30; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; }
        return sum;
    };
    const double i0b = bessel0 (beta);
    // Núcleo tabelado (512 pontos por amostra) e lido com interpolação linear.
    constexpr int over = 512;
    std::vector<float> table ((size_t) (halfTaps * over + 2), 0.f);
    for (size_t i = 0; i < table.size(); ++i)
    {
        const double d = (double) i / over;
        const double r = d / halfTaps;
        if (r >= 1.0) continue;
        const double arg = juce::MathConstants<double>::pi * cutoff * d;
        const double sinc = arg < 1.0e-9 ? 1.0 : std::sin (arg) / arg;
        table[i] = (float) (cutoff * sinc * bessel0 (beta * std::sqrt (1.0 - r * r)) / i0b);
    }
    auto kernel = [&] (double d)
    {
        const double a = std::abs (d) * over;
        const size_t i = (size_t) a;
        if (i + 1 >= table.size()) return 0.f;
        const float f = (float) (a - (double) i);
        return table[i] + f * (table[i + 1] - table[i]);
    };
    const int numCh = in.getNumChannels();
    parallelFor (std::max (1, outLength / 4096 + 1), [&] (int block)
    {
        const int k0 = block * 4096, k1 = std::min (outLength, k0 + 4096);
        for (int k = k0; k < k1; ++k)
        {
            const double pos = k * ratio;
            const int centre = (int) std::floor (pos);
            const int j0 = std::max (0, centre - halfTaps + 1), j1 = std::min (inLen - 1, centre + halfTaps);
            for (int c = 0; c < numCh; ++c)
            {
                const float* x = in.getReadPointer (c);
                double acc = 0;
                for (int j = j0; j <= j1; ++j) acc += x[j] * kernel (pos - j);
                out.setSample (c, k, (float) acc);
            }
        }
    });
    return out;
}
} // namespace detail

juce::AudioBuffer<float> accompaniment (const juce::AudioBuffer<float>& mix, const juce::AudioBuffer<float>& voice)
{
    juce::AudioBuffer<float> rest (mix);
    for (int c = 0; c < rest.getNumChannels(); ++c)
        rest.addFrom (c, 0, voice, std::min (c, voice.getNumChannels() - 1), 0, std::min (rest.getNumSamples(), voice.getNumSamples()), -1.0f);
    return rest;
}

namespace
{
// Emenda dos trechos: rampa de "fade" amostras (seno ao quadrado) nas duas pontas. Trechos
// seguidos começam a cada chunk - fade amostras, então as rampas somam 1.
int fadeFor (const Model& model, bool bestQuality)
{
    return bestQuality ? model.chunk / 2 : std::min (model.chunk / 4, model.sampleRate);
}
} // namespace

int chunksFor (const Model& model, double seconds, bool bestQuality)
{
    const int fade = fadeFor (model, bestQuality), step = model.chunk - fade;
    const int len = (int) (seconds * model.sampleRate);
    return std::max (1, (len + fade + step - 1) / step);
}

Result separateVoice (const Model& model, const juce::AudioBuffer<float>& mix, double sampleRate,
                      juce::AudioBuffer<float>& voice, std::function<bool (float)> progress, bool bestQuality)
{
    Result res;
    if (! model.isLoaded()) { res.error = juce::String::fromUTF8 ("O modelo de separação não está carregado."); return res; }
    const int inCh = mix.getNumChannels(), inLen = mix.getNumSamples();
    if (inCh <= 0 || inLen <= 0) { res.error = juce::String::fromUTF8 ("O áudio está vazio."); return res; }

    // Leva para a taxa e os canais do modelo.
    juce::AudioBuffer<float> work (model.channels, inLen);
    for (int c = 0; c < model.channels; ++c) work.copyFrom (c, 0, mix, std::min (c, inCh - 1), 0, inLen);
    if (model.channels == 1 && inCh > 1)
    {
        work.applyGain (1.0f / (float) inCh);
        for (int c = 1; c < inCh; ++c) work.addFrom (0, 0, mix, c, 0, inLen, 1.0f / (float) inCh);
    }
    const bool convert = std::abs (sampleRate - model.sampleRate) > 0.5;
    if (convert) work = detail::resample (work, sampleRate, model.sampleRate);
    const int len = work.getNumSamples();

    // Trechos de "chunk" amostras; o primeiro começa "fade" amostras antes do áudio para a rampa
    // de entrada cair fora dele.
    const int C = model.chunk, F = fadeFor (model, bestQuality), step = C - F;
    const int first = -F;
    const int numChunks = std::max (1, (len + F + step - 1) / step);
    juce::AudioBuffer<float> outAcc (model.channels, len);
    outAcc.clear();
    std::vector<float> wsum ((size_t) len, 0.f);
    std::vector<float> fade ((size_t) C, 1.0f);
    for (int i = 0; i < F; ++i)
    {
        const double s = std::sin (0.5 * juce::MathConstants<double>::pi * (i + 0.5) / F);
        fade[(size_t) i] = (float) (s * s);
        fade[(size_t) (C - 1 - i)] = (float) (s * s);
    }

    juce::AudioBuffer<float> seg (model.channels, C), segOut (model.channels, C);
    std::vector<float> spec, mask;
    for (int k = 0; k < numChunks; ++k)
    {
        const int start = first + k * step;
        seg.clear();
        bool any = false;
        for (int c = 0; c < model.channels; ++c)
            for (int i = 0; i < C; ++i)
            {
                const int j = start + i;
                if (j >= 0 && j < len) { seg.setSample (c, i, work.getSample (c, j)); any = true; }
            }
        if (! any) continue;
        // Trecho em silêncio total: a voz é silêncio (a rede não precisa rodar).
        if (seg.getMagnitude (0, C) < 1.0e-7f)
        {
            segOut.clear();
        }
        else
        {
            int frames = 0;
            detail::stft (seg.getArrayOfReadPointers(), model.channels, C, model.nfft, model.hop, spec, frames);
            mask.assign (spec.size(), 0.f);
            const bool ok = model.forward (spec.data(), frames, mask.data(), [&] (float p)
            {
                return ! progress || progress (((float) k + p) / (float) numChunks);
            });
            if (! ok) { res.cancelled = true; return res; }
            const int W = model.rowWidth();
            for (int t = 0; t < frames; ++t)
            {
                float* s = spec.data() + (size_t) t * (size_t) W;
                const float* m = mask.data() + (size_t) t * (size_t) W;
                for (int j = 0; j < W; j += 2)
                {
                    const float a = s[j], b = s[j + 1], c = m[j], d = m[j + 1];
                    s[j] = a * c - b * d;
                    s[j + 1] = a * d + b * c;
                }
                for (int j = 0; j < 2 * model.channels; ++j) s[j] = 0.f; // sem DC
            }
            detail::istft (spec.data(), frames, model.channels, model.nfft, model.hop, C, segOut.getArrayOfWritePointers());
        }
        for (int i = 0; i < C; ++i)
        {
            const int j = start + i;
            if (j < 0 || j >= len) continue;
            const float w = fade[(size_t) i];
            for (int c = 0; c < model.channels; ++c) outAcc.addSample (c, j, segOut.getSample (c, i) * w);
            wsum[(size_t) j] += w;
        }
        if (progress && ! progress ((float) (k + 1) / (float) numChunks)) { res.cancelled = true; return res; }
    }
    for (int c = 0; c < model.channels; ++c)
    {
        float* o = outAcc.getWritePointer (c);
        for (int i = 0; i < len; ++i) o[i] = wsum[(size_t) i] > 1.0e-6f ? o[i] / wsum[(size_t) i] : 0.f;
    }

    // Volta para a taxa e os canais originais.
    if (convert) outAcc = detail::resample (outAcc, model.sampleRate, sampleRate, inLen);
    voice.setSize (inCh, inLen);
    for (int c = 0; c < inCh; ++c)
    {
        if (model.channels == 1) voice.copyFrom (c, 0, outAcc, 0, 0, inLen);
        else if (inCh == 1)
        {
            voice.copyFrom (0, 0, outAcc, 0, 0, inLen);
            voice.applyGain (0, 0, inLen, 0.5f);
            voice.addFrom (0, 0, outAcc, 1, 0, inLen, 0.5f);
        }
        else voice.copyFrom (c, 0, outAcc, std::min (c, model.channels - 1), 0, inLen);
    }
    res.ok = true;
    return res;
}
} // namespace milion::sep
