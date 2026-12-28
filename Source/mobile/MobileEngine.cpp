#include "MobileEngine.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include "../PluginProcessor.h"
#include "../Presets.h"
#include "../Text.h"
#include "../dsp/Dynamics.h"
#include "../dsp/Separation.h"
#include "../dsp/PYin.h"
#include "../Parameters.h"

namespace milion::mobile
{
namespace
{
// Filtro de 2ª ordem (forma direta II transposta), em double.
struct Biquad2
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    double process (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};

// Ponderação K da BS.1770 (prateleira de agudos + passa-altas), calculada para qualquer taxa.
std::pair<Biquad2, Biquad2> kWeighting (double sr)
{
    Biquad2 shelf, hp;
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr);
        const double Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        shelf.b0 = (Vh + Vb * K / Q + K * K) / a0;
        shelf.b1 = 2.0 * (K * K - Vh) / a0;
        shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
        shelf.a1 = 2.0 * (K * K - 1.0) / a0;
        shelf.a2 = (1.0 - K / Q + K * K) / a0;
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr);
        const double a0 = 1.0 + K / Q + K * K;
        hp.b0 = 1.0; hp.b1 = -2.0; hp.b2 = 1.0;
        hp.a1 = 2.0 * (K * K - 1.0) / a0;
        hp.a2 = (1.0 - K / Q + K * K) / a0;
    }
    return { shelf, hp };
}

void setValue (MilionProcessor& p, const char* pid, float v)
{
    if (auto* prm = p.apvts.getParameter (pid))
        prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

float value (MilionProcessor& p, const char* pid)
{
    auto* v = p.apvts.getRawParameterValue (pid);
    return v != nullptr ? v->load() : 0.f;
}

// Passa o áudio inteiro pelo processador e devolve a saída alinhada (sem a latência).
bool runPass (MilionProcessor& proc, const juce::AudioBuffer<float>& in, double sr, juce::AudioBuffer<float>& out,
              const std::function<bool (float)>& progress, float from, float to)
{
    constexpr int block = 512;
    proc.prepareToPlay (sr, block);
    const int lat = proc.getLatencySamples(), n = in.getNumSamples(), total = n + lat;
    const int inCh = in.getNumChannels();
    out.setSize (2, n, false, true, false);
    out.clear();
    juce::AudioBuffer<float> blk (2, block);
    juce::MidiBuffer midi;
    TimePlayHead head;
    proc.setPlayHead (&head);
    struct Detach { MilionProcessor& p; ~Detach() { p.setPlayHead (nullptr); } } detach { proc };
    int reportEvery = 0;
    for (int pos = 0; pos < total; pos += block)
    {
        const int k = std::min (block, total - pos);
        blk.setSize (2, k, false, false, true);
        for (int c = 0; c < 2; ++c)
        {
            const int src = std::min (c, inCh - 1);
            const int avail = juce::jlimit (0, k, n - pos);
            if (avail > 0) blk.copyFrom (c, 0, in, src, pos, avail);
            if (avail < k) blk.clear (c, avail, k - avail);
        }
        head.seconds = (double) pos / sr;
        proc.processBlock (blk, midi);
        // Amostra "pos + i" da saída corresponde à entrada "pos + i - lat".
        const int dst = pos - lat;
        const int skip = std::max (0, -dst), len = std::min (k, n - dst) - skip;
        if (len > 0)
            for (int c = 0; c < 2; ++c) out.copyFrom (c, dst + skip, blk, c, skip, len);
        if (progress && ++reportEvery >= 64)
        {
            reportEvery = 0;
            if (! progress (from + (to - from) * (float) pos / (float) total)) return false;
        }
    }
    proc.releaseResources();
    return true;
}
} // namespace

float integratedLufs (const juce::AudioBuffer<float>& buffer, double sr)
{
    const int n = buffer.getNumSamples(), chs = std::min (2, buffer.getNumChannels());
    if (n <= 0 || chs <= 0 || sr <= 0) return -70.f;
    // Energia ponderada por amostra (soma dos canais, pesos 1,0 para esquerdo e direito).
    std::vector<double> z ((size_t) n, 0.0);
    for (int c = 0; c < chs; ++c)
    {
        auto [shelf, hp] = kWeighting (sr);
        const float* x = buffer.getReadPointer (c);
        for (int i = 0; i < n; ++i)
        {
            const double y = hp.process (shelf.process (x[i]));
            z[(size_t) i] += y * y;
        }
    }
    // Blocos de 400 ms com 75% de sobreposição.
    const int win = (int) std::lround (0.4 * sr), hop = std::max (1, win / 4);
    if (n < win) return -70.f;
    std::vector<double> blocks;
    double acc = 0;
    for (int i = 0; i < win; ++i) acc += z[(size_t) i];
    for (int start = 0;; start += hop)
    {
        blocks.push_back (acc / win);
        if (start + hop + win > n) break;
        for (int i = 0; i < hop; ++i) acc += z[(size_t) (start + win + i)] - z[(size_t) (start + i)];
    }
    auto lufsOf = [] (double ms) { return -0.691 + 10.0 * std::log10 (std::max (ms, 1e-12)); };
    double sum = 0; int cnt = 0;
    for (auto b : blocks) if (lufsOf (b) > -70.0) { sum += b; ++cnt; }
    if (cnt == 0) return -70.f;
    const double relGate = lufsOf (sum / cnt) - 10.0;
    sum = 0; cnt = 0;
    for (auto b : blocks) if (lufsOf (b) > -70.0 && lufsOf (b) > relGate) { sum += b; ++cnt; }
    return cnt == 0 ? -70.f : (float) lufsOf (sum / cnt);
}

juce::StringArray presetsForMode (int mode)
{
    juce::StringArray out;
    for (auto& p : factoryPresets())
        if (presetMode (p) == mode)
            out.add (p.category + "\t" + p.name + "\t" + p.description);
    return out;
}

dsp::AnalysisResult analyse (const juce::AudioBuffer<float>& in, double sr, int mode)
{
    std::vector<float> mono ((size_t) in.getNumSamples());
    const int chs = in.getNumChannels();
    for (int i = 0; i < in.getNumSamples(); ++i)
    {
        float v = 0;
        for (int c = 0; c < chs; ++c) v += in.getSample (c, i);
        mono[(size_t) i] = v / (float) chs;
    }
    return dsp::Assistant::analyse (mono, sr, mode == GuitarMode);
}

juce::String analysisSummary (const dsp::AnalysisResult& r, const MixSettings& s)
{
    if (! r.valid || r.summary.isEmpty()) return {};
    // Sem afinação, o tom não interessa a quem está no app (e lá não há onde escolher).
    const bool keyMatters = s.mode == VoiceMode && s.tune;
    juce::StringArray parts;
    for (auto& part : juce::StringArray::fromTokens (r.summary, "|", ""))
        if (keyMatters || ! part.trim().startsWith ("Tom")) parts.add (part.trim());
    return parts.joinIntoString ("  |  ");
}

void configure (MilionProcessor& proc, const MixSettings& s, const dsp::AnalysisResult* analysis)
{
    const int mode = juce::jlimit (0, 2, s.mode);
    proc.switchSource (mode);
    const auto& list = factoryPresets();
    int index = firstPresetOfMode (mode);
    for (int i = 0; i < (int) list.size(); ++i)
        if (list[(size_t) i].name == s.preset && presetMode (list[(size_t) i]) == mode) { index = i; break; }
    proc.setCurrentProgram (index); // sempre do zero: o mesmo resultado no ao vivo e na exportação
    setValue (proc, id::source, (float) mode);
    if (analysis != nullptr && s.analyse) proc.applyAnalysis (*analysis);
    // Afinação só na voz sozinha (e só se a pessoa quiser).
    if (mode != VoiceMode || ! s.tune) setValue (proc, id::pitchOn, 0);
    else if (s.forceTune && value (proc, id::pitchOn) < 0.5f)
    {
        // Preset sem afinação: liga uma natural (a mesma do "Pagode Romântico").
        setValue (proc, id::pitchOn, 1);
        setValue (proc, id::pitchMode, 0);
        setValue (proc, id::pitchSpeed, 25);
        setValue (proc, id::pitchHumanize, 40);
        setValue (proc, id::pitchTolerance, 10);
        setValue (proc, id::pitchVibrato, 30);
        setValue (proc, id::pitchAmount, 100);
    }
    if (s.cleanup > 0.5f)
    {
        setValue (proc, id::dnOn, 1);
        const float want = 4.f + 0.16f * juce::jlimit (0.f, 100.f, s.cleanup); // até 20 dB
        setValue (proc, id::dnReduction, std::max (value (proc, id::dnReduction), want));
    }
    applyPitch (proc, s);
    setMacros (proc, s);
    // A proteção contra estouro (limitador no fim) fica sempre ligada: o volume final sobe sem distorcer.
    setValue (proc, id::limOn, 1);
    setValue (proc, id::limCeiling, -1.f);
    if (s.outTrimDb != 0)
        setValue (proc, id::outGain, juce::jlimit (-24.f, 24.f, value (proc, id::outGain) + s.outTrimDb));
}

void applyPitch (MilionProcessor& proc, const MixSettings& s)
{
    if (juce::jlimit (0, 2, s.mode) == VoiceMode && s.tune && value (proc, id::pitchOn) > 0.5f)
    {
        if (s.pitchKey >= 0) setValue (proc, id::pitchKey, (float) juce::jlimit (0, 11, s.pitchKey));
        if (s.pitchScale >= 0) setValue (proc, id::pitchScale, (float) juce::jlimit (0, (int) scales().size() - 1, s.pitchScale));
        if (s.pitchSpeed >= 0) setValue (proc, id::pitchSpeed, juce::jlimit (0.f, 400.f, s.pitchSpeed));
        if (s.pitchHumanize >= 0) setValue (proc, id::pitchHumanize, juce::jlimit (0.f, 100.f, s.pitchHumanize));
        setManualNotes (proc, s);
    }
    else
        setManualNotes (proc, MixSettings {});
}

void setManualNotes (MilionProcessor& proc, const MixSettings& s)
{
    const bool manual = s.manualTuning && s.notes != nullptr && ! s.notes->empty() && s.mode == VoiceMode && s.tune;
    {
        const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
        if (manual) proc.notes.notes = *s.notes;
        else proc.notes.notes.clear();
    }
    setValue (proc, id::pitchMode, manual ? 1.f : 0.f);
}

void setMacros (MilionProcessor& proc, const MixSettings& s)
{
    setValue (proc, id::macroPresence, juce::jlimit (-100.f, 100.f, s.presence));
    setValue (proc, id::macroRasp, juce::jlimit (0.f, 100.f, s.rasp));
    setValue (proc, id::macroSpace, juce::jlimit (0.f, 100.f, s.space));
    setValue (proc, id::macroBright, juce::jlimit (-100.f, 100.f, s.bright));
    setValue (proc, id::macroControl, juce::jlimit (0.f, 100.f, s.control));
}

RenderResult render (const juce::AudioBuffer<float>& in, double sr, const MixSettings& s,
                     juce::AudioBuffer<float>& out, std::function<bool (float)> progress, bool normaliseLoudness)
{
    RenderResult res;
    if (in.getNumSamples() < (int) (sr * 0.5) || in.getNumChannels() < 1)
    {
        res.error = "O áudio é curto demais para mixar (menos de meio segundo)."_u;
        return res;
    }
    res.inputLufs = integratedLufs (in, sr);
    juce::StringArray notes;

    // No celular a mixagem roda numa thread própria. Tudo que mexe no estado do processador
    // (ValueTree, presets, timers) acontece com a thread de mensagens travada, como no plugin,
    // onde isso é feito pela interface. O processamento em si só lê os parâmetros (atômicos).
    std::unique_ptr<MilionProcessor> proc;
    auto lockedRelease = [&proc] { const juce::MessageManagerLock mml; proc.reset(); };
    struct Releaser { std::function<void()> f; ~Releaser() { f(); } } releaser { lockedRelease };
    std::unique_ptr<juce::MessageManagerLock> setupLock (new juce::MessageManagerLock());
    proc = std::make_unique<MilionProcessor>();
    proc->setPlayConfigDetails (2, 2, sr, 512);
    const int mode = juce::jlimit (0, 2, s.mode);
    if (s.analyse)
    {
        const auto r = analyse (in, sr, mode);
        configure (*proc, s, &r);
        const auto txt = analysisSummary (r, s);
        if (txt.isNotEmpty()) notes.add (txt);
    }
    else
        configure (*proc, s, nullptr);

    setupLock.reset();

    // 1ª passada: o som; mede o volume. 2ª (se precisar): acerta o volume no ganho de saída,
    // antes da proteção, para subir sem passar do teto.
    if (! runPass (*proc, in, sr, out, progress, 0.f, normaliseLoudness ? 0.5f : 1.f)) { res.cancelled = true; return res; }
    float lufs = integratedLufs (out, sr);
    const float delta = s.loudnessLufs - lufs;
    if (normaliseLoudness && lufs > -69.f && std::abs (delta) > 0.5f)
    {
        {
            const juce::MessageManagerLock mml;
            setValue (*proc, id::outGain, juce::jlimit (-24.f, 24.f, value (*proc, id::outGain) + delta));
        }
        if (! runPass (*proc, in, sr, out, progress, 0.5f, 1.f)) { res.cancelled = true; return res; }
        lufs = integratedLufs (out, sr);
        // Se ainda passou do alvo, só abaixa (abaixar nunca estoura).
        if (lufs > s.loudnessLufs + 0.3f)
        {
            out.applyGain (juce::Decibels::decibelsToGain (s.loudnessLufs - lufs));
            lufs = integratedLufs (out, sr);
        }
    }
    if (progress) progress (1.f);
    res.outputLufs = lufs;
    notes.add ("Volume final: "_u + juce::String (lufs, 1) + " LUFS (entrada " + juce::String (res.inputLufs, 1) + " LUFS).");
    res.summary = notes.joinIntoString ("\n");
    res.ok = true;
    return res;
}

bool readWav (const juce::File& f, juce::AudioBuffer<float>& out, double& sampleRate)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
    if (reader == nullptr) return false;
    const int len = (int) std::min<juce::int64> (reader->lengthInSamples, std::numeric_limits<int>::max() / 2);
    const int chs = (int) juce::jlimit (1u, 2u, reader->numChannels);
    out.setSize (chs, len);
    reader->read (&out, 0, len, 0, true, chs > 1);
    sampleRate = reader->sampleRate;
    return sampleRate > 0;
}

bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double sampleRate, int bits)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (f));
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                    .withSampleRate (sampleRate).withNumChannels (b.getNumChannels()).withBitsPerSample (bits)));
    return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

RenderResult renderFile (const juce::File& inWav, const juce::File& outWav, const MixSettings& s,
                         std::function<bool (float)> progress)
{
    RenderResult res;
    juce::AudioBuffer<float> in;
    double sr = 0;
    if (! readWav (inWav, in, sr)) { res.error = "Não consegui ler o áudio do vídeo."_u; return res; }

    juce::AudioBuffer<float> out;
    res = render (in, sr, s, out, std::move (progress));
    if (! res.ok) return res;
    if (! writeWav (outWav, out, sr))
    {
        res.ok = false;
        res.error = "Não consegui gravar o áudio mixado."_u;
    }
    return res;
}

// ---------------------------------------------------------------- voz e violão separados (IA)

void setNoteOrigin (dsp::PitchNote& n, NoteOrigin origin)
{
    n.fromAuto = n.autoShape = origin != NoteOrigin::Legacy;
    n.autoTarget = origin == NoteOrigin::Auto;
    n.flatten = origin == NoteOrigin::Legacy ? 0.3f : 1.0f;
}

VoiceNotes analyseVoiceNotes (const juce::AudioBuffer<float>& voice, double sr)
{
    VoiceNotes v;
    const int n = voice.getNumSamples(), chs = voice.getNumChannels();
    if (n <= 0 || chs <= 0) return v;
    std::vector<float> mono ((size_t) n, 0.f);
    for (int c = 0; c < chs; ++c)
        for (int i = 0; i < n; ++i) mono[(size_t) i] += voice.getSample (c, i) / (float) chs;
    v.trace = dsp::cleanPitchTrace (dsp::PYin::analyse (mono.data(), n, sr, 0.0));
    const auto a = dsp::Assistant::analyse (mono, sr, false);
    if (a.valid && a.key >= 0) { v.key = a.key; v.scale = a.scaleIndex; }
    // As notas que a automática escolhe no tom achado (sem tom: todos os semitons).
    dsp::PitchCorrector::Settings ps;
    ps.vibrato = 0.3f; // o "Preservar vibrato" da afinação do app
    if (v.key >= 0 && v.scale >= 0 && v.scale < (int) scales().size()) { ps.key = v.key; ps.scaleMask = scales()[(size_t) v.scale].mask; }
    v.notes = dsp::autoNotes (dsp::engineTrace (mono.data(), n, sr, 0.0), ps);
    return v;
}

MixSettings voiceSettings (const MixSettings& s)
{
    auto v = s;
    v.mode = VoiceMode;
    v.preset = s.voicePreset;
    v.separate = false;
    v.outTrimDb = 0;
    return v;
}

MixSettings guitarSettings (const MixSettings& s)
{
    auto g = s;
    g.mode = GuitarMode;
    g.preset = s.guitarPreset;
    g.tune = false;
    g.forceTune = false;
    g.separate = false;
    g.outTrimDb = 0;
    return g;
}

std::pair<float, float> stemGains (float voiceLufs, float guitarLufs, float voiceDb)
{
    float rel = voiceDb; // correção da voz em relação ao violão, em dB
    if (voiceLufs > -60.f && guitarLufs > -60.f)
        rel += juce::jlimit (-12.f, 12.f, kVoiceOverGuitarDb - (voiceLufs - guitarLufs));
    rel = juce::jlimit (-24.f, 24.f, rel);
    return { juce::Decibels::decibelsToGain (rel * 0.5f), juce::Decibels::decibelsToGain (-rel * 0.5f) };
}

RenderResult separateFile (const juce::File& modelFile, const juce::File& inWav,
                           const juce::File& voiceWav, const juce::File& guitarWav,
                           std::function<bool (float)> progress)
{
    RenderResult res;
    juce::AudioBuffer<float> mix;
    double sr = 0;
    if (! readWav (inWav, mix, sr)) { res.error = "Não consegui ler o áudio do vídeo."_u; return res; }
    if (progress && ! progress (0.f)) { res.cancelled = true; return res; }
    juce::AudioBuffer<float> voice;
    {
        sep::Model model; // ~320 MB: só fica na memória enquanto separa
        juce::String err;
        if (! model.load (modelFile, err)) { res.error = err; return res; }
        const auto r = sep::separateVoice (model, mix, sr, voice, [&] (float p) { return ! progress || progress (0.02f + 0.96f * p); }, false);
        if (r.cancelled) { res.cancelled = true; return res; }
        if (! r.ok) { res.error = r.error; return res; }
    }
    const auto guitar = sep::accompaniment (mix, voice);
    if (! writeWav (voiceWav, voice, sr, 24) || ! writeWav (guitarWav, guitar, sr, 24))
    {
        voiceWav.deleteFile();
        guitarWav.deleteFile();
        res.error = "Não consegui gravar as faixas separadas."_u;
        return res;
    }
    if (progress) progress (1.f);
    res.ok = true;
    res.inputLufs = integratedLufs (mix, sr);
    return res;
}

namespace
{
// O que a análise disse (primeira linha do resumo do render, sem o "Volume final").
juce::String analysisLine (const RenderResult& r)
{
    auto lines = juce::StringArray::fromLines (r.summary);
    lines.removeEmptyStrings();
    for (int i = lines.size(); --i >= 0;)
        if (lines[i].startsWith ("Volume final")) lines.remove (i);
    return lines.joinIntoString ("  |  ");
}
} // namespace

RenderResult renderStems (const juce::AudioBuffer<float>& voice, const juce::AudioBuffer<float>& guitar, double sr,
                          const MixSettings& s, juce::AudioBuffer<float>& out,
                          std::function<bool (float)> progress, bool normaliseLoudness)
{
    RenderResult res;
    const int n = std::min (voice.getNumSamples(), guitar.getNumSamples());
    if (n < (int) (sr * 0.5)) { res.error = "O áudio é curto demais para mixar (menos de meio segundo)."_u; return res; }
    auto part = [&progress] (float from, float to)
    {
        return [&progress, from, to] (float p) { return ! progress || progress (from + (to - from) * p); };
    };
    juce::AudioBuffer<float> outV, outG;
    // Só uma faixa: a outra nem passa pelo Milion (e entra com ganho zero).
    const bool wantVoice = s.stemsOnly != 2, wantGuitar = s.stemsOnly != 1;
    RenderResult rv, rg;
    rv.ok = rg.ok = true;
    if (wantVoice) rv = render (voice, sr, voiceSettings (s), outV, part (0.f, wantGuitar ? 0.5f : 0.95f), false);
    if (! rv.ok) return rv;
    if (wantGuitar) rg = render (guitar, sr, guitarSettings (s), outG, part (wantVoice ? 0.5f : 0.f, 0.95f), false);
    if (! rg.ok) return rg;
    if (! wantVoice) { outV.setSize (2, n); outV.clear(); }
    if (! wantGuitar) { outG.setSize (2, n); outG.clear(); }

    auto [gv, gg] = stemGains (rv.outputLufs, rg.outputLufs, s.voiceDb);
    if (! wantVoice) gv = 0.f;
    if (! wantGuitar) gg = 0.f;
    out.setSize (2, n);
    for (int c = 0; c < 2; ++c)
    {
        out.copyFrom (c, 0, outV, c, 0, n);
        out.applyGain (c, 0, n, gv);
        out.addFrom (c, 0, outG, c, 0, n, gg);
    }
    res.inputLufs = integratedLufs (voice, sr); // só informativo
    float lufs = integratedLufs (out, sr);
    if (normaliseLoudness && lufs > -69.f)
    {
        // Volume final + proteção contra estouro (o mesmo limitador do plugin, com antecipação).
        out.applyGain (juce::Decibels::decibelsToGain (juce::jlimit (-24.f, 24.f, s.loudnessLufs - lufs)));
        dsp::Limiter lim;
        lim.prepare (sr);
        const int lat = lim.latencySamples();
        juce::AudioBuffer<float> padded (2, n + lat);
        padded.clear();
        for (int c = 0; c < 2; ++c) padded.copyFrom (c, 0, out, c, 0, n);
        lim.process (padded.getArrayOfWritePointers(), 2, n + lat, -1.0f);
        for (int c = 0; c < 2; ++c) out.copyFrom (c, 0, padded, c, lat, n);
        lufs = integratedLufs (out, sr);
        if (lufs > s.loudnessLufs + 0.3f)
        {
            out.applyGain (juce::Decibels::decibelsToGain (s.loudnessLufs - lufs));
            lufs = integratedLufs (out, sr);
        }
    }
    if (progress) progress (1.f);
    res.outputLufs = lufs;
    juce::StringArray notes;
    const auto av = analysisLine (rv), ag = analysisLine (rg);
    if (av.isNotEmpty()) notes.add ("Voz: " + av);
    if (ag.isNotEmpty()) notes.add ("Violão: "_u + ag);
    notes.add ("Volume final: "_u + juce::String (lufs, 1) + " LUFS.");
    res.summary = notes.joinIntoString ("\n");
    res.ok = true;
    return res;
}

RenderResult renderStemsFile (const juce::File& voiceWav, const juce::File& guitarWav, const juce::File& outWav,
                              const MixSettings& s, std::function<bool (float)> progress)
{
    RenderResult res;
    juce::AudioBuffer<float> voice, guitar;
    double sv = 0, sg = 0;
    if (! readWav (voiceWav, voice, sv) || ! readWav (guitarWav, guitar, sg) || std::abs (sv - sg) > 0.5)
    {
        res.error = "Não consegui ler as faixas separadas."_u;
        return res;
    }
    juce::AudioBuffer<float> out;
    res = renderStems (voice, guitar, sv, s, out, std::move (progress));
    if (! res.ok) return res;
    if (! writeWav (outWav, out, sv))
    {
        res.ok = false;
        res.error = "Não consegui gravar o áudio mixado."_u;
    }
    return res;
}
} // namespace milion::mobile
