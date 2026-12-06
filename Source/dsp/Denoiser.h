#pragma once
#include "Biquad.h"
#include <juce_dsp/juce_dsp.h>
#include <vector>
#include <atomic>

namespace milion::dsp
{
// Redutor de ruído espectral (STFT 1024 / salto 256), no estilo dos redutores de voz clássicos:
// - Ruído estimado por faixa com presença de voz (MCRA, Cohen): um mínimo que segue o piso, e a
//   estimativa só anda onde a faixa parece ruído; onde há voz, ela quase não muda.
// - Ganho de Wiener com relação sinal-ruído "decision-directed" (Ephraim e Malah): mistura o quadro
//   anterior já limpo com o atual, o que tira o "ruído musical" (assobios) sem embaçar a voz.
// - "Aprender ruído": guarda o perfil de um trecho só de ruído e passa a usá-lo como base fixa
//   (útil quando a voz não tem pausas para o piso ser medido).
class Denoiser
{
public:
    static constexpr int order = 10, N = 1 << order, H = N / 4, bins = N / 2 + 1;
    static constexpr double kLearnSeconds = 2.0;
    static int latencySamples() { return N; }

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (int i = 0; i < N; ++i) // raiz de Hann periódica: análise e síntese
            window[(size_t) i] = (float) std::sqrt (0.5 - 0.5 * std::cos (2.0 * kPi * i / N));
        for (auto& c : chans) { c.in.assign (N, 0.f); c.out.assign (N, 0.f); }
        spec.assign (2, std::vector<float> (2 * N, 0.f));
        for (auto* v : { &power, &smoothP, &minP, &tmpMin, &presence, &prevClean, &gains, &tmp, &learnAcc })
            v->assign (bins, 0.f);
        noise.assign (bins, 1e-9f);
        std::fill (gains.begin(), gains.end(), 1.f);
        pos = 0; count = 0; framesSeen = 0; learnFrames = 0;
        // Fator de subida do mínimo: +3 dB por segundo.
        rise = (float) std::pow (10.0, 0.3 * (double) H / sr);
        learning.store (false);
        applyPendingProfile();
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

    // ---- Aprender ruído (thread de mensagens chama; o áudio mede).
    void startLearning() { learnRequest.store (true); }
    bool isLearning() const { return learning.load() || learnRequest.load(); }
    bool hasProfile() const { return profileActive.load(); }
    void forgetProfile() { const juce::SpinLock::ScopedLockType sl (profileLock); pending.clear(); pendingSet = true; }
    // Perfil em potência por frequência (Hz -> potência), para salvar no projeto.
    std::vector<std::pair<float, float>> getProfile() const
    {
        const juce::SpinLock::ScopedLockType sl (profileLock);
        return savedProfile;
    }
    void setProfile (const std::vector<std::pair<float, float>>& p)
    {
        const juce::SpinLock::ScopedLockType sl (profileLock);
        pending = p; pendingSet = true;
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

    // Ruído estimado agora numa faixa (para os testes).
    float noiseAt (int bin) const { return noise[(size_t) bin]; }

private:
    void applyPendingProfile()
    {
        const juce::SpinLock::ScopedTryLockType sl (profileLock);
        if (! sl.isLocked() || ! pendingSet) return;
        pendingSet = false;
        savedProfile = pending;
        if (pending.size() < 2) { profileActive.store (false); return; }
        // Reamostra o perfil (guardado por frequência) para as faixas desta taxa.
        learned.assign (bins, 0.f);
        size_t j = 0;
        for (int b = 0; b < bins; ++b)
        {
            const float hz = (float) (b * sr / N);
            while (j + 2 < pending.size() && pending[j + 1].first < hz) ++j;
            const auto& p0 = pending[j]; const auto& p1 = pending[j + 1];
            const float t = std::clamp ((hz - p0.first) / std::max (1.0f, p1.first - p0.first), 0.0f, 1.0f);
            learned[(size_t) b] = std::max (1e-12f, p0.second + t * (p1.second - p0.second));
        }
        profileActive.store (true);
    }

    void processFrame (int numCh)
    {
        applyPendingProfile();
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

        // ---- Aprender ruído: média da potência por faixa durante kLearnSeconds.
        if (learnRequest.exchange (false)) { std::fill (learnAcc.begin(), learnAcc.end(), 0.f); learnFrames = 0; learning.store (true); }
        if (learning.load())
        {
            for (int b = 0; b < bins; ++b) learnAcc[(size_t) b] += power[(size_t) b];
            if (++learnFrames >= (int) (kLearnSeconds * sr / H))
            {
                learning.store (false);
                const juce::SpinLock::ScopedTryLockType sl (profileLock);
                if (sl.isLocked())
                {
                    savedProfile.clear();
                    for (int b = 0; b < bins; ++b) savedProfile.push_back ({ (float) (b * sr / N), learnAcc[(size_t) b] / (float) learnFrames });
                    pending = savedProfile; pendingSet = true;
                }
            }
        }

        // ---- Estimativa do ruído (MCRA simplificado).
        const bool useLearned = profileActive.load() && learned.size() == (size_t) bins;
        for (int b = 0; b < bins; ++b)
        {
            const float lo = power[(size_t) std::max (0, b - 1)], mi = power[(size_t) b], hi = power[(size_t) std::min (bins - 1, b + 1)];
            const float pf = 0.25f * lo + 0.5f * mi + 0.25f * hi;           // suavizada na frequência
            auto& S = smoothP[(size_t) b];
            S = framesSeen == 1 ? pf : 0.7f * S + 0.3f * pf;                // e no tempo
        }
        // No começo (voz pode já estar soando) o piso vem do vale vizinho em frequência:
        // uma nota ocupa poucas faixas, o ruído ocupa todas.
        if (framesSeen < 8)
            for (int b = 0; b < bins; ++b)
            {
                float v = smoothP[(size_t) b];
                for (int k = std::max (0, b - 8); k <= std::min (bins - 1, b + 8); ++k) v = std::min (v, smoothP[(size_t) k]);
                tmpMin[(size_t) b] = std::min (smoothP[(size_t) b], 4.0f * v);   // vale x4: o mínimo local fica abaixo da média do ruído
            }
        for (int b = 0; b < bins; ++b)
        {
            const float mi = power[(size_t) b], S = smoothP[(size_t) b];
            auto& m = minP[(size_t) b];
            if (framesSeen < 8) m = framesSeen == 1 ? tmpMin[(size_t) b] : std::min (m, tmpMin[(size_t) b]);
            else m = S < m ? S : m * rise;                                  // mínimo: desce na hora, sobe devagar
            const float present = S > 5.0f * m ? 1.0f : 0.0f;              // voz nesta faixa?
            auto& pr = presence[(size_t) b];
            pr = 0.8f * pr + 0.2f * present;
            auto& nz = noise[(size_t) b];
            if (framesSeen < 8) nz = m;
            else
            {
                const float ad = 0.85f + 0.15f * pr;                        // com voz, quase não anda
                nz = ad * nz + (1.0f - ad) * mi;
                nz = std::min (nz, 2.5f * m);                               // nunca muito acima do piso medido
            }
            nz = std::max (nz, 1e-12f);
            if (useLearned) nz = std::max (learned[(size_t) b], std::min (nz, learned[(size_t) b] * 2.0f));
        }

        // ---- Ganho de Wiener com SNR decision-directed.
        const float binHz = (float) (sr / N);
        const float baseOver = 1.0f + 2.0f * sens;
        for (int b = 0; b < bins; ++b)
        {
            const float nz = noise[(size_t) b], p = power[(size_t) b];
            const float post = p / nz;
            const float prio = 0.98f * prevClean[(size_t) b] / nz + 0.02f * std::max (0.0f, post - 1.0f);
            const float f = (float) b * binHz;
            const float hf = std::clamp ((f - 2000.f) / 4000.f, 0.f, 1.f);
            const float over = baseOver * (1.0f - 0.4f * hiss * (1.0f - hf)) * (1.0f + 1.2f * hiss * hf);
            const float g = on ? prio / (prio + over) : 1.0f;
            const float gg = std::max (on ? floorGain : 1.0f, g);
            tmp[(size_t) b] = gg;
            prevClean[(size_t) b] = g * g * p;                              // estimativa limpa deste quadro
        }
        // Suavização leve em frequência (3 faixas) e no tempo (só na subida da redução).
        for (int b = 0; b < bins; ++b)
        {
            const float a = tmp[(size_t) std::max (0, b - 1)], m = tmp[(size_t) b], z = tmp[(size_t) std::min (bins - 1, b + 1)];
            const float target = 0.25f * a + 0.5f * m + 0.25f * z;
            auto& g = gains[(size_t) b];
            g = target > g ? target : 0.5f * g + 0.5f * target;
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
    std::vector<float> power, smoothP, minP, tmpMin, presence, prevClean, noise, gains, tmp, learnAcc, learned;
    std::vector<std::vector<float>> spec;
    int pos = 0, count = 0, framesSeen = 0, learnFrames = 0;
    float rise = 1.01f, floorGain = 0.25f, sens = 0.5f, hiss = 0.5f;
    bool on = false;

    mutable juce::SpinLock profileLock;
    std::vector<std::pair<float, float>> pending, savedProfile;
    bool pendingSet = false;
    std::atomic<bool> learnRequest { false }, learning { false }, profileActive { false };
};
} // namespace milion::dsp
