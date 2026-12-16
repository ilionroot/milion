// Núcleo com AVX2/FMA (compilado com /arch:AVX2 ou -mavx2 -mfma; ver CMakeLists.txt). Só é
// chamado depois de conferir que o processador tem AVX2 e FMA.
// Bloco de 6 linhas x 16 colunas inteiro em registradores (12 acumuladores de 8 floats).
#include "SeparationKernel.h"
#include <immintrin.h>
#include <algorithm>
#include <cstddef>

namespace milion::sep::kernel
{
namespace
{
template <int MR>
inline void block (int K, const float* A, int lda, const float* B, int ldb, float* C, int ldc)
{
    __m256 c0[MR], c1[MR];
    for (int r = 0; r < MR; ++r)
    {
        c0[r] = _mm256_loadu_ps (C + (size_t) r * (size_t) ldc);
        c1[r] = _mm256_loadu_ps (C + (size_t) r * (size_t) ldc + 8);
    }
    for (int k = 0; k < K; ++k)
    {
        const float* b = B + (size_t) k * (size_t) ldb;
        const __m256 b0 = _mm256_loadu_ps (b), b1 = _mm256_loadu_ps (b + 8);
        for (int r = 0; r < MR; ++r)
        {
            const __m256 a = _mm256_broadcast_ss (A + (size_t) r * (size_t) lda + (size_t) k);
            c0[r] = _mm256_fmadd_ps (a, b0, c0[r]);
            c1[r] = _mm256_fmadd_ps (a, b1, c1[r]);
        }
    }
    for (int r = 0; r < MR; ++r)
    {
        _mm256_storeu_ps (C + (size_t) r * (size_t) ldc, c0[r]);
        _mm256_storeu_ps (C + (size_t) r * (size_t) ldc + 8, c1[r]);
    }
}
} // namespace

void gemmAvx2 (int M, int N, int K, const float* A, int lda, const float* B, int ldb, float* C, int ldc)
{
    // K em fatias de 256: o pedaço de B (256 x 16) fica no cache enquanto passa por todas as linhas.
    constexpr int KC = 256;
    const int n16 = N / 16 * 16;
    for (int k0 = 0; k0 < K; k0 += KC)
    {
        const int kc = std::min (KC, K - k0);
        const float* Ak = A + k0;
        const float* Bk = B + (size_t) k0 * (size_t) ldb;
        for (int j0 = 0; j0 < n16; j0 += 16)
        {
            // Copia o pedaço de B para um bloco contínuo: com linhas longas (ldb grande) as
            // linhas de B cairiam no mesmo conjunto do cache e se expulsariam.
            alignas (32) float panel[KC * 16];
            for (int k = 0; k < kc; ++k)
            {
                const float* src = Bk + (size_t) k * (size_t) ldb + j0;
                _mm256_store_ps (panel + k * 16, _mm256_loadu_ps (src));
                _mm256_store_ps (panel + k * 16 + 8, _mm256_loadu_ps (src + 8));
            }
            int i0 = 0;
            for (; i0 + 6 <= M; i0 += 6)
                block<6> (kc, Ak + (size_t) i0 * (size_t) lda, lda, panel, 16, C + (size_t) i0 * (size_t) ldc + (size_t) j0, ldc);
            for (; i0 < M; ++i0)
                block<1> (kc, Ak + (size_t) i0 * (size_t) lda, lda, panel, 16, C + (size_t) i0 * (size_t) ldc + (size_t) j0, ldc);
        }
    }
    if (n16 < N) // colunas que sobram (menos de 16)
        gemmGeneric (M, N - n16, K, A, lda, B + n16, ldb, C + n16, ldc);
}
} // namespace milion::sep::kernel
