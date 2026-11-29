#pragma once
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <array>
#include <vector>
#include <cmath>

namespace milion::dsp
{
// Ponto de escuta do analisador: o áudio grava aqui (mono, sem travas) e a interface lê as últimas amostras.
class SpectrumTap
{
public:
    static constexpr int kSize = 8192; // potência de 2

    void push (const float* const* data, int numCh, int n)
    {
        unsigned w = write.load (std::memory_order_relaxed);
        const float g = numCh > 1 ? 0.5f : 1.f;
        for (int i = 0; i < n; ++i)
        {
            float s = data[0][i];
            if (numCh > 1) s += data[1][i];
            ring[w & (kSize - 1)].store (s * g, std::memory_order_relaxed);
            ++w;
        }
        write.store (w, std::memory_order_release);
    }

    // Copia as últimas n amostras (n <= kSize) para dst, da mais antiga para a mais nova.
    void copyLatest (float* dst, int n) const
    {
        const unsigned w = write.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i)
            dst[i] = ring[(w - (unsigned) n + (unsigned) i) & (kSize - 1)].load (std::memory_order_relaxed);
    }

    unsigned samplesWritten() const { return write.load (std::memory_order_acquire); }

private:
    std::array<std::atomic<float>, kSize> ring {};
    std::atomic<unsigned> write { 0 };
};

// Transforma um trecho de áudio num espectro em pontos espaçados em escala logarítmica.
// Uma senoide de amplitude 1 aparece em 0 dB.
class SpectrumAnalyzer
{
public:
    static constexpr int kOrder = 12, kFft = 1 << kOrder; // 4096 pontos (~93 ms a 44,1 kHz)

    SpectrumAnalyzer() : fft (kOrder), window ((size_t) kFft), buf ((size_t) kFft * 2)
    {
        for (int i = 0; i < kFft; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) (kFft - 1));
    }

    // input: kFft amostras. outDb: um valor por ponto, de loHz a hiHz em escala log.
    void analyse (const float* input, double sr, float loHz, float hiHz, std::vector<float>& outDb)
    {
        for (int i = 0; i < kFft; ++i) buf[(size_t) i] = input[i] * window[(size_t) i];
        std::fill (buf.begin() + kFft, buf.end(), 0.f);
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);

        const int points = (int) outDb.size();
        const float binHz = (float) sr / (float) kFft, scale = 4.0f / (float) kFft; // janela de Hann: ganho coerente 0,5
        const float ratio = std::pow (hiHz / loHz, 1.0f / (float) std::max (1, points - 1));
        const float half = std::sqrt (ratio); // cada ponto cobre do meio até o meio do vizinho
        for (int p = 0; p < points; ++p)
        {
            const float f = loHz * std::pow (ratio, (float) p);
            const float b0 = f / half / binHz, b1 = f * half / binHz;
            float mag;
            if ((int) b1 - (int) b0 < 1)
            {
                // Poucos bins por ponto (graves): interpola.
                const float b = juce::jlimit (0.f, (float) (kFft / 2 - 1), f / binHz);
                const int i = (int) b;
                const float t = b - (float) i;
                mag = buf[(size_t) i] * (1 - t) + buf[(size_t) std::min (i + 1, kFft / 2)] * t;
            }
            else
            {
                mag = 0;
                for (int i = std::max (0, (int) std::ceil (b0)); i <= std::min (kFft / 2, (int) b1); ++i) mag = std::max (mag, buf[(size_t) i]);
            }
            outDb[(size_t) p] = 20.0f * std::log10 (std::max (mag * scale, 1.0e-7f));
        }
    }

private:
    juce::dsp::FFT fft;
    std::vector<float> window, buf;
};
} // namespace milion::dsp
