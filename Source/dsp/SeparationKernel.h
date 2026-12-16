#pragma once
// Núcleo de multiplicação de matrizes da separação (Windows/Linux/Android; no Mac usa o Accelerate).
// C[M x N] += A[M x K] * B[K x N], tudo por linhas.
// - gemmAvx2 só existe em x86 (MILION_SEP_AVX2) e só pode ser chamado se o processador tiver AVX2 e FMA.
// - gemmNeon só existe em ARM 64 bits (celulares; MILION_SEP_NEON).
// - As versões "Half" recebem B em meia precisão (float16, os pesos como vêm do arquivo): metade
//   da memória, convertida para float na hora de copiar o bloco de B (a conta é toda em float).
#include <cstdint>
#include <cstring>

namespace milion::sep::kernel
{
void gemmGeneric (int M, int N, int K, const float* A, int lda, const float* B, int ldb, float* C, int ldc);
void gemmGenericHalf (int M, int N, int K, const float* A, int lda, const uint16_t* B, int ldb, float* C, int ldc);
void gemmAvx2 (int M, int N, int K, const float* A, int lda, const float* B, int ldb, float* C, int ldc);
void gemmNeon (int M, int N, int K, const float* A, int lda, const float* B, int ldb, float* C, int ldc);
void gemmNeonHalf (int M, int N, int K, const float* A, int lda, const uint16_t* B, int ldb, float* C, int ldc);

// float16 (IEEE 754 binary16) -> float, sem depender do processador.
inline float halfToFloat (uint16_t h)
{
    const uint32_t sign = (uint32_t) (h & 0x8000) << 16;
    uint32_t exp = (h >> 10) & 0x1f, mant = h & 0x3ff, bits;
    if (exp == 0)
    {
        if (mant == 0) bits = sign;
        else
        {
            exp = 127 - 15 + 1;
            while ((mant & 0x400) == 0) { mant <<= 1; --exp; }
            mant &= 0x3ff;
            bits = sign | (exp << 23) | (mant << 13);
        }
    }
    else if (exp == 31) bits = sign | 0x7f800000u | (mant << 13);
    else bits = sign | ((exp + 127 - 15) << 23) | (mant << 13);
    float f;
    std::memcpy (&f, &bits, 4);
    return f;
}
} // namespace milion::sep::kernel
