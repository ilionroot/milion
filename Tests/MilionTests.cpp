// Testes automatizados do Milion. Rodam no CI (ctest) e localmente:
//   cmake --build build --target MilionTests && ctest --test-dir build --output-on-failure
#include <juce_audio_formats/juce_audio_formats.h>
#include "../Source/PluginProcessor.h"
#include "../Source/Presets.h"
#include "../Source/ui/PitchEditor.h"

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

static NullTests nullTests;
static ModeTests modeTests;
static PitchTests pitchTests;
static RobustnessTests robustnessTests;
static StateTests stateTests;
static MatchTests matchTests;
static PianoRollTests pianoRollTests;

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
