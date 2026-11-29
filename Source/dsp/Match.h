#pragma once
#include "Biquad.h"
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_basics/juce_audio_basics.h>

namespace milion::dsp
{
// Faixas de 1/3 de oitava usadas na correspondência com a referência (40 Hz a 16 kHz).
constexpr int kMatchBands = 27;
inline float matchBandHz (int i) { return 40.0f * std::pow (2.0f, (float) i / 3.0f); }

// Retrato sonoro de um áudio: equilíbrio tonal, dinâmica, ambiente, largura e sibilância.
struct SoundProfile
{
    bool valid = false;
    std::array<float, kMatchBands> bandDb {}; // espectro médio normalizado (média 200 Hz–5 kHz = 0 dB)
    float rmsDb = -30, crestDb = 12, dynRangeDb = 10; // dinâmica nos trechos com som
    float wetness = 0;      // 0 = seco, 1 = muito ambiente (energia nas pausas / energia cantada)
    float correlation = 1;  // 1 = mono, 0 = muito largo
    float sibilanceDb = -20; // energia 5–9 kHz relativa ao total nos trechos mais brilhantes
    double seconds = 0;

    juce::String describe() const
    {
        juce::String s;
        const float body = (bandDb[(size_t) 6] + bandDb[(size_t) 7] + bandDb[(size_t) 8]) / 3.0f;   // ~160–250 Hz
        const float pres = (bandDb[(size_t) 17] + bandDb[(size_t) 18] + bandDb[(size_t) 19]) / 3.0f; // ~2–3,2 kHz
        const float air = (bandDb[(size_t) 24] + bandDb[(size_t) 25]) / 2.0f;                         // ~10–12,7 kHz
        if (seconds > 0) s << juce::roundToInt (seconds) << " s analisados  |  ";
        s << "Corpo " << juce::String (body, 1) << " dB, presença " << juce::String (pres, 1) << " dB, ar " << juce::String (air, 1) << " dB  |  ";
        s << "Dinâmica " << juce::String (dynRangeDb, 1) << " dB  |  ";
        s << (wetness > 0.35f ? "Bastante ambiente" : wetness > 0.15f ? "Ambiente moderado" : "Seco") << "  |  ";
        s << (correlation < 0.6f ? "Bem largo" : correlation < 0.9f ? "Estéreo" : "Quase mono");
        return s;
    }

    // Analisa um buffer (1 ou 2 canais). Feito fora da thread de áudio.
    static SoundProfile analyse (const juce::AudioBuffer<float>& buf, double sr)
    {
        SoundProfile p;
        const int n = buf.getNumSamples(), ch = buf.getNumChannels();
        if (n < (int) (sr * 2.0) || ch < 1) return p;
        p.seconds = n / sr;

        std::vector<float> mono ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            float s = 0;
            for (int c = 0; c < ch; ++c) s += buf.getSample (c, i);
            mono[(size_t) i] = s / (float) ch;
        }

        // Correlação L/R.
        if (ch >= 2)
        {
            double lr = 0, ll = 0, rr = 0;
            for (int i = 0; i < n; ++i) { const double l = buf.getSample (0, i), r = buf.getSample (1, i); lr += l * r; ll += l * l; rr += r * r; }
            p.correlation = (float) (lr / std::sqrt (std::max (1e-20, ll * rr)));
        }

        // Quadros de 50 ms: nível, dinâmica, ambiente.
        const int hop = (int) (0.05 * sr);
        std::vector<float> fr;
        for (int s = 0; s + hop <= n; s += hop)
        {
            double e = 0, pk = 0;
            for (int i = 0; i < hop; ++i) { const double v = mono[(size_t) (s + i)]; e += v * v; pk = std::max (pk, std::abs (v)); }
            fr.push_back ((float) (10.0 * std::log10 (e / hop + 1e-12)));
        }
        auto sorted = fr; std::sort (sorted.begin(), sorted.end());
        const float top = sorted[sorted.size() * 95 / 100];
        const float floorDb = sorted[sorted.size() / 10];
        std::vector<float> act;
        double sumE = 0;
        for (float v : fr) if (v > top - 30.0f) { act.push_back (v); sumE += std::pow (10.0, v / 10.0); }
        if (act.size() < 10) return p;
        std::sort (act.begin(), act.end());
        p.rmsDb = (float) (10.0 * std::log10 (sumE / (double) act.size()));
        p.dynRangeDb = act[act.size() * 95 / 100] - act[act.size() / 2];
        double peak = 0; for (float v : mono) peak = std::max (peak, (double) std::abs (v));
        p.crestDb = (float) (20.0 * std::log10 (peak + 1e-9)) - p.rmsDb;
        // Ambiente: o quanto as "pausas" (quadros entre -30 e -12 dB do topo) ainda têm energia.
        double tail = 0; int tc = 0;
        for (float v : fr) if (v < top - 12.0f && v > floorDb + 6.0f) { tail += v; ++tc; }
        p.wetness = tc > 0 ? std::clamp ((float) ((tail / tc) - (floorDb + 6.0)) / 24.0f, 0.0f, 1.0f) : 0.0f;

        // Espectro médio dos quadros com som (FFT 4096).
        const int order = 12, N = 1 << order, nb = N / 2 + 1;
        juce::dsp::FFT fft (order);
        std::vector<float> win ((size_t) N), tmp ((size_t) (2 * N));
        for (int i = 0; i < N; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPi * i / N));
        std::vector<double> avg ((size_t) nb, 0.0), bright ((size_t) nb, 0.0);
        std::vector<std::pair<double, std::vector<float>>> frames;
        int used = 0;
        for (int s = 0; s + N <= n; s += N / 2)
        {
            double e = 0;
            for (int i = 0; i < N; ++i) e += (double) mono[(size_t) (s + i)] * mono[(size_t) (s + i)];
            if (10.0 * std::log10 (e / N + 1e-12) < top - 25.0f) continue;
            for (int i = 0; i < N; ++i) tmp[(size_t) i] = mono[(size_t) (s + i)] * win[(size_t) i];
            std::fill (tmp.begin() + N, tmp.end(), 0.f);
            fft.performRealOnlyForwardTransform (tmp.data(), true);
            double hi = 0, tot = 0;
            for (int b = 0; b < nb; ++b)
            {
                const double pw = (double) tmp[(size_t) (2 * b)] * tmp[(size_t) (2 * b)] + (double) tmp[(size_t) (2 * b + 1)] * tmp[(size_t) (2 * b + 1)];
                avg[(size_t) b] += pw; tot += pw;
                const double f = b * sr / N;
                if (f > 5000 && f < 9000) hi += pw;
            }
            ++used;
            p.sibilanceDb = std::max (p.sibilanceDb, (float) (10.0 * std::log10 (hi / std::max (tot, 1e-20) + 1e-12)));
        }
        if (used < 4) return p;

        const double binHz = sr / N;
        for (int k = 0; k < kMatchBands; ++k)
        {
            const double fc = matchBandHz (k), lo = fc / std::pow (2.0, 1.0 / 6.0), hi = fc * std::pow (2.0, 1.0 / 6.0);
            double e = 0; int c = 0;
            for (int b = std::max (1, (int) (lo / binHz)); b <= std::min (nb - 1, (int) (hi / binHz)); ++b) { e += avg[(size_t) b]; ++c; }
            p.bandDb[(size_t) k] = (float) (10.0 * std::log10 (e / std::max (1, c) + 1e-20));
        }
        // Normaliza pela média 200 Hz–5 kHz (só a forma do espectro importa).
        double ref = 0; int rc = 0;
        for (int k = 0; k < kMatchBands; ++k) if (matchBandHz (k) >= 200 && matchBandHz (k) <= 5000) { ref += p.bandDb[(size_t) k]; ++rc; }
        for (auto& v : p.bandDb) v -= (float) (ref / rc);
        p.valid = true;
        return p;
    }
};

// Diferença suavizada entre referência e faixa -> ganhos do EQ de correspondência (limitados a ±12 dB).
inline std::array<float, kMatchBands> matchCurve (const SoundProfile& ref, const SoundProfile& own)
{
    std::array<float, kMatchBands> d {}, s {};
    for (int k = 0; k < kMatchBands; ++k) d[(size_t) k] = ref.bandDb[(size_t) k] - own.bandDb[(size_t) k];
    for (int k = 0; k < kMatchBands; ++k) // suavização (média de 3 faixas) para não criar picos estreitos
    {
        const float a = d[(size_t) std::max (0, k - 1)], b = d[(size_t) k], c = d[(size_t) std::min (kMatchBands - 1, k + 1)];
        const float v = 0.25f * a + 0.5f * b + 0.25f * c;
        // Zona morta: diferenças pequenas vêm mais da música diferente do que do timbre; não mexe nelas.
        const float dead = std::max (0.0f, std::abs (v) - 0.75f);
        s[(size_t) k] = std::clamp (std::copysign (dead, v), -12.0f, 12.0f);
    }
    // Abaixo de 60 Hz e acima de 14 kHz, mais conservador (ruído e falta de conteúdo enganam).
    for (int k = 0; k < kMatchBands; ++k)
    {
        const float f = matchBandHz (k);
        if (f < 60 || f > 14000) s[(size_t) k] = std::clamp (s[(size_t) k], -4.0f, 4.0f);
    }
    return s;
}

// EQ de 27 faixas que aplica a curva de correspondência.
class MatchEq
{
public:
    void prepare (double sampleRate) { sr = sampleRate; lastAmount = -1; for (auto& b : bands) b.reset(); }

    void set (const std::array<float, kMatchBands>& gainsDb, float amount01)
    {
        // Só recalcula quando a curva ou a intensidade mudam (o ajuste iterativo é caro para cada bloco).
        if (gainsDb == lastGains && std::abs (amount01 - lastAmount) < 1.0e-4f) return;
        lastGains = gainsDb; lastAmount = amount01;

        std::array<double, kMatchBands> target {}, g {};
        active = false;
        for (int k = 0; k < kMatchBands; ++k) { target[(size_t) k] = gainsDb[(size_t) k] * amount01; active |= std::abs (target[(size_t) k]) > 0.05; }
        if (! active) { for (auto& b : bands) b.active = false; return; }

        // Ajuste iterativo: as faixas vizinhas se somam, então corrigimos os ganhos até a resposta
        // total nos centros das faixas bater com a curva pedida.
        g = target;
        for (int it = 0; it < 12; ++it)
        {
            for (int k = 0; k < kMatchBands; ++k)
                coeffs[(size_t) k] = BiquadCoeffs::peak (sr, std::min ((double) matchBandHz (k), sr * 0.45), kQ, g[(size_t) k]);
            for (int k = 0; k < kMatchBands; ++k)
            {
                double resp = 0;
                const double f = std::min ((double) matchBandHz (k), sr * 0.45);
                for (int j = 0; j < kMatchBands; ++j) resp += coeffs[(size_t) j].magnitudeDb (sr, f);
                g[(size_t) k] = std::clamp (g[(size_t) k] + 0.6 * (target[(size_t) k] - resp), -18.0, 18.0);
            }
        }
        for (int k = 0; k < kMatchBands; ++k)
        {
            coeffs[(size_t) k] = BiquadCoeffs::peak (sr, std::min ((double) matchBandHz (k), sr * 0.45), kQ, g[(size_t) k]);
            bands[(size_t) k].set (coeffs[(size_t) k]);
            bands[(size_t) k].active = std::abs (g[(size_t) k]) > 0.02;
        }
    }

    void process (float* const* data, int numCh, int n)
    {
        if (! active) return;
        for (auto& b : bands) b.process (data, numCh, n);
    }

    // Resposta total em dB numa frequência (para o gráfico).
    float responseDb (float hz) const
    {
        double t = 0;
        for (auto& b : bands) if (b.active) t += b.ch[0].k.magnitudeDb (sr, hz);
        return (float) t;
    }

private:
    static constexpr double kQ = 2.2;
    double sr = 44100;
    std::array<StereoBiquad, kMatchBands> bands;
    std::array<BiquadCoeffs, kMatchBands> coeffs {};
    std::array<float, kMatchBands> lastGains {};
    float lastAmount = -1;
    bool active = false;
};
} // namespace milion::dsp
