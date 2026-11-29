// Testes automatizados do Milion. Rodam no CI (ctest) e localmente:
//   cmake --build build --target MilionTests && ctest --test-dir build --output-on-failure
#include <juce_audio_formats/juce_audio_formats.h>
#include "../Source/PluginProcessor.h"
#include "../Source/Presets.h"
#include "../Source/PluginEditor.h"

namespace
{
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
} // namespace

// =================================================================================================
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

        struct Opt { const char* pid; int count; const char* extraOn; };
        const Opt opts[] = { { "compStyle", 6, "compOn" }, { "dlyMode", 4, "dlyOn" }, { "rvbType", 9, "rvbOn" },
                             { "chMode", 4, "chOn" }, { "ampType", 5, "ampOn" }, { "ampCab", 3, "ampOn" } };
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
                a.notes.notes.push_back ({ 1.0, 1.5, 57.3f, 59.f, 0.4f, true });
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
                                M::PunchDoubler, M::Output })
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

static NullTests nullTests;
static ModeTests modeTests;
static PitchTests pitchTests;
static RobustnessTests robustnessTests;
static StateTests stateTests;
static MatchTests matchTests;
static ManualEditTests manualEditTests;

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);
    runner.runTestsInCategory ("Milion");
    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;
    std::cout << (failures == 0 ? "\nTODOS OS TESTES PASSARAM\n" : "\nFALHAS: " + std::to_string (failures) + "\n");
    return failures == 0 ? 0 : 1;
}
