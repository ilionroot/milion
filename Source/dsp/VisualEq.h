#pragma once
#include "Biquad.h"
#include <atomic>
#include <vector>

namespace milion::dsp
{
// Uma banda do EQ visual. type segue milion::VeqType (Sino, prateleiras, cortes, notch).
struct VeqBandSettings
{
    bool on = false;
    int type = 0;
    float freq = 1000.f, gainDb = 0.f, q = 1.f;
    // Dinâmica: o ganho só aparece quando a faixa da banda passa do limiar (como o EQ dinâmico do
    // Pro-Q). "gainDb" vira o máximo: 0 abaixo do limiar, o ganho todo kDynSpanDb acima dele.
    bool dynamic = false;
    float threshDb = -30.f;
};

// EQ paramétrico de bandas livres, com transições suaves para poder arrastar os pontos sem estalos.
template <int NumBands>
class VisualEq
{
public:
    enum Type { Bell = 0, LowShelf, HighShelf, LowCut, HighCut, Notch };

    static BiquadCoeffs coeffs (double sr, int type, double f, double gainDb, double q)
    {
        switch (type)
        {
            case LowShelf:  return BiquadCoeffs::lowShelf (sr, f, q, gainDb);
            case HighShelf: return BiquadCoeffs::highShelf (sr, f, q, gainDb);
            case LowCut:    return BiquadCoeffs::highPass (sr, f, q);
            case HighCut:   return BiquadCoeffs::lowPass (sr, f, q);
            case Notch:     return BiquadCoeffs::notch (sr, f, q);
            default:        return BiquadCoeffs::peak (sr, f, q, gainDb);
        }
    }
    static bool usesGain (int type) { return type == Bell || type == LowShelf || type == HighShelf; }
    static constexpr float kDynSpanDb = 10.0f;
    // Quanto do ganho a banda dinâmica aplica para um nível da faixa (0..1).
    static float dynamicAmount (float levelDb, float threshDb) { return std::clamp ((levelDb - threshDb) / kDynSpanDb, 0.0f, 1.0f); }
    // Ganho que está sendo aplicado agora em cada banda (dB): para o gráfico mostrar as dinâmicas.
    float currentGainDb (int band) const { const auto& s = state[(size_t) band]; return s.cur.gainDb * (s.cur.dynamic ? s.dynAmt : 1.0f); }

    // Resposta (dB) de uma banda numa frequência: usada pelo gráfico.
    static double bandResponseDb (double sr, const VeqBandSettings& b, double hz)
    {
        if (! b.on) return 0.0;
        return coeffs (sr, b.type, b.freq, b.gainDb, b.q).magnitudeDb (sr, hz);
    }

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        // Constante de tempo ~25 ms, atualizada a cada kStep amostras.
        smooth = 1.0f - std::exp (-(float) kStep / (0.025f * (float) sr));
        dynAtt = std::exp (-(float) kStep / (0.005f * (float) sr));  // banda dinâmica entra em ~5 ms
        dynRel = std::exp (-(float) kStep / (0.12f * (float) sr));   // e sai em ~120 ms
        for (auto& s : state) { s.cur = s.target; s.wet = s.target.on ? 1.f : 0.f; s.reset(); s.update (sr); }
        primed = true;
    }

    void reset() { for (auto& s : state) s.reset(); }

    void set (const std::array<VeqBandSettings, NumBands>& bands, bool enabled)
    {
        for (size_t i = 0; i < (size_t) NumBands; ++i)
        {
            auto t = bands[i];
            t.on = t.on && enabled;
            auto& s = state[i];
            if (t.type != s.target.type) // trocar o tipo: recomeça o filtro no novo tipo
            {
                s.cur = t; s.reset(); s.update (sr);
            }
            s.target = t;
        }
        if (! primed) for (auto& s : state) { s.cur = s.target; s.wet = s.target.on ? 1.f : 0.f; s.update (sr); }
    }

    bool isActive() const
    {
        for (auto& s : state) if (! s.isIdentity()) return true;
        return false;
    }

    void process (float* const* data, int numCh, int n)
    {
        numCh = std::min (numCh, 2);
        for (int start = 0; start < n; start += kStep)
        {
            const int len = std::min (kStep, n - start);
            for (auto& s : state)
            {
                if (s.target.dynamic && usesGain (s.target.type) && s.target.on)
                {
                    // Detector: a faixa da banda (passa-banda na frequência e largura dela), em dB.
                    float pk = 0;
                    for (int i = 0; i < len; ++i)
                    {
                        float x = 0;
                        for (int c = 0; c < numCh; ++c) x += data[c][start + i];
                        const float b = s.det.process (x / (float) numCh);
                        pk = std::max (pk, s.env.process (std::abs (b)));
                    }
                    const float want = dynamicAmount (gainToDb (pk), s.target.threshDb);
                    s.dynAmt = want > s.dynAmt ? want + dynAtt * (s.dynAmt - want) : want + dynRel * (s.dynAmt - want);
                }
                else s.dynAmt = 1.0f;
                s.advance (smooth, sr);
                if (s.isIdentity()) continue;
                const float w0 = s.wetPrev, w1 = s.wet;
                for (int c = 0; c < numCh; ++c)
                {
                    auto& f = s.filt[(size_t) c];
                    float* d = data[c] + start;
                    if (w0 >= 1.f && w1 >= 1.f)
                        for (int i = 0; i < len; ++i) d[i] = f.process (d[i]);
                    else
                        for (int i = 0; i < len; ++i)
                        {
                            const float w = w0 + (w1 - w0) * (float) (i + 1) / (float) len;
                            const float y = f.process (d[i]);
                            d[i] += w * (y - d[i]);
                        }
                }
            }
        }
    }

private:
    static constexpr int kStep = 32;

    struct BandState
    {
        VeqBandSettings target, cur;
        float wet = 0.f, wetPrev = 0.f, dynAmt = 1.f, appliedAmt = -1.f;
        std::array<Biquad, 2> filt;
        Biquad det;
        EnvelopeFollower env;

        void reset() { for (auto& f : filt) f.reset(); det.reset(); env.reset(); }
        void update (double sr)
        {
            const float amt = cur.dynamic ? dynAmt : 1.0f;
            appliedAmt = amt;
            const auto k = VisualEq::coeffs (sr, cur.type, cur.freq, cur.gainDb * amt, cur.q);
            for (auto& f : filt) f.set (k);
            det.set (BiquadCoeffs::bandPass (sr, cur.freq, std::max (0.5f, cur.q)));
            env.setTimes (sr, 2.0, 60.0);
        }
        // Sino/prateleira com ganho zero não muda nada: nem processa (mantém o teste nulo exato).
        bool isIdentity() const
        {
            if (wet <= 0.f && wetPrev <= 0.f) return true;
            return usesGain (cur.type) && usesGain (target.type) && std::abs (cur.gainDb) < 1.0e-3f && std::abs (target.gainDb) < 1.0e-3f;
        }
        void advance (float a, double sr)
        {
            wetPrev = wet;
            const float wt = target.on ? 1.f : 0.f;
            wet = std::abs (wt - wet) < 1.0e-3f ? wt : wet + a * (wt - wet);
            bool changed = false;
            auto approach = [&] (float& v, float t, float eps, bool logScale)
            {
                if (std::abs (v - t) <= eps) { if (v != t) { v = t; changed = true; } return; }
                v = logScale ? v * std::pow (t / v, a) : v + a * (t - v);
                changed = true;
            };
            approach (cur.freq, target.freq, cur.freq * 1.0e-4f, true);
            approach (cur.q, target.q, cur.q * 1.0e-4f, true);
            approach (cur.gainDb, target.gainDb, 1.0e-3f, false);
            if (cur.dynamic != target.dynamic || cur.threshDb != target.threshDb) changed = true;
            cur.on = target.on; cur.type = target.type; cur.dynamic = target.dynamic; cur.threshDb = target.threshDb;
            if (cur.dynamic && std::abs (dynAmt - appliedAmt) > 2.0e-3f) changed = true;
            if (changed) update (sr);
        }
    };

    std::array<BandState, (size_t) NumBands> state;
    double sr = 44100;
    float smooth = 0.1f, dynAtt = 0.5f, dynRel = 0.9f;
    bool primed = false;
};
} // namespace milion::dsp
