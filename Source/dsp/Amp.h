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
    enum Cab { Combo1x12 = 0, Stack4x12, NoCab, FileIr };
    // Resposta ao impulso (IR) de gabinete: no máximo 1 s, mais que isso é sala e não caixa.
    static constexpr double kMaxIrSeconds = 1.0;

    struct Settings { int type = Crunch; float drive01 = 0.5f, tone01 = 0.5f, midDb = 0, levelDb = 0, mix01 = 1; int cab = Combo1x12; };

    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        os = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        os->initProcessing ((size_t) maxBlock);
        dry.setSize (2, maxBlock);
        conv.prepare ({ sampleRate, (juce::uint32) maxBlock, 2 });
        reset();
    }

    void reset()
    {
        if (os) os->reset();
        for (auto* f : { &preHp, &preMid, &dc, &bass, &treble, &mid })
            f->reset();
        for (auto& f : cab) f.reset();
        conv.reset();
        inMs = outMs = 1e-6f; autoGain = 1;
    }

    // Filtros do amp para um ajuste (também desenhados pela edição manual).
    struct Filters
    {
        BiquadCoeffs preHp, preMid, bass, treble, mid;
        std::array<BiquadCoeffs, 6> cab {};
        bool cabActive = true;

        // Resposta somada (sem a saturação) numa frequência.
        double magnitudeDb (double sr, double f) const
        {
            double db = preHp.magnitudeDb (sr, f) + preMid.magnitudeDb (sr, f) + bass.magnitudeDb (sr, f)
                      + treble.magnitudeDb (sr, f) + mid.magnitudeDb (sr, f);
            if (cabActive) for (auto& c : cab) db += c.magnitudeDb (sr, f);
            return db;
        }
    };

    static Filters design (double sr, const Settings& st)
    {
        Filters f;
        static const float hpHz[]   = { 60, 90, 120, 110, 70 };
        static const float humpDb[] = { 0, 2, 6, 3, -2 };
        const int t = std::clamp (st.type, 0, 4);
        f.preHp = BiquadCoeffs::highPass (sr, hpHz[t], 0.707);
        f.preMid = BiquadCoeffs::peak (sr, 720, 0.8, humpDb[t]);
        const double tilt = (st.tone01 - 0.5) * 2.0; // -1 escuro, +1 brilhante
        f.bass = BiquadCoeffs::lowShelf (sr, 150, 0.7, -tilt * 4.0);
        f.treble = BiquadCoeffs::highShelf (sr, 2500, 0.7, tilt * 9.0);
        f.mid = BiquadCoeffs::peak (sr, 750, 0.9, st.midDb);

        // Gabinete: graves controlados, "buraco" nos médios-graves, presença e corte forte de agudos.
        f.cabActive = st.cab != NoCab;
        if (st.cab == Combo1x12)
            f.cab = { BiquadCoeffs::highPass (sr, 80, 0.707), BiquadCoeffs::peak (sr, 120, 1.0, 2.0), BiquadCoeffs::peak (sr, 400, 1.2, -3.0),
                      BiquadCoeffs::peak (sr, 2500, 1.5, 3.0), BiquadCoeffs::lowPass (sr, 5200, 0.707), BiquadCoeffs::lowPass (sr, 5200, 0.707) };
        else if (st.cab == Stack4x12)
            f.cab = { BiquadCoeffs::highPass (sr, 70, 0.707), BiquadCoeffs::peak (sr, 100, 1.0, 4.0), BiquadCoeffs::peak (sr, 500, 1.0, -4.0),
                      BiquadCoeffs::peak (sr, 2000, 1.2, 4.0), BiquadCoeffs::lowPass (sr, 4500, 0.707), BiquadCoeffs::lowPass (sr, 4500, 0.707) };
        return f;
    }

    // Ganho antes da saturação: cada tipo tem sua faixa de drive.
    static float driveGainDb (int type, float drive01)
    {
        static const float minDb[] = { 0, 8, 14, 22, 32 }, maxDb[] = { 14, 30, 38, 50, 62 };
        const int t = std::clamp (type, 0, 4);
        return minDb[t] + (maxDb[t] - minDb[t]) * drive01;
    }

    void set (const Settings& s)
    {
        st = s;
        const auto f = design (sr, st);
        preHp.set (f.preHp);
        preMid.set (f.preMid);
        dc.set (BiquadCoeffs::highPass (sr, 20, 0.707));
        bass.set (f.bass); treble.set (f.treble); mid.set (f.mid);
        cabActive = f.cabActive;
        if (cabActive) for (size_t i = 0; i < cab.size(); ++i) cab[i].set (f.cab[i]);
        gain = dbToGain (driveGainDb (st.type, st.drive01));
    }

    // Carrega o gabinete do arquivo (IR). Pode ser chamado de qualquer thread: a troca acontece sem travar o áudio.
    // Buffer vazio esquece o IR (o gabinete "Arquivo" passa a soar como sem gabinete).
    void loadIr (juce::AudioBuffer<float> ir, double irSampleRate)
    {
        if (ir.getNumSamples() < 2 || irSampleRate <= 0) { hasIr.store (false); conv.reset(); return; }
        const bool stereo = ir.getNumChannels() >= 2;
        conv.loadImpulseResponse (std::move (ir), irSampleRate, stereo ? juce::dsp::Convolution::Stereo::yes : juce::dsp::Convolution::Stereo::no,
                                  juce::dsp::Convolution::Trim::yes, juce::dsp::Convolution::Normalise::yes);
        hasIr.store (true);
    }
    bool hasFileIr() const { return hasIr.load(); }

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
            for (size_t i = 0; i < up.getNumSamples(); ++i) x[i] = shape (st.type, x[i] * gain);
        }
        os->processSamplesDown (block);

        dc.process (data, 2, n);
        bass.process (data, 2, n); treble.process (data, 2, n); mid.process (data, 2, n);
        if (cabActive) for (auto& f : cab) f.process (data, 2, n);
        if (st.cab == FileIr && hasIr.load())
        {
            juce::dsp::AudioBlock<float> b (data, 2, (size_t) n);
            conv.process (juce::dsp::ProcessContextReplacing<float> (b));
        }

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

    // Curva de saturação de cada tipo.
    static float shape (int type, float x)
    {
        switch (type)
        {
            case Clean:      return std::tanh (x);
            case Crunch:     return std::tanh (x + 0.2f) - 0.19738f;                  // assimétrico: harmônicos pares
            case Overdrive:  { const float y = x >= 0 ? 1.0f - std::exp (-x) : -(1.0f - std::exp (x)) * 0.9f; return y; } // diodos
            case Distortion: return std::tanh (3.0f * std::tanh (x));                  // dois estágios
            case Fuzz:       { const float y = std::clamp (x + 0.3f, -1.0f, 1.0f) - 0.3f; return std::tanh (2.0f * y); }
            default:         return x;
        }
    }

private:

    double sr = 44100;
    Settings st;
    std::unique_ptr<juce::dsp::Oversampling<float>> os;
    juce::AudioBuffer<float> dry;
    StereoBiquad preHp, preMid, dc, bass, treble, mid;
    std::array<StereoBiquad, 6> cab;
    bool cabActive = true;
    juce::dsp::Convolution conv;
    std::atomic<bool> hasIr { false };
    float gain = 4, inMs = 1e-6f, outMs = 1e-6f, autoGain = 1;
};
} // namespace milion::dsp
