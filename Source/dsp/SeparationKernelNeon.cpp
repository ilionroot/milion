// Núcleo para ARM 64 bits (celulares Android, Linux ARM): bloco de 8 linhas x 12 colunas inteiro em
// registradores (24 acumuladores de 4 floats), com A e B copiados para blocos contínuos.
// Em outros processadores este arquivo fica vazio.
#include "SeparationKernel.h"

#if defined(__aarch64__) || defined(_M_ARM64)
 #include <arm_neon.h>
 #include <algorithm>
 #include <cstddef>
 #include <vector>

namespace milion::sep::kernel
{
namespace
{
constexpr int MR = 8, NR = 12;
constexpr int KC = 256;      // profundidade do bloco (A: 8 KB no L1)
constexpr int NC = 12 * 16;  // colunas do bloco de B (KC x NC = 192 KB no L2)

// Copia um trecho de B (kc linhas x nc colunas) em fatias de 12 colunas: fatia p, linha k em
// panel[(p * kc + k) * 12]. Colunas que faltam no fim viram zero.
inline void packB (const float* B, int ldb, int kc, int nc, float* panel)
{
    for (int p = 0; p * NR < nc; ++p)
    {
        const int j0 = p * NR, w = std::min (NR, nc - j0);
        float* dst = panel + (size_t) p * (size_t) kc * NR;
        for (int k = 0; k < kc; ++k, dst += NR)
        {
            const float* src = B + (size_t) k * (size_t) ldb + j0;
            if (w == NR)
            {
                vst1q_f32 (dst, vld1q_f32 (src));
                vst1q_f32 (dst + 4, vld1q_f32 (src + 4));
                vst1q_f32 (dst + 8, vld1q_f32 (src + 8));
            }
            else
            {
                int j = 0;
                for (; j < w; ++j) dst[j] = src[j];
                for (; j < NR; ++j) dst[j] = 0.f;
            }
        }
    }
}

inline void packB (const uint16_t* B, int ldb, int kc, int nc, float* panel)
{
    for (int p = 0; p * NR < nc; ++p)
    {
        const int j0 = p * NR, w = std::min (NR, nc - j0);
        float* dst = panel + (size_t) p * (size_t) kc * NR;
        for (int k = 0; k < kc; ++k, dst += NR)
        {
            const uint16_t* src = B + (size_t) k * (size_t) ldb + j0;
            if (w == NR)
            {
                // float16 -> float32 pela instrução do processador (FCVTL).
                const float16x8_t h = vreinterpretq_f16_u16 (vld1q_u16 (src));
                const float16x4_t h2 = vreinterpret_f16_u16 (vld1_u16 (src + 8));
                vst1q_f32 (dst, vcvt_f32_f16 (vget_low_f16 (h)));
                vst1q_f32 (dst + 4, vcvt_high_f32_f16 (h));
                vst1q_f32 (dst + 8, vcvt_f32_f16 (h2));
            }
            else
            {
                int j = 0;
                for (; j < w; ++j) dst[j] = halfToFloat (src[j]);
                for (; j < NR; ++j) dst[j] = 0.f;
            }
        }
    }
}

// Copia 8 linhas de A (kc colunas) intercaladas: Ap[k * 8 + r]. Linhas que faltam viram zero.
inline void packA (const float* A, int lda, int rows, int kc, float* Ap)
{
    for (int r = 0; r < MR; ++r)
    {
        if (r < rows)
        {
            const float* src = A + (size_t) r * (size_t) lda;
            for (int k = 0; k < kc; ++k) Ap[k * MR + r] = src[k];
        }
        else
            for (int k = 0; k < kc; ++k) Ap[k * MR + r] = 0.f;
    }
}

// C[8 x 12] += Ap * Bp, com rows x cols válidos em C.
inline void micro (int kc, const float* __restrict Ap, const float* __restrict Bp, float* C, int ldc, int rows, int cols)
{
    float32x4_t c00 = vdupq_n_f32 (0), c01 = c00, c02 = c00, c10 = c00, c11 = c00, c12 = c00,
                c20 = c00, c21 = c00, c22 = c00, c30 = c00, c31 = c00, c32 = c00,
                c40 = c00, c41 = c00, c42 = c00, c50 = c00, c51 = c00, c52 = c00,
                c60 = c00, c61 = c00, c62 = c00, c70 = c00, c71 = c00, c72 = c00;
    for (int k = 0; k < kc; ++k)
    {
        const float32x4_t a0 = vld1q_f32 (Ap), a1 = vld1q_f32 (Ap + 4);
        const float32x4_t b0 = vld1q_f32 (Bp), b1 = vld1q_f32 (Bp + 4), b2 = vld1q_f32 (Bp + 8);
        Ap += MR; Bp += NR;
        c00 = vfmaq_laneq_f32 (c00, b0, a0, 0); c01 = vfmaq_laneq_f32 (c01, b1, a0, 0); c02 = vfmaq_laneq_f32 (c02, b2, a0, 0);
        c10 = vfmaq_laneq_f32 (c10, b0, a0, 1); c11 = vfmaq_laneq_f32 (c11, b1, a0, 1); c12 = vfmaq_laneq_f32 (c12, b2, a0, 1);
        c20 = vfmaq_laneq_f32 (c20, b0, a0, 2); c21 = vfmaq_laneq_f32 (c21, b1, a0, 2); c22 = vfmaq_laneq_f32 (c22, b2, a0, 2);
        c30 = vfmaq_laneq_f32 (c30, b0, a0, 3); c31 = vfmaq_laneq_f32 (c31, b1, a0, 3); c32 = vfmaq_laneq_f32 (c32, b2, a0, 3);
        c40 = vfmaq_laneq_f32 (c40, b0, a1, 0); c41 = vfmaq_laneq_f32 (c41, b1, a1, 0); c42 = vfmaq_laneq_f32 (c42, b2, a1, 0);
        c50 = vfmaq_laneq_f32 (c50, b0, a1, 1); c51 = vfmaq_laneq_f32 (c51, b1, a1, 1); c52 = vfmaq_laneq_f32 (c52, b2, a1, 1);
        c60 = vfmaq_laneq_f32 (c60, b0, a1, 2); c61 = vfmaq_laneq_f32 (c61, b1, a1, 2); c62 = vfmaq_laneq_f32 (c62, b2, a1, 2);
        c70 = vfmaq_laneq_f32 (c70, b0, a1, 3); c71 = vfmaq_laneq_f32 (c71, b1, a1, 3); c72 = vfmaq_laneq_f32 (c72, b2, a1, 3);
    }
    if (rows == MR && cols == NR)
    {
        auto add = [ldc, C] (int r, float32x4_t x0, float32x4_t x1, float32x4_t x2)
        {
            float* c = C + (size_t) r * (size_t) ldc;
            vst1q_f32 (c, vaddq_f32 (vld1q_f32 (c), x0));
            vst1q_f32 (c + 4, vaddq_f32 (vld1q_f32 (c + 4), x1));
            vst1q_f32 (c + 8, vaddq_f32 (vld1q_f32 (c + 8), x2));
        };
        add (0, c00, c01, c02); add (1, c10, c11, c12); add (2, c20, c21, c22); add (3, c30, c31, c32);
        add (4, c40, c41, c42); add (5, c50, c51, c52); add (6, c60, c61, c62); add (7, c70, c71, c72);
        return;
    }
    alignas (16) float t[MR][NR];
    auto put = [&t] (int r, float32x4_t x0, float32x4_t x1, float32x4_t x2)
    {
        vst1q_f32 (t[r], x0); vst1q_f32 (t[r] + 4, x1); vst1q_f32 (t[r] + 8, x2);
    };
    put (0, c00, c01, c02); put (1, c10, c11, c12); put (2, c20, c21, c22); put (3, c30, c31, c32);
    put (4, c40, c41, c42); put (5, c50, c51, c52); put (6, c60, c61, c62); put (7, c70, c71, c72);
    for (int r = 0; r < rows; ++r)
    {
        float* c = C + (size_t) r * (size_t) ldc;
        for (int j = 0; j < cols; ++j) c[j] += t[r][j];
    }
}

template <typename BT>
void gemmImpl (int M, int N, int K, const float* A, int lda, const BT* B, int ldb, float* C, int ldc)
{
    if (M <= 0 || N <= 0 || K <= 0) return;
    // Cada thread com os seus blocos (a separação chama isto de várias threads ao mesmo tempo).
    thread_local std::vector<float> panelStore, aStore;
    panelStore.resize ((size_t) KC * NC + 16);
    aStore.resize ((size_t) KC * MR + 16);
    float* panel = panelStore.data();
    float* Ap = aStore.data();
    for (int k0 = 0; k0 < K; k0 += KC)
    {
        const int kc = std::min (KC, K - k0);
        for (int j0 = 0; j0 < N; j0 += NC)
        {
            const int nc = std::min (NC, N - j0);
            packB (B + (size_t) k0 * (size_t) ldb + j0, ldb, kc, nc, panel);
            for (int i0 = 0; i0 < M; i0 += MR)
            {
                const int rows = std::min (MR, M - i0);
                packA (A + (size_t) i0 * (size_t) lda + k0, lda, rows, kc, Ap);
                for (int p = 0; p * NR < nc; ++p)
                {
                    const int cols = std::min (NR, nc - p * NR);
                    micro (kc, Ap, panel + (size_t) p * (size_t) kc * NR,
                           C + (size_t) i0 * (size_t) ldc + j0 + p * NR, ldc, rows, cols);
                }
            }
        }
    }
}
} // namespace

void gemmNeon (int M, int N, int K, const float* A, int lda, const float* B, int ldb, float* C, int ldc)
{
    gemmImpl (M, N, K, A, lda, B, ldb, C, ldc);
}

void gemmNeonHalf (int M, int N, int K, const float* A, int lda, const uint16_t* B, int ldb, float* C, int ldc)
{
    gemmImpl (M, N, K, A, lda, B, ldb, C, ldc);
}
} // namespace milion::sep::kernel
#endif
