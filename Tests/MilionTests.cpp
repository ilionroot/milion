// Testes automatizados do Milion. Rodam no CI (ctest) e localmente:
//   cmake --build build --target MilionTests && ctest --test-dir build --output-on-failure
#include <typeinfo>
#include <juce_audio_formats/juce_audio_formats.h>
#include <set>
#include "../Source/PluginProcessor.h"
#include "../Source/Presets.h"
#include "../Source/PluginEditor.h"
#include "../Source/ui/PitchEditor.h"
#include "../Source/dsp/PYin.h"
#include "../Source/ui/EqGraph.h"
#include "../Source/ui/Help.h"
#include "../Source/ui/MicMenu.h"
#include "../Source/PluginEditor.h"
#include "../Source/mobile/MobileEngine.h"
#include "../Source/mobile/LiveEngine.h"
#include "../Source/dsp/Separation.h"
#include "../Source/dsp/SeparationKernel.h"
#include "../Source/SeparationSession.h"
#include "SeparationFixture.h"

namespace
{
#if (defined(__aarch64__) || defined(_M_ARM64)) && ! (JUCE_MAC || JUCE_IOS)
 #define MILION_TEST_ARM64 1
#else
 #define MILION_TEST_ARM64 0
#endif
constexpr double kSr = 44100.0;
constexpr int kBlock = 512;

// ---- Sinais de teste (sintéticos, sem depender de gravações)
juce::AudioBuffer<float> voiceLike (double seconds, float hz = 220.f, float detuneCents = 0.f, unsigned seed = 1)
{
    const int n = (int) (seconds * kSr);
    juce::AudioBuffer<float> b (2, n);
    juce::Random rnd ((juce::int64) seed);
    const double f = hz * std::pow (2.0, detuneCents / 1200.0);
    double ph = 0;
    for (int i = 0; i < n; ++i)
    {
        // Harmônicos decrescentes + leve ruído + envelope de "frases".
        const double env = 0.55 + 0.45 * std::sin (2.0 * juce::MathConstants<double>::pi * i / (kSr * 1.7));
        double s = 0;
        for (int h = 1; h <= 8; ++h) s += std::sin (ph * h) / h;
        s = 0.18 * env * s + 0.003 * (rnd.nextFloat() * 2 - 1);
        ph += 2.0 * juce::MathConstants<double>::pi * f / kSr;
        b.setSample (0, i, (float) s); b.setSample (1, i, (float) s);
    }
    return b;
}

// "Violão": acordes dedilhados (cordas que decaem) a cada meio segundo, com um pouco de ruído.
juce::AudioBuffer<float> guitarLike (double seconds, unsigned seed = 5)
{
    const int n = (int) (seconds * kSr);
    juce::AudioBuffer<float> b (2, n);
    b.clear();
    juce::Random rnd ((juce::int64) seed);
    const float notes[] = { 110.f, 164.8f, 220.f, 277.2f, 329.6f };
    for (int start = 0; start < n; start += (int) (0.5 * kSr))
        for (int k = 0; k < 5; ++k)
        {
            const int at = start + k * 600;
            for (int i = at; i < n; ++i)
            {
                const double t = (i - at) / kSr;
                double s = 0;
                for (int h = 1; h <= 4; ++h) s += std::sin (2.0 * juce::MathConstants<double>::pi * notes[k] * h * t) / (h * h);
                const float v = (float) (0.05 * std::exp (-4.0 * t) * s);
                b.addSample (0, i, v); b.addSample (1, i, 0.9f * v);
            }
        }
    for (int i = 0; i < n; ++i) { const float r = 0.002f * (rnd.nextFloat() * 2 - 1); b.addSample (0, i, r); b.addSample (1, i, r); }
    return b;
}

float rmsDb (const juce::AudioBuffer<float>& b, int start = 0, int len = -1)
{
    if (len < 0) len = b.getNumSamples() - start;
    double e = 0;
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = start; i < start + len; ++i) e += (double) b.getSample (c, i) * b.getSample (c, i);
    return (float) (10.0 * std::log10 (e / (len * b.getNumChannels()) + 1e-20));
}

bool allFinite (const juce::AudioBuffer<float>& b)
{
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (! std::isfinite (b.getSample (c, i))) return false;
    return true;
}

void setParam (MilionProcessor& p, const char* pid, float v)
{
    auto* prm = p.apvts.getParameter (pid);
    jassert (prm != nullptr);
    prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

void allOff (MilionProcessor& p)
{
    for (auto pid : { "hpfOn", "popOn", "compOn", "dsOn", "toneOn", "eqcOn", "rvbOn", "limOn", "autoLevel" }) setParam (p, pid, 0);
}

// Processa o buffer pelo plugin e devolve a saída alinhada (latência compensada), com 1 s de cauda.
juce::AudioBuffer<float> render (MilionProcessor& p, const juce::AudioBuffer<float>& in)
{
    p.setPlayConfigDetails (2, 2, kSr, kBlock);
    p.prepareToPlay (kSr, kBlock);
    const int lat = p.getLatencySamples(), n = in.getNumSamples(), tail = (int) kSr;
    juce::AudioBuffer<float> out (2, n + lat + tail), blk (2, kBlock);
    juce::MidiBuffer m;
    for (int pos = 0; pos < n + lat + tail; pos += kBlock)
    {
        const int k = std::min (kBlock, n + lat + tail - pos);
        blk.setSize (2, k, false, false, true);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < k; ++i) blk.setSample (c, i, pos + i < n ? in.getSample (c, pos + i) : 0.f);
        p.processBlock (blk, m);
        for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, blk, c, 0, k);
    }
    juce::AudioBuffer<float> aligned (2, n + tail);
    for (int c = 0; c < 2; ++c) aligned.copyFrom (c, 0, out, c, lat, n + tail);
    return aligned;
}

float residualDb (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int lag = 0)
{
    double e = 0, s = 0;
    const int n = std::min (a.getNumSamples(), b.getNumSamples()) - std::abs (lag) - 1;
    for (int c = 0; c < 2; ++c)
        for (int i = 4096; i < n; ++i)
        {
            const double x = a.getSample (c, i), y = b.getSample (c, i + lag);
            e += (x - y) * (x - y); s += x * x;
        }
    return (float) (10.0 * std::log10 (e / std::max (s, 1e-20) + 1e-20));
}

// Altura média (MIDI) do trecho estável, por YIN.
float measuredMidi (const juce::AudioBuffer<float>& b)
{
    milion::dsp::YinDetector yin; yin.prepare (kSr);
    const int dec = yin.decimation(), w = yin.decimatedWindow();
    std::vector<float> d ((size_t) w), mids;
    for (int start = (int) kSr; start + w * dec < b.getNumSamples() - (int) kSr; start += 2048)
    {
        for (int i = 0; i < w; ++i)
        {
            float s = 0; for (int k = 0; k < dec; ++k) s += b.getSample (0, start + i * dec + k);
            d[(size_t) i] = s / (float) dec;
        }
        const auto r = yin.analyse (d.data());
        if (r.voiced) mids.push_back (milion::dsp::hzToMidi (r.hz));
    }
    if (mids.empty()) return -1;
    std::sort (mids.begin(), mids.end());
    return mids[mids.size() / 2];
}

// Tom harmônico de "voz" com volume constante (o volume de cada trecho é aplicado por fora).
float harmonicSample (double& ph, double hz)
{
    double s = 0;
    for (int h = 1; h <= 8; ++h) s += std::sin (ph * h) / h;
    ph += 2.0 * juce::MathConstants<double>::pi * hz / kSr;
    return (float) (0.18 * s);
}

float spreadDb (const std::vector<float>& v)
{
    double m = 0, e = 0;
    for (auto x : v) m += x;
    m /= (double) v.size();
    for (auto x : v) e += (x - m) * (x - m);
    return (float) std::sqrt (e / (double) v.size());
}
} // namespace

// =================================================================================================
class RiderBreathTests : public juce::UnitTest
{
public:
    RiderBreathTests() : juce::UnitTest ("Vocal rider e de-breath", "Milion") {}

    void runTest() override
    {
        beginTest ("Rótulos dos extremos das barras ficam fora da barra"_u);
        {
            milion::ui::ValueBar b;
            b.layout ({ 600.f, 40.f, 76.f, 300.f }, 15.f, 400.f);
            b.topLabel = "lento";
            b.bottomLabel = "rápido"_u;
            const auto bar = b.barBounds();
            expect (! b.topLabelBox().intersects (bar));
            expect (! b.bottomLabelBox().intersects (bar));
            expect (! b.nameBox().intersects (bar));
            expect (! b.bottomLabelBox().intersects (b.nameBox()));
            expect (b.bottomLabelBox().getBottom() <= bar.getBottom() + 32.f); // cabe na margem de baixo do gráfico
        }

        beginTest ("Vocal rider diminui a diferença de volume entre as sílabas"_u);
        {
            const int seg = (int) (0.5 * kSr), segs = 24;
            const float gains[] = { 0, -9, 3, -6, 1, -10, -2, 4, -7, 0, -4, 2 };
            juce::AudioBuffer<float> in (2, seg * segs);
            juce::Random rnd (5);
            double ph = 0;
            for (int i = 0; i < in.getNumSamples(); ++i)
            {
                const float g = milion::dsp::dbToGain (gains[(i / seg) % 12]);
                const float x = harmonicSample (ph, 220.0) * g + 0.0002f * (rnd.nextFloat() * 2 - 1);
                in.setSample (0, i, x); in.setSample (1, i, x);
            }
            auto levels = [&] (const juce::AudioBuffer<float>& b)
            {
                std::vector<float> v;
                for (int k = 4; k < segs; ++k) v.push_back (rmsDb (b, k * seg + seg / 3, seg / 2));
                return v;
            };
            MilionProcessor off; allOff (off);
            MilionProcessor on; allOff (on);
            setParam (on, "riderOn", 1); setParam (on, "riderAmount", 70); setParam (on, "riderRange", 6); setParam (on, "riderSpeed", 60);
            const auto outOff = render (off, in), outOn = render (on, in);
            const float sIn = spreadDb (levels (outOff)), sOut = spreadDb (levels (outOn));
            logMessage ("variação entre sílabas: sem rider "_u + juce::String (sIn, 2) + " dB, com rider " + juce::String (sOut, 2) + " dB");
            expectGreaterThan (sIn, 3.f);
            expectLessThan (sOut, sIn * 0.55f);
            expect (allFinite (outOn));

            // O nível médio fica no lugar (o rider não é um ganho fixo).
            const float meanOff = rmsDb (outOff, 2 * (int) kSr, in.getNumSamples() - 2 * (int) kSr);
            const float meanOn = rmsDb (outOn, 2 * (int) kSr, in.getNumSamples() - 2 * (int) kSr);
            logMessage ("nível médio: "_u + juce::String (meanOff, 1) + " / " + juce::String (meanOn, 1) + " dB");
            expectWithinAbsoluteError (meanOn, meanOff, 3.0f);
        }

        // Frases de canto separadas por respirações (ruído de sopro, sem grave, 24 dB abaixo).
        const int phrase = (int) (1.2 * kSr), breath = (int) (0.4 * kSr), gap = (int) (0.15 * kSr), cycle = phrase + gap + breath + gap;
        const int cycles = 6;
        juce::AudioBuffer<float> in (2, cycle * cycles);
        {
            juce::Random rnd (11);
            milion::dsp::Biquad hp1, hp2;
            hp1.set (milion::dsp::BiquadCoeffs::highPass (kSr, 1200, 0.707));
            hp2.set (milion::dsp::BiquadCoeffs::highPass (kSr, 1200, 0.707));
            double ph = 0;
            for (int i = 0; i < in.getNumSamples(); ++i)
            {
                const int t = i % cycle;
                const float noise = hp2.process (hp1.process (rnd.nextFloat() * 2 - 1));
                float x = 0.00015f * (rnd.nextFloat() * 2 - 1); // piso de ruído (~ -80 dB)
                if (t < phrase) x += harmonicSample (ph, 220.0);
                else if (t >= phrase + gap && t < phrase + gap + breath) x += 0.03f * noise;
                in.setSample (0, i, x); in.setSample (1, i, x);
            }
        }
        auto breathLevel = [&] (const juce::AudioBuffer<float>& b)
        {
            double e = 0; int c = 0;
            for (int k = 2; k < cycles; ++k)
            {
                e += std::pow (10.0, rmsDb (b, k * cycle + phrase + gap + breath / 4, breath / 2) / 10.0); ++c;
            }
            return (float) (10.0 * std::log10 (e / c));
        };
        auto voiceLevel = [&] (const juce::AudioBuffer<float>& b)
        {
            double e = 0; int c = 0;
            for (int k = 2; k < cycles; ++k) { e += std::pow (10.0, rmsDb (b, k * cycle + phrase / 5, phrase * 3 / 5) / 10.0); ++c; }
            return (float) (10.0 * std::log10 (e / c));
        };

        MilionProcessor ref; allOff (ref);
        const auto outRef = render (ref, in);
        beginTest ("De-breath abaixa as respirações sem mexer no canto"_u);
        {
            MilionProcessor p; allOff (p);
            setParam (p, "breathOn", 1); setParam (p, "breathSens", 50); setParam (p, "breathGain", -12);
            const auto out = render (p, in);
            const float dB = breathLevel (out) - breathLevel (outRef), dV = voiceLevel (out) - voiceLevel (outRef);
            logMessage ("respiração "_u + juce::String (dB, 1) + " dB, canto " + juce::String (dV, 2) + " dB");
            expectLessThan (dB, -8.f);
            expectWithinAbsoluteError (dV, 0.f, 0.5f);
        }
        beginTest ("De-breath com volume positivo realça as respirações"_u);
        {
            MilionProcessor p; allOff (p);
            setParam (p, "breathOn", 1); setParam (p, "breathGain", 6);
            const auto out = render (p, in);
            const float dB = breathLevel (out) - breathLevel (outRef), dV = voiceLevel (out) - voiceLevel (outRef);
            logMessage ("respiração +"_u + juce::String (dB, 1) + " dB, canto " + juce::String (dV, 2) + " dB");
            expectGreaterThan (dB, 4.f);
            expectWithinAbsoluteError (dV, 0.f, 0.5f);
        }
        beginTest ("Ouvir respirações toca só o que foi detectado"_u);
        {
            MilionProcessor p; allOff (p);
            setParam (p, "breathOn", 1); setParam (p, "breathListen", 1);
            const auto out = render (p, in);
            expectLessThan (voiceLevel (out), voiceLevel (outRef) - 30.f, "o canto deveria sumir");
            expectGreaterThan (breathLevel (out), breathLevel (outRef) - 3.f, "a respiração deveria continuar");
        }
        beginTest ("Vocal rider não sobe as respirações"_u);
        {
            MilionProcessor p; allOff (p);
            setParam (p, "riderOn", 1); setParam (p, "riderRange", 12); setParam (p, "riderAmount", 100);
            const auto out = render (p, in);
            const float dB = breathLevel (out) - breathLevel (outRef);
            logMessage ("respiração com rider: "_u + juce::String (dB, 1) + " dB");
            expectLessThan (dB, 1.5f);
        }
        beginTest ("No modo Violão o de-breath não age"_u);
        {
            MilionProcessor g; allOff (g); setParam (g, "source", 1);
            const auto outGtr = render (g, in);
            MilionProcessor p; allOff (p);
            setParam (p, "source", 1); setParam (p, "breathOn", 1); setParam (p, "breathGain", -30);
            const auto out = render (p, in);
            expectLessThan (residualDb (outGtr, out), -80.f);
        }
    }
};

class NullTests : public juce::UnitTest
{
public:
    NullTests() : juce::UnitTest ("Transparência (teste nulo)"_u, "Milion") {}
    void runTest() override
    {
        const auto in = voiceLike (3.0);
        beginTest ("Com tudo desligado a saída é idêntica à entrada"_u);
        {
            MilionProcessor p; allOff (p);
            const auto out = render (p, in);
            const float r = residualDb (in, out);
            logMessage ("resíduo: "_u + juce::String (r, 1) + " dB");
            expectLessThan (r, -80.f);
        }
        beginTest ("Afinação com intensidade 0 não altera o som nem o alinhamento"_u);
        {
            MilionProcessor p; allOff (p);
            setParam (p, "pitchOn", 1); setParam (p, "pitchAmount", 0);
            const auto out = render (p, in);
            const float r = residualDb (in, out);
            logMessage ("resíduo: "_u + juce::String (r, 1) + " dB");
            expectLessThan (r, -60.f);
        }
    }
};

class PitchTests : public juce::UnitTest
{
public:
    PitchTests() : juce::UnitTest ("Afinação"_u, "Milion") {}
    void runTest() override
    {
        beginTest ("Nota desafinada (+35 cents) sai na nota da escala");
        MilionProcessor p; allOff (p);
        // Lá3 (220 Hz) desafinado; Lá pertence a Mi menor.
        setParam (p, "pitchOn", 1); setParam (p, "pitchKey", 4); setParam (p, "pitchScale", 2);
        setParam (p, "pitchSpeed", 0); setParam (p, "pitchHumanize", 0); setParam (p, "pitchTolerance", 0); setParam (p, "pitchVibrato", 0);
        const auto in = voiceLike (4.0, 220.f, 35.f);
        const float before = measuredMidi (in);
        const float after = measuredMidi (render (p, in));
        logMessage ("antes " + juce::String (before, 2) + " / depois " + juce::String (after, 2) + " (alvo 57)");
        expectWithinAbsoluteError (before, 57.35f, 0.05f);
        expectWithinAbsoluteError (after, 57.0f, 0.06f);
    }
};

class LowLatencyTests : public juce::UnitTest
{
public:
    LowLatencyTests() : juce::UnitTest ("Baixa latência"_u, "Milion") {}
    void runTest() override
    {
        auto ms = [] (int samples) { return 1000.0 * samples / kSr; };
        beginTest ("Latência cai para gravar ouvindo"_u);
        {
            MilionProcessor p; allOff (p);
            p.setPlayConfigDetails (2, 2, kSr, kBlock);
            p.prepareToPlay (kSr, kBlock);
            const int normal = p.getLatencySamples();
            const int lowPitch = p.latencyFor (true, true), lowDry = p.latencyFor (true, false);
            logMessage ("normal " + juce::String (ms (normal), 1) + " ms / baixa com afinação "_u + juce::String (ms (lowPitch), 1)
                        + " ms / baixa sem afinação "_u + juce::String (ms (lowDry), 1) + " ms");
            expectGreaterThan (ms (normal), 60.0);
            expectLessThan (ms (lowPitch), 35.0);
            expectEquals (lowDry, 0);

            p.setLowLatency (true);
            p.prepareToPlay (kSr, kBlock);
            expectEquals (p.getLatencySamples(), 0);
            setParam (p, "pitchOn", 1);
            juce::AudioBuffer<float> blk (2, kBlock); blk.clear(); juce::MidiBuffer m;
            p.processBlock (blk, m); // a troca acontece no próximo bloco
            expectEquals (p.currentLatencySamples(), lowPitch);
            p.setLowLatency (false);
            p.processBlock (blk, m);
            expectEquals (p.currentLatencySamples(), normal);
            // Harmonias sem afinação também passam pelo motor: a latência baixa precisa contar com ele.
            p.setLowLatency (true); setParam (p, "pitchOn", 0); setParam (p, "harmOn", 1);
            p.processBlock (blk, m);
            expectEquals (p.currentLatencySamples(), lowPitch);
        }
        beginTest ("O afinador sai alinhado logo depois de ligar, nos dois modos"_u);
        for (int lowMode = 0; lowMode < 2; ++lowMode)
        {
            // Motor direto, sem o atraso do redutor de ruído na frente: a voz começa no primeiro bloco.
            milion::dsp::PitchEngine e; milion::dsp::NoteStore ns; e.notes = &ns;
            e.prepare (kSr, lowMode == 1);
            e.settings.amount = 0;
            const auto in = voiceLike (3.0);
            std::vector<float> y ((size_t) in.getNumSamples());
            for (int i = 0; i < in.getNumSamples(); ++i) y[(size_t) i] = in.getSample (0, i);
            for (int pos = 0; pos < (int) y.size(); pos += kBlock) e.process (y.data() + pos, std::min (kBlock, (int) y.size() - pos));
            const int lat = e.getLatency();
            double err = 0, sig = 0;
            for (int i = 8192; i < (int) y.size(); ++i)
            {
                const double d = in.getSample (0, i - lat) - y[(size_t) i];
                err += d * d; sig += (double) y[(size_t) i] * y[(size_t) i];
            }
            const float r = (float) (10.0 * std::log10 (err / std::max (sig, 1e-20) + 1e-20));
            logMessage ((lowMode ? "baixa latência"_u : juce::String ("normal")) + ": resíduo "_u + juce::String (r, 1) + " dB");
            expectLessThan (r, -60.f);
        }
        beginTest ("Com tudo desligado a saída é idêntica à entrada, sem atraso"_u);
        {
            const auto in = voiceLike (3.0);
            MilionProcessor p; allOff (p); p.setLowLatency (true);
            const auto out = render (p, in);
            const float r = residualDb (in, out);
            logMessage ("resíduo: "_u + juce::String (r, 1) + " dB");
            expectLessThan (r, -80.f);
        }
        beginTest ("Afinação com intensidade 0 não altera o som nem o alinhamento"_u);
        {
            const auto in = voiceLike (3.0);
            MilionProcessor p; allOff (p); p.setLowLatency (true);
            setParam (p, "pitchOn", 1); setParam (p, "pitchAmount", 0);
            const auto out = render (p, in);
            const float r = residualDb (in, out);
            logMessage ("resíduo: "_u + juce::String (r, 1) + " dB");
            expectLessThan (r, -60.f);
        }
        beginTest ("Nota desafinada (+35 cents) sai na nota da escala também na baixa latência"_u);
        {
            MilionProcessor p; allOff (p); p.setLowLatency (true);
            setParam (p, "pitchOn", 1); setParam (p, "pitchKey", 4); setParam (p, "pitchScale", 2);
            setParam (p, "pitchSpeed", 0); setParam (p, "pitchHumanize", 0); setParam (p, "pitchTolerance", 0); setParam (p, "pitchVibrato", 0);
            const auto in = voiceLike (4.0, 220.f, 35.f);
            const auto out = render (p, in);
            expect (allFinite (out));
            const float after = measuredMidi (out);
            logMessage ("depois " + juce::String (after, 2) + " (alvo 57)");
            expectWithinAbsoluteError (after, 57.0f, 0.08f);
        }
        beginTest ("Ligar e desligar no meio do som não gera valores inválidos"_u);
        {
            MilionProcessor p; p.setCurrentProgram (1); setParam (p, "pitchOn", 1); setParam (p, "dnOn", 1);
            p.setPlayConfigDetails (2, 2, kSr, kBlock);
            p.prepareToPlay (kSr, kBlock);
            const auto in = voiceLike (2.0);
            juce::AudioBuffer<float> blk (2, kBlock); juce::MidiBuffer m;
            bool ok = true;
            for (int pos = 0, k = 0; pos + kBlock <= in.getNumSamples(); pos += kBlock, ++k)
            {
                if (k % 20 == 10) p.setLowLatency (! p.isLowLatency());
                for (int c = 0; c < 2; ++c) blk.copyFrom (c, 0, in, c, pos, kBlock);
                p.processBlock (blk, m);
                ok = ok && allFinite (blk) && blk.getMagnitude (0, kBlock) < 4.f;
            }
            expect (ok);
        }
        beginTest ("Fica ligado ao trocar preset ou modo, e volta ao reabrir o projeto"_u);
        {
            MilionProcessor a; a.setLowLatency (true);
            a.setCurrentProgram (2);
            expect (a.isLowLatency());
            a.switchSource (1); a.switchSource (0);
            expect (a.isLowLatency());
            juce::MemoryBlock mb; a.getStateInformation (mb);
            MilionProcessor b; b.setStateInformation (mb.getData(), (int) mb.getSize());
            expect (b.isLowLatency());
            MilionProcessor c; c.getStateInformation (mb);
            b.setStateInformation (mb.getData(), (int) mb.getSize());
            expect (! b.isLowLatency());
        }
    }
};

class RobustnessTests : public juce::UnitTest
{
public:
    RobustnessTests() : juce::UnitTest ("Robustez de presets e estilos", "Milion") {}

    void check (MilionProcessor& p, const juce::String& what, const juce::AudioBuffer<float>& in)
    {
        const auto out = render (p, in);
        const bool finite = allFinite (out);
        const float peak = out.getMagnitude (0, out.getNumSamples());
        expect (finite, what + ": valores inválidos (NaN/Inf)"_u);
        expectLessOrEqual (peak, 1.0f, what + ": passou de 0 dBFS");
        expectGreaterThan (rmsDb (out, 0, in.getNumSamples()), -60.f, what + ": saída quase muda"_u);
    }

    void runTest() override
    {
        const auto in = voiceLike (2.0);
        beginTest ("Todos os presets de fábrica"_u);
        const auto& list = milion::factoryPresets();
        for (int i = 0; i < (int) list.size(); ++i)
        {
            MilionProcessor p; p.setCurrentProgram (i);
            check (p, list[(size_t) i].name, in);
        }

        beginTest ("Rider e de-breath ligados, nos extremos"_u);
        for (float speed : { 15.f, 400.f })
        {
            MilionProcessor p;
            setParam (p, "riderOn", 1); setParam (p, "riderAmount", 100); setParam (p, "riderRange", 12); setParam (p, "riderSpeed", speed);
            setParam (p, "breathOn", 1); setParam (p, "breathSens", 100); setParam (p, "breathGain", 12);
            check (p, "rider/de-breath velocidade " + juce::String (speed), in);
        }

        struct Opt { const char* pid; int count; const char* extraOn; };
        const Opt opts[] = { { "compStyle", 6, "compOn" }, { "dlyMode", 4, "dlyOn" }, { "rvbType", 9, "rvbOn" },
                             { "chMode", 4, "chOn" }, { "ampType", 5, "ampOn" }, { "ampCab", 3, "ampOn" },
                             { "hv1Interval", 11, "harmOn" }, { "harmMode", 2, "harmOn" } };
        for (auto& o : opts)
        {
            beginTest (juce::String ("Todas as opções de "_u) + o.pid);
            for (int v = 0; v < o.count; ++v)
            {
                MilionProcessor p;
                setParam (p, o.extraOn, 1); setParam (p, o.pid, (float) v);
                check (p, juce::String (o.pid) + "=" + juce::String (v), in);
            }
        }
    }
};

class StateTests : public juce::UnitTest
{
public:
    StateTests() : juce::UnitTest ("Estado e Desfazer", "Milion") {}
    void runTest() override
    {
        beginTest ("Salvar e reabrir mantém parâmetros, notas e curva da referência"_u);
        {
            MilionProcessor a;
            a.setCurrentProgram (3);
            setParam (a, "presGain", 5.5f); setParam (a, "rvbType", 7);
            {
                const juce::SpinLock::ScopedLockType sl (a.notes.lock);
                a.notes.notes.push_back ({ 1.0, 1.5, 57.3f, 59.f, 0.4f, true, false });
            }
            juce::MemoryBlock mb; a.getStateInformation (mb);
            MilionProcessor b; b.setStateInformation (mb.getData(), (int) mb.getSize());
            expectWithinAbsoluteError (b.apvts.getRawParameterValue ("presGain")->load(), 5.5f, 0.01f);
            expectEquals ((int) b.apvts.getRawParameterValue ("rvbType")->load(), 7);
            expectEquals ((int) b.notes.notes.size(), 1);
            expectWithinAbsoluteError (b.notes.notes[0].target, 59.f, 0.001f);
        }
        beginTest ("Desfazer do Analisar volta todos os controles");
        {
            MilionProcessor p; p.setCurrentProgram (1);
            std::vector<float> before;
            for (auto* prm : p.getParameters()) before.push_back (prm->getValue());
            milion::dsp::AnalysisResult r;
            r.valid = true; r.hpfHz = 120; r.mudHz = 300; r.mudGainDb = -5; r.sibilanceHz = 7000; r.noiseFloorDb = -50;
            r.activeRmsDb = -20; r.presDeltaDb = 2;
            p.applyAnalysis (r);
            int changed = 0, i = 0;
            for (auto* prm : p.getParameters()) changed += std::abs (prm->getValue() - before[(size_t) i++]) > 1e-6f;
            expectGreaterThan (changed, 3);
            p.undoAnalysis();
            int diff = 0; i = 0;
            for (auto* prm : p.getParameters()) diff += std::abs (prm->getValue() - before[(size_t) i++]) > 1e-6f;
            expectEquals (diff, 0);
        }
    }
};

// Base de violão em loop: acordes dedilhados a cada meio segundo, cordas soando umas sobre as
// outras, sem nenhuma pausa. Nível moderado (cerca de -30 dBFS RMS), como uma trilha no GarageBand.
static std::vector<float> guitarLoop (double seconds, float targetRmsDb, unsigned seed = 3)
{
    const int n = (int) (seconds * kSr), loopLen = (int) (2.0 * kSr);
    std::vector<float> loop ((size_t) loopLen, 0.f);
    const double chord[4][3] = { { 82.41, 123.47, 164.81 }, { 110.0, 164.81, 220.0 },
                                 { 98.0, 146.83, 196.0 },   { 123.47, 185.0, 246.94 } };
    juce::Random rnd ((juce::int64) seed);
    for (int c = 0; c < 4; ++c)
        for (int k = 0; k < 3; ++k)
        {
            const int onset = (int) (c * 0.5 * kSr) + k * 600;
            for (int i = 0; i < loopLen; ++i)
            {
                // A corda continua soando depois do loop dar a volta (sem silêncio entre voltas).
                const int idx = (onset + i) % loopLen;
                const double t = i / kSr;
                double v = 0;
                for (int h = 1; h <= 6; ++h)
                    v += std::sin (2.0 * juce::MathConstants<double>::pi * chord[c][k] * h * t) * std::exp (-t * (1.2 + 0.6 * h)) / h;
                loop[(size_t) idx] += (float) v;
            }
        }
    std::vector<float> x ((size_t) n);
    for (int i = 0; i < n; ++i) x[(size_t) i] = loop[(size_t) (i % loopLen)] + 0.0005f * (rnd.nextFloat() * 2 - 1);
    double e = 0; for (float v : x) e += (double) v * v;
    const float g = std::pow (10.f, targetRmsDb / 20.f) / (float) std::sqrt (e / n);
    for (auto& v : x) v *= g;
    return x;
}

static float vecRmsDb (const std::vector<float>& x)
{
    double e = 0; for (float v : x) e += (double) v * v;
    return (float) (10.0 * std::log10 (e / (double) x.size() + 1e-20));
}

class AnalyseTests : public juce::UnitTest
{
public:
    AnalyseTests() : juce::UnitTest ("Analisar"_u, "Milion") {}
    void runTest() override
    {
        using milion::dsp::Assistant;
        beginTest ("Base de violão em loop, sem pausas, em nível moderado é analisada"_u);
        {
            const auto x = guitarLoop (10.0, -30.f);
            const auto r = Assistant::analyse (x, kSr, true);
            expect (r.valid, "deveria analisar, veio: " + r.summary);
            expectWithinAbsoluteError (r.activeRmsDb, vecRmsDb (x), 3.f);
            expect (! r.noiseMeasured);
            // Sem pausas o piso não é medido: não pode cair dentro do violão (senão gate/redutor cortam o som).
            expectLessThan (r.noiseFloorDb, r.activeRmsDb - 30.f);
            expect (! r.summary.contains ("Pouco sinal"));

            MilionProcessor p; setParam (p, "source", 1.f);
            p.applyAnalysis (r);
            expectLessThan (p.apvts.getRawParameterValue ("dnOn")->load(), 0.5f);
            expectLessThan (p.apvts.getRawParameterValue ("gateOn")->load(), 0.5f);
        }
        beginTest ("Violão bem baixo (-45 dBFS) ainda é analisado"_u);
        {
            const auto r = Assistant::analyse (guitarLoop (10.0, -45.f), kSr, true);
            expect (r.valid, r.summary);
        }
        beginTest ("Só chiado continua sendo pouco sinal"_u);
        {
            std::vector<float> x ((size_t) (10 * kSr));
            juce::Random rnd (9);
            for (auto& v : x) v = 0.0015f * (rnd.nextFloat() * 2 - 1); // ~ -61 dBFS
            const auto r = Assistant::analyse (x, kSr, true);
            expect (! r.valid);
            expect (r.summary.contains ("Pouco sinal"));
        }
        beginTest ("Voz com pausas ainda mede o ruído de fundo"_u);
        {
            auto b = voiceLike (10.0, 220.f, 0.f, 5);
            std::vector<float> x ((size_t) b.getNumSamples());
            juce::Random rnd (4);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const bool pause = std::fmod (i / kSr, 2.5) > 1.8; // 0,7 s de pausa a cada 2,5 s
                x[(size_t) i] = (pause ? 0.f : b.getSample (0, i)) + 0.001f * (rnd.nextFloat() * 2 - 1);
            }
            const auto r = Assistant::analyse (x, kSr, false);
            expect (r.valid, r.summary);
            expect (r.noiseMeasured);
            expectWithinAbsoluteError (r.noiseFloorDb, -65.f, 6.f);
        }
    }
};

class MatchTests : public juce::UnitTest
{
public:
    MatchTests() : juce::UnitTest ("Referência"_u, "Milion") {}
    void runTest() override
    {
        beginTest ("Igualar aproxima o timbre da referência"_u);
        // Referência = o mesmo tipo de sinal, bem mais escuro (filtro passa-baixas forte).
        auto ref = voiceLike (12.0, 196.f, 0.f, 7);
        milion::dsp::StereoBiquad lp; lp.set (milion::dsp::BiquadCoeffs::lowPass (kSr, 1200, 0.707));
        lp.process (ref.getArrayOfWritePointers(), 2, ref.getNumSamples());
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("milion_ref_teste.wav");
        file.deleteFile();
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (file), kSr, 2, 24, {}, 0));
            w->writeFromAudioSampleBuffer (ref, 0, ref.getNumSamples());
        }
        MilionProcessor p; allOff (p);
        juce::String err;
        expect (p.loadReference (file, err), err);
        const auto own = voiceLike (25.0, 220.f, 0.f, 3);
        p.startOwnCapture();
        render (p, own);
        expect (p.ownCaptureReady(), "a captura de 20 s não terminou"_u);
        const auto summary = p.applyMatch();
        logMessage (summary);
        const auto before = milion::dsp::SoundProfile::analyse (own, kSr);
        const auto after = milion::dsp::SoundProfile::analyse (render (p, own), kSr);
        auto dist = [&] (const milion::dsp::SoundProfile& x)
        {
            double d = 0; int c = 0;
            for (int k = 0; k < milion::dsp::kMatchBands; ++k)
                if (milion::dsp::matchBandHz (k) >= 100 && milion::dsp::matchBandHz (k) <= 10000)
                { d += std::abs (x.bandDb[(size_t) k] - p.refProfile.bandDb[(size_t) k]); ++c; }
            return (float) (d / c);
        };
        logMessage ("distância antes "_u + juce::String (dist (before), 2) + " dB, depois " + juce::String (dist (after), 2) + " dB");
        expectLessThan (dist (after), dist (before) * 0.7f);
        file.deleteFile();
    }
};

class ModeTests : public juce::UnitTest
{
public:
    ModeTests() : juce::UnitTest ("Modo Voz/Violão"_u, "Milion") {}
    float val (MilionProcessor& p, const char* pid) { return p.apvts.getRawParameterValue (pid)->load(); }
    void runTest() override
    {
        beginTest ("Cada modo guarda os próprios ajustes"_u);
        MilionProcessor p;
        setParam (p, "presGain", 7.f);
        p.switchSource (1);
        expectEquals (p.getSource(), 1);
        expect (p.currentPresetName.startsWith ("Aço"_u), "violão deve começar pelo preset de aço: " + p.currentPresetName);
        expectEquals ((int) val (p, "pitchOn"), 0);
        setParam (p, "ampOn", 1);
        p.switchSource (0);
        expectEquals (p.getSource(), 0);
        expectWithinAbsoluteError (val (p, "presGain"), 7.f, 0.01f);
        expectEquals ((int) val (p, "ampOn"), 0);
        p.switchSource (1);
        expectEquals ((int) val (p, "ampOn"), 1);

        beginTest ("Os ajustes dos dois modos sobrevivem a salvar e reabrir"_u);
        juce::MemoryBlock mb; p.getStateInformation (mb); // salvo no modo Violão
        MilionProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
        expectEquals (q.getSource(), 1);
        expectEquals ((int) val (q, "ampOn"), 1);
        q.switchSource (0);
        expectWithinAbsoluteError (val (q, "presGain"), 7.f, 0.01f);

        beginTest ("No modo Voz o amp de guitarra não age, mesmo ligado"_u);
        {
            const auto in = voiceLike (1.0);
            MilionProcessor ref; allOff (ref);
            const auto outRef = render (ref, in);
            MilionProcessor v; allOff (v);
            setParam (v, "ampOn", 1); setParam (v, "ampType", 3); setParam (v, "ampDrive", 80);
            expectLessThan (residualDb (outRef, render (v, in)), -80.f);

            MilionProcessor g; allOff (g); setParam (g, "source", 1);
            const auto outGtr = render (g, in);
            MilionProcessor ga; allOff (ga); setParam (ga, "source", 1);
            setParam (ga, "ampOn", 1); setParam (ga, "ampType", 3); setParam (ga, "ampDrive", 80);
            expectGreaterThan (residualDb (outGtr, render (ga, in)), -40.f, "no violão/guitarra o amp deve mudar o som");
        }
    }
};

// Modo Voz e violão: os dois no mesmo microfone (vídeo gravado no celular).
class BothModeTests : public juce::UnitTest
{
public:
    BothModeTests() : juce::UnitTest ("Modo Voz e violão"_u, "Milion") {}
    float val (MilionProcessor& p, const char* pid) { return p.apvts.getRawParameterValue (pid)->load(); }
    void runTest() override
    {
        using namespace milion;
        beginTest ("O parâmetro Fonte tem os três modos"_u);
        {
            MilionProcessor p;
            auto* c = dynamic_cast<juce::AudioParameterChoice*> (p.apvts.getParameter ("source"));
            expect (c != nullptr);
            if (c != nullptr) { expectEquals (c->choices.size(), 3); expect (c->choices[2] == "Voz e violão"_u); }
        }

        beginTest ("Presets próprios, sem afinação nem harmonias"_u);
        {
            int count = 0;
            for (auto& pr : factoryPresets())
            {
                if (presetMode (pr) != BothMode) continue;
                ++count;
                float src = -1, pitch = -1, harm = -1, hpf = -1;
                for (auto& [pid, v] : pr.values)
                {
                    const juce::String id (pid);
                    if (id == "source") src = v;
                    if (id == "pitchOn") pitch = v;
                    if (id == "harmOn") harm = v;
                    if (id == "hpfFreq") hpf = v;
                }
                expectEquals ((int) src, 2, pr.name);
                expectEquals ((int) pitch, 0, pr.name);
                expectEquals ((int) harm, 0, pr.name);
                expect (hpf > 0 && hpf <= MilionProcessor::kBothMaxHpfHz, pr.name + ": o filtro não pode cortar o grave do violão"_u);
            }
            expectGreaterOrEqual (count, 4);
            // Os presets de voz e de violão continuam nos modos deles.
            expectEquals (presetMode (factoryPresets()[(size_t) firstPresetOfMode (VoiceMode)]), (int) VoiceMode);
            expectEquals (presetMode (factoryPresets()[(size_t) firstPresetOfMode (GuitarMode)]), (int) GuitarMode);
        }

        beginTest ("Entrar no modo começa pelo preset dele e voltar restaura os outros"_u);
        {
            MilionProcessor p;
            setParam (p, "presGain", 7.f);
            p.switchSource (2);
            expectEquals (p.getSource(), 2);
            expect (p.currentPresetName.startsWith ("Voz e Violão"_u), p.currentPresetName);
            expectEquals ((int) val (p, "pitchOn"), 0);
            setParam (p, "rvbMix", 33.f);
            p.switchSource (0);
            expectWithinAbsoluteError (val (p, "presGain"), 7.f, 0.01f);
            p.switchSource (2);
            expectWithinAbsoluteError (val (p, "rvbMix"), 33.f, 0.01f);

            juce::MemoryBlock mb; p.getStateInformation (mb);
            MilionProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
            expectEquals (q.getSource(), 2);
            expectWithinAbsoluteError (val (q, "rvbMix"), 33.f, 0.01f);
            q.switchSource (0);
            expectWithinAbsoluteError (val (q, "presGain"), 7.f, 0.01f);
            q.switchSource (2);
            expectWithinAbsoluteError (val (q, "rvbMix"), 33.f, 0.01f, "os ajustes do modo voz e violão vão com o projeto");
        }

        beginTest ("Harmonias e de-breath não agem com o violão junto, mesmo ligados"_u);
        {
            const auto in = voiceLike (1.5);
            MilionProcessor ref; allOff (ref); setParam (ref, "source", 2);
            const auto outRef = render (ref, in);
            MilionProcessor h; allOff (h); setParam (h, "source", 2);
            setParam (h, "harmOn", 1); setParam (h, "hv1On", 1); setParam (h, "hv1Level", 0.f);
            setParam (h, "breathOn", 1); setParam (h, "breathGain", -20.f);
            const auto outH = render (h, in);
            const int n = std::min (outRef.getNumSamples(), outH.getNumSamples());
            // A latência pode mudar com as harmonias; compara o volume e o som no trecho estável.
            expectWithinAbsoluteError (rmsDb (outH, (int) kSr / 2, n - (int) kSr), rmsDb (outRef, (int) kSr / 2, n - (int) kSr), 0.5f);
            expect (! h.isHarmonyListenActive());
        }

        beginTest ("Analisar não sobe o filtro de graves nem liga o gate"_u);
        {
            MilionProcessor p; p.switchSource (2);
            dsp::AnalysisResult r;
            r.valid = true; r.hpfHz = 140; r.noiseFloorDb = -55; r.activeRmsDb = -24;
            p.applyAnalysis (r);
            expectLessOrEqual (val (p, "hpfFreq"), MilionProcessor::kBothMaxHpfHz + 0.5f);
            expectEquals ((int) val (p, "gateOn"), 0);
            MilionProcessor v; v.switchSource (0);
            v.applyAnalysis (r);
            expectWithinAbsoluteError (val (v, "hpfFreq"), 140.f, 1.f); // na voz sozinha continua como era
        }

        beginTest ("Na tela: botão do modo e sem as abas Afinação e Harmonias"_u);
        {
            MilionProcessor p; p.switchSource (2);
            std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
            auto* me = dynamic_cast<MilionEditor*> (ed.get());
            if (me == nullptr) { expect (false); return; }
            me->timerCallbackForTests();
            bool foundOn = false, harmVisible = false;
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
            {
                if (auto* b = dynamic_cast<juce::TextButton*> (&c))
                {
                    if (b->getButtonText() == "Voz e violão"_u && b->isVisible() && b->getToggleState()) foundOn = true;
                    if (b->getButtonText().startsWith ("Harmonias") && b->isVisible()) harmVisible = true;
                }
                for (auto* ch : c.getChildren()) walk (*ch);
            };
            walk (*ed);
            expect (foundOn, "o botão Voz e violão deve aparecer aceso"_u);
            expect (! harmVisible, "a aba Harmonias some no modo voz e violão");
            expect (! me->getStudioStrip().chip (0)->isVisible(), "a afinação some da cadeia");
        }
    }
};

// Motor do app de celular: mixa o áudio do vídeo depois de gravar.
class MobileEngineTests : public juce::UnitTest
{
public:
    MobileEngineTests() : juce::UnitTest ("App de celular: motor de mixagem"_u, "Milion") {}
    static juce::AudioBuffer<float> sine (double seconds, float hz, float amp, int channels = 1)
    {
        const int n = (int) (seconds * kSr);
        juce::AudioBuffer<float> b (channels, n);
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < n; ++i) b.setSample (c, i, amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / kSr));
        return b;
    }
    void runTest() override
    {
        namespace mob = milion::mobile;
        beginTest ("Volume integrado (LUFS) bate com a referência da BS.1770"_u);
        {
            // Seno de 1 kHz a -20 dBFS nos dois canais = -20 LUFS (±0,1 pela norma).
            const auto s = sine (5.0, 1000.f, juce::Decibels::decibelsToGain (-20.f), 2);
            expectWithinAbsoluteError (mob::integratedLufs (s, kSr), -20.f, 0.15f);
            const auto m = sine (5.0, 1000.f, juce::Decibels::decibelsToGain (-20.f), 1);
            expectWithinAbsoluteError (mob::integratedLufs (m, kSr), -23.f, 0.15f); // um canal só: 3 dB a menos
            juce::AudioBuffer<float> silence (2, (int) kSr * 2); silence.clear();
            expectEquals (mob::integratedLufs (silence, kSr), -70.f);
        }

        beginTest ("Lista de presets por modo"_u);
        {
            for (int mode : { 0, 1, 2 })
            {
                const auto l = mob::presetsForMode (mode);
                expect (! l.isEmpty());
                for (auto& e : l) expectEquals (juce::StringArray::fromTokens (e, "\t", "").size(), 3, e);
            }
            expect (mob::presetsForMode (2)[0].startsWith ("Voz e violão\t"_u));
            expect (mob::presetsForMode (1)[0].startsWith ("Violão\t"_u));
        }

        beginTest ("Mixa nos três modos: mesmo tamanho, alinhado, no volume certo e sem estourar"_u);
        {
            const auto in = voiceLike (6.0);
            for (int mode : { 0, 1, 2 })
            {
                mob::MixSettings s; s.mode = mode; s.analyse = true;
                juce::AudioBuffer<float> out;
                float last = -1; bool monotonic = true;
                const auto r = mob::render (in, kSr, s, out, [&] (float p) { monotonic &= p >= last; last = p; return true; });
                expect (r.ok, r.error);
                expectEquals (out.getNumChannels(), 2);
                expectEquals (out.getNumSamples(), in.getNumSamples());
                expect (allFinite (out));
                expect (monotonic && last == 1.f, "progresso vai de 0 a 1");
                expectWithinAbsoluteError (r.outputLufs, -14.f, 1.0f, "modo " + juce::String (mode));
                expectLessThan (out.getMagnitude (0, out.getNumSamples()), 0.95f, "a proteção segura o pico");
                expect (r.summary.contains ("LUFS"));
            }
        }

        beginTest ("Sem atraso: o som mixado começa junto com o vídeo"_u);
        {
            // Um estalo em 1 s: na saída ele tem de estar em 1 s (latência descontada).
            juce::AudioBuffer<float> in (1, (int) (3 * kSr)); in.clear();
            const auto v = voiceLike (3.0);
            for (int i = 0; i < in.getNumSamples(); ++i) in.setSample (0, i, 0.05f * v.getSample (0, i));
            for (int i = 0; i < 64; ++i) in.setSample (0, (int) kSr + i, 0.9f * (i % 2 == 0 ? 1.f : -1.f));
            mob::MixSettings s; s.mode = 2; s.analyse = false; s.space = 0; s.preset = "Voz e Violão - Natural"_u;
            juce::AudioBuffer<float> out;
            const auto r = mob::render (in, kSr, s, out);
            expect (r.ok);
            int peakAt = 0; float best = 0;
            for (int i = (int) (0.5 * kSr); i < (int) (1.5 * kSr); ++i)
                if (std::abs (out.getSample (0, i)) > best) { best = std::abs (out.getSample (0, i)); peakAt = i; }
            expectWithinAbsoluteError (peakAt, (int) kSr + 32, (int) (0.005 * kSr), "o estalo sai no mesmo lugar (±5 ms)");
        }

        beginTest ("Afinação desligada fora da voz sozinha e quando a pessoa não quer"_u);
        {
            // Voz desafinada 40 cents: no modo Voz e violão ela tem de continuar desafinada.
            const auto in = voiceLike (4.0, 220.f, 40.f);
            mob::MixSettings s; s.mode = 2; s.analyse = false;
            juce::AudioBuffer<float> out;
            expect (mob::render (in, kSr, s, out).ok);
            expectWithinAbsoluteError (measuredMidi (out), measuredMidi (in), 0.15f);
        }

        beginTest ("Cancelar para no meio e avisa"_u);
        {
            const auto in = voiceLike (4.0);
            mob::MixSettings s;
            juce::AudioBuffer<float> out;
            const auto r = mob::render (in, kSr, s, out, [] (float p) { return p < 0.2f; });
            expect (! r.ok && r.cancelled);
        }

        beginTest ("Voz e violão separados: equilíbrio entre as faixas sem exagero"_u);
        {
            auto db = [] (float g) { return juce::Decibels::gainToDecibels (g); };
            auto [v1, g1] = mob::stemGains (-20.f, -20.f, 0.f); // mesmo volume: a voz fica 3 dB acima
            expectWithinAbsoluteError (db (v1) - db (g1), mob::kVoiceOverGuitarDb, 0.01f);
            auto [v2, g2] = mob::stemGains (-20.f, -20.f, 4.f); // + "voz mais alta"
            expectWithinAbsoluteError (db (v2) - db (g2), mob::kVoiceOverGuitarDb + 4.f, 0.01f);
            auto [v3, g3] = mob::stemGains (-60.f, -18.f, 0.f); // sem voz (só vazamento): não aumenta 40 dB
            expectWithinAbsoluteError (db (v3) - db (g3), 0.f, 0.01f);
            auto [v4, g4] = mob::stemGains (-45.f, -15.f, 0.f); // diferença enorme: corrige no máximo 12 dB
            expectWithinAbsoluteError (db (v4) - db (g4), 12.f, 0.01f);
        }

        beginTest ("Voz e violão separados: cada faixa com seu preset, voz afinada, soma no volume certo"_u);
        {
            const auto voice = voiceLike (4.0, 220.f, 40.f); // 40 cents acima do Lá
            const auto guitar = guitarLike (4.0);
            mob::MixSettings s; s.mode = 2; s.separate = true; s.analyse = false; s.tune = true; s.forceTune = true;
            // A voz sozinha pelo Milion da voz: o preset "Padrão" não tem afinação, e ela é ligada.
            juce::AudioBuffer<float> tunedVoice;
            expect (mob::render (voice, kSr, mob::voiceSettings (s), tunedVoice, {}, false).ok);
            expectWithinAbsoluteError (measuredMidi (voice), 57.4f, 0.1f);
            expectWithinAbsoluteError (measuredMidi (tunedVoice), 57.f, 0.12f, "voz afinada");
            // Sem afinação a voz continua como foi cantada.
            auto noTune = s; noTune.tune = false;
            juce::AudioBuffer<float> rawVoice;
            expect (mob::render (voice, kSr, mob::voiceSettings (noTune), rawVoice, {}, false).ok);
            expectWithinAbsoluteError (measuredMidi (rawVoice), 57.4f, 0.12f);
            // O violão nunca é afinado e usa os presets de violão.
            expectEquals (mob::guitarSettings (s).mode, 1);
            expect (! mob::guitarSettings (s).tune);

            juce::AudioBuffer<float> out;
            float last = -1; bool monotonic = true;
            const auto r = mob::renderStems (voice, guitar, kSr, s, out, [&] (float p) { monotonic &= p >= last; last = p; return true; });
            expect (r.ok, r.error);
            expectEquals (out.getNumChannels(), 2);
            expectEquals (out.getNumSamples(), voice.getNumSamples());
            expect (allFinite (out));
            expect (monotonic && last == 1.f);
            expectWithinAbsoluteError (r.outputLufs, -14.f, 1.0f);
            expectLessThan (out.getMagnitude (0, out.getNumSamples()), 0.95f, "a proteção segura o pico");
            const auto cancelled = mob::renderStems (voice, guitar, kSr, s, out, [] (float p) { return p < 0.6f; });
            expect (cancelled.cancelled && ! cancelled.ok);
            // Salvar só a voz ou só o violão: cada um sozinho, também no volume final.
            auto onlyV = s; onlyV.stemsOnly = 1;
            auto onlyG = s; onlyG.stemsOnly = 2;
            juce::AudioBuffer<float> ov, og;
            const auto r1 = mob::renderStems (voice, guitar, kSr, onlyV, ov);
            const auto r2 = mob::renderStems (voice, guitar, kSr, onlyG, og);
            expect (r1.ok && r2.ok);
            expectWithinAbsoluteError (r1.outputLufs, -14.f, 1.0f);
            expectWithinAbsoluteError (r2.outputLufs, -14.f, 1.0f);
            expectWithinAbsoluteError (measuredMidi (ov), 57.f, 0.15f, "só a voz (afinada)");
            double xy = 0, xx = 0, yy = 0;
            for (int i = 0; i < ov.getNumSamples(); ++i) { const double x = ov.getSample (0, i), y = og.getSample (0, i); xy += x * y; xx += x * x; yy += y * y; }
            expectLessThan ((float) std::abs (xy / std::sqrt (xx * yy + 1e-20)), 0.3f, "voz e violão sozinhos não são o mesmo som");
        }

        beginTest ("Afinação da voz no celular: tom e escala escolhidos, e afinar à mão pelas notas"_u);
        {
            const auto voice = voiceLike (4.0, 220.f, 40.f); // Lá + 40 cents (57,4)
            mob::MixSettings s; s.mode = 2; s.separate = true; s.analyse = false; s.tune = true; s.forceTune = true;
            // Ré bemol maior não tem Lá: vai para o Si bemol (58), a nota da escala mais perto.
            auto k = s; k.pitchKey = 1; k.pitchScale = 1; k.pitchSpeed = 0;
            juce::AudioBuffer<float> out;
            expect (mob::render (voice, kSr, mob::voiceSettings (k), out, {}, false).ok);
            expectWithinAbsoluteError (measuredMidi (out), 58.f, 0.15f, "tom escolhido");
            // À mão: uma nota no áudio todo levada para o Dó (60).
            auto notes = std::make_shared<std::vector<milion::dsp::PitchNote>>();
            milion::dsp::PitchNote n; n.start = 0.0; n.end = 4.0; n.detected = 57.4f; n.target = 60.f; n.flatten = 1.f;
            notes->push_back (n);
            auto m = s; m.manualTuning = true; m.notes = notes;
            expect (mob::render (voice, kSr, mob::voiceSettings (m), out, {}, false).ok);
            expectWithinAbsoluteError (measuredMidi (out), 60.f, 0.15f, "nota arrastada para o Dó");
            // Afinação desligada: as notas não valem.
            auto off = m; off.tune = false;
            expect (mob::render (voice, kSr, mob::voiceSettings (off), out, {}, false).ok);
            expectWithinAbsoluteError (measuredMidi (out), 57.4f, 0.15f);
            // O violão nunca recebe as notas.
            expect (! mob::guitarSettings (m).tune);
        }

        beginTest ("Notas da voz separada para o editor: curva cantada, notas e tom"_u);
        {
            auto a = voiceLike (2.5, 220.f), b = voiceLike (2.5, 246.94f, 0.f, 2);
            juce::AudioBuffer<float> voice (2, a.getNumSamples() + b.getNumSamples());
            for (int c = 0; c < 2; ++c) { voice.copyFrom (c, 0, a, c, 0, a.getNumSamples()); voice.copyFrom (c, a.getNumSamples(), b, c, 0, b.getNumSamples()); }
            const auto v = mob::analyseVoiceNotes (voice, kSr);
            expect (v.trace.size() > 100);
            expect (v.notes.size() >= 2, juce::String ((int) v.notes.size()) + " notas");
            bool hasA = false, hasB = false;
            for (auto& note : v.notes)
            {
                hasA |= std::abs (note.detected - 57.f) < 0.3f && note.start < 2.5;
                hasB |= std::abs (note.detected - 59.f) < 0.3f && note.end > 2.5;
                expect (note.end > note.start);
            }
            expect (hasA && hasB, "achou o Lá e o Si");
        }

        beginTest ("Afinar à mão sem mexer em nada sai igual à automática"_u);
        {
            const auto a = voiceLike (2.0, 220.f, 40.f), b = voiceLike (2.0, 246.94f, -35.f, 2);
            juce::AudioBuffer<float> voice (2, a.getNumSamples() + b.getNumSamples());
            for (int c = 0; c < 2; ++c) { voice.copyFrom (c, 0, a, c, 0, a.getNumSamples()); voice.copyFrom (c, a.getNumSamples(), b, c, 0, b.getNumSamples()); }
            const auto v = mob::analyseVoiceNotes (voice, kSr);
            mob::MixSettings s; s.mode = 0; s.analyse = false; s.tune = true; s.forceTune = true;
            s.pitchKey = v.key; s.pitchScale = v.scale;
            juce::AudioBuffer<float> automatic, manual;
            expect (mob::render (voice, kSr, s, automatic, {}, false).ok);
            auto diff = [&] (double from, double to)
            {
                float d = 0;
                for (int i = (int) (from * kSr); i < std::min ((int) (to * kSr), automatic.getNumSamples()); ++i)
                    d = std::max (d, std::abs (automatic.getSample (0, i) - manual.getSample (0, i)));
                return d;
            };
            auto list = std::make_shared<std::vector<milion::dsp::PitchNote>> (v.notes);
            for (auto& n : *list) mob::setNoteOrigin (n, mob::NoteOrigin::Auto);
            auto m = s; m.manualTuning = true; m.notes = list;
            expect (mob::render (voice, kSr, m, manual, {}, false).ok);
            expectEquals (diff (0, 4), 0.f);
            // Mover a última nota não muda o que vem antes.
            auto edited = std::make_shared<std::vector<milion::dsp::PitchNote>> (*list);
            edited->back().target += 2.f;
            mob::setNoteOrigin (edited->back(), mob::NoteOrigin::Moved);
            m.notes = edited;
            expect (mob::render (voice, kSr, m, manual, {}, false).ok);
            expectEquals (diff (0, edited->back().start - 0.1), 0.f);
            expect (diff (edited->back().start + 0.2, edited->back().end) > 0.01f);
        }

        beginTest ("Arquivo WAV de ida e volta"_u);
        {
            auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("milion-mobile-teste");
            dir.createDirectory();
            const auto inF = dir.getChildFile ("in.wav"), outF = dir.getChildFile ("out.wav");
            inF.deleteFile();
            {
                const auto in = voiceLike (3.0);
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (inF), kSr, 2, 16, {}, 0));
                expect (w != nullptr);
                if (w != nullptr) w->writeFromAudioSampleBuffer (in, 0, in.getNumSamples());
            }
            mob::MixSettings s; s.mode = 0; s.tune = false;
            const auto r = mob::renderFile (inF, outF, s);
            expect (r.ok, r.error);
            juce::AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (outF));
            expect (rd != nullptr);
            if (rd != nullptr) { expectEquals ((int) rd->lengthInSamples, (int) (3.0 * kSr)); expectEquals ((int) rd->numChannels, 2); }
            const auto bad = mob::renderFile (dir.getChildFile ("nao-existe.wav"), outF, s);
            expect (! bad.ok && bad.error.isNotEmpty());
            dir.deleteRecursively();
        }
    }
};

// Prévia ao vivo do app: o som muda enquanto o vídeo toca e soa igual ao arquivo exportado.
class LiveEngineTests : public juce::UnitTest
{
public:
    LiveEngineTests() : juce::UnitTest ("App de celular: prévia ao vivo"_u, "Milion") {}

    static std::vector<int16_t> toPcm (const juce::AudioBuffer<float>& b, int channels)
    {
        std::vector<int16_t> v ((size_t) b.getNumSamples() * (size_t) channels);
        for (int i = 0; i < b.getNumSamples(); ++i)
            for (int c = 0; c < channels; ++c)
                v[(size_t) (i * channels + c)] = (int16_t) std::lrint (juce::jlimit (-1.f, 1.f, b.getSample (c, i)) * 32767.f);
        return v;
    }
    static juce::AudioBuffer<float> fromPcm (const std::vector<int16_t>& v)
    {
        const int n = (int) v.size() / 2;
        juce::AudioBuffer<float> b (2, n);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c) b.setSample (c, i, v[(size_t) (i * 2 + c)] / 32768.f);
        return b;
    }
    // Toca o PCM todo pela prévia em pedaços de tamanhos variados (como o player faz) e solta a cauda.
    static std::vector<int16_t> play (milion::mobile::LiveEngine& e, const std::vector<int16_t>& pcm, int channels)
    {
        e.prepare (kSr, 4096);
        std::vector<int16_t> out, buf (8192 * 2);
        const int frames = (int) pcm.size() / channels;
        juce::Random rnd (7);
        for (int pos = 0; pos < frames;)
        {
            const int n = std::min (frames - pos, 100 + rnd.nextInt (3000));
            const int w = e.process (pcm.data() + (size_t) pos * (size_t) channels, n, channels, buf.data(), 8192);
            out.insert (out.end(), buf.begin(), buf.begin() + w * 2);
            pos += n;
        }
        const int w = e.drain (buf.data(), 8192);
        out.insert (out.end(), buf.begin(), buf.begin() + w * 2);
        return out;
    }

    void runTest() override
    {
        namespace mob = milion::mobile;
        const auto in = voiceLike (5.0);
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("milion-live-teste");
        dir.createDirectory();
        const auto wav = dir.getChildFile ("in.wav");
        {
            wav.deleteFile();
            juce::WavAudioFormat fmt;
            std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (wav), kSr, 2, 16, {}, 0));
            w->writeFromAudioSampleBuffer (in, 0, in.getNumSamples());
        }

        beginTest ("Mesmo tamanho e alinhada com o vídeo, em pedaços de qualquer tamanho"_u);
        {
            mob::LiveEngine e;
            mob::MixSettings s; s.mode = 2; s.analyse = false;
            e.setSettings (s);
            const auto out = play (e, toPcm (in, 1), 1);
            expectEquals ((int) out.size() / 2, in.getNumSamples());
        }

        beginTest ("A prévia soa igual à exportação (sem o acerto de volume)"_u);
        {
            for (int mode : { 0, 2 })
            {
                mob::MixSettings s; s.mode = mode; s.analyse = true; s.tune = false; s.space = 30; s.presence = 20;
                mob::LiveEngine e;
                expect (e.loadSource (wav));
                e.setSettings (s);
                const auto live = fromPcm (play (e, toPcm (in, 2), 2));
                juce::AudioBuffer<float> offline;
                expect (mob::render (in, kSr, s, offline, {}, false).ok);
                expectLessThan (residualDb (offline, live), -35.f, "modo " + juce::String (mode));
            }
        }

        beginTest ("Original: o som do vídeo, sem atraso"_u);
        {
            mob::LiveEngine e;
            e.setBypass (true);
            const auto out = fromPcm (play (e, toPcm (in, 2), 2));
            expectLessThan (residualDb (in, out), -60.f);
        }

        beginTest ("Macros mudam na hora sem recarregar o preset; preset novo recarrega"_u);
        {
            mob::LiveEngine e;
            mob::MixSettings s; s.mode = 2; s.analyse = false;
            e.setSettings (s);
            auto& p = e.processor();
            setParam (p, "rvbDecay", 4.5f); // mexida "por fora": só some se o preset for recarregado
            s.space = 60;
            e.setSettings (s);
            expectWithinAbsoluteError (p.apvts.getRawParameterValue ("macroSpace")->load(), 60.f, 0.01f);
            expectWithinAbsoluteError (p.apvts.getRawParameterValue ("rvbDecay")->load(), 4.5f, 0.01f);
            s.preset = "Voz e Violão - Ao Vivo"_u;
            e.setSettings (s);
            expect (p.currentPresetName == s.preset);
            expectWithinAbsoluteError (p.apvts.getRawParameterValue ("macroSpace")->load(), 60.f, 0.01f);
            s.mode = 1; s.preset = {};
            e.setSettings (s);
            expectEquals (p.getSource(), 1);
        }

        beginTest ("Depois de pular no vídeo o som continua alinhado"_u);
        {
            mob::LiveEngine e;
            mob::MixSettings s; s.mode = 2; s.analyse = false; s.space = 0;
            e.setSettings (s);
            e.prepare (kSr, 4096);
            std::vector<int16_t> noise (4096 * 2), buf (8192 * 2);
            juce::Random r (3);
            for (auto& v : noise) v = (int16_t) (r.nextInt (2000) - 1000);
            e.process (noise.data(), 4096, 2, buf.data(), 8192); // toca um pouco
            e.flush();
            // Depois do pulo: silêncio com um estalo em 3000; ele tem de sair em 3000.
            std::vector<int16_t> click (12000 * 2, 0), out; // depois do estalo, folga maior que a latência
            click[3000 * 2] = click[3000 * 2 + 1] = 30000;
            for (int pos = 0; pos < 12000; pos += 1000)
            {
                const int w = e.process (click.data() + pos * 2, 1000, 2, buf.data(), 8192);
                out.insert (out.end(), buf.begin(), buf.begin() + w * 2);
            }
            int peak = 0; int best = 0;
            for (int i = 0; i < (int) out.size() / 2; ++i)
                if (std::abs ((int) out[(size_t) i * 2]) > best) { best = std::abs ((int) out[(size_t) i * 2]); peak = i; }
            expectWithinAbsoluteError (peak, 3000, 64, "saíram " + juce::String ((int) out.size() / 2) + ", pico " + juce::String (best));
        }

        beginTest ("Voz e violão separados: a prévia se acha no vídeo pelo som e toca alinhada"_u);
        {
            // Voz com ruído em rajadas (sem repetição: dá para ver atraso) + violão.
            const int n = (int) (6.0 * kSr);
            juce::AudioBuffer<float> voice (2, n);
            juce::Random rnd (11);
            for (int i = 0; i < n; ++i)
            {
                const float env = (i / 2205) % 3 == 0 ? 0.25f : 0.02f;
                const float v = env * (rnd.nextFloat() * 2 - 1);
                voice.setSample (0, i, v); voice.setSample (1, i, v);
            }
            const auto guitar = guitarLike (6.0);
            juce::AudioBuffer<float> mix (voice);
            for (int c = 0; c < 2; ++c) mix.addFrom (c, 0, guitar, c, 0, n);
            const auto mixF = dir.getChildFile ("mix.wav"), vF = dir.getChildFile ("voz.wav"), gF = dir.getChildFile ("violao.wav");
            expect (mob::writeWav (mixF, mix, kSr, 16) && mob::writeWav (vF, voice, kSr, 24) && mob::writeWav (gF, guitar, kSr, 24));

            mob::MixSettings s; s.mode = 2; s.separate = true; s.analyse = false; s.tune = false; s.space = 0;
            mob::LiveEngine e;
            expect (e.loadSource (mixF));
            e.setSettings (s);
            expect (e.loadStems (vF, gF));
            e.matchLoudness (20.0);
            e.prepare (kSr, 4096);
            expect (e.isPlayingStems());

            // Começa no meio (como depois de pular no vídeo), sem dica de posição.
            const auto pcm = toPcm (mix, 2);
            const int from = (int) (2.3 * kSr), len = (int) (2.0 * kSr);
            std::vector<int16_t> out, buf (8192 * 2);
            e.flush();
            for (int pos = 0; pos < len;)
            {
                const int k = std::min (len - pos, 1500);
                const int w = e.process (pcm.data() + (size_t) (from + pos) * 2, k, 2, buf.data(), 8192);
                expectEquals (w, k, "sai o mesmo tanto que entra");
                out.insert (out.end(), buf.begin(), buf.begin() + w * 2);
                pos += k;
            }
            expectEquals ((int) e.stemPosition(), from + len, "achou o ponto pelo som");
            expectEquals (e.drain (buf.data(), 8192), 0);

            // O som da prévia bate com a mesma mixagem feita de uma vez (alinhado, sem atraso).
            juce::AudioBuffer<float> offline;
            expect (mob::renderStems (voice, guitar, kSr, s, offline, {}, false).ok);
            const auto live = fromPcm (out);
            int bestLag = 0; double best = -1;
            for (int lag = -200; lag <= 200; ++lag)
            {
                double xy = 0, xx = 0, yy = 0;
                for (int i = (int) (0.5 * kSr); i < (int) (1.8 * kSr); ++i)
                {
                    const double x = offline.getSample (0, from + i), y = live.getSample (0, i + lag);
                    xy += x * y; xx += x * x; yy += y * y;
                }
                const double cor = xy / std::sqrt (xx * yy + 1e-20);
                if (cor > best) { best = cor; bestLag = lag; }
            }
            expectEquals (bestLag, 0, "atraso entre a prévia e a exportação");
            expectGreaterThan ((float) best, 0.97f, "mesmo som");

            // Pulo para trás sem aviso (o vídeo recomeçou): se acha de novo.
            const int w = e.process (pcm.data() + (size_t) (int) (0.5 * kSr) * 2, 2000, 2, buf.data(), 8192);
            expectEquals (w, 2000);
            expectEquals ((int) e.stemPosition(), (int) (0.5 * kSr) + 2000);

            // Ouvir só uma faixa: a outra some da prévia.
            {
                auto grab = [&] (int which)
                {
                    e.setListen (which);
                    const int w3 = e.process (pcm.data() + (size_t) from * 2, 4000, 2, buf.data(), 8192);
                    return std::vector<int16_t> (buf.begin(), buf.begin() + w3 * 2);
                };
                auto corr = [] (const std::vector<int16_t>& x, const std::vector<int16_t>& y)
                {
                    double xy = 0, xx = 0, yy = 0;
                    for (size_t i = 0; i < std::min (x.size(), y.size()); ++i) { xy += (double) x[i] * y[i]; xx += (double) x[i] * x[i]; yy += (double) y[i] * y[i]; }
                    return xy / std::sqrt (xx * yy + 1e-20);
                };
                const auto voiceOnly = grab (1), guitarOnly = grab (2);
                expectEquals ((int) voiceOnly.size(), 8000);
                expect (corr (voiceOnly, voiceOnly) > 0.99 && corr (guitarOnly, guitarOnly) > 0.99, "as duas têm som");
                expectLessThan ((float) std::abs (corr (voiceOnly, guitarOnly)), 0.3f, "só a voz e só o violão são sons diferentes");
                e.setListen (0);
            }

            // "Original": o som do vídeo, igual.
            e.setBypass (true);
            const int w2 = e.process (pcm.data() + (size_t) from * 2, 1000, 2, buf.data(), 8192);
            bool same = w2 == 1000;
            for (int i = 0; i < 2000 && same; ++i) same = buf[(size_t) i] == pcm[(size_t) from * 2 + (size_t) i];
            expect (same);
            e.setBypass (false);

            // Afinar à mão ao vivo: a voz segue a nota arrastada no ponto certo do vídeo.
            {
                const auto sung = voiceLike (6.0, 220.f, 40.f);
                const auto vF2 = dir.getChildFile ("voz2.wav"), gF2 = dir.getChildFile ("violao2.wav"), mF2 = dir.getChildFile ("mix2.wav");
                juce::AudioBuffer<float> quiet (2, sung.getNumSamples()); quiet.clear();
                for (int i = 0; i < quiet.getNumSamples(); ++i) { const float r = 0.0005f * (float) ((i * 7919) % 101 - 50) / 50.f; quiet.setSample (0, i, r); quiet.setSample (1, i, r); }
                juce::AudioBuffer<float> mix2 (sung);
                for (int c = 0; c < 2; ++c) mix2.addFrom (c, 0, quiet, c, 0, mix2.getNumSamples());
                expect (mob::writeWav (mF2, mix2, kSr, 16) && mob::writeWav (vF2, sung, kSr, 24) && mob::writeWav (gF2, quiet, kSr, 24));
                mob::LiveEngine e2;
                expect (e2.loadSource (mF2));
                auto notes = std::make_shared<std::vector<milion::dsp::PitchNote>>();
                milion::dsp::PitchNote n; n.start = 0.0; n.end = 3.0; n.detected = 57.4f; n.target = 57.4f; n.flatten = 1.f;
                notes->push_back (n);
                n.start = 3.0; n.end = 6.0; n.target = 60.f; // a segunda metade vai para o Dó
                notes->push_back (n);
                mob::MixSettings ms; ms.mode = 2; ms.separate = true; ms.analyse = false; ms.tune = true; ms.forceTune = true;
                ms.manualTuning = true; ms.notes = notes;
                e2.setSettings (ms);
                expect (e2.loadStems (vF2, gF2));
                e2.prepare (kSr, 4096);
                const auto pcm2 = toPcm (mix2, 2);
                const int start2 = (int) (3.2 * kSr), len2 = (int) (2.6 * kSr);
                std::vector<int16_t> o2, b2 (8192 * 2);
                for (int pos = 0; pos < len2; pos += 1000)
                {
                    const int k = std::min (1000, len2 - pos);
                    const int w = e2.process (pcm2.data() + (size_t) (start2 + pos) * 2, k, 2, b2.data(), 8192);
                    o2.insert (o2.end(), b2.begin(), b2.begin() + w * 2);
                }
                // measuredMidi olha do 1 s até 1 s antes do fim.
                expectWithinAbsoluteError (measuredMidi (fromPcm (o2)), 60.f, 0.15f, "segunda nota no Dó");
            }

            // Modo Voz (sem separar): afinar à mão também segue o vídeo, achando o ponto pelo som.
            {
                const auto sung = voiceLike (6.0, 220.f, 40.f, 3);
                const auto srcF = dir.getChildFile ("voz-sozinha.wav");
                expect (mob::writeWav (srcF, sung, kSr, 16));
                mob::LiveEngine e3;
                expect (e3.loadSource (srcF));
                auto notes = std::make_shared<std::vector<milion::dsp::PitchNote>>();
                milion::dsp::PitchNote n; n.start = 0.0; n.end = 3.0; n.detected = 57.4f; n.target = 57.4f; n.flatten = 1.f;
                notes->push_back (n);
                n.start = 3.0; n.end = 6.0; n.target = 60.f;
                notes->push_back (n);
                mob::MixSettings vs; vs.mode = 0; vs.analyse = false; vs.tune = true; vs.forceTune = true; vs.space = 0;
                vs.manualTuning = true; vs.notes = notes;
                e3.setSettings (vs);
                e3.prepare (kSr, 4096);
                e3.flush();
                const auto pcm3 = toPcm (sung, 2);
                const int start3 = (int) (3.2 * kSr), len3 = (int) (2.7 * kSr);
                std::vector<int16_t> o3, b3 (8192 * 2);
                for (int pos = 0; pos < len3; pos += 1000)
                {
                    const int k = std::min (1000, len3 - pos);
                    const int w = e3.process (pcm3.data() + (size_t) (start3 + pos) * 2, k, 2, b3.data(), 8192);
                    o3.insert (o3.end(), b3.begin(), b3.begin() + w * 2);
                }
                expectWithinAbsoluteError (measuredMidi (fromPcm (o3)), 60.f, 0.15f, "modo Voz: segunda nota no Dó");
            }

            // Desligar a separação volta ao caminho normal.
            s.separate = false;
            e.setSettings (s);
            expect (! e.isPlayingStems());
        }

        beginTest ("Acerto de volume deixa a prévia perto do volume final"_u);
        {
            mob::LiveEngine e;
            mob::MixSettings s; s.mode = 2; s.analyse = true;
            expect (e.loadSource (wav));
            e.setSettings (s);
            e.matchLoudness();
            const auto live = fromPcm (play (e, toPcm (in, 2), 2));
            expectWithinAbsoluteError (mob::integratedLufs (live, kSr), -14.f, 1.5f);
        }
        dir.deleteRecursively();
    }
};

// Edição manual: os gráficos mostram a curva que o processamento realmente usa e mexem nos parâmetros certos.
class ManualEditTests : public juce::UnitTest
{
public:
    ManualEditTests() : juce::UnitTest ("Edição manual (gráficos)"_u, "Milion") {}

    static float val (MilionProcessor& p, const char* pid) { return p.apvts.getRawParameterValue (pid)->load(); }

    void runTest() override
    {
        using milion::dsp::Compressor;
        beginTest ("O estilo do compressor muda a curva desenhada"_u);
        {
            Compressor::Settings s; s.ratio = 8.f; s.kneeDb = 2.f; s.attackMs = 20.f;
            s.style = Compressor::Clean;
            expectEquals (Compressor::effective (s).ratio, 8.f);
            s.style = Compressor::Bus;
            expectEquals (Compressor::effective (s).ratio, 4.f);
            expectEquals (Compressor::effective (s).kneeDb, 8.f);
            s.style = Compressor::Opto;
            expectEquals (Compressor::effective (s).kneeDb, 10.f);
            expectWithinAbsoluteError (Compressor::effective (s).attackMs, 30.f, 0.001f);
            s.style = Compressor::Limit;
            expectEquals (Compressor::effective (s).ratio, 100.f);
            Compressor::Settings c; c.threshDb = -30.f; c.ratio = 4.f; c.kneeDb = 0.f;
            expectWithinAbsoluteError (Compressor::reductionDb (c, -18.f), 9.f, 0.001f);
            expectEquals (Compressor::reductionDb (c, -40.f), 0.f);
        }

        beginTest ("A curva do gráfico bate com a redução real do compressor"_u);
        for (int style : { (int) Compressor::Clean, (int) Compressor::Limit })
        {
            Compressor comp;
            comp.prepare (kSr);
            Compressor::Settings s;
            s.threshDb = -30.f; s.ratio = 4.f; s.kneeDb = 0.f; s.attackMs = 1.f; s.releaseMs = 50.f;
            s.autoMakeup = false; s.makeupDb = 0.f; s.autoRelease = false; s.style = style;
            comp.set (s);
            juce::AudioBuffer<float> b (2, kBlock);
            for (int k = 0; k < (int) kSr / kBlock; ++k)
            {
                for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (b.getWritePointer (c), 0.5f, kBlock);
                comp.process (b.getArrayOfWritePointers(), 2, kBlock);
            }
            const float expected = Compressor::reductionDb (Compressor::effective (s), comp.getDetectorDb());
            logMessage ("estilo " + juce::String (style) + ": real " + juce::String (comp.getGainReductionDb(), 2) + " dB, curva "
                        + juce::String (expected, 2) + " dB");
            expectWithinAbsoluteError (comp.getGainReductionDb(), expected, 0.25f);
        }

        beginTest ("Gate adaptativo nunca fica abaixo do piso + 8 dB"_u);
        {
            using milion::dsp::AdaptiveGate;
            expectEquals (AdaptiveGate::effectiveThresholdDb (-60.f, -75.f, true), -60.f);
            expectEquals (AdaptiveGate::effectiveThresholdDb (-60.f, -50.f, true), -42.f);
            expectEquals (AdaptiveGate::effectiveThresholdDb (-60.f, -50.f, false), -60.f);
            expectEquals (AdaptiveGate::outputDb (-30.f, -60.f, 12.f), -30.f);
            expectEquals (AdaptiveGate::outputDb (-70.f, -60.f, 12.f), -82.f);
        }

        beginTest ("Arrastar os pontos do compressor mexe nos parâmetros"_u);
        {
            MilionProcessor p;
            MilionEditor ed (p);
            ed.openManual (MilionEditor::Manual::Compressor);
            auto* g = ed.getManualEditor().getGraph();
            expect (g != nullptr && g->getWidth() > 200, "a tela de edição manual não abriu"_u);
            auto find = [&] (const juce::String& label)
            {
                for (int i = 0; i < g->numHandles(); ++i) if (g->handle (i).label == label) return i;
                return -1;
            };
            setParam (p, "compStyle", 0);
            const int th = find ("Limiar"), ra = find ("Razão"_u), at = find ("Ataque");
            expect (th >= 0 && ra >= 0 && at >= 0);

            g->simulateDrag (th, { 0.f, g->handle (th).position().y }); // tudo para a esquerda
            expectEquals (val (p, "compThresh"), -60.f);
            setParam (p, "compThresh", -24.f);
            g->simulateDrag (ra, { g->handle (ra).position().x, 0.f });  // saída em 0 dB = sem compressão
            expectWithinAbsoluteError (val (p, "compRatio"), 1.f, 0.01f);

            // No Óptico o ataque usado é 1,5x o do botão: soltar no mesmo lugar não pode mudar o botão.
            setParam (p, "compStyle", 1);
            setParam (p, "compAttack", 20.f);
            g->simulateDrag (at, g->handle (at).position());
            expectWithinAbsoluteError (val (p, "compAttack"), 20.f, 0.5f);
            setParam (p, "compStyle", 5);
            expect (! g->handle (at).enabled(), "no Limitador o ataque é fixo"_u);
        }

        beginTest ("Soltar um ponto onde ele está não muda nada (todos os gráficos)"_u);
        {
            MilionProcessor p;
            MilionEditor ed (p);
            setParam (p, "dlySync", 0); // tempo livre; o sincronizado tem teste próprio
            using M = MilionEditor::Manual;
            setParam (p, "micProfile", 1); // um microfone com curva, para o ponto de correção existir
            for (int src : { 0, 1 })
            for (auto which : { M::Input, M::Cleanup, M::Compressor, M::Gate, M::DeEsser, M::Delay, M::Reverb, M::Modulation, M::Amp, M::Texture,
                                M::PunchDoubler, M::Output, M::Rider })
            {
                setParam (p, "source", (float) src);
                ed.openManual (which);
                auto* g = ed.getManualEditor().getGraph();
                expect (g != nullptr);
                for (int i = 0; i < g->numHandles(); ++i)
                {
                    auto& h = g->handle (i);
                    if (! h.enabled()) continue;
                    std::vector<float> before;
                    for (auto* l : h.links) before.push_back (l->range().convertTo0to1 (l->get()));
                    g->simulateDrag (i, h.position());
                    for (size_t k = 0; k < h.links.size(); ++k)
                        expectWithinAbsoluteError (h.links[k]->range().convertTo0to1 (h.links[k]->get()), before[k], 0.01f,
                                                   h.label + " / " + h.links[k]->name());
                }
            }
        }

        beginTest ("Curvas do amp e da textura usadas pelos gráficos"_u);
        {
            using milion::dsp::AmpSim;
            expectEquals (AmpSim::driveGainDb (AmpSim::Crunch, 0.f), 8.f);
            expectEquals (AmpSim::driveGainDb (AmpSim::Fuzz, 1.f), 62.f);
            AmpSim::Settings bright, dark;
            bright.tone01 = 1.f; dark.tone01 = 0.f;
            expectGreaterThan ((float) AmpSim::design (48000.0, bright).magnitudeDb (48000.0, 4000.0),
                               (float) AmpSim::design (48000.0, dark).magnitudeDb (48000.0, 4000.0) + 6.f);
            // Pequeno sinal passa quase igual; sinal forte é achatado.
            using milion::dsp::Grit;
            expectWithinAbsoluteError (Grit::transfer (0.001f, 0.5f, 0.f), 0.001f, 0.0001f);
            expectLessThan (Grit::transfer (0.3f, 1.f, 0.f), 0.1f);
        }

        beginTest ("Saída e punch: os gráficos seguem o processamento"_u);
        {
            MilionProcessor p;
            MilionEditor ed (p);
            ed.openManual (MilionEditor::Manual::Output);
            auto* g = ed.getManualEditor().getGraph();
            // Arrastar "Saída" 6 dB para cima = +6 dB no ganho.
            setParam (p, "outGain", 0.f);
            const auto h = g->handle (0).position();
            setParam (p, "outGain", 6.f);
            const auto h6 = g->handle (0).position();
            setParam (p, "outGain", 0.f);
            g->simulateDrag (0, h6);
            expectWithinAbsoluteError (val (p, "outGain"), 6.f, 0.15f);
            expect (h6.y < h.y);
            // Punch: a pressão muda o limiar do compressor paralelo.
            expectEquals (MilionProcessor::punchSettings (0.f).threshDb, -18.f);
            expectEquals (MilionProcessor::punchSettings (1.f).threshDb, -42.f);
        }

        beginTest ("Delay: tempo sincronizado e filtro do tipo Fita"_u);
        {
            expectEquals (milion::effectiveDelayMs (true, 2, 120.0, 999.f), 500.f);  // 1/4 a 120 BPM
            expectEquals (milion::effectiveDelayMs (false, 2, 120.0, 333.f), 333.f);
            expectEquals (milion::nearestDelayDivision (250.f, 120.0), 5);            // 1/8
            using milion::dsp::StereoDelay;
            expectEquals (StereoDelay::effectiveLowPassHz (9000.f, StereoDelay::Tape), 5500.f);
            expectEquals (StereoDelay::effectiveLowPassHz (9000.f, StereoDelay::Digital), 9000.f);

            MilionProcessor p;
            MilionEditor ed (p);
            setParam (p, "dlySync", 1);
            p.hostBpm.store (120.0);
            ed.openManual (MilionEditor::Manual::Delay);
            auto* g = ed.getManualEditor().getGraph();
            auto* dg = dynamic_cast<milion::ui::DelayGraph*> (g);
            expect (dg != nullptr);
            // Arrastar para ~250 ms escolhe 1/8 sem mexer no tempo livre.
            const float before = val (p, "dlyTime");
            setParam (p, "dlyDiv", 5);
            const auto at250 = g->handle (0).position();
            setParam (p, "dlyDiv", 0);
            g->simulateDrag (0, at250);
            expectEquals ((int) val (p, "dlyDiv"), 5);
            expectEquals (val (p, "dlyTime"), before);
        }

        beginTest ("Arrastar os pontos do gate mexe nos parâmetros"_u);
        {
            MilionProcessor p;
            MilionEditor ed (p);
            ed.openManual (MilionEditor::Manual::Gate);
            auto* g = ed.getManualEditor().getGraph();
            expect (g != nullptr && g->numHandles() == 2);
            setParam (p, "gateRange", 20.f);
            g->simulateDrag (1, g->handle (1).position());
            expectWithinAbsoluteError (val (p, "gateRange"), 20.f, 0.5f);
            g->simulateDrag (0, { (float) g->getWidth(), g->handle (0).position().y });
            expectEquals (val (p, "gateThresh"), -20.f);
        }
    }
};

class PlatformTests : public juce::UnitTest
{
public:
    PlatformTests() : juce::UnitTest ("Plataformas (macOS, Windows, Linux)"_u, "Milion") {}
    void runTest() override
    {
        beginTest ("Textos com acento chegam inteiros em UTF-8"_u);
        const auto s = "Violão"_u;
        expectEquals (s.length(), 6);
        expect (s[4] == (juce::juce_wchar) 0x00E3, "o 'ã' foi trocado: o compilador não leu o código como UTF-8");
        expectEquals ("Aço"_u.toUTF8().sizeInBytes(), (size_t) 5); // A + ç (2 bytes) + o + \0

        beginTest ("Preset do usuário com acento e caracteres proibidos no Windows salva e reabre"_u);
        MilionProcessor p;
        setParam (p, "presGain", 4.5f);
        const auto name = "Teste: Violão \"ao vivo\" 1/2?"_u;
        expect (milion::saveUserPreset (p.apvts, name), "não salvou em " + milion::userPresetFolder().getFullPathName());
        juce::File saved;
        for (auto& f : milion::userPresets())
            if (f.getFileName().startsWith ("Teste"))
                saved = f;
        expect (saved.existsAsFile(), "o arquivo do preset não apareceu na lista");
        MilionProcessor q;
        expect (milion::loadUserPreset (q.apvts, saved));
        expectWithinAbsoluteError (q.apvts.getRawParameterValue ("presGain")->load(), 4.5f, 0.01f);
        saved.deleteFile();
    }
};

class PianoRollTests : public juce::UnitTest
{
public:
    PianoRollTests() : juce::UnitTest ("Piano-roll"_u, "Milion") {}

    static std::vector<milion::dsp::PitchNote> sampleNotes()
    {
        std::vector<milion::dsp::PitchNote> ns (3);
        const float det[] = { 60.3f, 63.6f, 66.8f };
        for (int i = 0; i < 3; ++i)
        {
            ns[(size_t) i].start = i * 0.5; ns[(size_t) i].end = i * 0.5 + 0.4;
            ns[(size_t) i].detected = det[i]; ns[(size_t) i].target = det[i];
        }
        return ns;
    }

    void runTest() override
    {
        using milion::dsp::NoteHistory;
        using milion::dsp::PitchNote;

        beginTest ("Desfazer e refazer voltam exatamente ao estado anterior"_u);
        {
            NoteHistory h;
            auto cur = sampleNotes();
            const auto original = cur;
            expect (! h.canUndo() && ! h.canRedo());
            h.push (cur); cur[0].target = 62.f;
            h.push (cur); cur[1].enabled = false;
            expect (h.undo (cur));
            expect (cur[1].enabled);
            expectWithinAbsoluteError (cur[0].target, 62.f, 1e-6f);
            expect (h.undo (cur));
            expectWithinAbsoluteError (cur[0].target, original[0].target, 1e-6f);
            expect (! h.undo (cur), "nada mais para desfazer");
            expect (h.redo (cur) && h.redo (cur));
            expect (! cur[1].enabled);
            expect (! h.redo (cur), "nada mais para refazer");

            beginTest ("Uma edição nova apaga o Refazer"_u);
            h.undo (cur);
            expect (h.canRedo());
            h.push (cur); cur[2].target = 70.f;
            expect (! h.canRedo());
        }

        beginTest ("Valores seguidos de um slider viram uma etapa só"_u);
        {
            NoteHistory h;
            auto cur = sampleNotes();
            for (int i = 1; i <= 5; ++i) { h.push (cur, 7); cur[0].flatten = i * 0.2f; }
            expect (h.undo (cur));
            expectWithinAbsoluteError (cur[0].flatten, 0.f, 1e-6f);
            expect (! h.canUndo());
            // Depois de breakCoalescing o mesmo tag abre uma etapa nova.
            h.push (cur, 7); cur[0].flatten = 0.5f;
            h.breakCoalescing();
            h.push (cur, 7); cur[0].flatten = 0.9f;
            expect (h.undo (cur));
            expectWithinAbsoluteError (cur[0].flatten, 0.5f, 1e-6f);
        }

        beginTest ("O histórico tem limite"_u);
        {
            NoteHistory h;
            auto cur = sampleNotes();
            for (size_t i = 0; i < NoteHistory::kMaxSteps + 50; ++i) h.push (cur);
            int n = 0;
            while (h.undo (cur)) ++n;
            expectEquals (n, (int) NoteHistory::kMaxSteps);
        }

        beginTest ("Corrigir centro: 0%, 50% e 100%"_u);
        {
            using milion::ui::PitchEditor;
            const int cMajor = 0b101010110101; // Dó maior: C D E F G A B
            auto ns = sampleNotes();
            PitchEditor::applyCenterCorrection (ns, {}, 0.f, 0, cMajor);
            for (size_t i = 0; i < ns.size(); ++i) expectWithinAbsoluteError (ns[i].target, ns[i].detected, 1e-5f);
            PitchEditor::applyCenterCorrection (ns, {}, 1.f, 0, cMajor);
            expectWithinAbsoluteError (ns[0].target, 60.f, 1e-5f); // C
            expectWithinAbsoluteError (ns[1].target, 64.f, 1e-5f); // 63,6 -> E (D# não está na escala)
            expectWithinAbsoluteError (ns[2].target, 67.f, 1e-5f); // G
            ns = sampleNotes();
            PitchEditor::applyCenterCorrection (ns, { 1 }, 0.5f, 0, cMajor);
            expectWithinAbsoluteError (ns[1].target, 63.8f, 1e-5f);
            expectWithinAbsoluteError (ns[0].target, ns[0].detected, 1e-5f); // fora da seleção: intacta
        }

        beginTest ("Editor: macro entra no histórico e o Desfazer restaura"_u);
        {
            MilionProcessor p;
            milion::ui::PitchEditor ed (p);
            { const juce::SpinLock::ScopedLockType sl (p.notes.lock); p.notes.notes = sampleNotes(); }
            expect (! ed.canUndo());
            ed.correctCenter (1.f);
            expect (ed.canUndo());
            { const juce::SpinLock::ScopedLockType sl (p.notes.lock); expectWithinAbsoluteError (p.notes.notes[0].target, std::round (p.notes.notes[0].target), 1e-5f); }
            ed.snapToScale();
            expect (ed.undo() && ed.undo());
            { const juce::SpinLock::ScopedLockType sl (p.notes.lock); expectWithinAbsoluteError (p.notes.notes[1].target, 63.6f, 1e-5f); }
            expect (ed.redo());
            { const juce::SpinLock::ScopedLockType sl (p.notes.lock); expectWithinAbsoluteError (p.notes.notes[1].target, 64.f, 1e-5f); }
            ed.clearAll();
            expect (ed.undo());
            { const juce::SpinLock::ScopedLockType sl (p.notes.lock); expectEquals ((int) p.notes.notes.size(), 3); }
        }
    }
};

// =================================================================================================
juce::AudioBuffer<float> sine (double seconds, float hz, float amp = 0.25f)
{
    const int n = (int) (seconds * kSr);
    juce::AudioBuffer<float> b (2, n);
    for (int i = 0; i < n; ++i)
    {
        const float s = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / kSr);
        b.setSample (0, i, s); b.setSample (1, i, s);
    }
    return b;
}

// Ganho (dB) do plugin numa frequência, medido com uma senoide (ignora o começo e a cauda).
float measuredGainDb (MilionProcessor& p, float hz)
{
    const auto in = sine (1.0, hz);
    const auto out = render (p, in);
    const int start = (int) (0.4 * kSr), len = (int) (0.5 * kSr);
    return rmsDb (out, start, len) - rmsDb (in, start, len);
}

void setBand (MilionProcessor& p, int band, int type, float hz, float gain, float q)
{
    using milion::VeqField; using milion::veqId;
    setParam (p, "veqOn", 1);
    setParam (p, veqId (band, VeqField::On), 1);
    setParam (p, veqId (band, VeqField::Type), (float) type);
    setParam (p, veqId (band, VeqField::Freq), hz);
    setParam (p, veqId (band, VeqField::Gain), gain);
    setParam (p, veqId (band, VeqField::Q), q);
}

// Afinação: agulhas de erro de oitava e notas forçadas.
class PitchSpikeTests : public juce::UnitTest
{
public:
    PitchSpikeTests() : juce::UnitTest ("Afinação: agulhas e notas forçadas"_u, "Milion") {}

    static milion::dsp::YinDetector::Result at (float midi)
    {
        milion::dsp::YinDetector::Result r;
        if (midi > 0) { r.hz = milion::dsp::midiToHz (midi); r.voiced = true; r.confidence = 0.9f; }
        return r;
    }

    void runTest() override
    {
        using namespace milion::dsp;
        using milion::ui::PitchEditor;
        const float dt = 256.f / 44100.f; // ~5,8 ms por análise

        beginTest ("Filtro: uma oitava errada por 1 a 3 análises não passa"_u);
        {
            PitchGuard g;
            std::vector<float> in;
            for (int i = 0; i < 20; ++i) in.push_back (64.f);
            in.push_back (52.f);                                  // sub-harmônico de 1 análise
            for (int i = 0; i < 10; ++i) in.push_back (64.f);
            for (int i = 0; i < 3; ++i) in.push_back (40.f);      // despenca por 3 análises
            for (int i = 0; i < 10; ++i) in.push_back (64.2f);
            float worst = 0;
            int idx = 0;
            for (float m : in)
            {
                const auto r = g.process (at (m), dt);
                if (idx++ >= 2 && r.voiced) worst = std::max (worst, std::abs (hzToMidi (r.hz) - 64.f));
            }
            expectLessThan (worst, 0.5f);
        }

        beginTest ("Filtro: salto de verdade passa em ~25 ms"_u);
        {
            PitchGuard g;
            for (int i = 0; i < 20; ++i) g.process (at (57.f), dt);
            int frames = 0; float out = 0;
            for (int i = 0; i < 30; ++i)
            {
                out = hzToMidi (g.process (at (69.f), dt).hz);
                if (std::abs (out - 69.f) < 0.01f) break;
                ++frames;
            }
            expectWithinAbsoluteError (out, 69.f, 0.01f);
            expect (frames >= 3 && frames <= 6, "esperou " + juce::String (frames) + " análises");
            // Deslizes e vibrato (passos pequenos) passam na hora.
            for (int i = 0; i < 40; ++i)
            {
                const float m = 69.f + 0.6f * std::sin ((float) i * 0.5f) - (float) i * 0.1f;
                expectWithinAbsoluteError (hzToMidi (g.process (at (m), dt).hz), m, 0.001f);
            }
        }

        beginTest ("Filtro: começo de trecho espera duas análises concordarem"_u);
        {
            PitchGuard g;
            expect (! g.process (at (45.f), dt).voiced, "primeira análise (errada) não passa");
            expect (! g.process (at (57.f), dt).voiced, "não concorda com a anterior");
            const auto r = g.process (at (57.1f), dt);
            expect (r.voiced);
            expectWithinAbsoluteError (hzToMidi (r.hz), 57.1f, 0.01f);
            for (int i = 0; i < 20; ++i) g.process (at (-1), dt); // pausa longa: recomeça
            expect (! g.process (at (60.f), dt).voiced);
        }

        beginTest ("Curva gravada: agulhas viram buraco, notas ficam"_u);
        {
            std::vector<CaptureFrame> f;
            double t = 1.0;
            auto add = [&] (float m, int count) { for (int i = 0; i < count; ++i) { f.push_back ({ t, m, 0.1f }); t += dt; } };
            add (-1, 5);
            add (40.f, 2);    // começo errado (despenca)
            add (64.f, 40);
            add (51.f, 1);    // agulha no meio
            add (64.f, 40);
            add (52.f, 3);    // fim errado
            add (-1, 30);
            add (70.f, 2);    // ilha solta de 12 ms
            add (-1, 30);
            add (62.f, 3);    // nota curta e solta de verdade (~17 ms) também some
            add (-1, 30);
            add (67.f, 14);   // nota curta (~80 ms) fica
            const auto c = cleanPitchTrace (f);
            int spikes = 0, kept = 0;
            for (size_t i = 0; i < c.size(); ++i)
            {
                if (c[i].midi < 0) continue;
                if (std::abs (c[i].midi - 64.f) > 0.01f && std::abs (c[i].midi - 67.f) > 0.01f) ++spikes;
                if (std::abs (c[i].midi - 64.f) < 0.01f) ++kept;
            }
            expectEquals (spikes, 0);
            expectEquals (kept, 80);
            int k67 = 0; for (auto& x : c) if (std::abs (x.midi - 67.f) < 0.01f) ++k67;
            expectEquals (k67, 14);
            // A divisão em notas não ganha notas falsas nas pontas.
            const auto notes = PitchEditor::segment (c);
            expectEquals ((int) notes.size(), 2);
            if (! notes.empty()) expectWithinAbsoluteError (notes[0].detected, 64.f, 0.01f);
        }

        // Duas notas detectadas e uma lacuna entre elas com voz instável (o detector não fez nota).
        std::vector<PitchNote> ns (2);
        ns[0].start = 1.0; ns[0].end = 1.5; ns[0].detected = ns[0].target = 60;
        ns[1].start = 2.5; ns[1].end = 3.0; ns[1].detected = ns[1].target = 64;
        std::vector<CaptureFrame> tr;
        for (double t = 1.0; t < 3.0; t += 0.006)
        {
            float m = -1;
            if (t < 1.5) m = 60.f;
            else if (t >= 1.8 && t < 2.2) m = 61.4f + 0.8f * (float) std::sin (t * 40.0); // instável
            else if (t >= 2.5) m = 64.f;
            tr.push_back ({ t, m, 0.1f });
        }

        beginTest ("Piano-roll: nome das notas com sustenido e bemol"_u);
        {
            expectEquals (PitchEditor::noteLabel (60.f), "Dó4"_u);
            expectEquals (PitchEditor::noteLabel (67.f), juce::String ("Sol4"));
            expectEquals (PitchEditor::noteLabel (66.f), "Fá#4 / Sol♭4"_u);
            expectEquals (PitchEditor::noteLabel (66.f, false), "Fá#4"_u);
            expectEquals (PitchEditor::noteLabel (64.4f), juce::String ("Mi4"));   // arredonda para o semitom
            expectEquals (PitchEditor::noteLabel (70.6f), "Si4"_u);
            expectEquals (PitchEditor::noteLabel (59.f), juce::String ("Si3"));
            expectEquals (PitchEditor::noteLabel (61.f), "Dó#4 / Ré♭4"_u);
            expectEquals (PitchEditor::noteLabel (45.f), "Lá2"_u);
            expectEquals (PitchEditor::centsLabel (64.f), juce::String());
            expectEquals (PitchEditor::centsLabel (64.12f), juce::String ("+12c"));
            expectEquals (PitchEditor::centsLabel (63.7f), juce::String ("-30c"));
        }

        beginTest ("Forçar nota: ocupa o trecho cantado da lacuna"_u);
        {
            const auto n = PitchEditor::makeForcedNote (ns, tr, 2.0, 62.3f);
            expect (n.has_value());
            if (n)
            {
                expect (n->forced && n->enabled);
                expectWithinAbsoluteError (n->target, 62.f, 1e-6f);
                expectWithinAbsoluteError (n->start, 1.8, 0.02);
                expectWithinAbsoluteError (n->end, 2.2, 0.02);
                expectWithinAbsoluteError (n->detected, 61.4f, 0.5f);
            }
            // Em cima de uma nota existente não cria.
            expect (! PitchEditor::makeForcedNote (ns, tr, 1.2, 62.f).has_value());
            // Sem curva gravada (projeto reaberto): nota de 0,25 s centrada no clique.
            const auto e = PitchEditor::makeForcedNote (ns, {}, 2.0, 66.f);
            expect (e.has_value());
            if (e) { expectWithinAbsoluteError (e->end - e->start, 0.25, 1e-6); expectWithinAbsoluteError (e->detected, 66.f, 1e-6f); }
            // Encostada numa vizinha: não invade.
            const auto c = PitchEditor::makeForcedNote (ns, {}, 1.55, 66.f);
            expect (c.has_value());
            if (c) expectGreaterOrEqual (c->start, 1.5);
        }

        beginTest ("Arrastar a borda respeita as vizinhas"_u);
        {
            auto v = ns;
            PitchEditor::resizeNote (v, 1, true, 1.2);  // tenta passar por cima da nota 0
            expectWithinAbsoluteError (v[1].start, 1.5, 1e-9);
            PitchEditor::resizeNote (v, 0, false, 0.5); // fim antes do começo: fica com o mínimo
            expectWithinAbsoluteError (v[0].end, 1.04, 1e-9);
            PitchEditor::resizeNote (v, 1, false, 3.4);
            expectWithinAbsoluteError (v[1].end, 3.4, 1e-9);
        }

        beginTest ("Editor: nota forçada entra no histórico, é salva e Delete apaga"_u);
        {
            MilionProcessor p;
            milion::ui::PitchEditor ed (p);
            { const juce::SpinLock::ScopedLockType sl (p.notes.lock); p.notes.notes = ns; }
            const int idx = ed.addForcedNote (2.0, 62.f);
            expectEquals (idx, 1);
            expectEquals (ed.numSelected(), 1);
            {
                const juce::SpinLock::ScopedLockType sl (p.notes.lock);
                expectEquals ((int) p.notes.notes.size(), 3);
                expect (p.notes.notes[1].forced);
                expect (p.notes.notes[0].start < p.notes.notes[1].start && p.notes.notes[1].start < p.notes.notes[2].start);
            }
            juce::MemoryBlock mb; p.getStateInformation (mb);
            MilionProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
            {
                const juce::SpinLock::ScopedLockType sl (q.notes.lock);
                expectEquals ((int) q.notes.notes.size(), 3);
                expect (q.notes.notes[1].forced && ! q.notes.notes[0].forced);
            }
            expect (ed.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey)));
            { const juce::SpinLock::ScopedLockType sl (p.notes.lock); expectEquals ((int) p.notes.notes.size(), 2); }
            expect (ed.undo());
            { const juce::SpinLock::ScopedLockType sl (p.notes.lock); expectEquals ((int) p.notes.notes.size(), 3); }
            expect (ed.undo());
            { const juce::SpinLock::ScopedLockType sl (p.notes.lock); expectEquals ((int) p.notes.notes.size(), 2); }
        }

        beginTest ("Nota forçada afina o som no trecho"_u);
        {
            const auto in = voiceLike (3.0, 220.f); // Lá3 = 57
            std::vector<CaptureFrame> line;
            for (double t = 0.1; t < 2.9; t += 0.006) line.push_back ({ t, 57.f, 0.1f });
            const auto forced = PitchEditor::makeForcedNote ({}, line, 1.5, 60.f);
            expect (forced.has_value());
            auto run = [&] (bool withNote)
            {
                PitchEngine e; NoteStore store;
                if (withNote && forced) store.notes.push_back (*forced);
                e.notes = &store;
                e.prepare (kSr);
                e.settings.manual = true; e.settings.speedMs = 20;
                juce::AudioBuffer<float> out (1, in.getNumSamples());
                out.copyFrom (0, 0, in, 0, 0, in.getNumSamples());
                const int lat = e.getLatency();
                for (int pos = 0; pos < out.getNumSamples(); pos += 512)
                {
                    const int n = std::min (512, out.getNumSamples() - pos);
                    e.setHostTime ((double) (pos - lat) / kSr, true);
                    e.process (out.getWritePointer (0) + pos, n);
                }
                return measuredMidi (out);
            };
            const float plain = run (false), tuned = run (true);
            logMessage ("sem nota " + juce::String (plain, 2) + " / com nota forçada " + juce::String (tuned, 2));
            expectWithinAbsoluteError (plain, 57.f, 0.1f);
            expectWithinAbsoluteError (tuned, 60.f, 0.1f);
        }
    }
};

class VisualEqTests : public juce::UnitTest
{
public:
    VisualEqTests() : juce::UnitTest ("EQ visual e analisador", "Milion") {}
    void runTest() override
    {
        using namespace milion;
        beginTest ("Banda em sino sobe só onde deve"_u);
        {
            MilionProcessor p; allOff (p);
            setBand (p, 2, VeqBell, 1000.f, 6.f, 1.f);
            const float at1k = measuredGainDb (p, 1000.f), at100 = measuredGainDb (p, 100.f), at10k = measuredGainDb (p, 10000.f);
            logMessage ("1 kHz " + juce::String (at1k, 2) + " dB, 100 Hz " + juce::String (at100, 2) + " dB, 10 kHz " + juce::String (at10k, 2) + " dB");
            expectWithinAbsoluteError (at1k, 6.f, 0.3f);
            expectWithinAbsoluteError (at100, 0.f, 0.5f);
            expectWithinAbsoluteError (at10k, 0.f, 0.5f);
        }
        beginTest ("Corta graves e prateleira aguda"_u);
        {
            MilionProcessor p; allOff (p);
            setBand (p, 0, VeqLowCut, 200.f, 0.f, 0.71f);
            setBand (p, 5, VeqHighShelf, 8000.f, -9.f, 0.71f);
            const float lo = measuredGainDb (p, 50.f), hi = measuredGainDb (p, 16000.f), mid = measuredGainDb (p, 1500.f);
            logMessage ("50 Hz " + juce::String (lo, 1) + " dB, 1,5 kHz " + juce::String (mid, 1) + " dB, 16 kHz " + juce::String (hi, 1) + " dB");
            expectLessThan (lo, -20.f);
            expectWithinAbsoluteError (hi, -9.f, 1.0f);
            expectWithinAbsoluteError (mid, 0.f, 0.6f);
        }
        beginTest ("Desligar o EQ visual volta ao som original"_u);
        {
            MilionProcessor p; allOff (p);
            setBand (p, 3, VeqBell, 2000.f, 9.f, 2.f);
            setParam (p, "veqOn", 0);
            const auto in = voiceLike (2.0);
            expectLessThan (residualDb (in, render (p, in)), -80.f);
        }
        beginTest ("O gráfico mostra o que o áudio faz (EQ visual + blocos da aba Mix)"_u);
        {
            MilionProcessor p; allOff (p);
            p.setPlayConfigDetails (2, 2, kSr, kBlock); p.prepareToPlay (kSr, kBlock);
            setParam (p, "toneOn", 1); setParam (p, "presGain", 5.f); setParam (p, "airGain", 0.f); setParam (p, "warmthGain", -3.f);
            setParam (p, "eqcOn", 1); setParam (p, "mudGain", -4.f); setParam (p, "nasalGain", 2.f);
            setBand (p, 1, VeqNotch, 6000.f, 0.f, 4.f);
            ui::EqGraph graph (p);
            for (float hz : { 80.f, 250.f, 1000.f, 3000.f, 5000.f, 12000.f })
            {
                const float drawn = (float) graph.totalResponseDb (hz), heard = measuredGainDb (p, hz);
                logMessage (juce::String (hz) + " Hz: gráfico "_u + juce::String (drawn, 2) + " dB, áudio "_u + juce::String (heard, 2) + " dB");
                expectWithinAbsoluteError (heard, drawn, 0.35f);
            }
        }
        beginTest ("Arrastar um ponto muda os parâmetros certos"_u);
        {
            MilionProcessor p;
            ui::EqGraph graph (p);
            const int pres = graph.nodeIndex ("Presença"_u), band = graph.nodeIndex ("Banda 4");
            expectGreaterOrEqual (pres, 0); expectGreaterOrEqual (band, 0);
            graph.moveNode (pres, 2500.f, 4.5f);
            expectWithinAbsoluteError (p.apvts.getRawParameterValue ("presFreq")->load(), 2500.f, 1.f);
            expectWithinAbsoluteError (p.apvts.getRawParameterValue ("presGain")->load(), 4.5f, 0.06f);
            graph.moveNode (band, 700.f, 30.f); // passa do limite: fica no máximo
            expectWithinAbsoluteError (p.apvts.getRawParameterValue (veqId (3, VeqField::Freq))->load(), 700.f, 1.f);
            expectWithinAbsoluteError (p.apvts.getRawParameterValue (veqId (3, VeqField::Gain))->load(), 18.f, 0.01f);
            const int hp = graph.nodeIndex ("Corte de graves");
            const float gainBefore = p.apvts.getRawParameterValue ("mudGain")->load();
            graph.moveNode (hp, 120.f, -10.f);
            expectWithinAbsoluteError (p.apvts.getRawParameterValue ("hpfFreq")->load(), 120.f, 1.f);
            expectEquals (p.apvts.getRawParameterValue ("mudGain")->load(), gainBefore);
        }
        beginTest ("Mudar o ganho no meio do som não estala"_u);
        {
            MilionProcessor p; allOff (p);
            setBand (p, 2, VeqBell, 1000.f, 0.f, 1.f);
            p.setPlayConfigDetails (2, 2, kSr, kBlock); p.prepareToPlay (kSr, kBlock);
            const auto in = sine (1.0, 1000.f, 0.2f);
            juce::AudioBuffer<float> blk (2, kBlock);
            juce::MidiBuffer m;
            float maxStep = 0, prev = 0;
            for (int pos = 0; pos + kBlock <= in.getNumSamples(); pos += kBlock)
            {
                if (pos == 20 * kBlock) setParam (p, veqId (2, VeqField::Gain), 12.f); // salto de 12 dB de uma vez
                for (int c = 0; c < 2; ++c) blk.copyFrom (c, 0, in, c, pos, kBlock);
                p.processBlock (blk, m);
                for (int i = 0; i < kBlock; ++i) { const float y = blk.getSample (0, i); if (pos > 4 * kBlock) maxStep = std::max (maxStep, std::abs (y - prev)); prev = y; }
            }
            // Senoide de 1 kHz com +12 dB: a maior diferença entre amostras é ~0,8 * 2π * 1000/44100 ≈ 0,11.
            const float steady = 0.2f * dsp::dbToGain (12.f) * 2.f * juce::MathConstants<float>::pi * 1000.f / (float) kSr;
            logMessage ("maior passo " + juce::String (maxStep, 4) + " (regime: " + juce::String (steady, 4) + ")");
            expectLessThan (maxStep, steady * 1.15f);
        }
        beginTest ("Analisador acha a frequência e o nível de uma senoide"_u);
        {
            dsp::SpectrumAnalyzer an;
            const auto s = sine (0.2, 1000.f, 0.5f);
            std::vector<float> out (240);
            an.analyse (s.getReadPointer (0), kSr, 20.f, 20000.f, out);
            const auto it = std::max_element (out.begin(), out.end());
            const float peakHz = 20.f * std::pow (1000.f, (float) (it - out.begin()) / 239.f);
            logMessage ("pico em " + juce::String (peakHz, 0) + " Hz com " + juce::String (*it, 1) + " dB");
            expectWithinAbsoluteError (peakHz, 1000.f, 60.f);
            expectWithinAbsoluteError (*it, -6.f, 1.5f);
            expectLessThan (out[(size_t) std::lround (239.f * std::log (100.f / 20.f) / std::log (1000.f))], -50.f);
        }
        beginTest ("O analisador só ouve quando a aba EQ pede"_u);
        {
            MilionProcessor p; allOff (p);
            render (p, sine (0.1, 440.f));
            expectEquals ((int) p.tapAfterEq.samplesWritten(), 0);
            p.analyzerWanted.store (true);
            render (p, sine (0.1, 440.f));
            expectGreaterThan ((int) p.tapAfterEq.samplesWritten(), 4000);
            expectEquals ((int) p.tapBeforeEq.samplesWritten(), (int) p.tapAfterEq.samplesWritten());
        }
        beginTest ("Bandas e modo do analisador sobrevivem a salvar e reabrir"_u);
        {
            MilionProcessor a;
            setBand (a, 4, VeqHighCut, 9000.f, 0.f, 0.9f);
            ui::EqGraph ga (a);
            ga.setAnalyzerMode (ui::EqGraph::AnalyzerAfter);
            juce::MemoryBlock mb; a.getStateInformation (mb);
            MilionProcessor b; b.setStateInformation (mb.getData(), (int) mb.getSize());
            expectEquals ((int) b.apvts.getRawParameterValue (veqId (4, VeqField::Type))->load(), (int) VeqHighCut);
            expectWithinAbsoluteError (b.apvts.getRawParameterValue (veqId (4, VeqField::Freq))->load(), 9000.f, 1.f);
            ui::EqGraph gb (b);
            expectEquals (gb.analyzerMode(), (int) ui::EqGraph::AnalyzerAfter);
        }
    }
};

// =================================================================================================
class OneKnobTests : public juce::UnitTest
{
public:
    OneKnobTests() : juce::UnitTest ("Modo um botão (macros)"_u, "Milion") {}

    static float bandDb (const juce::AudioBuffer<float>& b, bool high, float hz, int len, double q = 1.0)
    {
        juce::AudioBuffer<float> x (b);
        milion::dsp::StereoBiquad f;
        f.set (high ? milion::dsp::BiquadCoeffs::highPass (kSr, hz, 0.707) : milion::dsp::BiquadCoeffs::bandPass (kSr, hz, q));
        f.process (x.getArrayOfWritePointers(), 2, x.getNumSamples());
        return rmsDb (x, 4096, len - 4096);
    }
    // Desvio-padrão do nível em janelas de 50 ms: quanto menor, mais constante.
    static float levelSpreadDb (const juce::AudioBuffer<float>& b, int len)
    {
        const int w = (int) (0.05 * kSr);
        std::vector<float> v;
        for (int s = 8192; s + w <= len; s += w) v.push_back (rmsDb (b, s, w));
        float mean = 0; for (auto x : v) mean += x; mean /= (float) v.size();
        float var = 0; for (auto x : v) var += (x - mean) * (x - mean);
        return std::sqrt (var / (float) v.size());
    }

    void runTest() override
    {
        const auto in = voiceLike (3.0);
        const int len = in.getNumSamples();

        beginTest ("Macros no zero não mudam nada"_u);
        {
            milion::dsp::Macros m;
            expectEquals (m.presGainDb (2.f), 2.f);
            expectEquals (m.airGainDb (-3.f), -3.f);
            expectEquals (m.dsThreshDb (-12.f), -12.f);
            const auto c = m.comp (false, -22.f, 4.f);
            expect (! c.on); expectEquals (c.ratio, 4.f);
            expect (! m.grit (false, 0.35f, 0.3f).on);
            const auto r = m.reverb (true, 0.13f, 1.2f);
            expectEquals (r.mix01, 0.13f); expectEquals (r.decayS, 1.2f);

            // E no plugin, com um preset completo, a saída é idêntica com e sem passar pelas macros.
            MilionProcessor a; a.setCurrentProgram (2);
            MilionProcessor b; b.setCurrentProgram (2);
            setParam (b, "macroSpace", 40); setParam (b, "macroSpace", 0);
            expectLessThan (residualDb (render (a, in), render (b, in)), -100.f);
        }

        beginTest ("Presença e Brilho mexem nas faixas certas"_u);
        {
            // Ruído branco: tem energia em todas as faixas.
            juce::AudioBuffer<float> noise (2, len);
            juce::Random rnd (5);
            for (int i = 0; i < len; ++i) { const float v = 0.05f * (rnd.nextFloat() * 2 - 1); noise.setSample (0, i, v); noise.setSample (1, i, v); }
            MilionProcessor ref; allOff (ref);
            const auto base = render (ref, noise);
            MilionProcessor p; allOff (p); setParam (p, "macroPresence", 100);
            const float d = bandDb (render (p, noise), false, 3000, len) - bandDb (base, false, 3000, len);
            logMessage ("presença +100: "_u + juce::String (d, 1) + " dB em 3 kHz");
            expectGreaterThan (d, 3.f);
            MilionProcessor q; allOff (q); setParam (q, "macroBright", -100);
            const float e = bandDb (render (q, noise), true, 10000, len) - bandDb (base, true, 10000, len);
            logMessage ("brilho -100: "_u + juce::String (e, 1) + " dB acima de 10 kHz");
            expectLessThan (e, -3.f);
        }

        beginTest ("Espaço liga o reverb e deixa cauda"_u);
        {
            MilionProcessor ref; allOff (ref);
            MilionProcessor p; allOff (p); setParam (p, "macroSpace", 100);
            const int t0 = len + (int) (0.1 * kSr), tl = (int) (0.5 * kSr);
            const float dry = rmsDb (render (ref, in), t0, tl), wet = rmsDb (render (p, in), t0, tl);
            logMessage ("cauda: "_u + juce::String (dry, 1) + " -> " + juce::String (wet, 1) + " dB");
            expectGreaterThan (wet, dry + 30.f);
            expectGreaterThan (wet, -70.f);
        }

        beginTest ("Controle deixa o nível mais constante"_u);
        {
            MilionProcessor ref; allOff (ref);
            MilionProcessor p; allOff (p); setParam (p, "macroControl", 100);
            const float a = levelSpreadDb (render (ref, in), len), b = levelSpreadDb (render (p, in), len);
            logMessage ("variação do nível: "_u + juce::String (a, 2) + " -> " + juce::String (b, 2) + " dB");
            expectLessThan (b, a * 0.8f);
        }

        beginTest ("Rouquidão liga a textura"_u);
        {
            MilionProcessor ref; allOff (ref);
            MilionProcessor p; allOff (p); setParam (p, "macroRasp", 100);
            const float r = residualDb (render (ref, in), render (p, in));
            logMessage ("diferença: "_u + juce::String (r, 1) + " dB");
            expectGreaterThan (r, -40.f);
        }

        beginTest ("Macros no máximo e no mínimo não estouram"_u);
        for (float v : { -100.f, 100.f })
        {
            MilionProcessor p; p.setCurrentProgram (0);
            for (auto pid : { "macroPresence", "macroRasp", "macroSpace", "macroBright", "macroControl" }) setParam (p, pid, v);
            const auto out = render (p, in);
            expect (allFinite (out));
            expectLessOrEqual (out.getMagnitude (0, out.getNumSamples()), 1.0f);
        }

        beginTest ("Num preset de verdade, cada macro muda o som de forma clara"_u);
        {
            // Equilíbrio tonal: faixa medida menos os médios (700 Hz), para não depender do volume geral.
            auto tilt = [&] (const juce::AudioBuffer<float>& b, bool high, float hz) { return bandDb (b, high, hz, len, 4.0) - bandDb (b, false, 700, len, 4.0); };
            // Voz + ruído (para ter energia nos agudos) com 0,5 s de silêncio no meio para ouvir a cauda.
            auto sig = voiceLike (3.0);
            juce::Random rnd (9);
            const int g0 = (int) (1.5 * kSr), g1 = (int) (2.0 * kSr);
            for (int i = 0; i < len; ++i)
            {
                const float v = (i >= g0 && i < g1) ? 0.f : sig.getSample (0, i) + 0.02f * (rnd.nextFloat() * 2 - 1);
                sig.setSample (0, i, v); sig.setSample (1, i, v);
            }
            const auto& list = milion::factoryPresets();
            int idx = 0;
            for (int k = 0; k < (int) list.size(); ++k) if (list[(size_t) k].name == "Rouco Presente") { idx = k; break; }
            auto run = [&] (const char* pid, float v)
            {
                MilionProcessor p; p.setCurrentProgram (idx);
                if (pid != nullptr) setParam (p, pid, v);
                return render (p, sig);
            };
            const auto base = run (nullptr, 0);
            const int gapStart = g0 + (int) (0.1 * kSr), gapLen = (int) (0.35 * kSr);
            struct Check { const char* pid; float v; std::function<float (const juce::AudioBuffer<float>&)> measure; float minDelta; const char* what; };
            const Check checks[] = {
                { "macroPresence",  100, [&] (auto& b) { return tilt (b, false, 3200); },  3.f, "3 kHz" },
                { "macroPresence", -100, [&] (auto& b) { return -tilt (b, false, 3200); }, 3.f, "3 kHz (negativo)" },
                { "macroBright",    100, [&] (auto& b) { return tilt (b, true, 5000); },   4.f, "acima de 5 kHz" },
                { "macroBright",   -100, [&] (auto& b) { return -tilt (b, true, 5000); },  4.f, "acima de 5 kHz (negativo)" },
                { "macroSpace",     100, [&] (auto& b) { return rmsDb (b, gapStart, gapLen); },  6.f, "cauda no silêncio" },
                { "macroControl",   100, [&] (auto& b) { return -levelSpreadDb (b, g0); },       0.8f, "variação do nível (menor)" },
            };
            for (auto& c : checks)
            {
                const float d = c.measure (run (c.pid, c.v)) - c.measure (base);
                logMessage (juce::String (c.pid) + " " + juce::String (c.v) + ": "_u + juce::String (d, 1) + " dB em " + juce::String::fromUTF8 (c.what));
                expectGreaterThan (d, c.minDelta, juce::String (c.pid) + " " + juce::String (c.v));
            }
            const float r = residualDb (base, run ("macroRasp", 100));
            logMessage ("macroRasp 100: diferença "_u + juce::String (r, 1) + " dB");
            expectGreaterThan (r, -22.f);
        }

        beginTest ("Controle num preset com rider deixa a voz mais constante, sem bombear"_u);
        {
            auto sig = voiceLike (3.0);
            const int g0 = (int) (1.5 * kSr);
            const auto& list = milion::factoryPresets();
            int idx = -1;
            for (int k = 0; k < (int) list.size(); ++k) if (list[(size_t) k].name == "Sertanejo Atual") { idx = k; break; }
            expect (idx >= 0);
            auto spread = [&] (float ctl)
            {
                MilionProcessor p; p.setCurrentProgram (juce::jmax (0, idx));
                expect (p.apvts.getRawParameterValue ("riderOn")->load() > 0.5f);
                setParam (p, "macroControl", ctl);
                return levelSpreadDb (render (p, sig), g0);
            };
            float prev = spread (0);
            const float s0 = prev;
            for (float c : { 25.f, 50.f, 75.f, 100.f })
            {
                const float s = spread (c);
                logMessage ("Controle " + juce::String (c) + ": " + juce::String (s, 2) + " dB");
                expectLessOrEqual (s, prev + 0.1f, "subir o Controle não deve deixar o nível mais irregular");
                prev = s;
            }
            expectLessThan (prev, s0, "Controle no máximo deve nivelar mais que no zero");
        }

        beginTest ("Trocar de preset zera as macros e salvar guarda elas"_u);
        {
            MilionProcessor p;
            setParam (p, "macroSpace", 60); setParam (p, "macroBright", -30);
            juce::MemoryBlock mb; p.getStateInformation (mb);
            MilionProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
            expectWithinAbsoluteError (q.apvts.getRawParameterValue ("macroSpace")->load(), 60.f, 0.01f);
            expectWithinAbsoluteError (q.apvts.getRawParameterValue ("macroBright")->load(), -30.f, 0.01f);
            p.setCurrentProgram (1);
            expectEquals (p.apvts.getRawParameterValue ("macroSpace")->load(), 0.f);
            expectEquals (p.apvts.getRawParameterValue ("macroBright")->load(), 0.f);
        }
    }
};

class HarmonyTests : public juce::UnitTest
{
public:
    HarmonyTests() : juce::UnitTest ("Harmonias", "Milion") {}

    // Passa um sinal pelo motor de afinação e devolve as 3 vozes extras (uma por canal).
    juce::AudioBuffer<float> voices (milion::dsp::PitchEngine& e, const juce::AudioBuffer<float>& in)
    {
        const int n = in.getNumSamples(), lat = e.getLatency();
        juce::AudioBuffer<float> out (3, n), hv (3, kBlock);
        std::vector<float> x ((size_t) kBlock);
        for (int pos = 0; pos < n + lat; pos += kBlock)
        {
            const int k = std::min (kBlock, n + lat - pos);
            for (int i = 0; i < k; ++i) x[(size_t) i] = pos + i < n ? in.getSample (0, pos + i) : 0.f;
            e.setHostTime (std::nullopt, false);
            e.process (x.data(), k, hv.getArrayOfWritePointers());
            for (int c = 0; c < 3; ++c)
                for (int i = 0; i < k; ++i)
                    if (pos + i - lat >= 0 && pos + i - lat < n) out.setSample (c, pos + i - lat, hv.getSample (c, i));
        }
        return out;
    }
    static juce::AudioBuffer<float> channel (const juce::AudioBuffer<float>& b, int c)
    {
        juce::AudioBuffer<float> r (2, b.getNumSamples());
        r.copyFrom (0, 0, b, c, 0, b.getNumSamples()); r.copyFrom (1, 0, b, c, 0, b.getNumSamples());
        return r;
    }

    void runTest() override
    {
        using namespace milion::dsp;
        const int major = milion::scales()[1].mask, minor = milion::scales()[2].mask;

        beginTest ("Intervalos diatônicos no tom"_u);
        expectEquals (harmonyTarget (64, (int) HarmonyInterval::ThirdUp, 0, major), 67);   // Mi -> Sol em Dó maior
        expectEquals (harmonyTarget (64, (int) HarmonyInterval::FifthUp, 0, major), 71);   // Mi -> Si
        expectEquals (harmonyTarget (64, (int) HarmonyInterval::ThirdDown, 0, major), 60); // Mi -> Dó
        expectEquals (harmonyTarget (64, (int) HarmonyInterval::OctaveDown, 0, major), 52);
        expectEquals (harmonyTarget (60, (int) HarmonyInterval::ThirdUp, 0, major), 64);   // Dó -> Mi (3ª maior)
        expectEquals (harmonyTarget (62, (int) HarmonyInterval::ThirdUp, 0, major), 65);   // Ré -> Fá (3ª menor)
        expectEquals (harmonyTarget (57, (int) HarmonyInterval::ThirdUp, 4, minor), 60);   // Lá -> Dó em Mi menor
        expectEquals (harmonyTarget (57, (int) HarmonyInterval::SixthDown, 4, minor), 48); // Lá -> Dó abaixo
        expectEquals (harmonyTarget (60, (int) HarmonyInterval::ThirdUp, 0, 0xFFF), 64);   // cromática usa a maior do tom

        auto engine = [&] (PitchEngine& e, NoteStore& ns)
        {
            e.prepare (kSr); e.notes = &ns;
            e.settings.amount = 0; e.settings.transpose = 0; // voz principal intacta
            e.harmony.enabled = true; e.harmony.key = 4; e.harmony.scaleMask = minor;
            for (auto& v : e.harmony.voices) { v.on = true; v.humanize = 0; v.formantSemis = 0; }
            e.harmony.voices[0].interval = (int) HarmonyInterval::ThirdUp;
            e.harmony.voices[1].interval = (int) HarmonyInterval::FifthUp;
            e.harmony.voices[2].interval = (int) HarmonyInterval::OctaveDown;
        };
        const auto in = voiceLike (4.0, 220.f, 0.f, 5); // Lá3 (57)

        beginTest ("Cada voz sai na nota da escala (Lá em Mi menor: Dó, Mi e Lá abaixo)"_u);
        {
            PitchEngine e; NoteStore ns; engine (e, ns);
            const auto hv = voices (e, in);
            const float m0 = measuredMidi (channel (hv, 0)), m1 = measuredMidi (channel (hv, 1)), m2 = measuredMidi (channel (hv, 2));
            logMessage ("vozes: " + juce::String (m0, 2) + " / " + juce::String (m1, 2) + " / " + juce::String (m2, 2) + " (alvos 60, 64, 45)");
            expectWithinAbsoluteError (m0, 60.f, 0.1f);
            expectWithinAbsoluteError (m1, 64.f, 0.1f);
            expectWithinAbsoluteError (m2, 45.f, 0.1f);
            expectGreaterThan (rmsDb (channel (hv, 0)), rmsDb (in) - 6.f, "a voz extra está baixa demais");
        }

        beginTest ("Modo MIDI: a nota segurada vira a voz; vozes sem nota ficam mudas");
        {
            PitchEngine e; NoteStore ns; engine (e, ns);
            e.harmony.midi = true;
            e.noteOn (62); // Ré4
            const auto hv = voices (e, in);
            const float m0 = measuredMidi (channel (hv, 0));
            logMessage ("voz MIDI: " + juce::String (m0, 2) + " (alvo 62)");
            expectWithinAbsoluteError (m0, 62.f, 0.1f);
            expectLessThan (rmsDb (channel (hv, 1)), -80.f, "a voz sem nota MIDI deveria ficar muda");
        }

        beginTest ("No plugin: harmonias somam ao som sem mudar a latência"_u);
        {
            MilionProcessor off; allOff (off);
            const auto dryOut = render (off, in);
            const int latOff = off.getLatencySamples();
            MilionProcessor p; allOff (p);
            setParam (p, "harmOn", 1); setParam (p, "pitchKey", 4); setParam (p, "pitchScale", 2);
            const auto out = render (p, in);
            expectEquals (p.getLatencySamples(), latOff);
            expect (allFinite (out));
            const float added = rmsDb (out, 0, in.getNumSamples()) - rmsDb (dryOut, 0, in.getNumSamples());
            logMessage ("harmonias somaram " + juce::String (added, 1) + " dB");
            expectGreaterThan (added, 0.4f);
            // A voz principal continua alinhada: o resíduo em relação à entrada é só o das harmonias.
            float l = 0, r = 0;
            for (int i = 0; i < in.getNumSamples(); ++i) { l += std::abs (out.getSample (0, i)); r += std::abs (out.getSample (1, i)); }
            expectGreaterThan (std::abs (l - r) / (l + r), 0.01f, "o pan das vozes deveria abrir o estéreo");

            MilionProcessor g; g.switchSource (1); allOff (g);
            const auto gOff = render (g, in);
            setParam (g, "harmOn", 1);
            const float rg = residualDb (gOff, render (g, in));
            expectLessThan (rg, -80.f, "no modo Violão as harmonias não devem soar"_u);
        }

        beginTest ("Ouvir só as harmonias tira a voz principal; Solo toca uma voz só"_u);
        {
            using milion::dsp::HarmonyListen;
            auto setup = [] (MilionProcessor& p)
            {
                allOff (p);
                setParam (p, "harmOn", 1); setParam (p, "pitchKey", 4); setParam (p, "pitchScale", 2);
                setParam (p, "hv3On", 1);
            };
            const int len = in.getNumSamples();
            MilionProcessor full; setup (full);
            const auto mixOut = render (full, in);
            MilionProcessor only; setup (only); only.setHarmonyListen (HarmonyListen::OnlyHarmonies);
            const auto onlyOut = render (only, in);
            expect (allFinite (onlyOut));
            // Sem a voz principal, o que sobra é exatamente a mistura menos a entrada.
            juce::AudioBuffer<float> diff (2, len);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < len; ++i) diff.setSample (c, i, mixOut.getSample (c, i) - in.getSample (c, i));
            expectLessThan (residualDb (onlyOut, diff), -60.f, "só as harmonias deveria ser a mistura sem a voz principal"_u);
            expectGreaterThan (rmsDb (onlyOut, 0, len), rmsDb (in, 0, len) - 20.f, "as harmonias deveriam continuar soando");

            // Solo de cada voz: só ela (mesmo volume e pan), e as três juntas somam o "só harmonias".
            juce::AudioBuffer<float> sum (2, len); sum.clear();
            for (int k = 0; k < 3; ++k)
            {
                MilionProcessor s; setup (s);
                s.setHarmonyListen ((HarmonyListen) ((int) HarmonyListen::Solo2 + k));
                const auto o = render (s, in);
                expectGreaterThan (rmsDb (o, 0, len), rmsDb (in, 0, len) - 25.f, "a voz em solo deveria soar");
                for (int c = 0; c < 2; ++c) sum.addFrom (c, 0, o, c, 0, len);
            }
            expectLessThan (residualDb (sum, onlyOut), -50.f, "os três solos somados deveriam dar o mesmo que só as harmonias"_u);

            // Com as harmonias desligadas, o modo de escuta não cala a voz.
            MilionProcessor offH; allOff (offH); offH.setHarmonyListen (HarmonyListen::OnlyHarmonies);
            expectLessThan (residualDb (render (offH, in), in), -80.f, "sem harmonias a voz deveria passar inteira");
            expect (! offH.isHarmonyListenActive());
            expect (only.isHarmonyListenActive());

            // Não vai para o projeto: ao reabrir, volta ao som normal.
            juce::MemoryBlock mb; only.getStateInformation (mb);
            MilionProcessor reopened; reopened.setStateInformation (mb.getData(), (int) mb.getSize());
            expect (reopened.getHarmonyListen() == HarmonyListen::Normal);
        }
    }
};

// =================================================================================================
// Trechos com/sem harmonia ao longo da música (linha do tempo da aba Harmonias).
class HarmonySectionTests : public juce::UnitTest
{
public:
    HarmonySectionTests() : juce::UnitTest ("Trechos das harmonias", "Milion") {}

    // DAW de mentira: 120 BPM, 4/4, a posição anda com o áudio.
    struct FakeHead : juce::AudioPlayHead
    {
        double ppq = 0, bpm = 120; bool playing = true;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo i;
            i.setBpm (bpm); i.setIsPlaying (playing);
            i.setPpqPosition (ppq); i.setTimeInSeconds (ppq * 60.0 / bpm);
            i.setTimeSignature (TimeSignature { 4, 4 });
            return i;
        }
    };

    static juce::AudioBuffer<float> renderWithHead (MilionProcessor& p, const juce::AudioBuffer<float>& in, FakeHead& head)
    {
        p.setPlayHead (&head);
        p.setPlayConfigDetails (2, 2, kSr, kBlock);
        p.prepareToPlay (kSr, kBlock);
        const int lat = p.getLatencySamples(), n = in.getNumSamples();
        juce::AudioBuffer<float> out (2, n + lat), blk (2, kBlock);
        juce::MidiBuffer m;
        for (int pos = 0; pos < n + lat; pos += kBlock)
        {
            const int k = std::min (kBlock, n + lat - pos);
            blk.setSize (2, k, false, false, true);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < k; ++i) blk.setSample (c, i, pos + i < n ? in.getSample (c, pos + i) : 0.f);
            head.ppq = (double) pos / kSr * head.bpm / 60.0;
            p.processBlock (blk, m);
            for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, blk, c, 0, k);
        }
        p.setPlayHead (nullptr);
        juce::AudioBuffer<float> aligned (2, n);
        for (int c = 0; c < 2; ++c) aligned.copyFrom (c, 0, out, c, lat, n);
        return aligned;
    }

    // Energia (dB) de a - b entre t0 e t1 segundos.
    static float diffDb (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, double t0, double t1)
    {
        double e = 0; int cnt = 0;
        for (int c = 0; c < 2; ++c)
            for (int i = (int) (t0 * kSr); i < (int) (t1 * kSr); ++i) { const double d = a.getSample (c, i) - b.getSample (c, i); e += d * d; ++cnt; }
        return (float) (10.0 * std::log10 (e / std::max (1, cnt) + 1e-20));
    }

    void runTest() override
    {
        using namespace milion::dsp;
        beginTest ("Lista de trechos: ordena, junta e acha o tempo"_u);
        {
            auto v = HarmonySections::normalised ({ { 16, 20 }, { 4, 8 }, { 6, 10 }, { 3, 3 }, { 30, 24 } });
            expectEquals ((int) v.size(), 3);
            expect (v[0] == HarmonySection { 4, 10 });
            expect (v[1] == HarmonySection { 16, 20 });
            expect (v[2] == HarmonySection { 24, 30 }, "início e fim trocados são corrigidos"_u);
            expect (! HarmonySections::contains (v, 3.9));
            expect (HarmonySections::contains (v, 4.0));
            expect (HarmonySections::contains (v, 9.99));
            expect (! HarmonySections::contains (v, 10.0), "o fim do trecho já é sem harmonia"_u);
            expect (HarmonySections::contains (v, 17));

            HarmonySections hs;
            hs.set (1, { { 8, 16 } }); // só a 3ª voz
            std::vector<float> gate (8, -1.f);
            expect (! hs.fill (1, 0, 1, gate.data(), 8), "desligado: não decide nada (faixa toda)"_u);
            hs.setEnabled (true);
            expect (hs.fill (1, 6, 1, gate.data(), 8));
            const float want[] = { 0, 0, 1, 1, 1, 1, 1, 1 };
            for (int i = 0; i < 8; ++i) expectEquals (gate[(size_t) i], want[i]);
            // Cada voz tem a sua linha: a 2ª, sem trechos, fica muda.
            expect (hs.fill (0, 6, 1, gate.data(), 8));
            for (int i = 0; i < 8; ++i) expectEquals (gate[(size_t) i], 0.f);
            expect (hs.get (0).empty() && hs.get (2).empty());
            hs.setAll ({ { 0, 4 } });
            for (int k = 0; k < 3; ++k) expectEquals ((int) hs.get (k).size(), 1);
        }

        beginTest ("Rampa curta na entrada e na saída de um trecho (sem clique)"_u);
        {
            HarmonyMixer mx; mx.prepare (kSr, kBlock);
            for (int k = 0; k < 3; ++k) mx.setVoice (k, k == 0, 0.f, 0.f, 0.f);
            mx.reset();
            std::vector<float> v ((size_t) kBlock, 0.5f), z ((size_t) kBlock, 0.f), l ((size_t) kBlock), r ((size_t) kBlock), gate ((size_t) kBlock, 1.f);
            const float* voices[] = { v.data(), z.data(), z.data() };
            const float* gates[] = { gate.data(), nullptr, nullptr };
            for (int b = 0; b < 8; ++b) { std::fill (l.begin(), l.end(), 0.f); std::fill (r.begin(), r.end(), 0.f); mx.process (voices, l.data(), r.data(), kBlock, gates); }
            expectWithinAbsoluteError (mx.sectionGain (0), 1.f, 1e-6f);
            std::fill (gate.begin(), gate.end(), 0.f);
            float maxStep = 0, prev = l.back();
            for (int b = 0; b < 4; ++b)
            {
                std::fill (l.begin(), l.end(), 0.f); std::fill (r.begin(), r.end(), 0.f);
                mx.process (voices, l.data(), r.data(), kBlock, gates);
                for (float x : l) { maxStep = std::max (maxStep, std::abs (x - prev)); prev = x; }
            }
            expectLessThan (maxStep, 0.01f, "a voz deveria sumir em rampa, não de uma vez"_u);
            expectWithinAbsoluteError (mx.sectionGain (0), 0.f, 1e-6f);
            expectWithinAbsoluteError (mx.sectionGain (1), 1.f, 1e-6f, "as outras vozes não mudam"_u);
            expectLessThan (std::abs (l.back()), 1e-6f);
        }

        const auto in = voiceLike (12.0, 220.f, 0.f, 9);
        beginTest ("No plugin: harmonia só no trecho marcado, tocando"_u);
        {
            FakeHead h0, h1;
            MilionProcessor off; allOff (off); setParam (off, "pitchKey", 9); setParam (off, "pitchScale", 1);
            const auto dryOut = renderWithHead (off, in, h0);
            MilionProcessor p; allOff (p);
            setParam (p, "harmOn", 1); setParam (p, "pitchKey", 9); setParam (p, "pitchScale", 1);
            p.harmonySections.setAll ({ { 8, 16 } }); // compassos 3 e 4: de 4 s a 8 s a 120 BPM
            p.harmonySections.setEnabled (true);
            const auto out = renderWithHead (p, in, h1);
            expect (allFinite (out));
            const float before = diffDb (out, dryOut, 1.0, 3.8), inside = diffDb (out, dryOut, 4.3, 7.7), after = diffDb (out, dryOut, 8.3, 11.5);
            logMessage ("antes " + juce::String (before, 1) + " dB, no trecho " + juce::String (inside, 1) + " dB, depois " + juce::String (after, 1) + " dB");
            expectGreaterThan (inside, -40.f, "no trecho marcado as harmonias deveriam soar");
            expectLessThan (before, inside - 50.f, "antes do trecho: sem harmonia");
            expectLessThan (after, inside - 50.f, "depois do trecho: sem harmonia");

            // Faixa toda (modo desligado): soa antes e depois também.
            MilionProcessor w; allOff (w);
            setParam (w, "harmOn", 1); setParam (w, "pitchKey", 9); setParam (w, "pitchScale", 1);
            w.harmonySections.setAll ({ { 8, 16 } });
            FakeHead h2;
            const auto whole = renderWithHead (w, in, h2);
            expectGreaterThan (diffDb (whole, dryOut, 1.0, 3.8), inside - 10.f);

            // DAW parada: os trechos não valem, as harmonias soam como antes.
            MilionProcessor s; allOff (s);
            setParam (s, "harmOn", 1); setParam (s, "pitchKey", 9); setParam (s, "pitchScale", 1);
            s.harmonySections.setAll ({ { 8, 16 } }); s.harmonySections.setEnabled (true);
            FakeHead h3, h4; h3.playing = false; h4.playing = false;
            MilionProcessor offStopped; allOff (offStopped); setParam (offStopped, "pitchKey", 9); setParam (offStopped, "pitchScale", 1);
            const auto dryStopped = renderWithHead (offStopped, in, h4);
            expectGreaterThan (diffDb (renderWithHead (s, in, h3), dryStopped, 1.0, 3.8), inside - 10.f);

            // Por voz: só a 2ª voz marcada. No trecho soa igual a deixar só a 2ª voz ligada.
            MilionProcessor a; allOff (a);
            setParam (a, "harmOn", 1); setParam (a, "pitchKey", 9); setParam (a, "pitchScale", 1);
            a.harmonySections.set (0, { { 8, 16 } }); a.harmonySections.setEnabled (true);
            FakeHead h5, h6;
            const auto onlySecond = renderWithHead (a, in, h5);
            MilionProcessor b; allOff (b);
            setParam (b, "harmOn", 1); setParam (b, "pitchKey", 9); setParam (b, "pitchScale", 1);
            setParam (b, "hv2On", 0); setParam (b, "hv3On", 0);
            const auto secondVoice = renderWithHead (b, in, h6);
            const float extra = diffDb (secondVoice, dryOut, 4.3, 7.7), mismatch = diffDb (onlySecond, secondVoice, 4.3, 7.7);
            logMessage ("2ª voz "_u + juce::String (extra, 1) + " dB, diferença "_u + juce::String (mismatch, 1) + " dB"_u);
            expectGreaterThan (extra, -45.f);
            expectLessThan (mismatch, extra - 40.f, "no trecho só a 2ª voz deveria soar"_u);
            expectLessThan (diffDb (onlySecond, dryOut, 1.0, 3.8), extra - 50.f, "fora do trecho, nenhuma voz");
        }

        beginTest ("Trechos vão com o projeto, mas não com presets nem modos"_u);
        {
            MilionProcessor p;
            p.harmonySections.set (0, { { 4, 8 }, { 32, 48 } });
            p.harmonySections.set (2, { { 16, 20 } });
            p.harmonySections.setEnabled (true);
            juce::MemoryBlock mb; p.getStateInformation (mb);
            MilionProcessor q;
            q.setStateInformation (mb.getData(), (int) mb.getSize());
            expect (q.harmonySections.isEnabled());
            const auto v = q.harmonySections.get (0);
            expectEquals ((int) v.size(), 2);
            if (v.size() == 2) { expect (v[0] == milion::dsp::HarmonySection { 4, 8 }); expect (v[1] == milion::dsp::HarmonySection { 32, 48 }); }
            expect (q.harmonySections.get (1).empty(), "cada voz volta com a própria linha"_u);
            expect (q.harmonySections.get (2) == std::vector<milion::dsp::HarmonySection> { { 16, 20 } });
            // Trocar de preset não apaga a marcação da música.
            q.setCurrentProgram (std::min (3, q.getNumPrograms() - 1));
            expectEquals ((int) q.harmonySections.get (0).size(), 2);
            // Projeto da primeira versão (uma linha só): a marcação vale para as três vozes.
            {
                juce::MemoryBlock base; MilionProcessor().getStateInformation (base);
                auto xml = juce::AudioProcessor::getXmlFromBinary (base.getData(), (int) base.getSize());
                if (auto* old = xml->getChildByName ("TrechosHarmonia")) xml->removeChildElement (old, true);
                auto* hx = xml->createNewChildElement ("TrechosHarmonia");
                hx->setAttribute ("on", true);
                auto* t = hx->createNewChildElement ("T"); t->setAttribute ("s", 8.0); t->setAttribute ("e", 16.0);
                juce::MemoryBlock legacy; juce::AudioProcessor::copyXmlToBinary (*xml, legacy);
                MilionProcessor o;
                o.setStateInformation (legacy.getData(), (int) legacy.getSize());
                expect (o.harmonySections.isEnabled());
                for (int k = 0; k < 3; ++k)
                    expect (o.harmonySections.get (k) == std::vector<milion::dsp::HarmonySection> { { 8, 16 } }, "linha antiga vale para todas as vozes");
            }
            // Projeto antigo (sem trechos): faixa toda.
            MilionProcessor fresh;
            juce::MemoryBlock mb2; fresh.getStateInformation (mb2);
            q.setStateInformation (mb2.getData(), (int) mb2.getSize());
            expect (! q.harmonySections.isEnabled());
            expect (q.harmonySections.allEmpty());
        }

        beginTest ("Linha do tempo: marcar, esticar, mover e apagar trechos"_u);
        {
            MilionProcessor p;
            MilionEditor ed (p);
            auto& tl = ed.getHarmonySections();
            tl.setView (0, 64);
            expect (tl.getWholeButton().getToggleState(), "começa na faixa toda"_u);
            // Clique simples no compasso 2 da 3ª voz: marca o compasso inteiro só nela e liga "Só nos trechos".
            tl.press (1, 5.0, 0.2); tl.release();
            auto v = p.harmonySections.get (1);
            expectEquals ((int) v.size(), 1);
            if (! v.empty()) expect (v[0] == milion::dsp::HarmonySection { 4, 8 });
            expect (p.harmonySections.get (0).empty() && p.harmonySections.get (2).empty(), "as outras vozes não mudam"_u);
            expect (p.harmonySections.isEnabled());
            expect (tl.getPartsButton().getToggleState());
            // Arrastar com Shift: encaixa no tempo.
            tl.press (1, 9.0, 0.2, milion::ui::HarmonySectionsView::Snap::Beat); tl.dragTo (11.5); tl.release();
            v = p.harmonySections.get (1);
            expectEquals ((int) v.size(), 2);
            if (v.size() == 2) expect (v[1] == milion::dsp::HarmonySection { 9, 12 });
            // Esticar pela borda.
            tl.press (1, 12.05, 0.2, milion::ui::HarmonySectionsView::Snap::Beat); tl.dragTo (14.0); tl.release();
            v = p.harmonySections.get (1);
            if (v.size() == 2) expect (v[1] == milion::dsp::HarmonySection { 9, 14 });
            // Mover o primeiro 2 compassos para frente: encosta no segundo e os dois viram um só.
            tl.press (1, 6.0, 0.2); tl.dragTo (14.0); tl.release();
            v = p.harmonySections.get (1);
            expectEquals ((int) v.size(), 1);
            if (! v.empty()) expect (v[0] == milion::dsp::HarmonySection { 9, 16 });
            // Copiar para as outras vozes e limpar uma só.
            tl.copyToOthers (1);
            for (int k = 0; k < 3; ++k) expect (p.harmonySections.get (k) == std::vector<milion::dsp::HarmonySection> { { 9, 16 } });
            tl.clearVoice (2);
            expect (p.harmonySections.get (2).empty());
            expect (! p.harmonySections.get (0).empty());
            // Apagar (na faixa da voz certa).
            expect (! tl.eraseAt (2, 10.0), "a 4ª voz já não tinha trecho"_u);
            expect (tl.eraseAt (0, 10.0));
            expect (tl.eraseAt (1, 10.0));
            expect (p.harmonySections.allEmpty());
            // Voltar para a faixa toda.
            tl.getWholeButton().setToggleState (true, juce::dontSendNotification);
            tl.getWholeButton().onClick();
            expect (! p.harmonySections.isEnabled());
            // Status com a DAW tocando.
            setParam (p, "harmOn", 1);
            p.harmonySections.set (0, { { 0, 4 } }); p.harmonySections.setEnabled (true);
            p.hostHasPpq.store (true); p.hostPlaying.store (true); p.hostPpq.store (100.0);
            tl.poll();
            expect (tl.getStatus().getText().startsWith ("Agora"));
            // Mouse: a faixa de cada voz fica numa altura diferente.
            ed.setSize (1420, 820);
            expect (tl.voiceAtY (tl.rowArea (0).getCentreY()) == 0 && tl.voiceAtY (tl.rowArea (2).getCentreY()) == 2);
            expect (tl.getViewStart() <= 100.0 && tl.getViewStart() + tl.getViewLength() > 100.0, "a janela segue o cursor");
        }

        beginTest ("Linha do tempo: tamanho livre (Alt/Option) e desfazer/refazer"_u);
        {
            MilionProcessor p;
            MilionEditor ed (p);
            auto& tl = ed.getHarmonySections();
            using Snap = milion::ui::HarmonySectionsView::Snap;
            expect (milion::ui::HarmonySectionsView::snapFor (juce::ModifierKeys::altModifier) == Snap::Free);
            expect (milion::ui::HarmonySectionsView::snapFor (juce::ModifierKeys::shiftModifier) == Snap::Beat);
            expect (milion::ui::HarmonySectionsView::snapFor ({}) == Snap::Bar);
            tl.setView (0, 64);
            tl.press (0, 4.0, 0.2); tl.dragTo (7.0); tl.release();                 // [4, 8): compasso
            expect (p.harmonySections.get (0) == std::vector<milion::dsp::HarmonySection> { { 4, 8 } });
            // Livre: a borda vai exatamente até onde o mouse foi, sem grade.
            tl.press (0, 8.0, 0.2, Snap::Free); tl.dragTo (9.37); tl.release();
            auto v = p.harmonySections.get (0);
            expectEquals ((int) v.size(), 1);
            if (! v.empty()) expectWithinAbsoluteError (v[0].end, 9.37, 1e-9);
            // Encurtar livre: bem menos que um compasso, mas nunca a zero.
            tl.press (0, 4.0, 0.2, Snap::Free); tl.dragTo (9.36); tl.release();
            v = p.harmonySections.get (0);
            if (! v.empty()) { expectGreaterThan (v[0].end - v[0].start, 0.0); expectLessThan (v[0].end - v[0].start, 0.1); }
            // Soltar o Alt no meio do arraste volta a encaixar.
            tl.press (0, 20.0, 0.2, Snap::Free); tl.dragTo (21.3); tl.setSnap (Snap::Bar); tl.dragTo (21.3); tl.release();
            v = p.harmonySections.get (0);
            expectEquals ((int) v.size(), 2);
            if (v.size() == 2) expect (v[1] == milion::dsp::HarmonySection { 20, 24 });
            const auto afterAll = p.harmonySections.get (0);

            // Ctrl/Cmd+Z desfaz passo a passo; Ctrl+Y e Ctrl/Cmd+Shift+Z refazem.
            const auto cmdZ = juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0);
            const auto ctrlZ = juce::KeyPress ('z', juce::ModifierKeys::ctrlModifier, 0);
            const auto cmdShiftZ = juce::KeyPress ('z', juce::ModifierKeys (juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier), 0);
            const auto ctrlY = juce::KeyPress ('y', juce::ModifierKeys::ctrlModifier, 0);
            expect (tl.keyPressed (cmdZ));
            expectEquals ((int) p.harmonySections.get (0).size(), 1, "desfez o último trecho"_u);
            expect (tl.keyPressed (ctrlZ));
            v = p.harmonySections.get (0);
            if (! v.empty()) expectWithinAbsoluteError (v[0].start, 4.0, 1e-9);
            expect (tl.keyPressed (ctrlZ)); expect (tl.keyPressed (ctrlZ));
            expect (p.harmonySections.allEmpty(), "desfez até o começo"_u);
            expect (! p.harmonySections.isEnabled(), "e o modo volta para faixa toda");
            expect (! tl.canUndo());
            expect (tl.keyPressed (ctrlY));
            expect (p.harmonySections.get (0) == std::vector<milion::dsp::HarmonySection> { { 4, 8 } });
            expect (p.harmonySections.isEnabled());
            expect (tl.keyPressed (cmdShiftZ)); expect (tl.keyPressed (ctrlY)); expect (tl.keyPressed (ctrlY));
            expect (p.harmonySections.get (0) == afterAll, "refez tudo");
            expect (! tl.canRedo());
            // Limpar, copiar e trocar o modo também desfazem.
            tl.clearAll(); expect (p.harmonySections.allEmpty());
            tl.undo(); expect (p.harmonySections.get (0) == afterAll);
            tl.copyToOthers (0); tl.undo(); expect (p.harmonySections.get (1).empty());
            tl.setMode (false); tl.undo(); expect (p.harmonySections.isEnabled());
            // Uma mudança nova apaga o "refazer".
            tl.undo(); expect (tl.canRedo());
            tl.press (2, 40.0, 0.2); tl.release();
            expect (! tl.canRedo());
            // Clique sem mudar nada não entra no histórico.
            tl.press (2, 42.0, 0.2); tl.release();
            const bool couldUndo = tl.canUndo();
            tl.press (2, 42.0, 0.2); tl.release();
            expect (tl.canUndo() == couldUndo);
        }

        beginTest ("Ouvir na linha do tempo: voz gravada com as harmonias nos trechos"_u);
        {
            MilionProcessor p;
            MilionEditor ed (p);
            auto& tl = ed.getHarmonySections();
            // Sem voz gravada: não toca e explica o que fazer.
            expect (! tl.listenFrom (8.0));
            expect (tl.getStatus().getText().contains ("grave a voz"));
            p.hostPlaying.store (true);
            expect (! tl.listenFrom (8.0), "com a DAW tocando a prévia não abre"_u);
            p.hostPlaying.store (false);

            // O som da prévia, sem placa de som: só a 2ª voz, marcada de 4 s a 8 s (120 BPM).
            using namespace milion::dsp;
            const auto in = voiceLike (12.0, 220.f, 0.f, 11);
            PitchCapture cap; NoteStore notes;
            cap.ensureAudio (kSr, 20.0);
            for (int pos = 0; pos < in.getNumSamples(); pos += kBlock)
                cap.pushAudio ((double) pos / kSr, in.getReadPointer (0, pos), std::min (kBlock, in.getNumSamples() - pos));
            HarmonySections secs;
            secs.set (0, { { 8, 16 } }); secs.setEnabled (true);
            PitchCorrector::Settings ps; ps.amount = 0;
            auto renderPreview = [&] (const PreviewPlayer::HarmonyPreview* hp)
            {
                PreviewPlayer pl (cap, notes);
                pl.prepareOffline (kSr, kBlock);
                expect (pl.startOffline (0.0, ps, 0.f, hp));
                juce::AudioBuffer<float> out (2, in.getNumSamples()), blk (2, kBlock);
                out.clear();
                for (int pos = 0; pos + kBlock <= in.getNumSamples(); pos += kBlock)
                {
                    pl.renderBlock (blk.getArrayOfWritePointers(), 2, kBlock);
                    for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, blk, c, 0, kBlock);
                }
                return out;
            };
            PreviewPlayer::HarmonyPreview hp;
            hp.settings.enabled = true; hp.settings.key = 9; hp.settings.scaleMask = milion::scales()[1].mask;
            for (auto& vv : hp.settings.voices) { vv.on = false; vv.humanize = 0; vv.formantSemis = 0; }
            hp.settings.voices[0].on = true; hp.settings.voices[0].interval = (int) HarmonyInterval::ThirdUp;
            hp.sections = &secs; hp.bpm = 120;
            const auto plain = renderPreview (nullptr), withH = renderPreview (&hp);
            expect (allFinite (withH));
            const float before = diffDb (withH, plain, 1.0, 3.8), inside = diffDb (withH, plain, 4.3, 7.7), after = diffDb (withH, plain, 8.3, 11.5);
            logMessage ("prévia: antes "_u + juce::String (before, 1) + " dB, no trecho " + juce::String (inside, 1) + " dB, depois " + juce::String (after, 1) + " dB");
            expectGreaterThan (inside, -45.f, "no trecho a 2ª voz deveria soar na prévia"_u);
            expectLessThan (before, inside - 40.f);
            expectLessThan (after, inside - 40.f);
            // Modo de escuta "só harmonias": a voz principal some da prévia.
            hp.keepMain = false;
            const auto onlyH = renderPreview (&hp);
            expectLessThan (rmsDb (onlyH, (int) (1.0 * kSr), (int) (2.8 * kSr)), -100.f);
        }
    }
};

// =================================================================================================
class InterfaceTests : public juce::UnitTest
{
public:
    InterfaceTests() : juce::UnitTest ("Interface", "Milion") {}
    void runTest() override
    {
        beginTest ("Todo bloco da aba Mix tem explicação (ⓘ), com os nomes novos"_u);
        for (auto t : { "Entrada e microfone", "Entrada e captação", "Limpeza", "Ruído e gate", "EQ corretivo", "Compressor",
                        "De-esser", "Ruído de cordas", "Timbre", "Rouquidão", "Saturação", "Amp", "Modulação", "Punch e dobra",
                        "Punch", "Dobra", "Delay", "Reverb", "Saída", "Nivelador e respiração", "Nivelador" })
            expect (milion::help::module (juce::String::fromUTF8 (t)).isNotEmpty(), juce::String ("sem ajuda: ") + juce::String::fromUTF8 (t));

        beginTest ("O \"mexe em\" da aba Simples bate com o que cada macro faz"_u);
        {
            using milion::dsp::Macros;
            const auto pres = Macros::fromPercent (100, 0, 0, 0, 0), bright = Macros::fromPercent (0, 0, 0, 100, 0);
            const auto space = Macros::fromPercent (0, 0, 100, 0, 0), rasp = Macros::fromPercent (0, 100, 0, 0, 0);
            const auto ctrl = Macros::fromPercent (0, 0, 0, 0, 100), zero = Macros::fromPercent (0, 0, 0, 0, 0);
            expect (pres.presGainDb (2.f) > 2.f && pres.mudGainDb (-3.f) < -3.f, "Presença: Timbre e EQ corretivo");
            expect (pres.airGainDb (2.f) == 2.f && pres.dsThreshDb (-12.f) == -12.f, "Presença não mexe no Brilho");
            expect (bright.airGainDb (2.f) > 2.f && bright.dsThreshDb (-12.f) < -12.f, "Brilho: Timbre e De-esser");
            expect (space.reverb (false, 0.f, 1.f).on && space.delayMix01 (0.2f) > 0.2f, "Espaço: Reverb e Delay");
            expect (rasp.grit (false, 0.3f, 0.f).on, "Rouquidão: Textura");
            expect (ctrl.comp (false, -20.f, 2.f).on, "Controle: Compressor");
            expect (zero.presGainDb (2.f) == 2.f && ! zero.comp (false, -20.f, 2.f).on, "macros no zero não mudam nada");
        }

        beginTest ("A janela abre nos dois modos"_u);
        {
            juce::ScopedJuceInitialiser_GUI gui;
            MilionProcessor p;
            for (int mode : { 0, 1, 0 })
            {
                p.switchSource (mode);
                std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
                expect (ed != nullptr);
                ed->setSize (1340, 760);
                ed->setSize (1420, 820);
            }
        }

        beginTest ("Todo bloco tem explicação no botão ⓘ, nos dois modos"_u);
        {
            juce::ScopedJuceInitialiser_GUI gui;
            MilionProcessor p;
            for (int mode : { 0, 1 })
            {
                p.switchSource (mode);
                std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
                int panels = 0;
                std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
                {
                    for (auto* k : c.getChildren())
                    {
                        // As bandas da aba EQ não têm ⓘ: quem explica é o bloco "EQ visual".
                        auto* m = dynamic_cast<milion::ui::ModulePanel*> (k);
                        if (m != nullptr && ! m->getModuleTitle().startsWith ("Banda "))
                        {
                            ++panels;
                            expect (milion::help::module (m->getModuleTitle()).isNotEmpty(),
                                    "bloco sem explicação: " + m->getModuleTitle());
                        }
                        walk (*k);
                    }
                };
                walk (*ed);
                expect (panels >= 16, "achou só " + juce::String (panels) + " blocos");
            }
        }

        beginTest ("Bloco compacto: na Mix só os principais, recolhido mostra só o título"_u);
        {
            juce::ScopedJuceInitialiser_GUI gui;
            MilionProcessor p;
            milion::ui::ModulePanel full (p.apvts, "Reverb", milion::id::rvbOn), compact (p.apvts, "Reverb", milion::id::rvbOn);
            for (auto* m : { &full, &compact })
                m->knob (milion::id::rvbMix, "Mistura").knob (milion::id::rvbDecay, "Decaimento")
                  .knob (milion::id::rvbSize, "Tamanho").knob (milion::id::rvbDamp, "Corta agudos")
                  .knob (milion::id::rvbLowCut, "Corta graves").knob (milion::id::rvbMod, "Modulação"_u);
            compact.setSecondary ({ milion::id::rvbSize, milion::id::rvbDamp, milion::id::rvbLowCut, milion::id::rvbMod });
            auto visibleKids = [] (juce::Component& c) { int n = 0; for (auto* k : c.getChildren()) n += k->isVisible() ? 1 : 0; return n; };
            expect (visibleKids (compact) == visibleKids (full) - 4, "secundários somem só no bloco compacto");
            expect (compact.preferredHeight (260) < full.preferredHeight (260), "bloco compacto pede menos altura");
            compact.setControlVisible (milion::id::rvbSize, true);
            expect (visibleKids (compact) == visibleKids (full) - 4, "secundário continua escondido mesmo pedindo para mostrar");
            const int before = visibleKids (compact);
            compact.setCollapsed (true);
            expect (compact.preferredHeight (260) <= 36 && visibleKids (compact) < before, "recolhido fica só com o cabeçalho");
            compact.setCollapsed (false);
            expect (visibleKids (compact) == before, "ao abrir volta igual");
        }

        beginTest ("Mix em colunas: blocos dentro da página e sem sobreposição, nos dois modos"_u);
        {
            juce::ScopedJuceInitialiser_GUI gui;
            MilionProcessor p;
            for (int mode : { 0, 1 })
            {
                p.switchSource (mode);
                std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
                ed->setSize (1340, 760);
                // A página Mix é a que tem mais blocos como filhos diretos.
                juce::Component* mix = nullptr; int most = 0;
                std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
                {
                    int n = 0;
                    for (auto* k : c.getChildren()) n += dynamic_cast<milion::ui::ModulePanel*> (k) != nullptr ? 1 : 0;
                    if (n > most) { most = n; mix = &c; }
                    for (auto* k : c.getChildren()) walk (*k);
                };
                walk (*ed);
                expect (mix != nullptr && most == 16, "16 blocos na Mix (Punch e Dobra separados), achou " + juce::String (most));
                if (mix == nullptr) continue;
                std::vector<juce::Rectangle<int>> boxes;
                for (auto* k : mix->getChildren())
                    if (dynamic_cast<milion::ui::ModulePanel*> (k) != nullptr && k->isVisible())
                        boxes.push_back (k->getBounds());
                expect ((int) boxes.size() == (mode == 1 ? 16 : 15), "o Amp só aparece no modo Violão/Guitarra"_u);
                for (size_t i = 0; i < boxes.size(); ++i)
                {
                    expect (mix->getLocalBounds().contains (boxes[i]) && boxes[i].getHeight() >= 36, "bloco fora da página ou achatado: " + boxes[i].toString());
                    for (size_t j = i + 1; j < boxes.size(); ++j)
                        expect (! boxes[i].intersects (boxes[j]), "blocos sobrepostos: " + boxes[i].toString() + " e " + boxes[j].toString());
                }
            }
        }
    }
};

// =================================================================================================
class WindowAndHelpTests : public juce::UnitTest
{
public:
    WindowAndHelpTests() : juce::UnitTest ("Janela redimensionável, ícone de gráfico e dicas por modo"_u, "Milion") {}

    static bool talksAboutVoice (const juce::String& t)
    {
        const auto l = t.toLowerCase();
        for (auto w : { "voz", "cant", "sílab", "respira", "vocal" })
            if (l.contains (juce::String::fromUTF8 (w))) return true;
        return false;
    }
    static juce::Component* mixPageOf (juce::Component& root)
    {
        juce::Component* mix = nullptr; int most = 0;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            int n = 0;
            for (auto* k : c.getChildren()) n += dynamic_cast<milion::ui::ModulePanel*> (k) != nullptr ? 1 : 0;
            if (n > most) { most = n; mix = &c; }
            for (auto* k : c.getChildren()) walk (*k);
        };
        walk (root);
        return mix;
    }
    // Explicação e dicas de um bloco (só o que está à mostra) que ainda falam de voz.
    static juce::StringArray voiceTexts (milion::ui::ModulePanel& m)
    {
        juce::StringArray bad;
        if (talksAboutVoice (m.getHelpText())) bad.add (m.getModuleTitle() + " (ⓘ)"_u);
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            for (auto* k : c.getChildren())
            {
                if (! k->isVisible()) continue;
                if (auto* tc = dynamic_cast<juce::TooltipClient*> (k))
                    if (talksAboutVoice (tc->getTooltip())) bad.add (m.getModuleTitle() + ": " + tc->getTooltip());
                if (auto* cb = dynamic_cast<juce::ComboBox*> (k))
                    for (int i = 0; i < cb->getNumItems(); ++i)
                        if (talksAboutVoice (cb->getItemText (i))) bad.add (m.getModuleTitle() + " (opção): " + cb->getItemText (i));
                walk (*k);
            }
        };
        walk (m);
        return bad;
    }

    void runTest() override
    {
        juce::ScopedJuceInitialiser_GUI gui;
        namespace win = milion::ui::window;
        const auto storage = win::storageFile();

        beginTest ("Janela: redimensionável, com limites e canto visível"_u);
        {
            storage.deleteFile();
            MilionProcessor p;
            std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
            expect (ed->getWidth() == win::defaultW && ed->getHeight() == win::defaultH, "sem nada guardado abre no tamanho padrão"_u);
            expect (ed->isResizable(), "a janela tem que ser redimensionável"_u);
            auto* c = ed->getConstrainer();
            expect (c != nullptr && c->getMinimumWidth() == win::minW && c->getMinimumHeight() == win::minH && c->getMaximumWidth() >= 2560);
            ed->setSize (1800, 1000);
            expect (ed->resizableCorner != nullptr && ed->resizableCorner->isVisible()
                    && ed->resizableCorner->getRight() == ed->getWidth() && ed->resizableCorner->getBottom() == ed->getHeight(),
                    "canto de redimensionar no canto de baixo à direita"_u);
            expect (win::clamp (100, 100) == juce::Point<int> (win::minW, win::minH) && win::clamp (9000, 9000) == juce::Point<int> (win::maxW, win::maxH));
        }

        beginTest ("Janela: o tamanho fica no projeto e é lembrado na próxima vez"_u);
        {
            storage.deleteFile();
            juce::MemoryBlock saved;
            {
                MilionProcessor p;
                std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
                ed->setSize (1700, 950);
                expect (p.editorWidth.load() == 1700 && p.editorHeight.load() == 950);
                ed.reset(); // fechar a janela grava o último tamanho
                p.getStateInformation (saved);
            }
            expect (win::loadLast().has_value() && *win::loadLast() == juce::Point<int> (1700, 950), "último tamanho gravado ao fechar"_u);
            {
                // Outro projeto, mais tarde, com outro tamanho guardado.
                win::saveLast (1500, 800);
                MilionProcessor p;
                p.setStateInformation (saved.getData(), (int) saved.getSize());
                std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
                expect (ed->getWidth() == 1700 && ed->getHeight() == 950, "o projeto abre no tamanho dele: "_u + ed->getBounds().toString());
                ed.reset();
            }
            {
                // Milion novo: abre no último tamanho usado.
                win::saveLast (1500, 800);
                MilionProcessor p;
                std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
                expect (ed->getWidth() == 1500 && ed->getHeight() == 800, "Milion novo abre no último tamanho: "_u + ed->getBounds().toString());
            }
            storage.deleteFile();
        }

        beginTest ("Janela maior: o gráfico e os blocos ganham espaço"_u);
        {
            MilionProcessor p;
            std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
            auto* me = dynamic_cast<MilionEditor*> (ed.get());
            expect (me != nullptr);
            if (me == nullptr) return;
            ed->setSize (1420, 820);
            auto* mix = mixPageOf (*ed);
            const int mixW = mix != nullptr ? mix->getWidth() : 0;
            me->openManual (MilionEditor::Manual::Compressor);
            auto* g = me->getManualEditor().getGraph();
            const auto small = g != nullptr ? g->getBounds() : juce::Rectangle<int>();
            ed->setSize (2200, 1300);
            g = me->getManualEditor().getGraph();
            expect (g != nullptr && g->getWidth() > small.getWidth() + 600 && g->getHeight() > small.getHeight() + 400,
                    "gráfico não cresceu: "_u + small.toString() + " -> " + (g != nullptr ? g->getBounds().toString() : juce::String()));
            expect (mix != nullptr && mix->getWidth() > mixW + 600, "página Mix não cresceu"_u);
            ed->setSize (win::minW, win::minH);
            expect (g != nullptr && g->getWidth() > 300 && g->getHeight() > 300, "no tamanho mínimo o gráfico ainda cabe"_u);
        }

        beginTest ("Blocos: ícone de gráfico no lugar do botão Editar"_u);
        {
            MilionProcessor p;
            std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
            auto* me = dynamic_cast<MilionEditor*> (ed.get());
            auto* mix = mixPageOf (*ed);
            expect (me != nullptr && mix != nullptr);
            if (me == nullptr || mix == nullptr) return;
            int icons = 0;
            milion::ui::ModulePanel* comp = nullptr;
            for (auto* k : mix->getChildren())
                if (auto* m = dynamic_cast<milion::ui::ModulePanel*> (k))
                {
                    auto* b = m->getEditButton();
                    expect (b != nullptr, "bloco sem ícone de gráfico: "_u + m->getModuleTitle());
                    if (b == nullptr) continue;
                    ++icons;
                    expect (dynamic_cast<milion::ui::GraphButton*> (b) != nullptr && b->getButtonText() != "Editar", "ainda é o botão Editar"_u);
                    expect (b->getTooltip().contains ("gráfico"_u), "o ícone precisa de dica: "_u + b->getTooltip());
                    expect (b->getWidth() <= 30 && b->getHeight() >= 16, "ícone com tamanho de ícone: "_u + b->getBounds().toString());
                    if (m->getModuleTitle() == "Rouquidão"_u) comp = m; // (o Compressor abre a tela dele no Estúdio)
                }
            expect (icons >= 15, "ícones achados: "_u + juce::String (icons));
            expect (comp != nullptr);
            if (comp != nullptr)
            {
                comp->getEditButton()->onClick();
                expect (me->getManualEditor().isOpen(), "clicar no ícone abre o gráfico"_u);
            }
        }

        beginTest ("Modo Violão/Guitarra: explicações e dicas não falam de voz"_u);
        {
            // Textos de quem aparece no violão.
            for (auto t : { "Entrada e captação", "Limpeza", "Ruído e gate", "EQ corretivo", "Compressor", "Ruído de cordas", "Timbre",
                            "Saturação", "Amp", "Modulação", "Punch", "Dobra", "Punch e dobra", "Delay", "Reverb", "Saída", "Nivelador",
                            "EQ visual", "Referência" })
            {
                const auto title = juce::String::fromUTF8 (t);
                const auto txt = milion::help::module (title, true);
                expect (txt.isNotEmpty(), "sem explicação no violão: "_u + title);
                expect (! talksAboutVoice (txt), "explicação do violão fala de voz: "_u + title + "\n" + txt);
            }
            expect (milion::help::module ("Punch", false).contains ("voz"), "na voz continua falando de voz"_u);
            expect (milion::help::param ("punchOn", true) != milion::help::param ("punchOn", false));

            MilionProcessor p;
            p.switchSource (1);
            std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
            auto* me = dynamic_cast<MilionEditor*> (ed.get());
            auto* mix = mixPageOf (*ed);
            expect (me != nullptr && mix != nullptr);
            if (me == nullptr || mix == nullptr) return;
            mix->setVisible (true);
            for (auto* k : mix->getChildren())
                if (auto* m = dynamic_cast<milion::ui::ModulePanel*> (k); m != nullptr && m->isVisible())
                {
                    expect (m->isGuitarMode());
                    for (auto& b : voiceTexts (*m)) expect (false, "no violão: "_u + b);
                }

            // Telas do gráfico de cada bloco.
            using M = MilionEditor::Manual;
            for (auto w : { M::Input, M::Cleanup, M::Compressor, M::Gate, M::DeEsser, M::Delay, M::Reverb, M::Modulation, M::Amp,
                            M::Texture, M::PunchDoubler, M::Output, M::Rider })
            {
                me->openManual (w);
                auto* mp = me->getManualEditor().getPanel();
                expect (mp != nullptr && mp->isGuitarMode());
                if (mp != nullptr) for (auto& b : voiceTexts (*mp)) expect (false, "no gráfico, no violão: "_u + b);
            }
            // O caso do print: a dica do Punch na tela do gráfico.
            me->openManual (M::PunchDoubler);
            auto* punch = me->getManualEditor().getPanel();
            expect (punch != nullptr && punch->getControlTooltip (milion::id::punchOn).contains ("som mais firme"),
                    "dica do Punch no violão (era 'voz mais firme')"_u);

            // De volta para a voz: os textos voltam, também na tela aberta.
            p.switchSource (0);
            me->timerCallbackForTests();
            expect (punch != nullptr && punch->getControlTooltip (milion::id::punchOn).contains ("voz mais firme"), "na voz a dica volta"_u);
            expect (punch != nullptr && ! punch->isGuitarMode());
            {
                juce::StringArray names;
                for (auto* k : mix->getChildren())
                    if (auto* m = dynamic_cast<milion::ui::ModulePanel*> (k); m != nullptr && m->getModuleTitle() == "Compressor")
                        for (auto* c : m->getChildren())
                            if (auto* cb = dynamic_cast<juce::ComboBox*> (c))
                                for (int i = 0; i < cb->getNumItems(); ++i) names.add (cb->getItemText (i));
                expect (names.contains ("Limitador de voz"), "na voz o estilo volta a ser Limitador de voz: "_u + names.joinIntoString (", "));
            }
            me->getManualEditor().close();
        }
    }
};

// =================================================================================================
class PresetFeatureTests : public juce::UnitTest
{
public:
    PresetFeatureTests() : juce::UnitTest ("Presets com os recursos novos", "Milion") {}

    static const milion::Preset* find (const juce::String& name)
    {
        for (auto& pr : milion::factoryPresets()) if (pr.name == name) return &pr;
        return nullptr;
    }
    static bool has (const milion::Preset& pr, const juce::String& pid, float* value = nullptr)
    {
        for (auto& [k, v] : pr.values) if (pid == k) { if (value != nullptr) *value = v; return true; }
        return false;
    }
    static bool isOn (const milion::Preset& pr, const char* pid) { float v = 0; return has (pr, pid, &v) && v > 0.5f; }

    void runTest() override
    {
        const auto& list = milion::factoryPresets();

        beginTest ("Rider, de-breath e EQ visual aparecem nos presets"_u);
        {
            int rider = 0, breathCount = 0, eq = 0;
            for (auto& pr : list)
            {
                rider += isOn (pr, "riderOn") ? 1 : 0;
                breathCount += isOn (pr, "breathOn") ? 1 : 0;
                for (int b = 0; b < milion::kVeqBands; ++b)
                    if (has (pr, milion::veqId (b, milion::VeqField::Type))) { ++eq; break; }
            }
            logMessage (juce::String (rider) + " com rider, " + juce::String (breathCount) + " com de-breath, "
                        + juce::String (eq) + " com banda livre do EQ");
            expectGreaterThan (rider, 40);
            expectGreaterThan (breathCount, 30);
            expectGreaterOrEqual (eq, 7);
        }

        beginTest ("Cada recurso novo só onde faz sentido"_u);
        for (auto& pr : list)
        {
            float src = 0; has (pr, "source", &src);
            const bool guitar = src > 0.5f;
            // Harmonias dependem do tom da música: só nos presets próprios.
            if (isOn (pr, "harmOn")) expect (pr.category == "Harmonias", pr.name + ": harmonias fora da categoria Harmonias");
            // O de-breath não age no modo Violão; ligá-lo lá só confundiria.
            if (guitar) expect (! isOn (pr, "breathOn"), pr.name + ": de-breath num preset de violão"_u);
            // As macros do modo um botão começam no zero: o preset é o som de partida.
            for (auto m : { "macroPresence", "macroRasp", "macroSpace", "macroBright", "macroControl" })
                expect (! has (pr, m), pr.name + ": preset não deve mexer nas macros");
            // De-breath abaixa, nunca realça, nos presets de fábrica.
            float g = 0;
            if (isOn (pr, "breathOn") && has (pr, "breathGain", &g)) expectLessThan (g, 0.f, pr.name);
        }

        beginTest ("O caráter de cada estilo continua"_u);
        {
            float bossa = 0, sertanejo = 0, rapSpeed = 0, gtrSpeed = 0;
            auto* b = find ("Bossa Sussurrada"); auto* s = find ("Sertanejo Atual");
            auto* r = find ("Rap Seco na Cara"); auto* g = find ("Aço - Dedilhado"_u);
            expect (b && s && r && g);
            if (! (b && s && r && g)) return;
            has (*b, "riderAmount", &bossa); has (*s, "riderAmount", &sertanejo);
            has (*r, "riderSpeed", &rapSpeed); has (*g, "riderSpeed", &gtrSpeed);
            expectLessThan (bossa, sertanejo, "bossa deve nivelar menos que o sertanejo");
            expectLessThan (rapSpeed, gtrSpeed, "o rap segue cada sílaba; o violão, a frase"_u);
            expect (! isOn (*b, "breathOn"), "a bossa mantém as respirações naturais"_u);
            for (auto name : { "Rouquidão Suave"_u, "Soul Vintage"_u, "Aço - Batida"_u })
                if (auto* pr = find (name)) expect (! isOn (*pr, "riderOn"), name + ": a dinâmica faz parte do som");
        }

        beginTest ("Trocar de preset não mexe na baixa latência"_u);
        {
            MilionProcessor p;
            p.setLowLatency (true);
            for (int i = 0; i < p.getNumPrograms(); ++i) p.setCurrentProgram (i);
            expect (p.isLowLatency(), "a baixa latência é escolha de quem grava, não do preset"_u);
            p.setLowLatency (false);
            p.setCurrentProgram (0);
            expect (! p.isLowLatency(), "preset não deve ligar a baixa latência"_u);
        }

        beginTest ("Bandas do EQ visual chegam ao processador"_u);
        {
            const auto& all = milion::factoryPresets();
            for (int i = 0; i < (int) all.size(); ++i)
            {
                if (all[(size_t) i].name != "Lo-fi Quarto") continue;
                MilionProcessor p; p.setCurrentProgram (i);
                const auto band = [&] (milion::VeqField f) { return p.apvts.getRawParameterValue (milion::veqId (5, f))->load(); };
                expectEquals ((int) band (milion::VeqField::Type), (int) milion::VeqHighCut);
                expect (band (milion::VeqField::On) > 0.5f);
                expectWithinAbsoluteError (band (milion::VeqField::Freq), 6500.f, 5.f);
                // Trocar para outro preset devolve a banda ao padrão.
                p.setCurrentProgram (0);
                expectEquals ((int) band (milion::VeqField::Type), milion::veqDefaults()[5].type);
            }
        }

        // ---- Revisão de mercado: presets usando os recursos novos.
        // O último valor de cada parâmetro é o que vale (a base vem antes dos ajustes do preset).
        auto last = [] (const milion::Preset& pr, const juce::String& pid, float fallback)
        {
            float v = fallback;
            for (auto& [k, x] : pr.values) if (pid == k) v = x;
            return v;
        };
        auto category = [] (const milion::Preset& pr) { return pr.category; };

        beginTest ("Reverb: cauda grave e aguda pensadas para cada tipo"_u);
        {
            double plateHigh = 0, hallHigh = 0, hallBass = 0, plateBass = 0; int plates = 0, halls = 0;
            for (auto& pr : list)
            {
                if (last (pr, "rvbOn", 0) < 0.5f) continue;
                expect (has (pr, "rvbBassMult") && has (pr, "rvbHighMult"), pr.name + ": reverb sem cauda grave/aguda definida");
                const int type = (int) last (pr, "rvbType", 0);
                if (type == 0) { ++plates; plateHigh += last (pr, "rvbHighMult", 0); plateBass += last (pr, "rvbBassMult", 0); }
                if (type == 2) { ++halls; hallHigh += last (pr, "rvbHighMult", 0); hallBass += last (pr, "rvbBassMult", 0); }
            }
            expect (plates > 0 && halls > 0);
            if (plates > 0 && halls > 0)
            {
                expect (plateHigh / plates > hallHigh / halls, "plate tem agudo mais vivo que o hall");
                expect (hallBass / halls > plateBass / plates, "hall tem grave mais longo que o plate");
            }
            if (auto* lofi = find ("Lo-fi Quarto")) expectLessThan (last (*lofi, "rvbHighMult", 1), 0.4f, "lo-fi tem a cauda escura");
        }

        beginTest ("De-esser em banda inteira só nas vozes suaves"_u);
        {
            int wide = 0;
            for (auto& pr : list)
            {
                if (last (pr, "dsMode", 0) < 0.5f) continue;
                ++wide;
                const auto cat = category (pr);
                expect (cat != "Pop" && cat != "R&B" && cat != "Rap e Trap" && cat != "Sertanejo" && cat != "Violão"_u,
                        pr.name + ": estilo brilhante devia ficar em Só agudos");
            }
            expect (wide >= 5, "devia ter vozes suaves usando a banda inteira");
            if (auto* b = find ("Bossa Sussurrada")) expect (last (*b, "dsMode", 0) > 0.5f);
        }

        beginTest ("Seguir música só onde o nivelador está ligado e o estilo pede"_u);
        {
            int follow = 0;
            for (auto& pr : list)
            {
                const float m = last (pr, "riderMusic", 0);
                if (m <= 0) continue;
                ++follow;
                expect (last (pr, "riderOn", 0) > 0.5f, pr.name + ": seguir música sem nivelador");
                expectLessOrEqual (m, 50.f, pr.name + ": seguir música forte demais");
                const auto cat = category (pr);
                expect (cat != "Bossa Nova" && cat != "Rock" && cat != "Violão"_u && cat != "Fala", pr.name + ": estilo onde a dinâmica é da voz");
            }
            expect (follow >= 5);
        }

        beginTest ("Bandas dinâmicas cortam só nos picos"_u);
        {
            int dyn = 0;
            for (auto& pr : list)
                for (int b = 0; b < milion::kVeqBands; ++b)
                    if (last (pr, milion::veqId (b, milion::VeqField::Dyn), 0) > 0.5f)
                    {
                        ++dyn;
                        expectLessThan (last (pr, milion::veqId (b, milion::VeqField::Gain), 0), 0.f, pr.name + ": banda dinâmica devia cortar");
                        const float thr = last (pr, milion::veqId (b, milion::VeqField::Thresh), -30);
                        expect (thr >= -30 && thr <= -15, pr.name + ": limiar fora da faixa da voz");
                    }
            expect (dyn >= 5);
        }

        beginTest ("Filtro do detector e gabinete IR nos presets"_u);
        {
            for (auto& pr : list)
            {
                const float hz = last (pr, "compScHpf", 100);
                expect (hz >= 60 && hz <= 160, pr.name + ": filtro do detector fora do razoável");
                expect ((int) last (pr, "ampCab", 0) != (int) milion::dsp::AmpSim::FileIr, pr.name + ": preset não pode depender de arquivo IR");
            }
            if (auto* r = find ("Rouco Íntimo (perto do mic)"_u)) expectGreaterThan (last (*r, "compScHpf", 100), 120.f, "perto do mic o grave não deve afundar a voz");
        }
    }
};

// Meu microfone: curva própria do usuário, biblioteca de arquivos e edição no gráfico.
class CustomMicTests : public juce::UnitTest
{
public:
    CustomMicTests() : juce::UnitTest ("Meu microfone", "Milion") {}

    static float val (MilionProcessor& p, const char* pid) { return p.apvts.getRawParameterValue (pid)->load(); }

    // Pasta temporária no lugar de ~/Music/Milion/Microfones (apagada no fim).
    struct TempLibrary
    {
        juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("MilionMics", "");
        TempLibrary() { dir.createDirectory(); milion::userMicFolderOverride() = dir; }
        ~TempLibrary() { milion::userMicFolderOverride() = juce::File(); dir.deleteRecursively(); }
    };

    static milion::CustomMic boost1k (const juce::String& name)
    {
        auto m = milion::CustomMic::flat (name);
        m.bands[2] = { milion::BandType::Peak, 1000.f, 9.f, 1.f };
        return m;
    }

    // Nível de uma senoide depois do plugin, só com a correção do microfone.
    float sineOut (MilionProcessor& p, float hz)
    {
        const int n = (int) (kSr * 0.5);
        juce::AudioBuffer<float> in (2, n);
        for (int i = 0; i < n; ++i)
        {
            const float v = 0.1f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / kSr);
            in.setSample (0, i, v); in.setSample (1, i, v);
        }
        auto out = render (p, in);
        return rmsDb (out, n / 2, n / 4);
    }

    void runTest() override
    {
        using milion::CustomMic;
        TempLibrary lib;

        beginTest ("A curva vai para o áudio e some ao voltar para Nenhum"_u);
        {
            MilionProcessor p;
            allOff (p);
            for (auto pid : { "dnOn", "gateOn", "riderOn", "breathOn", "veqOn" }) if (p.apvts.getParameter (pid) != nullptr) setParam (p, pid, 0);
            const float flat = sineOut (p, 1000.f);
            p.useCustomMic (boost1k ("Teste"));
            expectEquals ((int) val (p, "micProfile"), milion::kCustomMicIndex);
            expect (p.isCustomMicSelected());
            expectWithinAbsoluteError (sineOut (p, 1000.f) - flat, 9.f, 1.f);
            setParam (p, "micAmount", 50.f);
            expectWithinAbsoluteError (sineOut (p, 1000.f) - flat, 4.5f, 1.f);
            setParam (p, "micProfile", 0);
            expectWithinAbsoluteError (sineOut (p, 1000.f) - flat, 0.f, 0.2f);
        }

        beginTest ("Salvar e reabrir o projeto mantém o microfone próprio"_u);
        {
            MilionProcessor a;
            a.useCustomMic (boost1k ("Lapela do Igus"));
            juce::MemoryBlock mb;
            a.getStateInformation (mb);
            MilionProcessor b;
            b.setStateInformation (mb.getData(), (int) mb.getSize());
            expect (b.isCustomMicSelected());
            expect (b.getCustomMic() == boost1k ("Lapela do Igus"));
            expect (b.activeMicCurve() == boost1k ("Lapela do Igus"));
        }

        beginTest ("Cada modo (Voz/Violão) guarda a sua curva e o preset do usuário leva a curva junto"_u);
        {
            MilionProcessor p;
            p.useCustomMic (boost1k ("Voz"));
            p.switchSource (1);
            p.useCustomMic (CustomMic::flat ("Violão"_u));
            p.switchSource (0);
            expectEquals (p.getCustomMic().name, juce::String ("Voz"));
            p.switchSource (1);
            expectEquals (p.getCustomMic().name, juce::String ("Violão"_u));

            p.switchSource (0);
            expect (milion::saveUserPreset (p.apvts, "Teste mic"));
            p.setCustomMic (CustomMic::flat ("Outro"));
            expect (milion::loadUserPreset (p.apvts, milion::userPresetFolder().getChildFile ("Teste mic.milionpreset")));
            expect (p.getCustomMic() == boost1k ("Voz"));
            milion::userPresetFolder().getChildFile ("Teste mic.milionpreset").deleteFile();
        }

        beginTest ("Biblioteca: salvar, listar, renomear e excluir"_u);
        {
            expect (milion::saveUserMic (boost1k ("Microfone ação: 1/2")));
            expect (milion::saveUserMic (CustomMic::flat ("BM do estúdio"_u)));
            auto all = milion::userMics();
            expectEquals ((int) all.size(), 2);
            expect (all[0].name == "BM do estúdio"_u);
            expect (all[1] == boost1k ("Microfone ação: 1/2"));
            expectEquals (milion::uniqueMicName ("BM do estúdio"_u), "BM do estúdio 2"_u);

            expect (! milion::renameUserMic ("BM do estúdio"_u, "Microfone ação: 1/2"), "não sobrescreve outro"_u);
            expect (milion::renameUserMic ("BM do estúdio"_u, "Condensador"));
            expect (! milion::userMicExists ("BM do estúdio"_u) && milion::userMicExists ("Condensador"));
            expectEquals (milion::loadUserMic (milion::userMicFile ("Condensador"))->name, juce::String ("Condensador"));
            expect (milion::deleteUserMic ("Condensador"));
            expect (milion::deleteUserMic ("Microfone ação: 1/2"));
            expect (milion::userMics().empty());
        }

        beginTest ("Menu: criar a partir do microfone escolhido, renomear e excluir"_u);
        {
            MilionProcessor p;
            int edits = 0;
            milion::ui::MicCombo combo (p, [&edits] { ++edits; });
            combo.selectIndex (2); // Lark A1
            const auto m = combo.createMic ("Minha lapela");
            expect (p.isCustomMicSelected());
            expect (milion::userMicExists ("Minha lapela"));
            for (size_t i = 0; i < 5; ++i)
                expectWithinAbsoluteError (m.bands[i].gainDb, milion::micProfiles()[2].bands[i].gainDb, 0.001f);
            expectEquals (combo.createMic ("Minha lapela").name, juce::String ("Minha lapela 2"));

            auto menu = combo.buildMenu();
            int libItems = 0, ticked = 0;
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
            {
                const auto& item = it.getItem();
                if (item.itemID >= milion::ui::MicCombo::kLibraryBase && item.itemID < milion::ui::MicCombo::kNewMic) ++libItems;
                if (item.isTicked) ++ticked;
            }
            expectEquals (libItems, 2);
            expectEquals (ticked, 1);

            expect (combo.renameCurrent ("Lark do Igus"));
            expectEquals (p.getCustomMic().name, juce::String ("Lark do Igus"));
            expect (! milion::userMicExists ("Minha lapela 2") && milion::userMicExists ("Lark do Igus"));
            expect (! combo.renameCurrent ("Minha lapela"), "nome já usado"_u);

            combo.deleteCurrent();
            expect (! milion::userMicExists ("Lark do Igus"));
            expectEquals ((int) val (p, "micProfile"), 0);
            milion::deleteUserMic ("Minha lapela");
        }

        beginTest ("Gráfico: arrastar uma banda muda a curva e salva o arquivo"_u);
        {
            MilionProcessor p;
            MilionEditor ed (p);
            p.useCustomMic (CustomMic::flat ("Arrastado"));
            milion::saveUserMic (p.getCustomMic());
            ed.openManual (MilionEditor::Manual::Input);
            auto* g = ed.getManualEditor().getGraph();
            expect (g != nullptr);
            int band = -1, amount = -1;
            for (int i = 0; i < g->numHandles(); ++i)
            {
                if (g->handle (i).label == "Faixa 2") band = i;
                if (g->handle (i).label == "Corr. mic") amount = i;
            }
            expect (band >= 0 && amount >= 0);
            expect (g->handle (band).enabled());
            expect (! g->handle (amount).enabled(), "no Meu microfone os pontos são as bandas"_u);

            // Soltar no mesmo lugar não muda nada.
            const auto before = p.getCustomMic();
            g->simulateDrag (band, g->handle (band).position());
            expectWithinAbsoluteError (p.getCustomMic().bands[2].freq, before.bands[2].freq, before.bands[2].freq * 0.01f);
            expectWithinAbsoluteError (p.getCustomMic().bands[2].gainDb, 0.f, 0.05f);

            // Para cima: ganho positivo, que chega ao arquivo e ao áudio.
            const auto pos = g->handle (band).position();
            g->simulateDrag (band, { pos.x, pos.y - 80.f });
            const float gain = p.getCustomMic().bands[2].gainDb;
            expectGreaterThan (gain, 2.f);
            expectLessOrEqual (gain, CustomMic::kMaxDb);
            expectWithinAbsoluteError (milion::loadUserMic (milion::userMicFile ("Arrastado"))->bands[2].gainDb, gain, 0.001f);

            setParam (p, "micProfile", 1);
            expect (! g->handle (band).enabled(), "bandas só aparecem no Meu microfone"_u);
            milion::deleteUserMic ("Arrastado");
        }

        beginTest ("Arquivo estragado ou de outra coisa não quebra a lista"_u);
        {
            lib.dir.getChildFile ("ruim.milionmic").replaceWithText ("<isso nao e um microfone/>");
            lib.dir.getChildFile ("vazio.milionmic").replaceWithText ("");
            expect (milion::userMics().empty());
            expect (! milion::CustomMic::fromTree (juce::ValueTree ("Outro")).has_value());
        }
    }
};


// =================================================================================================
// Quadros sintéticos de altura (MIDI) como o YIN entregaria: nota com vibrato, glissando de entrada
// e pausas entre frases. notes: {midi, segundos}; midi < 0 = pausa.
struct SynthPitch { std::vector<int> frames; std::vector<float> midis; };
static SynthPitch synthPitch (const std::vector<std::pair<float, double>>& notes, float detuneCents, double frameSec)
{
    SynthPitch sp; int f = 0; float prev = -1;
    for (auto [m, sec] : notes)
    {
        const int n = (int) std::lround (sec / frameSec);
        if (m < 0) { f += n; prev = -1; continue; }
        for (int i = 0; i < n; ++i, ++f)
        {
            float v = m + detuneCents / 100.f + 0.25f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 5.5 * i * frameSec);
            if (prev >= 0 && i < 3) v = prev + (v - prev) * (float) (i + 1) / 4.f; // glissando
            sp.frames.push_back (f); sp.midis.push_back (v);
        }
        prev = m;
    }
    return sp;
}

class KeyDetectTests : public juce::UnitTest
{
public:
    KeyDetectTests() : juce::UnitTest ("Tom", "Milion") {}

    void runTest() override
    {
        using milion::dsp::KeyDetector;
        const double fs = 1024.0 / 48000.0;
        const float P = -1;
        // Lá maior (= Fá# menor), usando as 7 notas, frases terminando em Lá.
        const std::vector<std::pair<float, double>> aMajor {
            { 69, .4 }, { 71, .3 }, { 73, .3 }, { 74, .3 }, { 76, .5 }, { 73, .3 }, { 69, .7 }, { P, .4 },
            { 66, .3 }, { 68, .3 }, { 69, .3 }, { 71, .4 }, { 64, .4 }, { 69, .8 }, { P, .4 },
            { 74, .3 }, { 73, .3 }, { 71, .3 }, { 68, .4 }, { 69, .9 } };
        auto sameSet = [] (int key, int scale, int majorTonic)
        { return (scale == 1 && key == majorTonic) || (scale == 2 && key == (majorTonic + 9) % 12); };

        beginTest ("Tom: acha o conjunto de notas mesmo com o cantor 45 cents abaixo"_u);
        {
            const auto sp = synthPitch (aMajor, -45.f, fs);
            const auto e = KeyDetector::estimate (sp.frames, sp.midis, fs);
            expect (e.confident, "confiança " + juce::String (e.confidence));
            expect (sameSet (e.key, e.scaleIndex, 9), "tom " + juce::String (e.key) + "/" + juce::String (e.scaleIndex));
            expectWithinAbsoluteError (e.tuningCents, -45.f, 8.f);

            // O método antigo (arredondar cada quadro) espalha as notas: muita duração cai fora da escala.
            std::array<double, 12> naive {};
            for (auto m : sp.midis) naive[(size_t) (((int) std::lround (m)) % 12)] += 1;
            double out = 0, all = 0;
            for (int p = 0; p < 12; ++p)
            { all += naive[(size_t) p]; if (! ((KeyDetector::majorMask >> ((p - 9 + 12) % 12)) & 1)) out += naive[(size_t) p]; }
            expect (out / all > 0.15, "o caso de teste precisa derrubar o método antigo");
        }

        beginTest ("Tom: frases terminando em Fá# escolhem Fá# menor e não Lá maior"_u);
        {
            const auto sp = synthPitch ({
                { 66, .5 }, { 69, .3 }, { 71, .3 }, { 73, .4 }, { 69, .3 }, { 66, .8 }, { P, .4 },
                { 64, .3 }, { 66, .3 }, { 68, .3 }, { 69, .3 }, { 71, .3 }, { 73, .4 }, { 66, .8 }, { P, .4 },
                { 74, .3 }, { 73, .3 }, { 69, .3 }, { 68, .3 }, { 66, .9 } }, 10.f, fs);
            const auto e = KeyDetector::estimate (sp.frames, sp.midis, fs);
            expect (e.confident);
            expectEquals (e.key, 6); expectEquals (e.scaleIndex, 2);
        }

        beginTest ("Tom: só pentatônica fica incerto, mas a resposta certa está entre as candidatas"_u);
        {
            const auto sp = synthPitch ({
                { 60, .4 }, { 62, .4 }, { 64, .4 }, { 67, .4 }, { 69, .4 }, { 67, .4 }, { 64, .4 }, { 60, .8 }, { P, .4 },
                { 69, .4 }, { 67, .4 }, { 64, .4 }, { 62, .4 }, { 60, .9 } }, 0.f, fs);
            const auto e = KeyDetector::estimate (sp.frames, sp.midis, fs);
            expect (! e.confident);
            expectEquals ((int) e.candidates.size(), 3);
            bool found = false;
            for (auto& c : e.candidates) found = found || sameSet (c.key, c.scaleIndex, 0);
            expect (found);
            expect (sameSet (e.key, e.scaleIndex, 0), "a primeira candidata deve ser Dó maior / Lá menor");
        }

        beginTest ("Tom: pouco material não afirma o tom"_u);
        {
            const auto sp = synthPitch ({ { 69, .3 }, { 71, .3 }, { 73, .4 } }, 0.f, fs);
            expect (! KeyDetector::estimate (sp.frames, sp.midis, fs).confident);
        }

        beginTest ("Analisar acha o tom de uma melodia cantada desafinada"_u);
        {
            std::vector<float> x;
            double ph = 0;
            for (auto [m, sec] : aMajor)
            {
                const int n = (int) (sec * kSr);
                const double hz = m < 0 ? 0 : 440.0 * std::pow (2.0, (m - 69 - 0.4) / 12.0);
                for (int i = 0; i < n; ++i)
                {
                    const double vib = hz * std::pow (2.0, 0.2 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.5 * i / kSr) / 12.0);
                    x.push_back (m < 0 ? 0.f : harmonicSample (ph, vib));
                }
            }
            while (x.size() < (size_t) (10 * kSr)) x.push_back (0.f);
            const auto r = milion::dsp::Assistant::analyse (x, kSr, false);
            expect (r.keyConfident, r.summary);
            expect (sameSet (r.key, r.scaleIndex, 9), r.summary);
            expect (r.summary.startsWith ("Tom: "), r.summary);
        }

        // Violão sintético: acordes com harmônicos, ataque de palhetada (ruído) e afinação deslocada.
        auto strum = [] (const std::vector<std::vector<int>>& chords, double secEach, float detuneCents, int loops)
        {
            std::vector<float> x;
            juce::Random rnd (7);
            for (int l = 0; l < loops; ++l)
                for (auto& ch : chords)
                {
                    const int n = (int) (secEach * kSr);
                    std::vector<double> ph (ch.size() * 8, 0.0);
                    for (int i = 0; i < n; ++i)
                    {
                        const double t = i / kSr, env = std::exp (-t * 1.2);
                        double v = 0;
                        for (size_t k = 0; k < ch.size(); ++k)
                        {
                            const double f0 = 440.0 * std::pow (2.0, (ch[k] - 69 + detuneCents / 100.0) / 12.0);
                            for (int h = 1; h <= 8; ++h)
                                v += std::sin (2.0 * juce::MathConstants<double>::pi * f0 * h * t) / h * std::exp (-t * 0.4 * h);
                        }
                        if (t < 0.03) v += (rnd.nextFloat() * 2 - 1) * 2.0 * (1 - t / 0.03);
                        x.push_back ((float) (0.08 * env * v));
                    }
                }
            while (x.size() < (size_t) (10 * kSr)) x.push_back (0.f);
            x.resize ((size_t) (10 * kSr));
            return x;
        };
        // Lá maior: A, D, E, F#m (com baixo).
        const std::vector<std::vector<int>> aChords { { 45, 57, 61, 64 }, { 50, 57, 62, 66 }, { 40, 56, 59, 64 }, { 42, 57, 61, 66 } };

        beginTest ("Tom: violão acha o tom pelos acordes"_u);
        {
            const auto r = milion::dsp::Assistant::analyse (strum (aChords, 1.25, 30.f, 2), kSr, true);
            logMessage ("violão: " + r.summary + " | cobertura " + juce::String (r.keyCandidates.empty() ? 0.f : r.keyCandidates[0].coverage)
                        + " / " + juce::String (r.keyCandidates.size() > 1 ? r.keyCandidates[1].coverage : 0.f));
            expect (r.keyConfident, r.summary);
            expect (sameSet (r.key, r.scaleIndex, 9), r.summary);
            expect (r.summary.contains ("Tom do violão: "_u), r.summary);
        }

        beginTest ("Tom: análises somam (violão + voz pentatônica resolve o tom)"_u);
        {
            // Voz só com Dó Ré Mi Sol Lá: sozinha fica incerta.
            std::vector<float> voice; double ph = 0;
            for (int rep = 0; rep < 2; ++rep)
                for (float m : { 60.f, 62.f, 64.f, 67.f, 69.f, 67.f, 64.f, 60.f, -1.f })
                    for (int i = 0; i < (int) (0.55 * kSr); ++i)
                        voice.push_back (m < 0 ? 0.f : harmonicSample (ph, 440.0 * std::pow (2.0, (m - 69) / 12.0)));
            voice.resize ((size_t) (10 * kSr), 0.f);
            const auto alone = milion::dsp::Assistant::analyse (voice, kSr, false);
            expect (! alone.keyConfident, alone.summary);

            // Base em Dó maior: C, F, G, Am.
            const auto g = milion::dsp::Assistant::analyse (strum ({ { 48, 60, 64, 67 }, { 41, 60, 65, 69 }, { 43, 59, 62, 67 }, { 45, 60, 64, 69 } }, 1.25, 0.f, 2), kSr, true);
            expectEquals (g.keyAnalyses, 1);
            const auto both = milion::dsp::Assistant::analyse (voice, kSr, false, &g.keyStats, g.keyAnalyses);
            expectEquals (both.keyAnalyses, 2);
            expect (both.keyConfident, both.summary);
            expect (sameSet (both.key, both.scaleIndex, 0), both.summary);
            expect (both.summary.contains ("somando 2"), both.summary);
        }

        beginTest ("Tom: recomeçar a contagem zera as análises somadas"_u);
        {
            milion::dsp::Assistant a;
            a.resetKeyHistory();
            expectEquals (a.keyHistoryCount(), 0);
        }

        beginTest ("Tom: botão mostra as candidatas e escolher aplica na afinação"_u);
        {
            MilionProcessor p;
            MilionEditor ed (p);
            expect (! ed.getKeyButton().isVisible());

            milion::dsp::AnalysisResult r;
            r.valid = true; r.key = 6; r.scaleIndex = 2; r.keyConfident = false;
            r.keyCandidates = { { 6, 2, 0.97f }, { 1, 2, 0.9f }, { 11, 1, 0.85f } };
            const float keyBefore = p.apvts.getRawParameterValue (milion::id::pitchKey)->load();
            p.applyAnalysis (r);
            expectEquals (p.apvts.getRawParameterValue (milion::id::pitchKey)->load(), keyBefore, "incerto não troca o tom");
            expectEquals ((int) p.keyCandidates.size(), 3);

            ed.timerCallbackForTests();
            expect (ed.getKeyButton().isVisible());
            expectEquals (ed.keyMenu().getNumItems(), 7); // título + 3 candidatas com as relativas

            p.chooseKey (6, 2);
            expectEquals ((int) p.apvts.getRawParameterValue (milion::id::pitchKey)->load(), 6);
            expectEquals ((int) p.apvts.getRawParameterValue (milion::id::pitchScale)->load(), 2);
            ed.timerCallbackForTests();
            expect (ed.getKeyButton().getButtonText().contains ("menor"), ed.getKeyButton().getButtonText());

            r.guitar = true; p.applyAnalysis (r);
            expect (p.keyCandidates.empty(), "violão ainda não tem candidatas");
        }
    }
};

// Proteção contra estouro: limitador true peak no fim da cadeia.
class ProtectionTests : public juce::UnitTest
{
public:
    ProtectionTests() : juce::UnitTest ("Proteção contra estouro"_u, "Milion") {}

    static float tpDb (const juce::AudioBuffer<float>& b, int start = 0)
    {
        float pk = 0;
        for (int c = 0; c < b.getNumChannels(); ++c)
            pk = std::max (pk, milion::dsp::Limiter::truePeak (b.getReadPointer (c), b.getNumSamples(), start, b.getNumSamples() - 64));
        return milion::dsp::gainToDb (pk);
    }

    // Seno em fs/4 com fase de 45°: as amostras ficam em 0,707 do pico, mas entre elas o sinal chega a 1.
    static juce::AudioBuffer<float> intersampleSine (float amp, double seconds = 0.5)
    {
        const int n = (int) (seconds * kSr);
        juce::AudioBuffer<float> b (2, n);
        for (int i = 0; i < n; ++i)
        {
            const float v = amp * (float) std::sin (juce::MathConstants<double>::halfPi * i + juce::MathConstants<double>::pi / 4);
            b.setSample (0, i, v); b.setSample (1, i, v * 0.8f);
        }
        return b;
    }

    void runTest() override
    {
        beginTest ("Sinal 12 dB acima do máximo não passa do teto, nem entre as amostras"_u);
        {
            milion::dsp::Limiter lim; lim.prepare (kSr);
            auto b = intersampleSine (4.f);
            lim.process (b.getArrayOfWritePointers(), 2, b.getNumSamples(), -1.f);
            const float out = tpDb (b, 4096);
            logMessage ("true peak de saída: " + juce::String (out, 2) + " dBTP");
            expectLessOrEqual (out, -0.9f);
            expectGreaterThan (out, -2.f, "não deve abaixar mais que o necessário");
            expect (lim.takeInputPeak() > 3.9f, "mede o pico verdadeiro de entrada");
        }

        beginTest ("Pico isolado (transiente) também fica abaixo do teto"_u);
        {
            milion::dsp::Limiter lim; lim.prepare (kSr);
            juce::AudioBuffer<float> b (2, 8192); b.clear();
            // Ataque de 3 kHz que começa do nada em +9,5 dB (como uma batida ou consoante forte).
            for (int i = 4000; i < 4400; ++i)
            {
                const float v = 3.f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 3000.0 * (i - 4000) / kSr) * std::exp (-(float) (i - 4000) / 200.f);
                b.setSample (0, i, v); b.setSample (1, i, -v);
            }
            lim.process (b.getArrayOfWritePointers(), 2, b.getNumSamples(), -1.f);
            expectLessOrEqual (tpDb (b), -0.9f);
        }

        beginTest ("Abaixo do teto o som passa intacto (só atrasado)"_u);
        {
            milion::dsp::Limiter lim; lim.prepare (kSr);
            auto in = voiceLike (1.0);
            in.applyGain (0.5f / std::max (0.01f, in.getMagnitude (0, in.getNumSamples())));
            auto b = in;
            lim.process (b.getArrayOfWritePointers(), 2, b.getNumSamples(), -1.f);
            const int lat = lim.lookaheadLatency();
            double e = 0;
            for (int i = lat; i < b.getNumSamples(); ++i) e = std::max (e, (double) std::abs (b.getSample (0, i) - in.getSample (0, i - lat)));
            expectLessThan ((float) e, 1.0e-6f);
            expectWithinAbsoluteError (lim.getGainReductionDb(), 0.f, 1.0e-4f);
        }

        beginTest ("Sem antecipação (baixa latência): sem atraso e com teto rígido"_u);
        {
            milion::dsp::Limiter lim; lim.prepare (kSr); lim.setLookahead (false);
            expectEquals (lim.latencySamples(), 0);
            auto b = intersampleSine (4.f);
            lim.process (b.getArrayOfWritePointers(), 2, b.getNumSamples(), -1.f);
            expectLessOrEqual (milion::dsp::gainToDb (b.getMagnitude (0, b.getNumSamples())), -1.f + 1.0e-4f);
        }

        // Tudo que soma volume no máximo: saída +24 dB, reverb, estéreo aberto e metade do som seco por cima.
        auto hot = [] (MilionProcessor& p, bool protect)
        {
            setParam (p, "outGain", 24.f); setParam (p, "rvbOn", 1); setParam (p, "rvbMix", 60.f);
            setParam (p, "width", 180.f); setParam (p, "mix", 60.f); setParam (p, "inGain", 6.f);
            setParam (p, "limOn", protect ? 1.f : 0.f);
        };
        const auto in = voiceLike (2.0);

        beginTest ("No plugin: som muito alto não passa de -1 dBTP com a proteção ligada (padrão)"_u);
        {
            MilionProcessor p;
            expect (p.apvts.getRawParameterValue ("limOn")->load() > 0.5f, "a proteção vem ligada");
            hot (p, true);
            const auto out = render (p, in);
            expect (allFinite (out));
            const float tp = tpDb (out, 2048);
            logMessage ("true peak com proteção: " + juce::String (tp, 2) + " dBTP");
            expectLessOrEqual (tp, -0.9f);
            expect (p.meters.saved.load(), "avisa que segurou picos");
            expect (! p.meters.clipped.load());
            p.resetClipIndicators();
            expect (! p.meters.saved.load());
        }

        beginTest ("No plugin: com a proteção desligada estoura e acende o aviso"_u);
        {
            MilionProcessor p; hot (p, false);
            const auto out = render (p, in);
            expectGreaterThan (milion::dsp::gainToDb (out.getMagnitude (0, out.getNumSamples())), 0.f);
            expect (p.meters.clipped.load(), "a luz de estouro acende");
        }

        beginTest ("No plugin: baixa latência também segura o pico"_u);
        {
            MilionProcessor p; p.setLowLatency (true); hot (p, true);
            const auto out = render (p, in);
            expectEquals (p.getLatencySamples(), 0);
            expectLessOrEqual (milion::dsp::gainToDb (out.getMagnitude (0, out.getNumSamples())), -1.f + 1.0e-4f);
        }

        beginTest ("Ligar ou desligar a proteção não muda a latência nem desalinha o som seco"_u);
        {
            MilionProcessor a; allOff (a);
            const auto outOff = render (a, in);
            const int latOff = a.getLatencySamples();
            MilionProcessor b; allOff (b); setParam (b, "limOn", 1);
            const auto outOn = render (b, in);
            expectEquals (b.getLatencySamples(), latOff);
            expectLessThan (residualDb (outOn, outOff), -80.f);
            // Mix 50%: seco e processado alinhados (sem filtro pente).
            MilionProcessor c; allOff (c); setParam (c, "mix", 50.f);
            expectLessThan (residualDb (render (c, in), outOff), -80.f);
        }

        beginTest ("Botão Proteção: estado, aviso de estouro e clique que liga e zera"_u);
        {
            MilionProcessor p;
            MilionEditor ed (p);
            auto& btn = ed.getProtectionButton();
            expect (btn.isVisible());
            btn.refresh();
            expectEquals (btn.getText(), juce::String ("Proteção ligada"_u));
            btn.click();
            expect (p.apvts.getRawParameterValue ("limOn")->load() < 0.5f);
            expectEquals (btn.getText(), juce::String ("Proteção desligada"_u));
            p.meters.clipped.store (true);
            btn.refresh();
            expect (btn.showsClip());
            expect (btn.getText().startsWith ("Estourou"));
            btn.click();
            expect (p.apvts.getRawParameterValue ("limOn")->load() > 0.5f, "um clique liga a proteção");
            expect (! p.meters.clipped.load(), "e apaga o aviso");
            expect (! btn.showsClip());
        }
    }
};

// Conflitos entre controles (análise de redundâncias): cada correção tem um teste aqui.
class ConflictTests : public juce::UnitTest
{
public:
    ConflictTests() : juce::UnitTest ("Conflitos entre controles"_u, "Milion") {}

    static int presetIndex (const juce::String& name)
    {
        const auto& all = milion::factoryPresets();
        for (int i = 0; i < (int) all.size(); ++i) if (all[(size_t) i].name == name) return i;
        return -1;
    }
    static float val (MilionProcessor& p, const char* pid) { return p.apvts.getRawParameterValue (pid)->load(); }

    // Voz com pausas, baixa (gravação fraca), com ruído de fundo constante.
    static juce::AudioBuffer<float> quietVoiceWithPauses (double seconds, float voiceGain, float noiseAmp)
    {
        auto b = voiceLike (seconds, 220.f, 0.f, 3);
        juce::Random rnd (11);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const bool pause = std::fmod (i / kSr, 2.0) > 1.2;
            const float v = (pause ? 0.f : b.getSample (0, i) * voiceGain) + noiseAmp * (rnd.nextFloat() * 2 - 1);
            b.setSample (0, i, v); b.setSample (1, i, v);
        }
        return b;
    }

    void runTest() override
    {
        const auto in = voiceLike (3.0);

        beginTest ("Trocar de preset mantém Tom, Escala, microfone e volume de entrada"_u);
        {
            MilionProcessor p;
            setParam (p, "pitchKey", 0); setParam (p, "pitchScale", 1); setParam (p, "micProfile", 3);
            setParam (p, "micAmount", 60); setParam (p, "inGain", 4); setParam (p, "autoLevelTarget", -22);
            const int harm = presetIndex ("Coro em 3ª e 5ª"_u);
            expect (harm >= 0);
            p.setCurrentProgram (harm);
            expect (val (p, "harmOn") > 0.5f, "o preset de harmonias aplica as harmonias");
            expectEquals ((int) val (p, "pitchKey"), 0, "o tom da música continua (senão as harmonias saem erradas)"_u);
            expectEquals ((int) val (p, "pitchScale"), 1);
            expectEquals ((int) val (p, "micProfile"), 3, "o microfone escolhido continua"_u);
            expectWithinAbsoluteError (val (p, "micAmount"), 60.f, 0.5f);
            expectWithinAbsoluteError (val (p, "inGain"), 4.f, 0.05f);
            expectWithinAbsoluteError (val (p, "autoLevelTarget"), -22.f, 0.3f);
            // Um preset que escolhe o microfone ainda escolhe.
            p.setCurrentProgram (presetIndex ("BM-800 Ajustado"));
            expectEquals ((int) val (p, "micProfile"), 1);
        }

        beginTest ("Preset sabe quando tem ajustes não salvos"_u);
        {
            MilionProcessor p; p.setCurrentProgram (2);
            expect (! p.isPresetModified());
            setParam (p, "pitchKey", 7); setParam (p, "inGain", -3);
            expect (! p.isPresetModified(), "Tom e ganho de entrada não são ajustes do preset"_u);
            setParam (p, "compThresh", -35);
            expect (p.isPresetModified());
            // Vai e volta com o projeto.
            juce::MemoryBlock mb; p.getStateInformation (mb);
            MilionProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
            expect (q.isPresetModified(), "o projeto reaberto lembra que havia ajustes não salvos"_u);
            p.markPresetClean();
            expect (! p.isPresetModified());
            // Trocar de modo (Voz/Violão) e voltar mantém o estado.
            setParam (p, "compThresh", -30);
            p.switchSource (1); p.switchSource (0);
            expect (p.isPresetModified());
        }

        beginTest ("Trocar de preset com ajustes não salvos pergunta antes"_u);
        {
            MilionProcessor p; p.setCurrentProgram (0);
            MilionEditor ed (p);
            const int start = p.getCurrentProgram();
            ed.stepPresetForTests (1);
            expect (p.getCurrentProgram() != start, "sem ajustes troca direto"_u);
            expect (! ed.isAskingAboutUnsavedPreset());

            const int now = p.getCurrentProgram();
            setParam (p, "rvbMix", 33);
            ed.timerCallbackForTests();
            expect (ed.getPresetButton().getButtonText().contains ("*"), "o nome do preset mostra que há ajustes"_u);
            ed.stepPresetForTests (1);
            expect (ed.isAskingAboutUnsavedPreset(), "com ajustes pergunta"_u);
            expectEquals (p.getCurrentProgram(), now, "e não troca enquanto não responder"_u);
            ed.answerUnsavedPreset (MilionEditor::KeepEditing);
            expect (! ed.isAskingAboutUnsavedPreset());
            expectEquals (p.getCurrentProgram(), now, "Cancelar mantém o preset e os ajustes"_u);
            expectWithinAbsoluteError (val (p, "rvbMix"), 33.f, 0.5f);

            ed.stepPresetForTests (1);
            ed.answerUnsavedPreset (MilionEditor::Discard);
            expect (p.getCurrentProgram() != now, "Descartar troca"_u);
            expect (! p.isPresetModified());
        }

        beginTest ("Processado abaixo de 100% não traz de volta a voz desafinada"_u);
        {
            auto setup = [] (MilionProcessor& p, float mix)
            {
                allOff (p); setParam (p, "pitchOn", 1); setParam (p, "pitchTranspose", 7); setParam (p, "mix", mix);
            };
            MilionProcessor a; setup (a, 100.f);
            MilionProcessor b; setup (b, 40.f);
            const auto full = render (a, in), part = render (b, in);
            expectLessThan (residualDb (full, part), -60.f, "só afinação: a parte seca já é a voz afinada"_u);
        }

        beginTest ("Saída vale também para a parte seca do Processado"_u);
        {
            MilionProcessor p; allOff (p); setParam (p, "mix", 0.f); setParam (p, "outGain", -6.f);
            const auto out = render (p, in);
            expectWithinAbsoluteError (rmsDb (out, 0, in.getNumSamples()), rmsDb (in) - 6.f, 0.2f);
        }

        beginTest ("Ouvir só as harmonias com Processado abaixo de 100% não vaza a voz principal"_u);
        {
            using milion::dsp::HarmonyListen;
            auto setup = [] (MilionProcessor& p, float mix)
            {
                allOff (p); setParam (p, "harmOn", 1); setParam (p, "pitchKey", 4); setParam (p, "pitchScale", 2);
                setParam (p, "mix", mix); p.setHarmonyListen (HarmonyListen::OnlyHarmonies);
            };
            MilionProcessor a; setup (a, 100.f);
            MilionProcessor b; setup (b, 50.f);
            const auto full = render (a, in);
            auto half = render (b, in);
            half.applyGain (2.f);
            expectLessThan (residualDb (full, half), -60.f, "metade do Processado = metade das harmonias, sem voz principal"_u);
        }

        beginTest ("Punch mistura sem aumentar o volume"_u);
        {
            MilionProcessor off; allOff (off);
            MilionProcessor on; allOff (on); setParam (on, "punchOn", 1); setParam (on, "punchAmount", 100); setParam (on, "punchDrive", 60);
            const float dOff = rmsDb (render (off, in), 0, in.getNumSamples()), dOn = rmsDb (render (on, in), 0, in.getNumSamples());
            logMessage ("Punch 100%: " + juce::String (dOn - dOff, 2) + " dB");
            expectLessThan (std::abs (dOn - dOff), 1.5f);
        }

        beginTest ("Compensação automática do compressor é conservadora"_u);
        {
            using milion::dsp::Compressor;
            expectLessOrEqual (Compressor::kMaxAutoMakeupDb, 9.f);
            Compressor c; c.prepare (kSr);
            Compressor::Settings s; s.threshDb = -50; s.ratio = 20; s.style = Compressor::Clean; s.autoMakeup = true;
            c.set (s);
            auto b = voiceLike (3.0);
            c.process (b.getArrayOfWritePointers(), 2, b.getNumSamples());
            expectLessOrEqual (c.getMakeupDb(), 9.f + 1.0e-3f);
        }

        beginTest ("Botão Proteção diz o que está somando volume"_u);
        {
            MilionProcessor p; allOff (p);
            expect (p.levelBoosters().isEmpty());
            setParam (p, "outGain", 6.f); setParam (p, "punchOn", 1); setParam (p, "punchAmount", 80);
            setParam (p, "width", 160);
            render (p, in);
            const auto b = p.levelBoosters();
            expect (b.joinIntoString (",").contains ("Saída"_u));
            expect (b.contains ("Punch"));
            expect (b.joinIntoString (",").contains ("Estéreo"_u));
            MilionEditor ed (p);
            expect (ed.getProtectionButton().boosterHint().contains ("Punch"));
        }

        beginTest ("Analisar de novo não soma a correção de tom outra vez"_u);
        {
            MilionProcessor p; p.setCurrentProgram (0);
            const float base = val (p, "presGain");
            milion::dsp::AnalysisResult r; r.valid = true; r.presDeltaDb = 3.f; r.airDeltaDb = -2.f;
            p.applyAnalysis (r);
            expectWithinAbsoluteError (val (p, "presGain"), base + 3.f, 0.11f);
            p.applyAnalysis (r);
            expectWithinAbsoluteError (val (p, "presGain"), base + 3.f, 0.11f, "a segunda análise parte do mesmo valor"_u);
            // Mexer à mão recomeça dali.
            setParam (p, "presGain", 0.f);
            p.applyAnalysis (r);
            expectWithinAbsoluteError (val (p, "presGain"), 3.f, 0.11f);
        }

        beginTest ("Analisar conta com a correção do microfone"_u);
        {
            using milion::dsp::Assistant;
            auto b = voiceLike (10.0, 220.f, 0.f, 5);
            std::vector<float> x ((size_t) b.getNumSamples());
            for (int i = 0; i < b.getNumSamples(); ++i) x[(size_t) i] = b.getSample (0, i);
            const auto plain = Assistant::analyse (x, kSr, false);
            // Um microfone cuja correção já realça 6 dB em 2-5 kHz: a análise deve pedir menos presença.
            const auto withMic = Assistant::analyse (x, kSr, false, nullptr, 0, [] (double hz) { return hz > 1800 && hz < 5500 ? 6.0 : 0.0; });
            expect (plain.valid && withMic.valid);
            expectLessThan (withMic.presDeltaDb, plain.presDeltaDb - 0.5f);
            // O processador passa a curva do microfone escolhido.
            MilionProcessor p; setParam (p, "micProfile", 1); setParam (p, "micAmount", 100);
            p.prepareToPlay (kSr, kBlock);
            expectWithinAbsoluteError (p.inputCorrectionDb (5500.0), -3.0, 1.0);
        }

        beginTest ("Gate adaptativo fecha no ruído mesmo com o Ganho auto subindo uma gravação baixa"_u);
        {
            const auto x = quietVoiceWithPauses (8.0, 0.08f, 0.0006f); // voz ~-40 dB, ruído ~-70 dB
            auto run = [&] (bool gateOn)
            {
                MilionProcessor p; allOff (p);
                setParam (p, "autoLevel", 1); setParam (p, "autoLevelTarget", -18);
                setParam (p, "gateOn", gateOn ? 1.f : 0.f); setParam (p, "gateAuto", 1); setParam (p, "gateThresh", -90);
                setParam (p, "gateRange", 30);
                return render (p, x);
            };
            const auto open = run (false), gated = run (true);
            // Última pausa (7,2 s a 8 s), sem o começo (fim da frase).
            const int s0 = (int) (7.35 * kSr), len = (int) (0.6 * kSr);
            const float nOpen = rmsDb (open, s0, len), nGated = rmsDb (gated, s0, len);
            logMessage ("ruído na pausa: sem gate " + juce::String (nOpen, 1) + " dB, com gate " + juce::String (nGated, 1) + " dB");
            expectLessThan (nGated, nOpen - 4.f, "o gate deveria fechar nas pausas (antes ficava aberto: 0 dB)"_u);
        }

        beginTest ("Com o redutor de ruído ligado pela análise, o gate só entra com ruído muito alto"_u);
        {
            milion::dsp::AnalysisResult r; r.valid = true; r.noiseFloorDb = -55.f; r.activeRmsDb = -20.f;
            MilionProcessor p; setParam (p, "micProfile", 0); p.applyAnalysis (r);
            expect (val (p, "dnOn") > 0.5f);
            expect (val (p, "gateOn") < 0.5f);
            r.noiseFloorDb = -45.f;
            MilionProcessor q; setParam (q, "micProfile", 0); q.applyAnalysis (r);
            expect (val (q, "dnOn") > 0.5f && val (q, "gateOn") > 0.5f);
            r.noiseFloorDb = -62.f;
            MilionProcessor z; setParam (z, "micProfile", 0); z.applyAnalysis (r);
            expect (val (z, "dnOn") < 0.5f && val (z, "gateOn") > 0.5f, "ruído moderado: só o gate"_u);
        }

        beginTest ("De-esser vem depois dos realces de agudo"_u);
        {
            // Voz com "s" (ruído agudo por cima): realçar o agudo no EQ visual faz o de-esser trabalhar mais.
            auto x = voiceLike (3.0);
            juce::Random rnd (8);
            for (int i = 0; i < x.getNumSamples(); ++i)
            {
                const float sib = std::fmod (i / kSr, 0.5) < 0.12 ? 0.05f * (rnd.nextFloat() * 2 - 1) : 0.f;
                for (int c = 0; c < 2; ++c) x.setSample (c, i, x.getSample (c, i) + sib);
            }
            auto gr = [&] (float shelfDb)
            {
                MilionProcessor p; allOff (p); setParam (p, "dsOn", 1); setParam (p, "dsFreq", 6500); setParam (p, "dsThresh", -12);
                setParam (p, "dsRange", 20);
                setParam (p, "veqOn", 1);
                setParam (p, milion::veqId (5, milion::VeqField::Gain), shelfDb);
                setParam (p, milion::veqId (5, milion::VeqField::Freq), 5000);
                const auto out = render (p, x);
                // Energia de agudo (diferença entre amostras realça o "s"): com o de-esser depois do EQ,
                // o realce não volta inteiro.
                juce::AudioBuffer<float> d (2, x.getNumSamples());
                for (int c = 0; c < 2; ++c)
                    for (int i = 1; i < x.getNumSamples(); ++i) d.setSample (c, i, out.getSample (c, i) - out.getSample (c, i - 1));
                return rmsDb (d, 1, x.getNumSamples() - 1);
            };
            const float flat = gr (0.f), boosted = gr (12.f);
            logMessage ("agudo com +12 dB no EQ visual: " + juce::String (boosted - flat, 2) + " dB");
            expectLessThan (boosted - flat, 10.f, "o de-esser segura parte do realce (antes dele, passava ~11 dB)"_u);
        }

        beginTest ("Gráfico do EQ soma a correção do microfone e as macros"_u);
        {
            MilionProcessor p; p.prepareToPlay (kSr, kBlock);
            milion::ui::EqGraph g (p);
            const double before = g.totalResponseDb (5500.0);
            setParam (p, "micProfile", 1); setParam (p, "micAmount", 100);
            expectWithinAbsoluteError (g.totalResponseDb (5500.0) - before, -3.0, 1.0);
            setParam (p, "macroBright", 100);
            expectGreaterThan (g.totalResponseDb (10000.0), before + 5.0);
        }

        beginTest ("Nomes que não se confundem"_u);
        {
            MilionProcessor p;
            expectEquals (p.apvts.getParameter ("autoLevel")->getName (64), juce::String ("Ganho automático"_u));
            auto* style = dynamic_cast<juce::AudioParameterChoice*> (p.apvts.getParameter ("compStyle"));
            expect (style != nullptr && style->choices[5] == "Limitador de voz");
        }
    }
};

// =================================================================================================
// Nota arrastada na aba Afinação: tem que tocar na DAW, não só na prévia interna.
class ForcedNoteTests : public juce::UnitTest
{
public:
    ForcedNoteTests() : juce::UnitTest ("Nota forçada toca na DAW"_u, "Milion") {}

    static int mode (MilionProcessor& p) { return (int) std::lround (p.apvts.getRawParameterValue ("pitchMode")->load()); }
    static void forceNote (MilionProcessor& p)
    {
        // Lá3 cantado (57) arrastado para Dó#4 (61) durante toda a gravação.
        const juce::SpinLock::ScopedLockType sl (p.notes.lock);
        p.notes.notes = { { 0.0, 4.0, 57.f, 61.f, 0.f, true } };
    }
    static void tuneManual (MilionProcessor& p)
    {
        allOff (p);
        setParam (p, "pitchOn", 1); setParam (p, "pitchMode", 1); setParam (p, "pitchSpeed", 0);
    }

    void runTest() override
    {
        using Head = HarmonySectionTests::FakeHead;
        const auto in = voiceLike (4.0, 220.f);

        beginTest ("No modo Manual a nota forçada sai na reprodução da DAW"_u);
        {
            MilionProcessor p; tuneManual (p); forceNote (p);
            Head head;
            const float m = measuredMidi (HarmonySectionTests::renderWithHead (p, in, head));
            logMessage ("ouvido na DAW: " + juce::String (m, 2) + " (alvo 61)");
            expectWithinAbsoluteError (m, 61.f, 0.15f);
        }

        beginTest ("Trocar de preset não tira a edição da reprodução"_u);
        {
            MilionProcessor p; tuneManual (p); forceNote (p);
            p.setCurrentProgram (2); // os presets voltam tudo ao padrão, que é o Automático
            expectEquals (mode (p), 1, "o preset voltou para o Automático e a nota forçada sumiu da DAW"_u);
            p.setCurrentProgram (5);
            expectEquals (mode (p), 1);
        }

        beginTest ("Sem notas editadas o preset continua escolhendo o modo"_u);
        {
            MilionProcessor p; setParam (p, "pitchMode", 1);
            p.setCurrentProgram (2);
            expectEquals (mode (p), 0);
        }

        beginTest ("Editar notas no piano-roll passa para o modo Manual"_u);
        {
            MilionProcessor p; forceNote (p);
            milion::ui::PitchEditor ed (p);
            setParam (p, "pitchMode", 0);
            ed.snapToScale();
            expectEquals (mode (p), 1);
            setParam (p, "pitchMode", 0);
            ed.resetTargets();
            expectEquals (mode (p), 1);
        }

        beginTest ("A nota editada começa no mesmo instante na DAW e na prévia"_u);
        {
            // Lá3 o tempo todo; só a partir de 1,5 s a nota foi puxada para Dó#4. Antes a DAW
            // começava a afinar ~23 ms antes da nota (pegando o fim da nota anterior), porque o
            // redutor de ruído atrasa a voz antes do afinador e o motor achava que ela era mais nova.
            using namespace milion::dsp;
            const double edit = 1.5;
            // A voz entra em 0,5 s: a entrada serve de régua para alinhar as duas saídas
            // (a prévia sai com o próprio atraso do afinador).
            auto voice = voiceLike (4.0, 220.f);
            voice.clear (0, (int) (0.5 * kSr));
            auto setNotes = [&] (NoteStore& ns)
            {
                const juce::SpinLock::ScopedLockType sl (ns.lock);
                ns.notes = { { 0.0, edit, 57.f, 57.f, 0.f, true }, { edit, 4.0, 57.f, 61.f, 0.f, true } };
            };

            MilionProcessor p; tuneManual (p); setNotes (p.notes);
            Head head;
            const auto daw = HarmonySectionTests::renderWithHead (p, voice, head);

            PitchCapture cap; NoteStore notes; setNotes (notes);
            cap.ensureAudio (kSr, 10.0);
            for (int pos = 0; pos < voice.getNumSamples(); pos += kBlock)
                cap.pushAudio ((double) pos / kSr, voice.getReadPointer (0, pos), std::min (kBlock, voice.getNumSamples() - pos));
            PitchCorrector::Settings ps; ps.manual = true; ps.speedMs = 0;
            PreviewPlayer pl (cap, notes);
            pl.prepareOffline (kSr, kBlock);
            expect (pl.startOffline (0.0, ps, 0.f));
            juce::AudioBuffer<float> prev (2, voice.getNumSamples()), blk (2, kBlock);
            prev.clear();
            for (int pos = 0; pos + kBlock <= voice.getNumSamples(); pos += kBlock)
            {
                pl.renderBlock (blk.getArrayOfWritePointers(), 2, kBlock);
                for (int c = 0; c < 2; ++c) prev.copyFrom (c, pos, blk, c, 0, kBlock);
            }

            const double oDaw = onsetTime (daw), oPrev = onsetTime (prev);
            const double tDaw = riseTime (daw, edit - 0.3) - (oDaw - 0.5), tPrev = riseTime (prev, edit - 0.3 + oPrev - 0.5) - (oPrev - 0.5);
            logMessage ("subida na DAW " + juce::String (tDaw, 4) + " s, na prévia " + juce::String (tPrev, 4) + " s (nota em 1,5 s; entradas em "_u
                        + juce::String (oDaw, 4) + " e " + juce::String (oPrev, 4) + " s)");
            expectWithinAbsoluteError (tDaw, tPrev, 0.006, "a DAW afina num instante diferente da prévia"_u);
            expectGreaterThan (tDaw, edit - 0.006, "a DAW começa a afinar antes da nota editada"_u);
        }
    }

    // Instante (s) em que o som começa (primeira amostra acima de -40 dB).
    static double onsetTime (const juce::AudioBuffer<float>& b)
    {
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (std::abs (b.getSample (0, i)) > 0.01f) return i / kSr;
        return -1;
    }

    // Instante (s) em que a altura passa do meio do caminho entre Lá3 e Dó#4, por YIN em passos de 1 ms.
    static double riseTime (const juce::AudioBuffer<float>& b, double from)
    {
        milion::dsp::YinDetector yin; yin.prepare (kSr);
        const int dec = yin.decimation(), w = yin.decimatedWindow(), step = (int) (kSr * 0.001);
        std::vector<float> d ((size_t) w);
        for (int start = (int) (from * kSr); start + w * dec < b.getNumSamples(); start += step)
        {
            for (int i = 0; i < w; ++i)
            {
                float s = 0; for (int k = 0; k < dec; ++k) s += b.getSample (0, start + i * dec + k);
                d[(size_t) i] = s / (float) dec;
            }
            const auto r = yin.analyse (d.data());
            if (r.voiced && milion::dsp::hzToMidi (r.hz) > 59.f) return (start + 0.5 * w * dec) / kSr;
        }
        return -1;
    }
};

// ---------------------------------------------------------------------------------------------
// Espaço: reverb (decaimento por faixa, estéreo, estabilidade) e dobra.
namespace space
{
using milion::dsp::FdnReverb;

std::array<std::vector<float>, 2> runReverb (const FdnReverb::Settings& s, const std::vector<float>& inL, const std::vector<float>& inR, int extra)
{
    FdnReverb rv;
    rv.prepare (kSr);
    rv.set (s);
    const int n = (int) inL.size() + extra;
    std::array<std::vector<float>, 2> out { std::vector<float> ((size_t) n), std::vector<float> ((size_t) n) };
    std::vector<float> a (kBlock), b (kBlock), wl (kBlock), wr (kBlock), duck (kBlock, 1.0f);
    for (int pos = 0; pos < n; pos += kBlock)
    {
        const int m = std::min (kBlock, n - pos);
        for (int i = 0; i < m; ++i)
        {
            const size_t k = (size_t) (pos + i);
            a[(size_t) i] = k < inL.size() ? inL[k] : 0.f;
            b[(size_t) i] = k < inR.size() ? inR[k] : 0.f;
        }
        const float* in[2] = { a.data(), b.data() };
        float* wet[2] = { wl.data(), wr.data() };
        rv.process (in, wet, duck.data(), m);
        for (int i = 0; i < m; ++i) { out[0][(size_t) (pos + i)] = wl[(size_t) i]; out[1][(size_t) (pos + i)] = wr[(size_t) i]; }
    }
    return out;
}

// Tempo de decaimento (RT60) de uma faixa de 1/2 oitava em volta de fc: curva de Schroeder,
// reta entre -5 e -25 dB, extrapolada para 60 dB.
double bandRt60 (const std::vector<float>& x, double fc)
{
    milion::dsp::Biquad f1, f2;
    f1.set (milion::dsp::BiquadCoeffs::bandPass (kSr, fc, 2.8));
    f2.set (milion::dsp::BiquadCoeffs::bandPass (kSr, fc, 2.8));
    std::vector<double> e (x.size());
    for (size_t i = 0; i < x.size(); ++i) { const double y = f2.process (f1.process (x[i])); e[i] = y * y; }
    for (size_t i = e.size() - 1; i-- > 0;) e[i] += e[i + 1];
    const double total = e[0];
    double t5 = -1, t25 = -1;
    for (size_t i = 0; i < e.size(); ++i)
    {
        const double db = 10.0 * std::log10 (e[i] / total + 1e-30);
        if (t5 < 0 && db <= -5.0) t5 = (double) i / kSr;
        if (t25 < 0 && db <= -25.0) { t25 = (double) i / kSr; break; }
    }
    return (t5 < 0 || t25 < 0) ? -1.0 : 3.0 * (t25 - t5);
}

double correlation (const std::vector<float>& a, const std::vector<float>& b, size_t from, size_t to)
{
    double ab = 0, aa = 0, bb = 0;
    for (size_t i = from; i < to; ++i) { ab += (double) a[i] * b[i]; aa += (double) a[i] * a[i]; bb += (double) b[i] * b[i]; }
    return ab / std::sqrt (aa * bb + 1e-30);
}
} // namespace space

class SpaceTests : public juce::UnitTest
{
public:
    SpaceTests() : juce::UnitTest ("Espaço: reverb e dobra"_u, "Milion") {}

    void runTest() override
    {
        using namespace space;
        using milion::dsp::DecayFilter;

        beginTest ("Decaimento por faixa: o filtro de cada linha bate com os tempos pedidos");
        {
            DecayFilter f;
            const double len = 2000;
            f.set (kSr, len, 3.0, 1.5, 0.5, 250.0, 4000.0);
            const double gL = DecayFilter::gainFor (kSr, len, 3.0), gM = DecayFilter::gainFor (kSr, len, 1.5), gH = DecayFilter::gainFor (kSr, len, 0.5);
            expectWithinAbsoluteError (f.magnitude (kSr, 30.0), gL, 0.02 * gL);
            expectWithinAbsoluteError (f.magnitude (kSr, 1000.0), gM, 0.06 * gM);
            expectWithinAbsoluteError (f.magnitude (kSr, 18000.0), gH, 0.04 * gH);
            double worst = 0;
            for (double hz = 10; hz < 22000; hz *= 1.05) worst = std::max (worst, f.magnitude (kSr, hz));
            expect (worst < 1.0, "ganho por volta sempre abaixo de 1 (estável)"_u);
        }

        beginTest ("Linhas do reverb com comprimentos primos e diferentes");
        {
            FdnReverb rv; rv.prepare (kSr);
            for (int type : { 1, 2, 5 })
            {
                FdnReverb::Settings s; s.type = type; rv.set (s);
                std::set<int> seen;
                for (int k = 0; k < FdnReverb::L; ++k)
                {
                    const int v = (int) rv.lineLength (k);
                    bool prime = v > 2;
                    for (int d = 2; d * d <= v && prime; ++d) prime = v % d != 0;
                    expect (prime, "linha " + juce::String (k) + " = " + juce::String (v));
                    seen.insert (v);
                }
                expectEquals ((int) seen.size(), FdnReverb::L);
            }
        }

        beginTest ("Tempo de decaimento medido bate com o Decaimento, graves e agudos seguem os multiplicadores");
        {
            std::vector<float> imp (64, 0.f); imp[0] = 1.f;
            for (int type : { FdnReverb::Hall, FdnReverb::Room, FdnReverb::Plate })
            {
                FdnReverb::Settings s; s.type = type; s.decayS = 2.0f; s.predelayMs = 0; s.lowCutHz = 20; s.mod01 = 0.3f;
                s.bassMult = 1.0f; s.highMult = 1.0f; s.dampHz = 4000;
                auto flat = runReverb (s, imp, imp, (int) (kSr * 5));
                const double t1k = bandRt60 (flat[0], 1000.0);
                const juce::String nm = "tipo " + juce::String (type) + ": ";
                expect (t1k > 1.6 && t1k < 2.5, nm + "RT60 em 1 kHz = " + juce::String (t1k, 2) + " s (pedido 2 s)");

                s.bassMult = 2.0f; s.highMult = 0.35f; s.dampHz = 3000;
                auto shaped = runReverb (s, imp, imp, (int) (kSr * 8));
                const double lo = bandRt60 (shaped[0], 90.0), mid = bandRt60 (shaped[0], 1000.0), hi = bandRt60 (shaped[0], 9000.0);
                expect (lo > 1.5 * mid, nm + "graves 2x: " + juce::String (lo, 2) + " s contra " + juce::String (mid, 2) + " s");
                expect (hi > 0 && hi < 0.6 * mid, nm + "agudos 0,35x: " + juce::String (hi, 2) + " s contra " + juce::String (mid, 2) + " s");
            }
        }

        beginTest ("Cauda estéreo: esquerda e direita descorrelacionadas mesmo com entrada mono"_u);
        {
            juce::Random rnd (7);
            std::vector<float> burst ((size_t) (kSr * 0.05));
            for (auto& v : burst) v = 0.3f * (rnd.nextFloat() * 2 - 1);
            for (int type : { FdnReverb::Plate, FdnReverb::Room, FdnReverb::Hall, FdnReverb::Cathedral })
            {
                FdnReverb::Settings s; s.type = type; s.decayS = 2.0f; s.predelayMs = 0;
                auto o = runReverb (s, burst, burst, (int) (kSr * 2));
                const double c = correlation (o[0], o[1], (size_t) (kSr * 0.15), (size_t) (kSr * 1.5));
                expect (std::abs (c) < 0.35, "tipo " + juce::String (type) + ": correlação "_u + juce::String (c, 2));
            }
        }

        beginTest ("Reflexões iniciais: Sala tem energia nos primeiros 50 ms, Plate não precisa delas"_u);
        {
            std::vector<float> imp (64, 0.f); imp[0] = 1.f;
            FdnReverb::Settings s; s.type = FdnReverb::Room; s.predelayMs = 0; s.lowCutHz = 20;
            auto o = runReverb (s, imp, imp, (int) (kSr * 0.06));
            double early = 0;
            for (size_t i = 0; i < (size_t) (kSr * 0.05); ++i) early += o[0][i] * o[0][i];
            expect (early > 1e-3, "energia inicial " + juce::String (early));
        }

        beginTest ("Estável no extremo: Catedral, 10 s, graves 2x, sem estourar nem travar"_u);
        {
            juce::Random rnd (11);
            std::vector<float> noise ((size_t) kSr);
            for (auto& v : noise) v = 0.5f * (rnd.nextFloat() * 2 - 1);
            for (int type : { FdnReverb::Cathedral, FdnReverb::Plate, FdnReverb::Shimmer })
            {
                FdnReverb::Settings s; s.type = type; s.decayS = 10.0f; s.bassMult = 2.0f; s.highMult = 1.0f; s.size01 = 1.0f; s.mod01 = 1.0f;
                auto o = runReverb (s, noise, noise, (int) (kSr * 20));
                float peak = 0; bool finite = true;
                for (int c = 0; c < 2; ++c) for (float v : o[(size_t) c]) { finite = finite && std::isfinite (v); peak = std::max (peak, std::abs (v)); }
                expect (finite, "sem NaN");
                expect (peak < 4.0f, "pico " + juce::String (peak));
                double first = 0, last = 0;
                for (size_t i = (size_t) (kSr * 1.5); i < (size_t) (kSr * 2.5); ++i) first += o[0][i] * o[0][i];
                for (size_t i = o[0].size() - (size_t) kSr; i < o[0].size(); ++i) last += o[0][i] * o[0][i];
                expect (last < first * 0.1, "a cauda cai depois que a entrada para");
            }
        }

        beginTest ("Dobra: desafinação nunca passa do pedido e o movimento não se repete"_u);
        {
            milion::dsp::Doubler d;
            d.prepare (kSr);
            for (float cents : { 4.f, 8.f, 30.f })
            {
                d.set (0.5f, 0.8f, cents, 18.f);
                const int n = (int) (kSr * 12);
                std::vector<float> l ((size_t) kBlock, 0.1f), r ((size_t) kBlock, 0.1f);
                std::array<std::vector<double>, 2> traj;
                for (int pos = 0; pos < n; pos += kBlock)
                {
                    float* io[2] = { l.data(), r.data() };
                    for (int i = 0; i < kBlock; ++i)
                    {
                        d.process (io, 1);
                        for (size_t k = 0; k < 2; ++k) traj[k].push_back (d.currentDelay (k));
                    }
                }
                const double maxDev = std::pow (2.0, cents / 1200.0) - 1.0;
                for (size_t k = 0; k < 2; ++k)
                {
                    double worst = 0, minD = 1e9;
                    for (size_t i = 1; i < traj[k].size(); ++i)
                    {
                        worst = std::max (worst, std::abs (traj[k][i] - traj[k][i - 1]));
                        minD = std::min (minD, traj[k][i]);
                    }
                    expect (worst <= maxDev * 1.05, juce::String (cents) + " cents: desvio "_u + juce::String (worst / maxDev, 2) + "x do pedido");
                    expect (worst >= maxDev * 0.3, "chega perto do desvio pedido");
                    expect (minD >= 18.0 * (k == 0 ? 1.0 : 1.37) * 0.001 * kSr - 1.0, "nunca abaixo do atraso escolhido");
                    // Um seno a 0,6 Hz se repetiria a cada ~1,64 s: aqui o trecho seguinte é diferente.
                    const size_t lag = (size_t) (kSr / 0.61);
                    double diff = 0, span = 0;
                    for (size_t i = 0; i + lag < traj[k].size(); i += 64)
                    { diff += std::abs (traj[k][i + lag] - traj[k][i]); span = std::max (span, traj[k][i]); }
                    diff /= (double) ((traj[k].size() - lag) / 64);
                    expect (diff > 0.1 * d.excursionSamples (k), "movimento não periódico"_u);
                }
            }
        }
    }
};


// ---------------------------------------------------------------------------------------------
// Dinâmica: de-esser com antecipação e banda inteira, filtro e saturação do compressor,
// relaxamento da Proteção e Nivelador acompanhando a música.
namespace dyn
{
// Amplitude de uma frequência (Goertzel) no trecho [from, to).
double toneAmp (const std::vector<float>& x, double hz, size_t from, size_t to)
{
    const double w = 2.0 * juce::MathConstants<double>::pi * hz / kSr, c = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (size_t i = from; i < to; ++i) { const double s0 = x[i] + c * s1 - s2; s2 = s1; s1 = s0; }
    const double re = s1 - s2 * std::cos (w), im = s2 * std::sin (w);
    return 2.0 * std::sqrt (re * re + im * im) / (double) (to - from);
}

// Voz grave contínua + um "s" (ruído agudo) que começa de repente em 0,5 s e dura 80 ms.
std::array<std::vector<float>, 2> sibilantTake (double seconds = 1.0)
{
    const int n = (int) (kSr * seconds);
    std::array<std::vector<float>, 2> x { std::vector<float> ((size_t) n), std::vector<float> ((size_t) n) };
    juce::Random rnd (5);
    milion::dsp::Biquad hp1, hp2;
    hp1.set (milion::dsp::BiquadCoeffs::highPass (kSr, 5000.0, 0.707));
    hp2.set (milion::dsp::BiquadCoeffs::highPass (kSr, 5000.0, 0.707));
    const int s0 = (int) (0.5 * kSr), s1 = s0 + (int) (0.08 * kSr);
    for (int i = 0; i < n; ++i)
    {
        const float tone = 0.2f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 200.0 * i / kSr);
        const float hiss = hp2.process (hp1.process (rnd.nextFloat() * 2 - 1));
        const float v = tone + (i >= s0 && i < s1 ? 0.5f * hiss : 0.0f);
        x[0][(size_t) i] = v; x[1][(size_t) i] = v;
    }
    return x;
}

std::array<std::vector<float>, 2> runDeEsser (milion::dsp::DeEsser& d, std::array<std::vector<float>, 2> x, bool enabled = true)
{
    for (size_t pos = 0; pos < x[0].size(); pos += (size_t) kBlock)
    {
        const int m = (int) std::min ((size_t) kBlock, x[0].size() - pos);
        float* io[2] = { x[0].data() + pos, x[1].data() + pos };
        d.process (io, 2, m, enabled);
    }
    return x;
}

double energy (const std::vector<float>& x, size_t from, size_t to)
{
    double e = 0;
    for (size_t i = from; i < to; ++i) e += (double) x[i] * x[i];
    return e;
}
} // namespace dyn

namespace eqc
{
double goertzel (const std::vector<float>& x, double hz, size_t from, size_t to)
{
    const double w = 2.0 * juce::MathConstants<double>::pi * hz / kSr, c = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (size_t i = from; i < to; ++i) { const double s0 = x[i] + c * s1 - s2; s2 = s1; s1 = s0; }
    const double re = s1 - s2 * std::cos (w), im = s2 * std::sin (w);
    return 2.0 * std::sqrt (re * re + im * im) / (double) (to - from);
}

std::vector<float> sine (double hz, float amp, double seconds)
{
    std::vector<float> x ((size_t) (seconds * kSr));
    for (size_t i = 0; i < x.size(); ++i) x[i] = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * (double) i / kSr);
    return x;
}

// Passa um sinal mono (copiado nos 2 canais) por um processador estéreo em blocos.
template <typename Fn>
std::vector<float> runStereo (std::vector<float> x, Fn&& fn)
{
    std::vector<float> r = x;
    for (size_t pos = 0; pos < x.size(); pos += (size_t) kBlock)
    {
        const int m = (int) std::min ((size_t) kBlock, x.size() - pos);
        float* io[2] = { x.data() + pos, r.data() + pos };
        fn (io, m);
    }
    return x;
}

// IR de "caixa" bem escura: passa-baixa de um polo em 800 Hz, 50 ms.
juce::AudioBuffer<float> darkIr (double sr = 48000.0)
{
    juce::AudioBuffer<float> ir (1, (int) (0.05 * sr));
    const float a = (float) std::exp (-2.0 * juce::MathConstants<double>::pi * 800.0 / sr);
    float y = 0;
    for (int i = 0; i < ir.getNumSamples(); ++i) { y = (i == 0 ? 1.0f - a : 0.0f) + a * y; ir.setSample (0, i, y); }
    return ir;
}

// Toca a mistura 300 Hz + 8 kHz pelo amp limpo e devolve a razão (dB) 8 kHz / 300 Hz na saída.
double ampHighRatioDb (milion::dsp::AmpSim& amp, int cab)
{
    milion::dsp::AmpSim::Settings st; st.type = milion::dsp::AmpSim::Clean; st.drive01 = 0; st.cab = cab;
    amp.set (st);
    auto lo = sine (300.0, 0.05f, 1.5), hi = sine (8000.0, 0.05f, 1.5);
    for (size_t i = 0; i < lo.size(); ++i) lo[i] += hi[i];
    const auto y = runStereo (lo, [&] (float** io, int m) { amp.process (io, m); });
    const size_t a = (size_t) (0.7 * kSr), b = y.size();
    return 20.0 * std::log10 (goertzel (y, 8000.0, a, b) / std::max (1e-12, goertzel (y, 300.0, a, b)));
}

// Espera a convolução trocar de IR (o carregamento roda em segundo plano).
void settleConvolution (milion::dsp::AmpSim& amp)
{
    std::vector<float> z ((size_t) kBlock, 0.f), z2 = z;
    for (int k = 0; k < 40; ++k)
    {
        float* io[2] = { z.data(), z2.data() };
        amp.process (io, kBlock);
        juce::Thread::sleep (10);
    }
}
} // namespace eqc

class EqCleanTests : public juce::UnitTest
{
public:
    EqCleanTests() : juce::UnitTest ("EQ e limpeza: EQ dinâmico, filtros fiéis, redutor e gabinete IR"_u, "Milion") {}

    void runTest() override
    {
        using namespace eqc;
        using milion::dsp::BiquadCoeffs;

        beginTest ("Filtros matched: sino em 12 kHz fica igual ao analógico (o bilinear esmaga)"_u);
        {
            for (double f0 : { 10000.0, 14000.0 })
            {
                const auto m = BiquadCoeffs::peak (kSr, f0, 1.0, 6.0), b = BiquadCoeffs::peakBilinear (kSr, f0, 1.0, 6.0);
                double errM = 0, errB = 0;
                for (double f : { f0 * 0.7, f0, std::min (f0 * 1.3, 19000.0) })
                {
                    const double an = BiquadCoeffs::analogPeakDb (f0, 1.0, 6.0, f);
                    errM = std::max (errM, std::abs (m.magnitudeDb (kSr, f) - an));
                    errB = std::max (errB, std::abs (b.magnitudeDb (kSr, f) - an));
                }
                logMessage ("sino " + juce::String (f0, 0) + " Hz: erro matched " + juce::String (errM, 2) + " dB, bilinear " + juce::String (errB, 2) + " dB");
                expect (errM < 1.0, "matched longe do analógico");
                expect (errM < errB, "matched devia ser mais fiel que o bilinear");
            }
            // Nos médios os dois são praticamente iguais (presets antigos soam igual).
            const auto m = BiquadCoeffs::peak (kSr, 1000.0, 1.0, 6.0), b = BiquadCoeffs::peakBilinear (kSr, 1000.0, 1.0, 6.0);
            for (double f : { 500.0, 1000.0, 2000.0 })
                expectWithinAbsoluteError (m.magnitudeDb (kSr, f), b.magnitudeDb (kSr, f), 0.1);
            // Ganho zero é transparente e shelves acertam os extremos.
            expectWithinAbsoluteError (BiquadCoeffs::peak (kSr, 3000.0, 2.0, 0.0).magnitudeDb (kSr, 3000.0), 0.0, 1e-6);
            expectWithinAbsoluteError (BiquadCoeffs::highShelf (kSr, 8000.0, 0.7, 6.0).magnitudeDb (kSr, 20000.0), 6.0, 0.8);
            expectWithinAbsoluteError (BiquadCoeffs::lowShelf (kSr, 150.0, 0.7, -4.0).magnitudeDb (kSr, 20.0), -4.0, 0.5);
        }

        beginTest ("EQ dinâmico: a banda só corta quando a faixa passa do limiar"_u);
        {
            using Veq = milion::dsp::VisualEq<4>;
            auto gainAt = [&] (bool dynamic, float amp)
            {
                Veq eq; eq.prepare (kSr);
                std::array<milion::dsp::VeqBandSettings, 4> bands {};
                bands[0].on = true; bands[0].type = Veq::Bell; bands[0].freq = 3000.f; bands[0].gainDb = -9.f; bands[0].q = 1.5f;
                bands[0].dynamic = dynamic; bands[0].threshDb = -30.f;
                eq.set (bands, true);
                const auto x = sine (3000.0, amp, 1.0);
                const auto y = runStereo (x, [&] (float** io, int m) { eq.process (io, 2, m); });
                const size_t a = (size_t) (0.5 * kSr);
                return 20.0 * std::log10 (goertzel (y, 3000.0, a, y.size()) / goertzel (x, 3000.0, a, x.size()));
            };
            const double quiet = gainAt (true, 0.003f), loud = gainAt (true, 0.3f), fixedQuiet = gainAt (false, 0.003f);
            logMessage ("dinâmica baixa "_u + juce::String (quiet, 2) + " dB, alta " + juce::String (loud, 2) + " dB, fixa " + juce::String (fixedQuiet, 2) + " dB");
            expect (std::abs (quiet) < 0.5, "abaixo do limiar a banda dinâmica não devia mexer");
            expect (loud < -7.0, "acima do limiar a banda dinâmica devia cortar quase tudo");
            expect (fixedQuiet < -8.0, "banda comum corta sempre");
            expectEquals (Veq::dynamicAmount (-40.f, -30.f), 0.f);
            expectEquals (Veq::dynamicAmount (-15.f, -30.f), 1.f);
        }

        beginTest ("Redutor de ruído: tira o chiado e mantém a nota"_u);
        {
            milion::dsp::Denoiser d; d.prepare (kSr); d.set (true, 18.f, 0.5f, 0.5f);
            auto x = sine (440.0, 0.2f, 4.0);
            juce::Random rnd (11);
            std::vector<float> noiseOnly (x.size());
            for (size_t i = 0; i < x.size(); ++i) { noiseOnly[i] = 0.01f * (rnd.nextFloat() * 2 - 1); x[i] += noiseOnly[i]; }
            const auto y = runStereo (x, [&] (float** io, int m) { d.process (io, 2, m); });
            const size_t lat = (size_t) milion::dsp::Denoiser::latencySamples(), a = (size_t) (2.0 * kSr);
            // Ruído = tudo acima de 3 kHz (a nota é 440 Hz, sem harmônicos).
            auto hiRms = [&] (const std::vector<float>& v, size_t from)
            {
                milion::dsp::Biquad h1, h2; h1.set (BiquadCoeffs::highPass (kSr, 3000.0, 0.707)); h2.set (BiquadCoeffs::highPass (kSr, 3000.0, 0.707));
                double e = 0; size_t k = 0;
                for (size_t i = 0; i < v.size(); ++i) { const float z = h2.process (h1.process (v[i])); if (i >= from) { e += z * z; ++k; } }
                return 10.0 * std::log10 (e / (double) k + 1e-20);
            };
            const double cut = hiRms (x, a) - hiRms (y, a + lat);
            const double tone = 20.0 * std::log10 (goertzel (y, 440.0, a + lat, y.size()) / goertzel (x, 440.0, a, x.size() - lat));
            logMessage ("chiado -" + juce::String (cut, 1) + " dB, nota " + juce::String (tone, 2) + " dB");
            expect (cut > 10.0, "o chiado devia cair pelo menos 10 dB");
            expect (std::abs (tone) < 1.5, "a nota devia passar inteira");
        }

        beginTest ("Aprender ruído: 2 s de ruído viram o perfil, que vai junto com o projeto"_u);
        {
            MilionProcessor a; allOff (a);
            setParam (a, milion::id::dnOn, 1);
            a.prepareToPlay (kSr, kBlock);
            a.learnNoise();
            expect (a.isLearningNoise());
            juce::AudioBuffer<float> noise (2, (int) (2.6 * kSr));
            juce::Random rnd (3);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < noise.getNumSamples(); ++i) noise.setSample (c, i, 0.02f * (rnd.nextFloat() * 2 - 1));
            render (a, noise);
            expect (! a.isLearningNoise(), "devia terminar de aprender em 2 s");
            expect (a.hasNoiseProfile(), "perfil aprendido");
            const auto prof = a.noiseProfile();
            expect (prof.size() > 100);

            // Gabinete IR junto: as amostras vão no projeto.
            a.setCabIr (darkIr(), 48000.0, "Caixa teste");
            juce::MemoryBlock mb; a.getStateInformation (mb);
            MilionProcessor b; b.setStateInformation (mb.getData(), (int) mb.getSize());
            b.prepareToPlay (kSr, kBlock);
            juce::AudioBuffer<float> blk (2, kBlock); blk.clear(); juce::MidiBuffer midi;
            b.processBlock (blk, midi);
            expect (b.hasNoiseProfile(), "o perfil devia voltar com o projeto");
            const auto prof2 = b.noiseProfile();
            expectEquals ((int) prof2.size(), (int) prof.size());
            if (prof2.size() == prof.size()) expectWithinAbsoluteError (prof2[50].second, prof[50].second, prof[50].second * 1e-4f + 1e-12f);
            expectEquals (b.getCabIrName(), juce::String ("Caixa teste"));
            expect (b.hasCabIr(), "o IR devia voltar com o projeto");

            // Esquecer volta a medir sozinho e some do projeto.
            b.forgetNoise(); b.forgetCabIr();
            b.processBlock (blk, midi);
            expect (! b.hasNoiseProfile(), "esquecer devia tirar o perfil");
            juce::MemoryBlock mb2; b.getStateInformation (mb2);
            MilionProcessor c; c.setStateInformation (mb2.getData(), (int) mb2.getSize());
            c.prepareToPlay (kSr, kBlock); c.processBlock (blk, midi);
            expect (! c.hasNoiseProfile(), "perfil esquecido voltou do projeto"); expect (! c.hasCabIr(), "IR esquecido voltou do projeto");
        }

        beginTest ("Gabinete por arquivo (IR): o som do arquivo substitui a caixa simulada"_u);
        {
            using milion::dsp::AmpSim;
            AmpSim none; none.prepare (kSr, kBlock);
            const double ratioNone = ampHighRatioDb (none, AmpSim::NoCab);
            // Sem arquivo carregado, "Arquivo (IR)" soa como sem gabinete.
            AmpSim empty; empty.prepare (kSr, kBlock);
            expectWithinAbsoluteError (ampHighRatioDb (empty, AmpSim::FileIr), ratioNone, 0.01);

            AmpSim withIr; withIr.prepare (kSr, kBlock);
            withIr.loadIr (darkIr(), 48000.0);
            expect (withIr.hasFileIr());
            settleConvolution (withIr);
            const double ratioIr = ampHighRatioDb (withIr, AmpSim::FileIr);
            logMessage ("8 kHz/300 Hz: sem gabinete " + juce::String (ratioNone, 1) + " dB, com IR escuro " + juce::String (ratioIr, 1) + " dB");
            expect (ratioIr < ratioNone - 15.0, "o IR escuro devia tirar os agudos");

            // Arquivo de verdade: grava um .wav e carrega pelo processador (liga o gabinete Arquivo).
            auto f = juce::File::createTempFile (".wav");
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), 48000.0, 1, 24, {}, 0));
                expect (w != nullptr);
                const auto ir = darkIr();
                if (w != nullptr) w->writeFromAudioSampleBuffer (ir, 0, ir.getNumSamples());
            }
            MilionProcessor p;
            expect (p.loadCabIr (f), "devia ler o .wav");
            expectEquals ((int) p.apvts.getRawParameterValue (milion::id::ampCab)->load(), (int) AmpSim::FileIr);
            expect (p.getCabIrName().isNotEmpty());
            f.deleteFile();
            expect (! p.loadCabIr (juce::File::createTempFile (".wav")), "arquivo vazio não é IR");
        }
    }
};

namespace afin
{
using milion::dsp::PitchNote;

// Voz sintética com altura variando no tempo (midiAt(t)), 8 harmônicos, mais ruído opcional.
std::vector<float> sungLine (double seconds, std::function<float (double)> midiAt, float noise = 0.f, unsigned seed = 2)
{
    std::vector<float> x ((size_t) (seconds * kSr));
    juce::Random rnd ((juce::int64) seed);
    double ph = 0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / kSr;
        const float m = midiAt (t);
        double v = 0;
        if (m > 0)
        {
            for (int h = 1; h <= 8; ++h) v += std::sin (ph * h) / h;
            ph += 2.0 * juce::MathConstants<double>::pi * 440.0 * std::pow (2.0, (m - 69.0) / 12.0) / kSr;
        }
        x[i] = (float) (0.15 * v) + noise * (rnd.nextFloat() * 2 - 1);
    }
    return x;
}

// Roda o motor de afinação no modo manual com as notas dadas (tempo da DAW = tempo do sinal).
juce::AudioBuffer<float> runManual (const juce::AudioBuffer<float>& in, const std::vector<PitchNote>& notes, float globalFormant = 0)
{
    milion::dsp::PitchEngine e; milion::dsp::NoteStore store;
    store.notes = notes;
    e.notes = &store;
    e.prepare (kSr);
    e.settings.manual = true; e.settings.speedMs = 20; e.formantSemis = globalFormant;
    juce::AudioBuffer<float> out (1, in.getNumSamples());
    out.copyFrom (0, 0, in, 0, 0, in.getNumSamples());
    const int lat = e.getLatency();
    for (int pos = 0; pos < out.getNumSamples(); pos += 512)
    {
        const int n = std::min (512, out.getNumSamples() - pos);
        e.setHostTime ((double) (pos - lat) / kSr, true);
        e.process (out.getWritePointer (0) + pos, n);
    }
    // Alinha (tira a latência) para comparar com a entrada.
    juce::AudioBuffer<float> al (1, in.getNumSamples() - lat);
    al.copyFrom (0, 0, out, 0, lat, al.getNumSamples());
    return al;
}

// Centróide espectral (Hz) de um trecho.
double centroid (const juce::AudioBuffer<float>& b, int from, int len)
{
    constexpr int order = 13, N = 1 << order;
    juce::dsp::FFT fft (order);
    double num = 0, den = 0;
    for (int s = from; s + N <= from + len; s += N / 2)
    {
        std::vector<float> buf (2 * N, 0.f);
        for (int i = 0; i < N; ++i)
            buf[(size_t) i] = b.getSample (0, s + i) * (float) (0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * i / N));
        fft.performFrequencyOnlyForwardTransform (buf.data());
        for (int k = 1; k < N / 2; ++k) { const double hz = k * kSr / N; if (hz < 100 || hz > 5000) continue; const double pw = (double) buf[(size_t) k] * buf[(size_t) k]; num += hz * pw; den += pw; }
    }
    return num / std::max (den, 1e-12);
}
} // namespace afin

class TuningEditTests : public juce::UnitTest
{
public:
    TuningEditTests() : juce::UnitTest ("Afinação: deriva x vibrato, volume e formante por nota, pYIN"_u, "Milion") {}

    void runTest() override
    {
        using namespace afin;
        using milion::dsp::DriftFilter;
        using milion::ui::PitchEditor;

        beginTest ("Deriva e vibrato se controlam separados"_u);
        {
            // Nota em 60 cantada com deriva lenta (+-0,4 st a 0,25 Hz) e vibrato (+-0,5 st a 5,5 Hz).
            auto amp = [&] (float flatten, float vib, double hz)
            {
                PitchNote n; n.start = 0; n.end = 4; n.detected = 60; n.target = 62; n.flatten = flatten; n.vibrato = vib;
                DriftFilter f; const float dt = 0.005f;
                double re = 0, im = 0; int k = 0;
                for (int i = 0; i < 2600; ++i)
                {
                    const double t = i * dt;
                    const float sung = 60.f + 0.4f * (float) std::sin (2 * juce::MathConstants<double>::pi * 0.25 * t)
                                     + 0.5f * (float) std::sin (2 * juce::MathConstants<double>::pi * 5.5 * t);
                    const float y = n.corrected (sung, f.process (sung, dt)) - 62.f;
                    if (t < 1.0) continue; // passa a entrada da nota
                    re += y * std::cos (2 * juce::MathConstants<double>::pi * hz * t); im += y * std::sin (2 * juce::MathConstants<double>::pi * hz * t); ++k;
                }
                return 2.0 * std::sqrt (re * re + im * im) / k;
            };
            const double vibKeep = amp (1.f, 1.f, 5.5), vibOff = amp (0.f, 0.f, 5.5), vibDouble = amp (1.f, 2.f, 5.5);
            const double driftKeep = amp (0.f, 0.f, 0.25), driftOff = amp (1.f, 1.f, 0.25);
            logMessage ("vibrato: mantido " + juce::String (vibKeep, 2) + ", tirado " + juce::String (vibOff, 2) + ", dobrado " + juce::String (vibDouble, 2)
                        + " | deriva: mantida " + juce::String (driftKeep, 2) + ", tirada " + juce::String (driftOff, 2));
            expect (vibKeep > 0.4 && vibKeep < 0.6, "vibrato 100% devia passar como cantou");
            expect (vibOff < 0.1, "vibrato 0% devia sair quase reto");
            expect (vibDouble > 0.85, "vibrato 200% devia dobrar");
            expect (driftKeep > 0.3, "deriva 0% devia manter o deslize lento");
            expect (driftOff < 0.12, "deriva 100% devia tirar a maior parte do deslize lento");
        }

        beginTest ("Volume por nota muda só a nota escolhida"_u);
        {
            const auto in = voiceLike (3.0, 220.f);
            PitchNote a; a.start = 0.2; a.end = 1.4; a.detected = 57; a.target = 57;
            PitchNote b = a; b.start = 1.6; b.end = 2.9; b.gainDb = -6.f;
            const auto plain = runManual (in, { a, [&] { auto c = b; c.gainDb = 0; return c; }() });
            const auto quiet = runManual (in, { a, b });
            const int s1 = (int) (0.5 * kSr), s2 = (int) (1.9 * kSr), len = (int) (0.6 * kSr);
            const float d1 = rmsDb (quiet, s1, len) - rmsDb (plain, s1, len), d2 = rmsDb (quiet, s2, len) - rmsDb (plain, s2, len);
            logMessage ("nota sem ajuste " + juce::String (d1, 2) + " dB, nota com -6 dB " + juce::String (d2, 2) + " dB");
            expectWithinAbsoluteError (d1, 0.f, 0.2f);
            expectWithinAbsoluteError (d2, -6.f, 0.6f);
        }

        beginTest ("Formante por nota clareia o timbre sem mudar a altura"_u);
        {
            // Vogal sintética: 220 Hz rica em harmônicos passando por uma ressonância em 800 Hz.
            const auto raw = voiceLike (2.5, 220.f);
            juce::AudioBuffer<float> in (2, raw.getNumSamples());
            {
                milion::dsp::Biquad bp; bp.set (milion::dsp::BiquadCoeffs::peak (kSr, 800.0, 3.0, 18.0));
                milion::dsp::Biquad lp; lp.set (milion::dsp::BiquadCoeffs::lowPass (kSr, 1500.0, 0.707));
                juce::Random rnd (4);
                double ph = 0;
                for (int i = 0; i < in.getNumSamples(); ++i)
                {
                    double v = 0;
                    for (int h = 1; h <= 30; ++h) v += std::sin (ph * h);
                    ph += 2.0 * juce::MathConstants<double>::pi * 220.0 / kSr;
                    const float y = lp.process (bp.process ((float) (0.01 * v)));
                    in.setSample (0, i, y); in.setSample (1, i, y);
                }
            }
            PitchNote n; n.start = 0.1; n.end = 2.4; n.detected = 57; n.target = 57;
            const auto plain = runManual (in, { n });
            n.formant = 4.f;
            const auto bright = runManual (in, { n });
            const int s = (int) (0.5 * kSr), len = (int) (1.5 * kSr);
            const double c0 = centroid (plain, s, len), c1 = centroid (bright, s, len);
            logMessage ("centróide "_u + juce::String (c0, 0) + " Hz -> " + juce::String (c1, 0) + " Hz");
            expect (c1 > c0 * 1.1, "formante +4 devia subir o centróide");
            juce::AudioBuffer<float> st (2, bright.getNumSamples());
            st.copyFrom (0, 0, bright, 0, 0, bright.getNumSamples()); st.copyFrom (1, 0, bright, 0, 0, bright.getNumSamples());
            expectWithinAbsoluteError (measuredMidi (st), 57.f, 0.15f);
        }

        beginTest ("Notas salvas: vibrato, volume e formante; projetos antigos mantêm o som"_u);
        {
            MilionProcessor a;
            {
                const juce::SpinLock::ScopedLockType sl (a.notes.lock);
                PitchNote n; n.start = 1; n.end = 2; n.detected = 57; n.target = 59; n.flatten = 0.7f; n.vibrato = 1.5f; n.gainDb = -3.f; n.formant = 2.f;
                a.notes.notes.push_back (n);
            }
            juce::MemoryBlock mb; a.getStateInformation (mb);
            MilionProcessor b; b.setStateInformation (mb.getData(), (int) mb.getSize());
            expectEquals ((int) b.notes.notes.size(), 1);
            if (! b.notes.notes.empty())
            {
                const auto& n = b.notes.notes[0];
                expectWithinAbsoluteError (n.vibrato, 1.5f, 1e-4f);
                expectWithinAbsoluteError (n.gainDb, -3.f, 1e-4f);
                expectWithinAbsoluteError (n.formant, 2.f, 1e-4f);
            }
            // Projeto antigo (sem "v"): firmeza 70% tirava 70% do vibrato também.
            std::unique_ptr<juce::XmlElement> state (MilionProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize()));
            if (auto* nx = state->getChildByName ("Notes"))
                for (auto* e : nx->getChildIterator()) { e->removeAttribute ("v"); e->removeAttribute ("g"); e->removeAttribute ("fm"); }
            juce::MemoryBlock old; MilionProcessor::copyXmlToBinary (*state, old);
            MilionProcessor c; c.setStateInformation (old.getData(), (int) old.getSize());
            if (! c.notes.notes.empty())
            {
                expectWithinAbsoluteError (c.notes.notes[0].vibrato, 0.3f, 1e-4f);
                expectWithinAbsoluteError (c.notes.notes[0].gainDb, 0.f, 1e-6f);
            }
        }

        beginTest ("pYIN: curva certa com vibrato e sem voz nas pausas"_u);
        {
            auto line = [] (double t)
            {
                if (t < 0.3 || t > 1.7) return -1.f;
                return 57.f + 0.5f * (float) std::sin (2 * juce::MathConstants<double>::pi * 5.5 * t) + (t > 1.0 ? 3.f : 0.f);
            };
            const auto x = sungLine (2.0, line, 0.0005f);
            const auto tr = milion::dsp::PYin::analyse (x.data(), (int) x.size(), kSr, 0.0);
            int voicedIn = 0, inside = 0, voicedOut = 0, outside = 0;
            double err = 0;
            for (auto& f : tr)
            {
                const double t = f.time;
                const bool edge = std::abs (t - 0.3) < 0.06 || std::abs (t - 1.7) < 0.06 || std::abs (t - 1.0) < 0.04;
                if (edge) continue;
                const float truth = line (t);
                if (truth > 0) { ++inside; if (f.midi >= 0) { ++voicedIn; err += std::abs (f.midi - truth); } }
                else { ++outside; if (f.midi >= 0) ++voicedOut; }
            }
            const double meanErr = err / std::max (1, voicedIn);
            logMessage ("pYIN: com voz " + juce::String (voicedIn) + "/" + juce::String (inside) + ", erro médio "_u + juce::String (meanErr * 100, 1)
                        + " cents, falsos " + juce::String (voicedOut) + "/" + juce::String (outside));
            expect (voicedIn >= inside * 0.97, "devia achar a voz em quase todos os quadros");
            expect (meanErr < 0.15, "altura devia bater com a cantada");
            expect (voicedOut <= outside / 50, "pausas deviam ficar sem voz");
        }

        beginTest ("pYIN segura a nota em voz soprada (com muito ar)"_u);
        {
            auto line = [] (double t) { return t < 0.2 || t > 2.8 ? -1.f : 60.f; };
            const auto x = sungLine (3.0, line, 0.06f, 9);
            if (juce::SystemStats::getEnvironmentVariable ("MILION_BENCH", {}).isNotEmpty())
            {
                const auto big = sungLine (180.0, [] (double t) { return 57.f + (float) std::fmod (t, 5.0); }, 0.01f);
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                milion::dsp::PYin::analyse (big.data(), (int) big.size(), kSr, 0.0);
                logMessage ("pYIN 3 min: " + juce::String (juce::Time::getMillisecondCounterHiRes() - t0, 0) + " ms");
            }
            const auto tr = milion::dsp::PYin::analyse (x.data(), (int) x.size(), kSr, 0.0);
            int inside = 0, ok = 0, octave = 0;
            for (auto& f : tr)
            {
                if (f.time < 0.3 || f.time > 2.7) continue;
                ++inside;
                if (f.midi >= 0 && std::abs (f.midi - 60.f) < 0.5f) ++ok;
                if (f.midi >= 0 && std::abs (f.midi - 60.f) > 6.f) ++octave;
            }
            // Para comparar: o YIN comum (limiar fixo) nos mesmos quadros.
            milion::dsp::YinDetector yin; yin.prepare (kSr);
            const int dec = yin.decimation(), w = yin.decimatedWindow();
            std::vector<float> d ((size_t) w);
            int yinOk = 0, yinN = 0;
            for (int s = (int) (0.3 * kSr); s + w * dec < (int) (2.7 * kSr); s += (int) (0.01 * kSr))
            {
                for (int j = 0; j < w; ++j) d[(size_t) j] = x[(size_t) (s + j * dec)];
                const auto r = yin.analyse (d.data());
                ++yinN;
                if (r.voiced && std::abs (milion::dsp::hzToMidi (r.hz) - 60.f) < 0.5f) ++yinOk;
            }
            logMessage ("voz soprada: pYIN " + juce::String (ok) + "/" + juce::String (inside) + " (oitava errada " + juce::String (octave)
                        + "), YIN " + juce::String (yinOk) + "/" + juce::String (yinN));
            expect (ok >= inside * 0.9, "pYIN devia manter a nota");
            expect (octave == 0, "sem erro de oitava");
            expect ((double) ok / inside >= (double) yinOk / yinN, "pYIN devia ir no mínimo tão bem quanto o YIN");
        }

        beginTest ("Gravar melodia usa o pYIN e divide as notas"_u);
        {
            auto line = [] (double t) { return t < 0.2 ? -1.f : t < 1.0 ? 57.f : t < 1.1 ? -1.f : t < 2.0 ? 60.f : -1.f; };
            const auto x = sungLine (2.3, line, 0.001f);
            auto tr = milion::dsp::cleanPitchTrace (milion::dsp::PYin::analyse (x.data(), (int) x.size(), kSr, 5.0));
            const auto notes = PitchEditor::segment (tr);
            expectEquals ((int) notes.size(), 2);
            if (notes.size() == 2)
            {
                expectWithinAbsoluteError (notes[0].detected, 57.f, 0.1f);
                expectWithinAbsoluteError (notes[1].detected, 60.f, 0.1f);
                expectWithinAbsoluteError (notes[0].start, 5.2, 0.05);
                expectWithinAbsoluteError (notes[1].end, 7.0, 0.05);
            }
        }
    }
};

class DynamicsTests : public juce::UnitTest
{
public:
    DynamicsTests() : juce::UnitTest ("Dinâmica: de-esser, compressor, Proteção e Nivelador"_u, "Milion") {}

    void runTest() override
    {
        using namespace dyn;
        using milion::dsp::DeEsser;

        beginTest ("De-esser desligado: o som passa igual, só atrasado pela antecipação"_u);
        {
            DeEsser d; d.prepare (kSr); d.set (6000.f, -12.f, 10.f, false);
            const auto in = sibilantTake();
            const auto out = runDeEsser (d, in, false);
            const int la = d.latencySamples();
            expectEquals (la, (int) std::lround (DeEsser::kLookaheadMs * 0.001 * kSr));
            double err = 0;
            for (size_t i = (size_t) la; i < in[0].size(); ++i) err = std::max (err, (double) std::abs (out[0][i] - in[0][i - (size_t) la]));
            expectLessThan (err, 1.0e-6, "atraso exato"_u);
        }

        beginTest ("Antecipação: o começo do 's' já sai reduzido"_u);
        {
            const auto in = sibilantTake();
            auto onsetDb = [&] (bool lookahead)
            {
                DeEsser d; d.prepare (kSr); d.setLookahead (lookahead); d.set (6000.f, -12.f, 12.f, false);
                const auto out = runDeEsser (d, in);
                const size_t la = (size_t) d.latencySamples(), s0 = (size_t) (0.5 * kSr), w = (size_t) (0.003 * kSr);
                auto highs = [] (const std::vector<float>& x)
                {
                    milion::dsp::Biquad f1, f2; std::vector<float> y (x.size());
                    f1.set (milion::dsp::BiquadCoeffs::highPass (kSr, 3000.0, 0.707)); f2.set (milion::dsp::BiquadCoeffs::highPass (kSr, 3000.0, 0.707));
                    for (size_t i = 0; i < x.size(); ++i) y[i] = f2.process (f1.process (x[i]));
                    return y;
                };
                return 10.0 * std::log10 (energy (highs (out[0]), s0 + la, s0 + la + w) / energy (highs (in[0]), s0, s0 + w));
            };
            const double with = onsetDb (true), without = onsetDb (false);
            expectLessThan (with, without - 2.0, "primeiros 3 ms: com antecipação "_u + juce::String (with, 1) + " dB, sem "_u + juce::String (without, 1) + " dB");
        }

        beginTest ("Banda inteira abaixa a voz toda no 's'; Só agudos deixa o grave intacto"_u);
        {
            const auto in = sibilantTake();
            auto lowDuringS = [&] (int mode)
            {
                DeEsser d; d.prepare (kSr); d.set (6000.f, -12.f, 10.f, false, mode);
                const auto out = runDeEsser (d, in);
                const size_t la = (size_t) d.latencySamples(), s0 = (size_t) (0.52 * kSr) + la, s1 = (size_t) (0.57 * kSr) + la;
                return 20.0 * std::log10 (toneAmp (out[0], 200.0, s0, s1) / 0.2);
            };
            const double split = lowDuringS (DeEsser::HighsOnly), wide = lowDuringS (DeEsser::Wideband);
            expectWithinAbsoluteError (split, 0.0, 0.5, "só agudos: grave "_u + juce::String (split, 2) + " dB");
            expectLessThan (wide, -2.0, "banda inteira: grave "_u + juce::String (wide, 2) + " dB");
        }

        beginTest ("Filtro do detector: grave forte não afunda a compressão"_u);
        {
            auto grWith = [] (float hpHz)
            {
                milion::dsp::Compressor c; c.prepare (kSr);
                milion::dsp::Compressor::Settings st; st.threshDb = -24; st.ratio = 4; st.style = milion::dsp::Compressor::Clean; st.detectorHpHz = hpHz;
                c.set (st);
                std::vector<float> l ((size_t) kBlock), r ((size_t) kBlock);
                double ph = 0, ph2 = 0; float gr = 0;
                for (int b = 0; b < 80; ++b)
                {
                    for (int i = 0; i < kBlock; ++i)
                    {
                        l[(size_t) i] = r[(size_t) i] = (float) (0.5 * std::sin (ph) + 0.05 * std::sin (ph2));
                        ph += 2.0 * juce::MathConstants<double>::pi * 50.0 / kSr; ph2 += 2.0 * juce::MathConstants<double>::pi * 1000.0 / kSr;
                    }
                    float* io[2] = { l.data(), r.data() };
                    c.process (io, 2, kBlock);
                    gr = c.getGainReductionDb();
                }
                return gr;
            };
            const float off = grWith (0.f), on = grWith (150.f);
            expectGreaterThan (off, 6.f, "sem filtro o grave comprime: "_u + juce::String (off, 1) + " dB");
            expectLessThan (on, off * 0.35f, "com filtro: "_u + juce::String (on, 1) + " dB"_u);
        }

        beginTest ("Saturação do FET e do Vintage sem aliasing (ADAA)"_u);
        {
            for (int style : { milion::dsp::Compressor::Fet, milion::dsp::Compressor::Vintage })
            {
                const float k = style == milion::dsp::Compressor::Fet ? 1.6f : 1.2f;
                milion::dsp::Compressor c; c.prepare (kSr);
                milion::dsp::Compressor::Settings st; st.threshDb = 0; st.ratio = 1; st.autoMakeup = false; st.style = style;
                c.set (st);
                const int n = (int) kSr;
                std::vector<float> x ((size_t) n), naive ((size_t) n);
                for (int i = 0; i < n; ++i)
                {
                    x[(size_t) i] = (float) (0.95 * std::sin (2.0 * juce::MathConstants<double>::pi * 6000.0 * i / kSr));
                    naive[(size_t) i] = std::tanh (k * x[(size_t) i]) / k;
                }
                std::vector<float> y = x, y2 = x;
                for (int pos = 0; pos < n; pos += kBlock)
                {
                    float* io[2] = { y.data() + pos, y2.data() + pos };
                    c.process (io, 2, std::min (kBlock, n - pos));
                }
                // 5ª harmônica (30 kHz) dobra para 14,1 kHz; 7ª (42 kHz) para 2,1 kHz.
                for (double alias : { 14100.0, 2100.0 })
                {
                    const double a = toneAmp (y, alias, 4096, (size_t) n), b = toneAmp (naive, alias, 4096, (size_t) n);
                    expectLessThan (20.0 * std::log10 (a / b), -6.0, "estilo "_u + juce::String (style) + ", alias em "_u + juce::String (alias) + " Hz");
                }
            }
        }

        beginTest ("Proteção: pico isolado solta rápido, trecho denso solta devagar"_u);
        {
            milion::dsp::Limiter lim; lim.prepare (kSr);
            const int n = (int) (kSr * 0.6), spike = (int) (0.2 * kSr);
            std::vector<float> l ((size_t) n, 0.3f), r ((size_t) n, 0.3f);
            for (int i = spike; i < spike + 20; ++i) l[(size_t) i] = r[(size_t) i] = 2.0f;
            std::vector<float> gr;
            for (int pos = 0; pos < n; pos += 32)
            {
                float* io[2] = { l.data() + pos, r.data() + pos };
                lim.process (io, 2, std::min (32, n - pos), -1.0f, true);
                gr.push_back (lim.getGainReductionDb());
            }
            const size_t at = (size_t) ((spike + (int) (0.15 * kSr)) / 32);
            expectLessThan (gr[at], 0.5f, "150 ms depois do pico isolado: "_u + juce::String (gr[at], 2) + " dB");

            // Trecho denso: picos a cada 12 ms. A redução varia pouco entre os picos (não bombeia).
            milion::dsp::Limiter dense; dense.prepare (kSr);
            const int m = (int) (kSr * 2.0);
            std::vector<float> a ((size_t) m), b ((size_t) m);
            for (int i = 0; i < m; ++i) a[(size_t) i] = b[(size_t) i] = (i % (int) (0.012 * kSr)) < 40 ? 1.8f : 0.5f;
            float lo = 100, hi = -100;
            for (int pos = 0; pos < m; pos += 16)
            {
                float* io[2] = { a.data() + pos, b.data() + pos };
                dense.process (io, 2, std::min (16, m - pos), -1.0f, true);
                if (pos > (int) (1.0 * kSr)) { lo = std::min (lo, dense.getGainReductionDb()); hi = std::max (hi, dense.getGainReductionDb()); }
            }
            expectLessThan (hi - lo, 3.0f, "variação da redução no trecho denso: "_u + juce::String (hi - lo, 2) + " dB");
        }

        beginTest ("Nivelador acompanha a música da entrada lateral"_u);
        {
            auto riderGain = [] (float follow)
            {
                milion::dsp::VocalRider rd; rd.prepare (kSr); rd.set (0.7f, 6.0f, 60.0f); rd.setMusicFollow (follow);
                const auto voice = voiceLike (16.0);
                juce::Random rnd (3);
                std::vector<float> l ((size_t) kBlock), r ((size_t) kBlock), ml ((size_t) kBlock);
                float sum = 0; int cnt = 0;
                const int n = voice.getNumSamples();
                for (int pos = 0; pos + kBlock <= n; pos += kBlock)
                {
                    const bool loud = pos > (int) (10.0 * kSr);
                    for (int i = 0; i < kBlock; ++i)
                    {
                        l[(size_t) i] = voice.getSample (0, pos + i); r[(size_t) i] = voice.getSample (1, pos + i);
                        ml[(size_t) i] = (loud ? 0.1f : 0.05f) * (rnd.nextFloat() * 2 - 1);
                    }
                    const float* sc[1] = { ml.data() };
                    rd.music (sc, 1, kBlock);
                    float* io[2] = { l.data(), r.data() };
                    rd.process (io, 2, kBlock, -90.f);
                    if (pos > (int) (12.0 * kSr)) { sum += rd.getMusicOffsetDb(); ++cnt; }
                }
                return sum / (float) std::max (1, cnt);
            };
            const float none = riderGain (0.f), full = riderGain (1.f);
            expectWithinAbsoluteError (none, 0.f, 0.01f);
            expectGreaterThan (full, 3.0f, "base 6 dB mais alta: alvo sobe "_u + juce::String (full, 2) + " dB");
        }

        beginTest ("Plugin: entrada lateral opcional para a música"_u);
        {
            MilionProcessor p;
            expectEquals (p.getBusCount (true), 2);
            auto layout = p.getBusesLayout();
            expect (layout.getChannelSet (true, 1).isDisabled(), "desligada por padrão"_u);
            layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
            expect (p.checkBusesLayoutSupported (layout), "aceita música estéreo"_u);
            layout.inputBuses.getReference (1) = juce::AudioChannelSet::create5point1();
            expect (! p.checkBusesLayoutSupported (layout));
        }

        beginTest ("Processado abaixo de 100% continua alinhado com a antecipação do de-esser"_u);
        {
            const auto in = voiceLike (2.0);
            auto setup = [] (MilionProcessor& p, float mix) { allOff (p); setParam (p, "dsOn", 1); setParam (p, "mix", mix); };
            MilionProcessor a; setup (a, 100.f);
            MilionProcessor b; setup (b, 40.f);
            const auto full = render (a, in), part = render (b, in);
            expectLessThan (residualDb (full, part), -50.f, "seco e processado no mesmo tempo"_u);
        }
    }
};

// ---------------------------------------------------------------------------------------------
// Aprender da Limpeza por problema: pop, zumbido e graves, cada um no seu trecho.
namespace cl
{
// Voz sintética (harmônicos de hz) com estouros graves de "p" nos instantes pops (s),
// zumbido da rede (mainsHz, 0 = sem) e ronco abaixo de 50 Hz (rumble = amplitude).
std::vector<float> take (double seconds, float hz, std::vector<double> pops = {}, int mainsHz = 0, float voice = 1.f, float rumble = 0.f)
{
    const int n = (int) (seconds * kSr);
    std::vector<float> x ((size_t) n);
    juce::Random rnd (7);
    double ph = 0, lp = 0;
    const double tau = 2.0 * juce::MathConstants<double>::pi;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / kSr;
        double s = voice > 0 ? voice * (0.55 + 0.45 * std::sin (tau * t / 1.7)) * harmonicSample (ph, hz) : 0.0;
        for (double p0 : pops)
            if (t >= p0 && t < p0 + 0.25)
            {
                const double u = t - p0;
                s += 0.7 * (1.0 - std::exp (-u / 0.004)) * std::exp (-u / 0.04) * std::sin (tau * 70.0 * u);
            }
        if (mainsHz > 0)
            s += 0.004 * (std::sin (tau * mainsHz * t) + 0.6 * std::sin (tau * 3 * mainsHz * t) + 0.3 * std::sin (tau * 2 * mainsHz * t));
        if (rumble > 0)
        {
            lp += 0.004 * ((rnd.nextFloat() * 2 - 1) - lp); // ruído passado num passa-baixas bem grave
            s += rumble * (30.0 * lp + 0.5 * std::sin (tau * 31.0 * t));
        }
        s += 0.0005 * (rnd.nextFloat() * 2 - 1);
        x[(size_t) i] = (float) s;
    }
    return x;
}

juce::AudioBuffer<float> stereo (const std::vector<float>& x)
{
    juce::AudioBuffer<float> b (2, (int) x.size());
    for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, x.data(), (int) x.size());
    return b;
}

// Passa o áudio pelo plugin já preparado (sem prepareToPlay, que zeraria o que está ouvindo).
void feed (MilionProcessor& p, const std::vector<float>& x)
{
    juce::AudioBuffer<float> blk (2, kBlock); juce::MidiBuffer m;
    for (int pos = 0; pos < (int) x.size(); pos += kBlock)
    {
        const int k = std::min (kBlock, (int) x.size() - pos);
        blk.setSize (2, k, false, false, true);
        for (int c = 0; c < 2; ++c) blk.copyFrom (c, 0, x.data() + pos, k);
        p.processBlock (blk, m);
    }
}

// Espera o aprender terminar, rodando o timer do editor (que aplica o resultado).
bool waitLearn (MilionProcessor& p, MilionEditor& ed)
{
    for (int i = 0; i < 400; ++i)
    {
        ed.timerCallbackForTests();
        if (! p.cleanupLearner.isBusy()) { ed.timerCallbackForTests(); return true; }
        juce::Thread::sleep (10);
    }
    return false;
}
} // namespace cl

class CleanupLearnTests : public juce::UnitTest
{
public:
    CleanupLearnTests() : juce::UnitTest ("Aprender da Limpeza por problema"_u, "Milion") {}

    void runTest() override
    {
        using namespace cl;
        using milion::dsp::CleanupLearner;
        using P = milion::dsp::CleanupProblem;
        auto val = [] (MilionProcessor& p, const char* pid) { return p.apvts.getRawParameterValue (pid)->load(); };

        beginTest ("Pop: acha os estouros, a faixa e uma sensibilidade que pega os pops e não a voz"_u);
        {
            const auto x = take (6.0, 220.f, { 1.5, 3.0, 4.5 });
            const auto r = CleanupLearner::analyse (x, kSr, P::Pop, false);
            expect (r.popFound, r.summary);
            expectEquals (r.pops, 3);
            expect (r.popFreq >= 60.f && r.popFreq <= 300.f, juce::String (r.popFreq));
            expect (! r.humTried && ! r.rumbleTried, "só o pop devia ser aprendido"_u);

            // Com o que aprendeu, o Anti-pop abaixa os estouros e deixa a voz quase em paz.
            milion::dsp::AntiPop ap; ap.prepare (kSr); ap.set (r.popFreq, r.popSensitivity / 100.f);
            auto y = x;
            float atPop = 0, elsewhere = 0;
            for (int i = 0; i < (int) y.size(); ++i)
            {
                float* ch[1] = { y.data() + i };
                ap.process (ch, 1, 1);
                const double t = i / kSr;
                const bool nearPop = (t > 1.49 && t < 1.8) || (t > 2.99 && t < 3.3) || (t > 4.49 && t < 4.8);
                if (nearPop) atPop = std::max (atPop, ap.getGainReductionDb());
                else if (t > 0.5) elsewhere = std::max (elsewhere, ap.getGainReductionDb());
            }
            expectGreaterThan (atPop, 6.f);
            expectLessThan (elsewhere, 1.f);
        }

        beginTest ("Pop: trecho sem pop não muda nada"_u);
        {
            const auto r = CleanupLearner::analyse (take (5.0, 220.f), kSr, P::Pop, false);
            expect (! r.popFound, r.summary);
            expect (r.summary.contains ("nenhum"), r.summary);
            MilionProcessor p; setParam (p, "popAmount", 37.f);
            p.applyCleanupLearn (r);
            expectWithinAbsoluteError (val (p, "popAmount"), 37.f, 0.5f);
            expect (! p.canUndoAnalysis());
        }

        beginTest ("Zumbido: separa 50 Hz de 60 Hz e não inventa zumbido"_u);
        {
            const auto r60 = CleanupLearner::analyse (take (4.0, 220.f, {}, 60), kSr, P::Hum, false);
            expect (r60.humFound, r60.summary);
            expectEquals (r60.humMainsHz, 60);
            const auto r50 = CleanupLearner::analyse (take (4.0, 220.f, {}, 50), kSr, P::Hum, false);
            expect (r50.humFound, r50.summary);
            expectEquals (r50.humMainsHz, 50);
            const auto none = CleanupLearner::analyse (take (4.0, 220.f), kSr, P::Hum, false);
            expect (! none.humFound, none.summary);
            // Voz grave (Lá 110 Hz) não pode virar zumbido.
            const auto low = CleanupLearner::analyse (take (4.0, 110.f), kSr, P::Hum, false);
            expect (! low.humFound, low.summary);
        }

        beginTest ("Graves: corte abaixo da nota mais grave; sem voz, só o ronco"_u);
        {
            const auto r = CleanupLearner::analyse (take (4.0, 110.f), kSr, P::Rumble, false);
            expect (r.rumbleFound && r.fromNotes, r.summary);
            expectWithinAbsoluteError (r.hpfHz, 82.f, 6.f);
            const auto g = CleanupLearner::analyse (take (4.0, 82.4f), kSr, P::Rumble, true);
            expect (g.rumbleFound && g.hpfHz <= 60.f, g.summary);
            const auto ronco = CleanupLearner::analyse (take (4.0, 220.f, {}, 0, 0.f, 0.05f), kSr, P::Rumble, false);
            expect (ronco.rumbleFound && ! ronco.fromNotes, ronco.summary);
            expect (ronco.hpfHz >= 40.f && ronco.hpfHz <= 120.f, juce::String (ronco.hpfHz));
            expect (ronco.steep);
            const auto quiet = CleanupLearner::analyse (take (4.0, 220.f, {}, 0, 0.f, 0.f), kSr, P::Rumble, false);
            expect (! quiet.rumbleFound, quiet.summary);
        }

        beginTest ("Aprender só um problema mexe só nos controles dele; Desfazer volta"_u);
        {
            const auto x = take (6.0, 220.f, { 1.5, 3.0, 4.5 }, 50);
            MilionProcessor p;
            setParam (p, "humOn", 0); setParam (p, "humFreq", 0); setParam (p, "popFreq", 150); setParam (p, "popAmount", 50);
            setParam (p, "hpfFreq", 80);
            const auto hum = CleanupLearner::analyse (x, kSr, P::Hum, false);
            p.applyCleanupLearn (hum);
            expectGreaterThan (val (p, "humOn"), 0.5f);
            expectEquals ((int) val (p, "humFreq"), 1); // 50 Hz
            expectWithinAbsoluteError (val (p, "popFreq"), 150.f, 0.5f);
            expectWithinAbsoluteError (val (p, "popAmount"), 50.f, 0.5f);
            expectWithinAbsoluteError (val (p, "hpfFreq"), 80.f, 0.5f);
            expect (p.canUndoAnalysis());
            p.undoAnalysis();
            expectLessThan (val (p, "humOn"), 0.5f);

            // Tudo de uma vez: o mesmo trecho acerta pop, zumbido e graves.
            const auto all = CleanupLearner::analyse (x, kSr, P::All, false);
            expect (all.popFound && all.humFound && all.rumbleFound, all.summary);
            p.applyCleanupLearn (all);
            expectGreaterThan (val (p, "humOn"), 0.5f);
            expectGreaterThan (val (p, "popOn"), 0.5f);
            expectWithinAbsoluteError (val (p, "popFreq"), all.popFreq, 1.f);
            expectWithinAbsoluteError (val (p, "hpfFreq"), all.hpfHz, 1.f);
            // No violão o "tudo" não mexe no pop.
            const auto gtr = CleanupLearner::analyse (x, kSr, P::All, true);
            expect (! gtr.popTried);
        }

        beginTest ("Pelo botão: ouve o trecho tocando, para antes no Parar e aplica"_u);
        {
            MilionProcessor p;
            p.setPlayConfigDetails (2, 2, kSr, kBlock);
            p.prepareToPlay (kSr, kBlock);
            setParam (p, "humOn", 0);
            MilionEditor ed (p);
            ed.learnCleanup (MilionEditor::LearnHum);
            expect (p.cleanupLearner.isCapturing());
            ed.timerCallbackForTests();
            expect (ed.getCleanupLearnButton().getButtonText().startsWith ("Parar"), ed.getCleanupLearnButton().getButtonText());
            feed (p, take (3.0, 220.f, {}, 60));
            ed.getCleanupLearnButton().onClick(); // Parar: aprende com os 3 s
            expect (waitLearn (p, ed), "o aprender não terminou");
            expectGreaterThan (val (p, "humOn"), 0.5f);
            expect (ed.getStatusMessage().contains ("Zumbido de 60 Hz"), ed.getStatusMessage());
            expectEquals (ed.getCleanupLearnButton().getButtonText(), juce::String ("Aprender ▾"_u));

            // Sem Parar: ouve 10 s e aprende sozinho.
            ed.learnCleanup (MilionEditor::LearnPop);
            feed (p, take (10.5, 220.f, { 1.5, 4.5 }));
            expect (waitLearn (p, ed), "o aprender não terminou");
            expectGreaterThan (val (p, "popOn"), 0.5f);
            expect (ed.getStatusMessage().contains ("Pop: 2 estouros"), ed.getStatusMessage());

            // Ruído de fundo: usa o Aprender do redutor (2 s sem voz).
            ed.learnCleanup (MilionEditor::LearnNoise);
            expect (p.isLearningNoise());
            expectGreaterThan (val (p, "dnOn"), 0.5f);

            // Os textos do botão cabem nele.
            auto& b = ed.getCleanupLearnButton();
            const auto font = b.getLookAndFeel().getTextButtonFont (b, b.getHeight());
            for (auto t : { juce::String ("Aprender ▾"_u), juce::String ("Parar 100%"), juce::String ("Aprendendo") })
                expectLessThan (juce::GlyphArrangement::getStringWidth (font, t), (float) b.getWidth() - 6.f, t);
        }
    }
};

static CleanupLearnTests cleanupLearnTests;
static DynamicsTests dynamicsTests;
static EqCleanTests eqCleanTests;
static TuningEditTests tuningEditTests;
static SpaceTests spaceTests;
static InterfaceTests interfaceTests;
static WindowAndHelpTests windowAndHelpTests;
static NullTests nullTests;
static ModeTests modeTests;
static BothModeTests bothModeTests;
static MobileEngineTests mobileEngineTests;
static LiveEngineTests liveEngineTests;
static PitchTests pitchTests;
static LowLatencyTests lowLatencyTests;
static RobustnessTests robustnessTests;
static StateTests stateTests;
static MatchTests matchTests;
static AnalyseTests analyseTests;
static ManualEditTests manualEditTests;
static PlatformTests platformTests;
static PianoRollTests pianoRollTests;
static PitchSpikeTests pitchSpikeTests;
static VisualEqTests visualEqTests;
static OneKnobTests oneKnobTests;
static HarmonyTests harmonyTests;
static HarmonySectionTests harmonySectionTests;
static RiderBreathTests riderBreathTests;
static PresetFeatureTests presetFeatureTests;
static CustomMicTests customMicTests;
static KeyDetectTests keyDetectTests;
static ProtectionTests protectionTests;
static ForcedNoteTests forcedNoteTests;
static ConflictTests conflictTests;

// =================================================================================================
// Aba Estúdio (telas dedicadas) e o cuidado com os textos: nada cortado, espremido ou por cima de outra coisa.
class StudioTests : public juce::UnitTest
{
public:
    StudioTests() : juce::UnitTest ("Estúdio: telas dedicadas e textos que cabem"_u, "Milion") {}

    using Ed = MilionEditor;

    static void setParam (MilionProcessor& p, const char* pid, float v)
    {
        if (auto* prm = p.apvts.getParameter (pid)) prm->setValueNotifyingHost (prm->convertTo0to1 (v));
    }
    static bool showing (juce::Component& c, juce::Component& root)
    {
        for (auto* k = &c; k != nullptr && k != &root; k = k->getParentComponent())
            if (! k->isVisible()) return false;
        return true;
    }
    static juce::String where (juce::Component& c)
    {
        for (auto* k = c.getParentComponent(); k != nullptr; k = k->getParentComponent())
            if (auto* m = dynamic_cast<milion::ui::ModulePanel*> (k)) return " [" + m->getModuleTitle() + "]";
        return {};
    }
    static bool isTextWidget (juce::Component& c)
    {
        return dynamic_cast<juce::Label*> (&c) != nullptr || dynamic_cast<juce::Button*> (&c) != nullptr
            || dynamic_cast<juce::ComboBox*> (&c) != nullptr || dynamic_cast<milion::ui::Knob*> (&c) != nullptr
            || dynamic_cast<juce::Slider*> (&c) != nullptr;
    }

    // Tudo que aparece na tela agora: texto que não cabe, título cortado, controles um por cima do outro.
    static juce::StringArray textProblems (juce::Component& root)
    {
        juce::StringArray bad;
        constexpr float squash = 0.85f; // o quanto um texto pode ser apertado na horizontal, no máximo
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            std::vector<juce::Component*> widgets;
            for (auto* k : c.getChildren())
            {
                if (! k->isVisible() || k->getWidth() <= 0 || k->getHeight() <= 0) continue;
                if (isTextWidget (*k)) widgets.push_back (k);
                if (auto* l = dynamic_cast<juce::Label*> (k))
                {
                    const auto t = l->getText();
                    if (t.isNotEmpty() && ! t.containsChar ('\n') && ! l->isBeingEdited())
                    {
                        const auto bd = l->getBorderSize();
                        const float avail = (float) (l->getWidth() - bd.getLeftAndRight());
                        const float w = milion::ui::fonts::width (l->getFont(), t);
                        // Rótulos de várias linhas (texto de ajuda) quebram de propósito: só os de uma linha contam.
                        const bool oneLine = (float) l->getHeight() < l->getFont().getHeight() * 2.f;
                        if (oneLine && w * squash > avail + 0.5f)
                            bad.add ("texto não cabe: \""_u + t + "\" (" + juce::String (w, 0) + " em " + juce::String (avail, 0) + " px, borda " + juce::String (bd.getLeftAndRight()) + ")" + where (*l));
                        if (oneLine && (float) (l->getHeight() - bd.getTopAndBottom()) + 1.f < l->getFont().getHeight())
                            bad.add ("texto cortado embaixo: \""_u + t + "\"" + where (*l));
                    }
                }
                else if (auto* tb = dynamic_cast<milion::ui::TabButton*> (k))
                {
                    if (milion::ui::fonts::width (milion::ui::TabButton::font (true), tb->getButtonText()) * squash > (float) tb->getWidth() - 4.f)
                        bad.add ("aba apertada: "_u + tb->getButtonText());
                }
                else if (auto* b = dynamic_cast<juce::TextButton*> (k))
                {
                    const auto f = b->getLookAndFeel().getTextButtonFont (*b, b->getHeight());
                    if (b->getButtonText().isNotEmpty() && milion::ui::fonts::width (f, b->getButtonText()) * squash > (float) b->getWidth() - 12.f)
                        bad.add ("botão apertado: \""_u + b->getButtonText() + "\" (" + juce::String (b->getWidth()) + " px)" + where (*b));
                }
                else if (auto* tg = dynamic_cast<juce::ToggleButton*> (k); tg != nullptr && dynamic_cast<milion::ui::PowerButton*> (k) == nullptr)
                {
                    const auto t = tg->getButtonText();
                    const float avail = (float) (tg->getWidth() - tg->getHeight() - 4);
                    if (t.isNotEmpty() && milion::ui::fonts::width (juce::Font (juce::FontOptions (12.5f)), t) * squash > avail)
                        bad.add ("opção apertada: \""_u + t + "\"" + where (*tg));
                }
                if (auto* m = dynamic_cast<milion::ui::ModulePanel*> (k); m != nullptr && ! m->titleFits())
                    bad.add ("título cortado: "_u + m->shownTitle() + " (" + juce::String (m->getWidth()) + " px)");
                walk (*k);
            }
            for (size_t i = 0; i < widgets.size(); ++i)
                for (size_t j = i + 1; j < widgets.size(); ++j)
                {
                    const auto a = widgets[i]->getBounds(), b = widgets[j]->getBounds();
                    if (a.getIntersection (b).getWidth() > 1 && a.getIntersection (b).getHeight() > 1)
                        bad.add ("um por cima do outro: "_u + widgets[i]->getName() + "/" + juce::String (typeid (*widgets[i]).name()) + " "
                                 + a.toString() + " e " + widgets[j]->getName() + "/" + juce::String (typeid (*widgets[j]).name()) + " " + b.toString() + where (*widgets[i]));
                }
        };
        walk (root);
        bad.removeDuplicates (false);
        return bad;
    }

    void runTest() override
    {
        beginTest ("Aba Estúdio: faixa Cadeia na ordem do áudio, EQ e Afinação dentro dela"_u);
        {
            MilionProcessor p;
            std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
            auto* me = dynamic_cast<Ed*> (ed.get());
            expect (me != nullptr);
            if (me == nullptr) return;
            auto& strip = me->getStudioStrip();
            expect (! strip.isVisible(), "a faixa só aparece no Estúdio"_u);
            // EQ e Afinação não são mais abas do topo.
            for (auto* k : ed->getChildren())
                if (auto* t = dynamic_cast<milion::ui::TabButton*> (k))
                    expect (t->getButtonText() != "EQ" && t->getButtonText() != "Afinação"_u, "aba antiga no topo: "_u + t->getButtonText());
            me->getStudioTab().onClick();
            expect (me->getPage() == Ed::EqPage, "o Estúdio abre no EQ da primeira vez"_u);
            expect (strip.isVisible() && me->getStudioTab().getToggleState());
            const juce::StringArray order { "Afinação"_u, "Compressor", "EQ", "De-esser", "Delay", "Reverb" };
            const int pages[] = { Ed::PitchPage, Ed::CompPage, Ed::EqPage, Ed::DeEsserPage, Ed::DelayPage, Ed::ReverbPage };
            for (int i = 0; i < order.size(); ++i)
            {
                auto* chip = strip.chip (i);
                expect (chip != nullptr && chip->getButtonText() == order[i], "ordem da faixa: "_u + order[i]);
                if (chip == nullptr) continue;
                chip->onClick();
                expect (me->getPage() == pages[i] && chip->getToggleState(), "a faixa abre a tela: "_u + order[i]);
            }
            // Volta para a Mix e de novo para o Estúdio: abre a última tela usada.
            me->showPage (Ed::MixPage);
            expect (! strip.isVisible());
            me->getStudioTab().onClick();
            expect (me->getPage() == Ed::ReverbPage, "lembra a última tela do Estúdio"_u);
            // O ícone de gráfico dos blocos com tela própria abre a tela no Estúdio.
            me->showPage (Ed::MixPage);
            for (auto* k : mixPageOf (*ed)->getChildren())
                if (auto* m = dynamic_cast<milion::ui::ModulePanel*> (k); m != nullptr && m->getModuleTitle() == "De-esser")
                    m->getEditButton()->onClick();
            expect (me->getPage() == Ed::DeEsserPage, "o ícone do De-esser abre a tela do De-esser"_u);
            // LED da faixa acompanha o liga/desliga do bloco.
            setParam (p, milion::id::dlyOn, 0);
            me->timerCallbackForTests();
            setParam (p, milion::id::dlyOn, 1);
            me->timerCallbackForTests();
        }

        beginTest ("Telas do Estúdio mexem nos mesmos ajustes da Mix"_u);
        {
            MilionProcessor p;
            std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
            auto* me = dynamic_cast<Ed*> (ed.get());
            if (me == nullptr) { expect (false); return; }
            for (int pg : { Ed::CompPage, Ed::DeEsserPage, Ed::DelayPage, Ed::ReverbPage })
            {
                auto* sc = me->getStudioScreen (pg);
                expect (sc != nullptr && sc->getChoices() != nullptr, "tela sem os ladrilhos de escolha"_u);
                if (sc == nullptr || sc->getChoices() == nullptr) continue;
                me->showPage (pg);
                expect (sc->isVisible() && sc->getWidth() > 900 && sc->getGraph().getWidth() > 500, "tela pequena demais"_u);
            }
            // Ladrilho do estilo do compressor muda o parâmetro, e o parâmetro muda o ladrilho.
            auto* grid = me->getStudioScreen (Ed::CompPage)->getChoices();
            expect (grid->numTiles() == 6);
            grid->tile (3)->onClick();
            expect ((int) p.apvts.getRawParameterValue (milion::id::compStyle)->load() == 3, "clicar no FET muda o estilo"_u);
            setParam (p, milion::id::compStyle, 1);
            expect (grid->getSelected() == 1 && grid->tile (1)->getToggleState(), "o ladrilho segue o parâmetro"_u);
            auto* rv = me->getStudioScreen (Ed::ReverbPage)->getChoices();
            expect (rv->numTiles() == 9);
            rv->tile (2)->onClick();
            expect ((int) p.apvts.getRawParameterValue (milion::id::rvbType)->load() == 2, "Hall escolhido pelo ladrilho"_u);
            // Medição ao vivo do compressor anda com o timer.
            me->showPage (Ed::CompPage);
            p.meters.compInDb.store (-10.f); p.meters.compGr.store (4.f);
            for (int i = 0; i < 5; ++i) me->timerCallbackForTests();
        }

        beginTest ("Estúdio no violão: sem Afinação, e o De-esser vira Ruído de cordas"_u);
        {
            MilionProcessor p;
            std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
            auto* me = dynamic_cast<Ed*> (ed.get());
            if (me == nullptr) { expect (false); return; }
            me->showPage (Ed::PitchPage);
            p.switchSource (1);
            me->timerCallbackForTests();
            expect (me->getPage() == Ed::EqPage, "no violão a afinação some e o Estúdio vai para o EQ"_u);
            expect (! me->getStudioStrip().chip (0)->isVisible());
            expect (me->getStudioStrip().chip (3)->getButtonText() == "Ruído de cordas"_u);
            auto& pnl = me->getStudioScreen (Ed::CompPage)->getPanel();
            expect (pnl.isGuitarMode());
            for (auto& b : WindowAndHelpTests::voiceTexts (pnl)) expect (false, "no violão: "_u + b);
        }

        beginTest ("Textos cabem e não se sobrepõem em nenhuma página"_u);
        {
            for (int mode : { 0, 1, 2 })
            {
                MilionProcessor p;
                p.switchSource (mode);
                std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
                auto* me = dynamic_cast<Ed*> (ed.get());
                if (me == nullptr) { expect (false); return; }
                me->timerCallbackForTests();
                namespace win = milion::ui::window;
                for (auto sz : { juce::Point<int> (win::minW, win::minH), juce::Point<int> (win::defaultW, win::defaultH), juce::Point<int> (1900, 1080) })
                {
                    ed->setSize (sz.x, sz.y);
                    for (int pg = 0; pg <= Ed::SeparatePage; ++pg)
                    {
                        if (mode != 0 && (pg == Ed::PitchPage || pg == Ed::HarmPage)) continue;
                        me->showPage (pg);
                        me->timerCallbackForTests();
                        const auto where = (mode == 0 ? juce::String ("voz") : mode == 1 ? juce::String ("violão"_u) : "voz e violão"_u) + ", página " + juce::String (pg)
                                         + ", " + juce::String (sz.x) + "x" + juce::String (sz.y) + ": ";
                        for (auto& b : textProblems (*ed)) expect (false, where + b);
                    }
                    // Telas de gráfico (edição manual) dos blocos.
                    using M = Ed::Manual;
                    for (auto w : { M::Input, M::Cleanup, M::Gate, M::Modulation, M::Amp, M::Texture, M::PunchDoubler, M::Output, M::Rider })
                    {
                        me->showPage (Ed::MixPage);
                        me->openManual (w);
                        for (auto& b : textProblems (*ed)) expect (false, "gráfico " + juce::String ((int) w) + ", " + juce::String (sz.x) + ": " + b);
                    }
                    me->showPage (Ed::MixPage);
                }
            }
        }
    }

    static juce::Component* mixPageOf (juce::Component& root) { return WindowAndHelpTests::mixPageOf (root); }
};

static StudioTests studioTests;

// ---------------------------------------------------------------------------------------------
// Separar voz e violão (IA). O modelo de verdade (~320 MB) não entra nos testes: um BS-RoFormer
// minúsculo com pesos aleatórios confere a conta contra uma referência em PyTorch
// (Tools/separacao/gerar_fixture_teste.py).
class SeparationTests : public juce::UnitTest
{
public:
    SeparationTests() : juce::UnitTest ("Separar voz e violão (IA)"_u, "Milion") {}

    static bool loadTiny (milion::sep::Model& m)
    {
        juce::MemoryOutputStream mo;
        juce::Base64::convertFromBase64 (mo, sepfixture::kModelBase64);
        juce::String err;
        return m.loadFromMemory (mo.getData(), mo.getDataSize(), err);
    }
    static uint16_t floatToHalf (float f)
    {
        uint32_t x; std::memcpy (&x, &f, 4);
        const uint32_t sign = (x >> 16) & 0x8000u;
        const int e = (int) ((x >> 23) & 0xff) - 127 + 15;
        uint32_t m = x & 0x7fffffu;
        if (e <= 0)
        {
            if (e < -10) return (uint16_t) sign;
            m |= 0x800000u;
            const int shift = 14 - e;
            uint32_t h = m >> shift;
            if ((m >> (shift - 1)) & 1u) ++h;
            return (uint16_t) (sign | h);
        }
        if (e >= 31) return (uint16_t) (sign | 0x7c00u);
        uint32_t h = sign | ((uint32_t) e << 10) | (m >> 13);
        if (m & 0x1000u) ++h;
        return (uint16_t) h;
    }
    // O modelo minúsculo (float32) regravado em float16.
    static juce::MemoryBlock toHalfModel()
    {
        juce::MemoryOutputStream mo;
        juce::Base64::convertFromBase64 (mo, sepfixture::kModelBase64);
        const auto* bytes = static_cast<const uint8_t*> (mo.getData());
        uint32_t hlen = 0; std::memcpy (&hlen, bytes + 8, 4);
        auto header = juce::JSON::parse (juce::String::fromUTF8 ((const char*) bytes + 12, (int) hlen));
        const size_t dataStart = (12 + (size_t) hlen + 63) / 64 * 64;
        auto* obj = header.getDynamicObject();
        if (obj == nullptr) return {};
        obj->setProperty ("dtype", "f16");
        std::vector<std::pair<size_t, size_t>> parts; // (offset f32, count)
        size_t next = 0;
        if (auto* list = header["tensors"].getArray())
            for (auto& t : *list)
            {
                size_t count = 1;
                if (auto* sh = t["shape"].getArray()) for (auto& d : *sh) count *= (size_t) (int) d;
                parts.push_back ({ (size_t) (juce::int64) t["offset"], count });
                t.getDynamicObject()->setProperty ("offset", (juce::int64) next);
                next += (count * 2 + 63) / 64 * 64;
            }
        const auto json = juce::JSON::toString (header, true).toStdString();
        juce::MemoryBlock out;
        juce::MemoryOutputStream os (out, false);
        os.write ("MILSEP01", 8);
        os.writeInt ((int) json.size());
        os.write (json.data(), json.size());
        const size_t newStart = (12 + json.size() + 63) / 64 * 64;
        while ((size_t) os.getPosition() < newStart) os.writeByte (0);
        for (auto [off, count] : parts)
        {
            const size_t at = (size_t) os.getPosition();
            for (size_t i = 0; i < count; ++i)
            {
                float f; std::memcpy (&f, bytes + dataStart + off + 4 * i, 4);
                os.writeShort ((short) floatToHalf (f));
            }
            while ((size_t) os.getPosition() < at + (count * 2 + 63) / 64 * 64) os.writeByte (0);
        }
        os.flush();
        return out;
    }
    static juce::AudioBuffer<float> fixtureInput()
    {
        juce::AudioBuffer<float> b (2, sepfixture::kSamples);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (c, i, (float) (0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * (c + 1) * i / 44100.0)
                                            + 0.2 * std::sin (0.37 * i + c)));
        return b;
    }
    static juce::AudioBuffer<float> tone (double sr, double seconds, double hz, int channels = 2, float amp = 0.3f)
    {
        juce::AudioBuffer<float> b (channels, (int) (sr * seconds));
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (c, i, amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / sr));
        return b;
    }

    void runTest() override
    {
        using namespace milion;

        beginTest ("Separação: rede e emendas iguais à referência em PyTorch"_u);
        {
            sep::Model m;
            expect (loadTiny (m), "modelo minúsculo carrega");
            expectEquals (m.framesPerChunk(), 17);
            juce::AudioBuffer<float> voice;
            const auto res = sep::separateVoice (m, fixtureInput(), 44100.0, voice);
            expect (res.ok);
            float worst = 0, scale = 0;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < sepfixture::kSamples; ++i)
                {
                    worst = std::max (worst, std::abs (voice.getSample (c, i) - sepfixture::kVoice[c][i]));
                    scale = std::max (scale, std::abs (sepfixture::kVoice[c][i]));
                }
            expect (scale > 0.01f, "a referência tem sinal");
            expect (worst < 2.0e-4f * std::max (1.0f, scale), "diferença máxima " + juce::String (worst, 7));
        }

        beginTest ("Separação: voz + violão devolvem exatamente o original"_u);
        {
            sep::Model m;
            loadTiny (m);
            auto mix = tone (48000.0, 0.05, 330.0, 1);
            juce::AudioBuffer<float> voice;
            expect (sep::separateVoice (m, mix, 48000.0, voice, {}, false).ok);
            expectEquals (voice.getNumChannels(), 1);
            expectEquals (voice.getNumSamples(), mix.getNumSamples());
            auto rest = sep::accompaniment (mix, voice);
            float err = 0;
            for (int i = 0; i < mix.getNumSamples(); ++i) err = std::max (err, std::abs (rest.getSample (0, i) + voice.getSample (0, i) - mix.getSample (0, i)));
            expect (err < 1.0e-6f);
        }

        beginTest ("Separação: cancelar para no meio"_u);
        {
            sep::Model m;
            loadTiny (m);
            juce::AudioBuffer<float> voice;
            int calls = 0;
            const auto res = sep::separateVoice (m, fixtureInput(), 44100.0, voice, [&] (float) { return ++calls < 3; });
            expect (res.cancelled && ! res.ok);
        }

        beginTest ("Separação: pesos em meia precisão (celular) dão o mesmo resultado"_u);
        {
            // O modelo minúsculo é float32; monta a versão float16 (como o modelo de verdade).
            const auto f16 = toHalfModel();
            expect (f16.getSize() > 0);
            sep::Model full, half;
            full.halfWeights = false;
            half.halfWeights = true;
            juce::String err;
            expect (full.loadFromMemory (f16.getData(), f16.getSize(), err), err);
            expect (half.loadFromMemory (f16.getData(), f16.getSize(), err), err);
            juce::AudioBuffer<float> a, b;
            expect (sep::separateVoice (full, fixtureInput(), 44100.0, a).ok);
            expect (sep::separateVoice (half, fixtureInput(), 44100.0, b).ok);
            float diff = 0, ref = 0;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < a.getNumSamples(); ++i)
                {
                    diff = std::max (diff, std::abs (a.getSample (c, i) - b.getSample (c, i)));
                    ref = std::max (ref, std::abs (a.getSample (c, i) - sepfixture::kVoice[c][i]));
                }
            expect (diff < 1.0e-5f, "meia precisão x float com os mesmos pesos: " + juce::String (diff, 8));
            expect (ref < 0.02f, "arredondar os pesos quase não muda a voz: " + juce::String (ref, 6));
            expect (sep::Model::defaultHalfWeights() == (bool) MILION_TEST_ARM64);
        }

        beginTest ("Separar no celular: grava voz e violão, e os dois somados dão o original"_u);
        {
            auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("milion-sep-celular");
            dir.deleteRecursively();
            dir.createDirectory();
            const auto modelFile = dir.getChildFile ("modelo.msep");
            {
                juce::MemoryOutputStream mo;
                juce::Base64::convertFromBase64 (mo, sepfixture::kModelBase64);
                modelFile.replaceWithData (mo.getData(), mo.getDataSize());
            }
            const auto mix = fixtureInput();
            const auto in = dir.getChildFile ("original.wav"), v = dir.getChildFile ("voz.wav"), g = dir.getChildFile ("violao.wav");
            expect (mobile::writeWav (in, mix, 44100.0, 24));
            float last = -1;
            const auto r = mobile::separateFile (modelFile, in, v, g, [&] (float p) { last = p; return true; });
            expect (r.ok, r.error);
            expectEquals (last, 1.f);
            juce::AudioBuffer<float> vb, gb, mb;
            double sv = 0, sg = 0, sm = 0;
            expect (mobile::readWav (v, vb, sv) && mobile::readWav (g, gb, sg) && mobile::readWav (in, mb, sm));
            expectEquals (vb.getNumSamples(), mix.getNumSamples());
            sep::Model tiny;
            loadTiny (tiny);
            juce::AudioBuffer<float> fast;
            expect (sep::separateVoice (tiny, mb, 44100.0, fast, {}, false).ok); // no celular: modo rápido
            float err = 0, voiceErr = 0;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < mix.getNumSamples(); ++i)
                {
                    err = std::max (err, std::abs (vb.getSample (c, i) + gb.getSample (c, i) - mb.getSample (c, i)));
                    voiceErr = std::max (voiceErr, std::abs (vb.getSample (c, i) - fast.getSample (c, i)));
                }
            expect (err < 1.0e-5f, "soma " + juce::String (err, 8));
            expect (voiceErr < 1.0e-5f, "voz " + juce::String (voiceErr, 8));
            const auto cancelled = mobile::separateFile (modelFile, in, v, g, [] (float p) { return p < 0.3f; });
            expect (cancelled.cancelled);
            const auto bad = mobile::separateFile (dir.getChildFile ("nao-existe.msep"), in, v, g);
            expect (! bad.ok && bad.error.isNotEmpty());
            dir.deleteRecursively();
        }

        beginTest ("Separação: núcleos de multiplicação (genérico, meia precisão e ARM) dão a mesma conta"_u);
        {
            juce::Random r (9);
            const int sizes[][3] = { { 1, 1, 1 }, { 7, 13, 5 }, { 9, 25, 257 }, { 100, 200, 300 }, { 33, 130, 512 } };
            for (auto& sz : sizes)
            {
                const int M = sz[0], N = sz[1], K = sz[2], lda = K + 3, ldb = N + 5, ldc = N + 2;
                std::vector<float> A ((size_t) (M * lda)), B ((size_t) (K * ldb)), C0 ((size_t) (M * ldc));
                std::vector<uint16_t> Bh (B.size());
                for (auto& x : A) x = r.nextFloat() * 2 - 1;
                for (size_t i = 0; i < B.size(); ++i) { Bh[i] = floatToHalf (r.nextFloat() * 2 - 1); B[i] = sep::kernel::halfToFloat (Bh[i]); }
                for (auto& x : C0) x = r.nextFloat() * 2 - 1;
                std::vector<std::vector<float>> outs;
                auto run = [&] (auto fn) { auto C = C0; fn (C.data()); outs.push_back (std::move (C)); };
                run ([&] (float* C) { sep::kernel::gemmGeneric (M, N, K, A.data(), lda, B.data(), ldb, C, ldc); });
                run ([&] (float* C) { sep::kernel::gemmGenericHalf (M, N, K, A.data(), lda, Bh.data(), ldb, C, ldc); });
               #if defined(__aarch64__) || defined(_M_ARM64)
                run ([&] (float* C) { sep::kernel::gemmNeon (M, N, K, A.data(), lda, B.data(), ldb, C, ldc); });
                run ([&] (float* C) { sep::kernel::gemmNeonHalf (M, N, K, A.data(), lda, Bh.data(), ldb, C, ldc); });
               #endif
                double worst = 0;
                for (int i = 0; i < M; ++i)
                    for (int j = 0; j < ldc; ++j)
                    {
                        double ref = C0[(size_t) (i * ldc + j)];
                        if (j < N) for (int k = 0; k < K; ++k) ref += (double) A[(size_t) (i * lda + k)] * B[(size_t) (k * ldb + j)];
                        for (auto& C : outs) worst = std::max (worst, std::abs (C[(size_t) (i * ldc + j)] - ref)); // fora de N: intocado
                    }
                expect (worst < 1.0e-4, juce::String (M) + "x" + juce::String (N) + "x" + juce::String (K) + ": " + juce::String (worst, 8));
            }
        }

        beginTest ("Separação: STFT e inversa voltam ao mesmo sinal"_u);
        {
            juce::Random r (3);
            const int n = 44100;
            std::vector<float> x ((size_t) n), y ((size_t) n);
            for (auto& v : x) v = r.nextFloat() * 2 - 1;
            const float* in[1] = { x.data() };
            float* out[1] = { y.data() };
            std::vector<float> spec;
            int frames = 0;
            sep::detail::stft (in, 1, n, 2048, 441, spec, frames);
            expectEquals (frames, 1 + n / 441);
            sep::detail::istft (spec.data(), frames, 1, 2048, 441, n, out);
            float err = 0;
            for (int i = 0; i < n; ++i) err = std::max (err, std::abs (x[(size_t) i] - y[(size_t) i]));
            expect (err < 1.0e-4f, "erro " + juce::String (err, 7));
            // Bin do seno no lugar certo (convenção do torch.stft: 1000 Hz no bin 1000/(44100/2048)).
            std::vector<float> s ((size_t) n);
            for (int i = 0; i < n; ++i) s[(size_t) i] = std::sin (2.0f * juce::MathConstants<float>::pi * 21.533203f * 40.f * i / 44100.f);
            const float* sp[1] = { s.data() };
            sep::detail::stft (sp, 1, n, 2048, 441, spec, frames);
            const int W = 1025 * 2;
            int best = 0; float bestMag = 0;
            for (int f = 0; f < 1025; ++f)
            {
                const float re = spec[(size_t) (50 * W + 2 * f)], im = spec[(size_t) (50 * W + 2 * f + 1)];
                if (re * re + im * im > bestMag) { bestMag = re * re + im * im; best = f; }
            }
            expectEquals (best, 40);
        }

        beginTest ("Separação: troca de taxa sem atraso e sem estragar o som"_u);
        {
            const auto a = tone (48000.0, 1.0, 1000.0, 1);
            const auto b = sep::detail::resample (a, 48000.0, 44100.0);
            expectEquals (b.getNumSamples(), 44100);
            const auto c = sep::detail::resample (b, 44100.0, 48000.0, a.getNumSamples());
            double e = 0, s = 0;
            for (int i = 2000; i < a.getNumSamples() - 2000; ++i)
            {
                const double d = a.getSample (0, i) - c.getSample (0, i);
                e += d * d; s += (double) a.getSample (0, i) * a.getSample (0, i);
            }
            expect (10.0 * std::log10 (s / (e + 1.0e-20)) > 60.0, "ida e volta 48k -> 44,1k -> 48k");
        }

        beginTest ("Separar: grava Voz.wav e Violão.wav e abre de novo"_u);
        {
            sep::Model m;
            loadTiny (m);
            auto dir = juce::File::createTempFile ("milion-sep");
            dir.createDirectory();
            const auto in = dir.getChildFile ("Minha música.wav"_u);
            const auto mix = tone (44100.0, 0.1, 220.0);
            expect (SeparationSession::writeWav (in, mix, 44100.0));
            SeparationSession session;
            juce::String err;
            const auto out = dir.getChildFile ("saida");
            expect (session.separateNow (m, in, out, true, err), err);
            expect (out.getChildFile ("Voz.wav").existsAsFile());
            expect (out.getChildFile ("Violão.wav"_u).existsAsFile());
            auto st = session.getStems();
            expect (st != nullptr && st->length() == mix.getNumSamples());
            SeparationSession reopen;
            expect (reopen.openFolder (out, err), err);
            auto st2 = reopen.getStems();
            expect (st2 != nullptr && st2->length() == mix.getNumSamples());
            if (st2 != nullptr)
            {
                // WAV de 24 bits: voz + violão = original (até a quantização).
                float e = 0;
                for (int i = 0; i < mix.getNumSamples(); ++i)
                    e = std::max (e, std::abs (st2->voice.getSample (0, i) + st2->guitar.getSample (0, i) - mix.getSample (0, i)));
                expect (e < 1.0e-5f, "soma " + juce::String (e, 8));
            }
            // Pasta nova não sobrescreve uma separação antiga do mesmo arquivo.
            const auto f1 = SeparationSession::uniqueFolderFor (in);
            f1.createDirectory();
            expect (SeparationSession::uniqueFolderFor (in) != f1);
            f1.deleteRecursively();
            expect (! reopen.openFolder (dir, err), "pasta sem as faixas");
            dir.deleteRecursively();
        }

        beginTest ("Separar: tocar as duas faixas com volume, mudo e solo"_u);
        {
            auto st = std::make_shared<Stems>();
            st->sampleRate = 48000;
            st->voice.setSize (1, 4800); st->guitar.setSize (1, 4800);
            for (int i = 0; i < 4800; ++i) { st->voice.setSample (0, i, 0.25f); st->guitar.setSample (0, i, 0.5f); }
            StemPlayer pl;
            pl.setStems (st);
            std::vector<float> l (256), r (256);
            float* outs[2] = { l.data(), r.data() };
            auto level = [&] { pl.seek (0.0); pl.renderForTests (outs, 2, 256, 48000.0); return l[100]; };
            expectWithinAbsoluteError (level(), 0.75f, 1.0e-5f);
            pl.mute[1].store (true);
            expectWithinAbsoluteError (level(), 0.25f, 1.0e-5f);
            pl.mute[1].store (false);
            pl.solo[1].store (true);
            expectWithinAbsoluteError (level(), 0.5f, 1.0e-5f);
            pl.solo[1].store (false);
            pl.gain[0].store (2.0f);
            expectWithinAbsoluteError (level(), 1.0f, 1.0e-5f);
            pl.seek (0.098);
            pl.renderForTests (outs, 2, 256, 48000.0);
            expect (! pl.isPlaying(), "para no fim");
        }

        beginTest ("Separar: voz na Afinação, violão junto na prévia e exportar a voz afinada"_u);
        {
            MilionProcessor p;
            p.switchSource (2); // Voz e violão: "Afinar a voz" passa para o modo Voz
            std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
            auto* me = dynamic_cast<MilionEditor*> (ed.get());
            if (me == nullptr) { expect (false); return; }
            ed->setSize (1340, 760);
            // Separação de mentira: voz = Lá3 cantado (com harmônicos), violão = acorde baixo.
            auto dir = juce::File::createTempFile ("milion-sep-afinar");
            dir.createDirectory();
            const double sr = 44100.0;
            auto voice = voiceLike (2.0, 220.f, 30.f);
            auto guitar = tone (sr, 2.0, 110.0, 2, 0.1f);
            expect (SeparationSession::writeWav (dir.getChildFile ("Voz.wav"), voice, sr));
            expect (SeparationSession::writeWav (dir.getChildFile ("Violão.wav"_u), guitar, sr));
            juce::String err;
            expect (p.separation.openFolder (dir, err), err);
            me->tuneSeparatedVoice();
            expectEquals (p.getSource(), 0);
            expectEquals (me->getPage(), (int) MilionEditor::PitchPage);
            expect (p.hasRecordedVoice());
            expect (p.hasPreviewBacking());
            expect (p.manualTuningActive());
            {
                const juce::SpinLock::ScopedLockType sl (p.notes.lock);
                expect (! p.notes.notes.empty(), "notas detectadas na voz separada");
                for (auto& n : p.notes.notes) expectWithinAbsoluteError (n.target, 57.0f, 0.01f); // Lá3
            }
            // Clicar de novo não refaz as notas (não perde edições).
            { const juce::SpinLock::ScopedLockType sl (p.notes.lock); p.notes.notes.front().target = 59.0f; }
            me->tuneSeparatedVoice();
            { const juce::SpinLock::ScopedLockType sl (p.notes.lock); expectWithinAbsoluteError (p.notes.notes.front().target, 59.0f, 0.01f); }
            { const juce::SpinLock::ScopedLockType sl (p.notes.lock); p.notes.notes.front().target = 57.0f; }

            // Voz afinada: mesmo tamanho da original.
            juce::AudioBuffer<float> tuned;
            expect (p.renderTunedVoice (tuned));
            expectEquals (tuned.getNumSamples(), voice.getNumSamples());
            // A correção puxou os 30 cents para o Lá: a voz afinada está mais perto de 220 Hz.
            auto hzOf = [&] (const juce::AudioBuffer<float>& b)
            {
                int crossings = 0;
                for (int i = 30001; i < 70000; ++i) if (b.getSample (0, i - 1) < 0 && b.getSample (0, i) >= 0) ++crossings;
                return crossings / (40000.0 / sr);
            };
            expect (std::abs (hzOf (tuned) - 220.0) < std::abs (hzOf (voice) - 220.0), "voz corrigida");

            // Alinhamento (sem atraso): ruído sem notas passa direto e cai no mesmo lugar.
            {
                MilionProcessor q;
                juce::Random rnd (7);
                std::vector<float> noise (44100);
                for (auto& v : noise) v = 0.2f * (rnd.nextFloat() * 2 - 1);
                q.capture.loadAudio (noise.data(), (int) noise.size(), sr, 0.0);
                juce::AudioBuffer<float> out;
                expect (q.renderTunedVoice (out));
                int bestLag = 0; double bestC = -1;
                for (int lag = -2000; lag <= 2000; ++lag)
                {
                    double c = 0;
                    for (int i = 5000; i < 30000; i += 2) c += (double) out.getSample (0, i) * noise[(size_t) (i - lag)];
                    if (c > bestC) { bestC = c; bestLag = lag; }
                }
                expectEquals (bestLag, 0, "atraso da voz exportada");
            }

            me->exportTunedVoice();
            expect (dir.getChildFile ("Voz afinada.wav").existsAsFile());
            expect (dir.getChildFile ("Mix com a voz afinada.wav").existsAsFile());
            me->showPage (MilionEditor::SeparatePage);
            expect (me->getSeparatePage().isVisible());
            ed.reset();
            p.setPreviewBacking (nullptr, 44100.0);
            dir.deleteRecursively();
        }
    }
};
static SeparationTests separationTests;

// =================================================================================================
// Afinação manual partindo da automática: sem edição toca igual; editar uma nota só muda ela.
class ManualFromAutoTests : public juce::UnitTest
{
public:
    ManualFromAutoTests() : juce::UnitTest ("Manual parte da automática"_u, "Milion") {}

    // Melodia desafinada em Dó maior, com notas fora da escala, escorregadas, vibrato e uma nota curta.
    static float melody (double t)
    {
        if (t < 0.2 || t > 3.8 || (t > 1.9 && t < 2.1)) return -1.f;
        const float vib = 0.25f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 5.5 * t);
        if (t < 0.8) return 60.3f + 0.3f * (float) (t - 0.5);
        if (t < 1.4) return 63.4f + vib;                                   // entre Ré# e Mi: a escala manda para o Mi
        if (t < 1.5) return 65.2f;                                         // nota curta
        if (t < 1.9) return 67.f - 0.4f + vib;
        if (t < 2.5) return 61.4f - 0.9f * (float) std::exp (-(t - 2.1) * 12); // Dó#: fora da escala, entra escorregando
        if (t < 3.1) return 59.3f + vib;
        return 57.2f + 0.8f * (float) (t - 3.1);                           // desliza de Lá até quase Lá#
    }
    static juce::AudioBuffer<float> voice()
    {
        const auto x = afin::sungLine (4.0, melody);
        juce::AudioBuffer<float> b (2, (int) x.size());
        for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, x.data(), (int) x.size());
        return b;
    }
    static void setup (MilionProcessor& p, int mode)
    {
        allOff (p);
        setParam (p, "pitchOn", 1); setParam (p, "pitchMode", (float) mode);
        setParam (p, "pitchKey", 0); setParam (p, "pitchScale", 1); // Dó maior
        setParam (p, "pitchSpeed", 25); setParam (p, "pitchHumanize", 40); setParam (p, "pitchTolerance", 10); setParam (p, "pitchVibrato", 30);
    }
    static juce::AudioBuffer<float> play (MilionProcessor& p, const juce::AudioBuffer<float>& in)
    {
        HarmonySectionTests::FakeHead head;
        return HarmonySectionTests::renderWithHead (p, in, head);
    }
    static float maxDiff (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, double from, double to)
    {
        float d = 0;
        for (int i = (int) (from * kSr); i < std::min ({ (int) (to * kSr), a.getNumSamples(), b.getNumSamples() }); ++i)
            d = std::max (d, std::abs (a.getSample (0, i) - b.getSample (0, i)));
        return d;
    }
    static std::vector<milion::dsp::PitchNote> notesOf (MilionProcessor& p)
    {
        const juce::SpinLock::ScopedLockType sl (p.notes.lock);
        return p.notes.notes;
    }

    void runTest() override
    {
        beginTest ("Referência: a voz no modo Automático"_u);
        const auto in = voice();
        MilionProcessor autoP; setup (autoP, 0);
        expectEquals (milion::scales()[1].mask, 0b101010110101, "a escala 1 é a maior"_u);
        const auto reference = play (autoP, in);
        expect (maxDiff (reference, in, 0.5, 3.5) > 0.05f, "a automática corrige alguma coisa"_u);

        beginTest ("Manual sem nenhuma nota toca igual ao Automático"_u);
        {
            MilionProcessor p; setup (p, 1);
            expectEquals (maxDiff (play (p, in), reference, 0, 4), 0.f);
        }

        MilionProcessor p; setup (p, 1);
        milion::ui::PitchEditor ed (p);
        ed.loadVoice (in.getReadPointer (0), in.getNumSamples(), kSr);
        const auto notes = notesOf (p);

        beginTest ("As notas geradas são as da automática e tocam igual a ela"_u);
        {
            expect (notes.size() >= 6, "notas: " + juce::String ((int) notes.size()));
            for (auto& n : notes)
            {
                logMessage (juce::String (n.start, 2) + "-" + juce::String (n.end, 2) + "  cantada " + juce::String (n.detected, 2) + "  alvo " + juce::String (n.target, 0));
                expect (n.autoTarget && n.autoShape && n.fromAuto);
                expect ((0b101010110101 >> ((int) n.target % 12)) & 1, "alvo na escala");
                expect (n.end - n.start >= 0.05);
            }
            auto at = [&] (double t) { for (auto& n : notes) if (t >= n.start && t <= n.end) return n.target; return -1.f; };
            expectEquals (at (1.1), 64.f); // o semitom mais próximo (Ré#) está fora da escala
            expectEquals (at (1.45), 65.f);
            expectEquals (maxDiff (play (p, in), reference, 0, 4), 0.f);
        }

        beginTest ("Mover uma nota só muda ela, e ela vai para a altura nova"_u);
        {
            size_t k = 0;
            while (k < notes.size() && ! (notes[k].start <= 2.8 && notes[k].end >= 2.8)) ++k;
            expect (k < notes.size());
            {
                const juce::SpinLock::ScopedLockType sl (p.notes.lock);
                p.notes.notes[k].target = 62.f; p.notes.notes[k].autoTarget = false;
            }
            const auto out = play (p, in);
            expectEquals (maxDiff (out, reference, 0, notes[k].start - 0.05), 0.f);
            expect (maxDiff (out, reference, notes[k].start + 0.1, notes[k].end) > 0.05f);
            juce::AudioBuffer<float> mid (2, (int) (0.3 * kSr));
            for (int c = 0; c < 2; ++c) mid.copyFrom (c, 0, out, c, (int) (2.75 * kSr), mid.getNumSamples());
            milion::dsp::YinDetector yin; yin.prepare (kSr);
            const auto tr = milion::dsp::engineTrace (mid.getReadPointer (0), mid.getNumSamples(), kSr, 0);
            std::vector<float> v;
            for (auto& f : tr) if (f.midi > 0) v.push_back (f.midi);
            expect (! v.empty());
            std::sort (v.begin(), v.end());
            if (! v.empty()) expectWithinAbsoluteError (v[v.size() / 2], 62.f, 0.2f);
        }

        beginTest ("Salvar e abrir o projeto mantém as notas ligadas à automática"_u);
        {
            juce::MemoryBlock mb; p.getStateInformation (mb);
            MilionProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
            expectEquals (maxDiff (play (q, in), play (p, in), 0, 4), 0.f);
        }

        beginTest ("Voltar ao automático desfaz tudo, até em notas de projeto antigo"_u);
        {
            {
                const juce::SpinLock::ScopedLockType sl (p.notes.lock);
                for (auto& n : p.notes.notes) { n.fromAuto = n.autoTarget = n.autoShape = false; n.flatten = 0.3f; n.vibrato = 1.f; n.target = std::round (n.detected); }
            }
            expect (maxDiff (play (p, in), reference, 0, 4) > 0.05f);
            ed.resetTargets();
            expectEquals (maxDiff (play (p, in), reference, 0, 4), 0.f);
            const auto back = notesOf (p);
            for (size_t i = 0; i < back.size(); ++i) expectEquals (back[i].target, notes[i].target);
        }

        beginTest ("Projeto antigo: fora das notas a voz segue sem correção"_u);
        {
            MilionProcessor o; setup (o, 1);
            { const juce::SpinLock::ScopedLockType sl (o.notes.lock); o.notes.notes = { { 0.0, 0.1, 60.f, 60.f, 0.3f, true } }; }
            MilionProcessor off; setup (off, 1); setParam (off, "pitchAmount", 0);
            expectEquals (maxDiff (play (o, in), play (off, in), 0.3, 4), 0.f);
        }

        beginTest ("Nota desligada (Delete) fica como cantou"_u);
        {
            milion::dsp::NoteStore ns; ns.notes = notes; ns.notes[1].enabled = false;
            milion::dsp::PitchNote n; bool found = true, follow = true;
            expect (ns.find (0.5 * (notes[1].start + notes[1].end), n, found, &follow));
            expect (! found && ! follow);
        }
    }
};
static ManualFromAutoTests manualFromAutoTests;

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    // Os testes não mexem no tamanho de janela guardado do usuário.
    milion::ui::window::storageOverride() = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("milion-testes-janela.xml");
    milion::ui::window::storageOverride().deleteFile();
    // Escreve cada linha direto na saída (no Windows o log padrão do JUCE só vai para o depurador,
    // e numa queda o CI não mostrava em que teste parou).
    struct ConsoleRunner : juce::UnitTestRunner
    {
        void logMessage (const juce::String& m) override { std::cout << m.toStdString() << std::endl; }
    } runner;
    runner.setAssertOnFailure (false);
    // MILION_TEST=trecho roda só os testes cujo nome contém o trecho (para iterar rápido).
    if (const char* only = std::getenv ("MILION_TEST"); only != nullptr && *only != 0)
    {
        juce::Array<juce::UnitTest*> sel;
        for (auto* t : juce::UnitTest::getTestsInCategory ("Milion"))
            if (t->getName().containsIgnoreCase (only)) sel.add (t);
        runner.runTests (sel);
    }
    else
        runner.runTestsInCategory ("Milion");
    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;
    std::cout << (failures == 0 ? "\nTODOS OS TESTES PASSARAM\n" : "\nFALHAS: " + std::to_string (failures) + "\n");
    return failures == 0 ? 0 : 1;
}
