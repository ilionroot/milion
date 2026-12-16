// Núcleo genérico (qualquer processador): blocos de 4 linhas x 128 colunas com os acumuladores no
// cache L1; o laço de dentro (sobre j) vira instruções vetoriais.
#include "SeparationKernel.h"
#include <algorithm>
#include <cstddef>
#include <cstring>

namespace milion::sep::kernel
{
namespace
{
inline void copyRow (float* dst, const float* src, int n) { std::memcpy (dst, src, sizeof (float) * (size_t) n); }
inline void copyRow (float* dst, const uint16_t* src, int n) { for (int j = 0; j < n; ++j) dst[j] = halfToFloat (src[j]); }

template <typename BT>
void gemmImpl (int M, int N, int K, const float* A, int lda, const BT* B, int ldb, float* C, int ldc)
{
    constexpr int NB = 128, KC = 128;
    alignas (64) float acc[4][NB];
    alignas (64) float panel[KC * NB];
    for (int k0 = 0; k0 < K; k0 += KC)
    {
        const int kc = std::min (KC, K - k0);
        for (int j0 = 0; j0 < N; j0 += NB)
        {
            const int nb = std::min (NB, N - j0);
            // Copia o pedaço de B para um bloco contínuo (linhas longas de B cairiam no mesmo
            // conjunto do cache e se expulsariam).
            for (int k = 0; k < kc; ++k) copyRow (panel + k * NB, B + (size_t) (k0 + k) * (size_t) ldb + j0, nb);
            int i0 = 0;
            for (; i0 + 4 <= M; i0 += 4)
            {
                for (int r = 0; r < 4; ++r) std::memcpy (acc[r], C + (size_t) (i0 + r) * (size_t) ldc + j0, sizeof (float) * (size_t) nb);
                const float* a0 = A + (size_t) i0 * (size_t) lda + k0;
                const float* a1 = a0 + lda;
                const float* a2 = a1 + lda;
                const float* a3 = a2 + lda;
                for (int k = 0; k < kc; ++k)
                {
                    const float* __restrict b = panel + k * NB;
                    const float v0 = a0[k], v1 = a1[k], v2 = a2[k], v3 = a3[k];
                    float* __restrict c0 = acc[0];
                    float* __restrict c1 = acc[1];
                    float* __restrict c2 = acc[2];
                    float* __restrict c3 = acc[3];
                    for (int j = 0; j < nb; ++j)
                    {
                        const float bj = b[j];
                        c0[j] += v0 * bj; c1[j] += v1 * bj; c2[j] += v2 * bj; c3[j] += v3 * bj;
                    }
                }
                for (int r = 0; r < 4; ++r) std::memcpy (C + (size_t) (i0 + r) * (size_t) ldc + j0, acc[r], sizeof (float) * (size_t) nb);
            }
            for (; i0 < M; ++i0)
            {
                float* __restrict c = C + (size_t) i0 * (size_t) ldc + j0;
                const float* a = A + (size_t) i0 * (size_t) lda + k0;
                for (int k = 0; k < kc; ++k)
                {
                    const float* __restrict b = panel + k * NB;
                    const float v = a[k];
                    for (int j = 0; j < nb; ++j) c[j] += v * b[j];
                }
            }
        }
    }
}
} // namespace

void gemmGeneric (int M, int N, int K, const float* A, int lda, const float* B, int ldb, float* C, int ldc)
{
    gemmImpl (M, N, K, A, lda, B, ldb, C, ldc);
}

void gemmGenericHalf (int M, int N, int K, const float* A, int lda, const uint16_t* B, int ldb, float* C, int ldc)
{
    gemmImpl (M, N, K, A, lda, B, ldb, C, ldc);
}
} // namespace milion::sep::kernel
