#pragma once
#include "Biquad.h"
#include <juce_dsp/juce_dsp.h>
#include <vector>

namespace milion::dsp
{
// Redutor de ruído espectral (STFT 1024 / salto 256). Aprende o ruído sozinho rastreando o mínimo
// de energia de cada faixa de frequência ao longo do tempo, e aplica ganho suavizado (sem "ruído musical").
class Denoiser
{
public:
    static constexpr int order = 10, N = 1 << order, H = N / 4, bins = N / 2 + 1;

    static int latencySamples() { return N; }

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (int i = 0; i < N; ++i) // raiz de Hann periódica: análise e síntese
            window[(size_t) i] = (float) std::sqrt (0.5 - 0.5 * std::cos (2.0 * kPi * i / N));
        for (auto& c : chans) { c.in.assign (N, 0.f); c.out.assign (N, 0.f); }
        fftBuf.assign (2 * N, 0.f);
        spec.assign (2, std::vector<float> (2 * N, 0.f));
        power.assign (bins, 0.f);
        noise.assign (bins, 1e-9f);
        gains.assign (bins, 1.f);
        tmp.assign (bins, 1.f);
        pos = 0; count = 0; framesSeen = 0;
        // Fator de subida do piso: +3 dB por segundo.
        rise = (float) std::pow (10.0, 0.3 * (double) H / sr);
    }

    // Zera o que está em trânsito (mantém o ruído aprendido). Seguro na thread de áudio.
    void reset()
    {
        for (auto& c : chans) { std::fill (c.in.begin(), c.in.end(), 0.f); std::fill (c.out.begin(), c.out.end(), 0.f); }
        pos = 0; count = 0;
    }

    void set (bool enabled, float reductionDb, float sensitivity01, float hiss01)
    {
        on = enabled; floorGain = dbToGain (-reductionDb); sens = sensitivity01; hiss = hiss01;
    }

    // Processa até 2 canais no lugar. A saída tem atraso fixo de N amostras.
    void process (float* const* data, int numCh, int n)
    {
        numCh = std::min (numCh, 2);
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < numCh; ++c)
            {
                auto& ch = chans[(size_t) c];
                ch.in[(size_t) pos] = data[c][i];
                data[c][i] = ch.out[(size_t) pos];
                ch.out[(size_t) pos] = 0.f;
            }
            pos = (pos + 1) % N;
            if (++count == H) { count = 0; processFrame (numCh); }
        }
    }

private:
    void processFrame (int numCh)
    {
        std::fill (power.begin(), power.end(), 0.f);
        for (int c = 0; c < numCh; ++c)
        {
            auto& s = spec[(size_t) c];
            const auto& in = chans[(size_t) c].in;
            for (int k = 0; k < N; ++k)
                s[(size_t) k] = in[(size_t) ((pos + k) % N)] * window[(size_t) k];
            std::fill (s.begin() + N, s.end(), 0.f);
            fft.performRealOnlyForwardTransform (s.data(), true);
            for (int b = 0; b < bins; ++b)
                power[(size_t) b] += (s[(size_t) (2 * b)] * s[(size_t) (2 * b)] + s[(size_t) (2 * b + 1)] * s[(size_t) (2 * b + 1)]) / (float) numCh;
        }

        ++framesSeen;
        const float binHz = (float) (sr / N);
        const float baseOver = 1.0f + 3.0f * sens; // sobre-subtração
        const float gUp = 0.55f, gDown = 0.85f;    // suavização temporal do ganho

        for (int b = 0; b < bins; ++b)
        {
            auto& nz = noise[(size_t) b];
            const float p = power[(size_t) b];
            // Rastreamento de mínimo: desce rápido, sobe devagar. Nos primeiros quadros aprende direto.
            if (framesSeen < 8) nz = framesSeen == 1 ? p : std::min (nz, p);
            else nz = p < nz ? 0.7f * nz + 0.3f * p : nz * rise;
            nz = std::max (nz, 1e-12f);

            const float f = (float) b * binHz;
            const float hf = std::clamp ((f - 2000.f) / 4000.f, 0.f, 1.f);
            const float over = baseOver * (1.0f - 0.4f * hiss * (1.0f - hf)) * (1.0f + 1.2f * hiss * hf) * 1.5f;
            const float g = on ? std::sqrt (std::max (0.f, 1.0f - over * nz / std::max (p, 1e-12f))) : 1.0f;
            tmp[(size_t) b] = std::max (on ? floorGain : 1.0f, g);
        }
        // Suavização em frequência (3 faixas) e no tempo.
        for (int b = 0; b < bins; ++b)
        {
            const float a = tmp[(size_t) std::max (0, b - 1)], m = tmp[(size_t) b], z = tmp[(size_t) std::min (bins - 1, b + 1)];
            const float target = 0.25f * a + 0.5f * m + 0.25f * z;
            auto& g = gains[(size_t) b];
            g = target > g ? gUp * g + (1 - gUp) * target : gDown * g + (1 - gDown) * target;
        }

        for (int c = 0; c < numCh; ++c)
        {
            auto& s = spec[(size_t) c];
            for (int b = 0; b < bins; ++b) { s[(size_t) (2 * b)] *= gains[(size_t) b]; s[(size_t) (2 * b + 1)] *= gains[(size_t) b]; }
            fft.performRealOnlyInverseTransform (s.data());
            auto& out = chans[(size_t) c].out;
            for (int k = 0; k < N; ++k) // Hann com 75% de sobreposição soma 2
                out[(size_t) ((pos + k) % N)] += s[(size_t) k] * window[(size_t) k] * 0.5f;
        }
    }

    struct Chan { std::vector<float> in, out; };
    double sr = 44100;
    juce::dsp::FFT fft { order };
    std::array<float, N> window {};
    std::array<Chan, 2> chans;
    std::vector<float> fftBuf, power, noise, gains, tmp;
    std::vector<std::vector<float>> spec;
    int pos = 0, count = 0, framesSeen = 0;
    float rise = 1.01f, floorGain = 0.25f, sens = 0.5f, hiss = 0.5f;
    bool on = false;
};
} // namespace milion::dsp
