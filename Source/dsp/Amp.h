#pragma once
#include "Biquad.h"
#include <juce_dsp/juce_dsp.h>

namespace milion::dsp
{
// Simulador de amplificador + gabinete para dar ao violão caráter de guitarra.
// Saturação em 4x a taxa de amostragem (anti-aliasing) e nível de saída automático.
class AmpSim
{
public:
    enum Type { Clean = 0, Crunch, Overdrive, Distortion, Fuzz };
    enum Cab { Combo1x12 = 0, Stack4x12, NoCab };

    struct Settings { int type = Crunch; float drive01 = 0.5f, tone01 = 0.5f, midDb = 0, levelDb = 0, mix01 = 1; int cab = Combo1x12; };

    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        os = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        os->initProcessing ((size_t) maxBlock);
        dry.setSize (2, maxBlock);
        reset();
    }

    void reset()
    {
        if (os) os->reset();
        for (auto* f : { &preHp, &preMid, &dc, &bass, &treble, &mid })
            f->reset();
        for (auto& f : cab) f.reset();
        inMs = outMs = 1e-6f; autoGain = 1;
    }

    void set (const Settings& s)
    {
        st = s;
        static const float hpHz[]   = { 60, 90, 120, 110, 70 };
        static const float humpDb[] = { 0, 2, 6, 3, -2 };
        preHp.set (BiquadCoeffs::highPass (sr, hpHz[st.type], 0.707));
        preMid.set (BiquadCoeffs::peak (sr, 720, 0.8, humpDb[st.type]));
        dc.set (BiquadCoeffs::highPass (sr, 20, 0.707));
        const double tilt = (st.tone01 - 0.5) * 2.0; // -1 escuro, +1 brilhante
        bass.set (BiquadCoeffs::lowShelf (sr, 150, 0.7, -tilt * 4.0));
        treble.set (BiquadCoeffs::highShelf (sr, 2500, 0.7, tilt * 9.0));
        mid.set (BiquadCoeffs::peak (sr, 750, 0.9, st.midDb));

        // Gabinete: graves controlados, "buraco" nos médios-graves, presença e corte forte de agudos.
        cabActive = st.cab != NoCab;
        if (st.cab == Combo1x12)
        {
            cab[0].set (BiquadCoeffs::highPass (sr, 80, 0.707));
            cab[1].set (BiquadCoeffs::peak (sr, 120, 1.0, 2.0));
            cab[2].set (BiquadCoeffs::peak (sr, 400, 1.2, -3.0));
            cab[3].set (BiquadCoeffs::peak (sr, 2500, 1.5, 3.0));
            cab[4].set (BiquadCoeffs::lowPass (sr, 5200, 0.707));
            cab[5].set (BiquadCoeffs::lowPass (sr, 5200, 0.707));
        }
        else if (st.cab == Stack4x12)
        {
            cab[0].set (BiquadCoeffs::highPass (sr, 70, 0.707));
            cab[1].set (BiquadCoeffs::peak (sr, 100, 1.0, 4.0));
            cab[2].set (BiquadCoeffs::peak (sr, 500, 1.0, -4.0));
            cab[3].set (BiquadCoeffs::peak (sr, 2000, 1.2, 4.0));
            cab[4].set (BiquadCoeffs::lowPass (sr, 4500, 0.707));
            cab[5].set (BiquadCoeffs::lowPass (sr, 4500, 0.707));
        }
        static const float minDb[] = { 0, 8, 14, 22, 32 }, maxDb[] = { 14, 30, 38, 50, 62 };
        gain = dbToGain (minDb[st.type] + (maxDb[st.type] - minDb[st.type]) * st.drive01);
    }

    void process (float* const* data, int n)
    {
        for (int c = 0; c < 2; ++c) dry.copyFrom (c, 0, data[c], n);

        preHp.process (data, 2, n);
        preMid.process (data, 2, n);

        juce::dsp::AudioBlock<float> block (data, 2, (size_t) n);
        auto up = os->processSamplesUp (block);
        for (size_t c = 0; c < up.getNumChannels(); ++c)
        {
            float* x = up.getChannelPointer (c);
            for (size_t i = 0; i < up.getNumSamples(); ++i) x[i] = shape (x[i] * gain);
        }
        os->processSamplesDown (block);

        dc.process (data, 2, n);
        bass.process (data, 2, n); treble.process (data, 2, n); mid.process (data, 2, n);
        if (cabActive) for (auto& f : cab) f.process (data, 2, n);

        // Nível automático: a saída acompanha o volume da entrada, o Volume ajusta por cima.
        const float msC = onePoleCoef (sr, 300.0), gC = onePoleCoef (sr, 200.0);
        const float level = dbToGain (st.levelDb);
        const float* d0 = dry.getReadPointer (0);
        const float* d1 = dry.getReadPointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float xi = 0.5f * (d0[i] * d0[i] + d1[i] * d1[i]);
            const float yo = 0.5f * (data[0][i] * data[0][i] + data[1][i] * data[1][i]);
            inMs = xi + msC * (inMs - xi);
            outMs = yo + msC * (outMs - yo);
            const float want = std::clamp (std::sqrt (inMs / std::max (outMs, 1e-9f)), 0.06f, 4.0f);
            autoGain = want + gC * (autoGain - want);
            const float g = autoGain * level;
            data[0][i] = d0[i] + (data[0][i] * g - d0[i]) * st.mix01;
            data[1][i] = d1[i] + (data[1][i] * g - d1[i]) * st.mix01;
        }
    }

private:
    float shape (float x) const
    {
        switch (st.type)
        {
            case Clean:      return std::tanh (x);
            case Crunch:     return std::tanh (x + 0.2f) - 0.19738f;                  // assimétrico: harmônicos pares
            case Overdrive:  { const float y = x >= 0 ? 1.0f - std::exp (-x) : -(1.0f - std::exp (x)) * 0.9f; return y; } // diodos
            case Distortion: return std::tanh (3.0f * std::tanh (x));                  // dois estágios
            case Fuzz:       { const float y = std::clamp (x + 0.3f, -1.0f, 1.0f) - 0.3f; return std::tanh (2.0f * y); }
            default:         return x;
        }
    }

    double sr = 44100;
    Settings st;
    std::unique_ptr<juce::dsp::Oversampling<float>> os;
    juce::AudioBuffer<float> dry;
    StereoBiquad preHp, preMid, dc, bass, treble, mid;
    std::array<StereoBiquad, 6> cab;
    bool cabActive = true;
    float gain = 4, inMs = 1e-6f, outMs = 1e-6f, autoGain = 1;
};
} // namespace milion::dsp
