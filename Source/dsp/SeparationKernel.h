#pragma once
// Núcleo de multiplicação de matrizes da separação (Windows/Linux; no Mac usa o Accelerate).
// C[M x N] += A[M x K] * B[K x N], tudo por linhas. gemmAvx2 só existe em x86 (MILION_SEP_AVX2)
// e só pode ser chamado se o processador tiver AVX2 e FMA.
namespace milion::sep::kernel
{
void gemmGeneric (int M, int N, int K, const float* A, int lda, const float* B, int ldb, float* C, int ldc);
void gemmAvx2 (int M, int N, int K, const float* A, int lda, const float* B, int ldb, float* C, int ldc);
} // namespace milion::sep::kernel
