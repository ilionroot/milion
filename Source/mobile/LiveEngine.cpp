#include "LiveEngine.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include "../PluginProcessor.h"
#include "../Presets.h"

namespace milion::mobile
{
namespace
{
bool sameSound (const MixSettings& a, const MixSettings& b)
{
    return a.mode == b.mode && a.preset == b.preset && a.analyse == b.analyse && a.tune == b.tune
        && a.cleanup == b.cleanup && a.separate == b.separate && a.voicePreset == b.voicePreset
        && a.guitarPreset == b.guitarPreset && a.forceTune == b.forceTune;
}

bool samePitch (const MixSettings& a, const MixSettings& b)
{
    return a.pitchKey == b.pitchKey && a.pitchScale == b.pitchScale && a.pitchSpeed == b.pitchSpeed
        && a.pitchHumanize == b.pitchHumanize && a.manualTuning == b.manualTuning && a.notes == b.notes;
}

bool wantsStems (const MixSettings& s) { return s.separate && s.mode == BothMode; }
} // namespace

LiveEngine::LiveEngine()
{
    const juce::MessageManagerLock mml;
    proc = std::make_unique<MilionProcessor>();
    proc->setPlayConfigDetails (2, 2, 48000.0, 512);
    mainHead.active = false;
    proc->setPlayHead (&mainHead);
    configure (*proc, settings, nullptr);
    applied = settings;
    configured = true;
}

LiveEngine::~LiveEngine()
{
    const juce::MessageManagerLock mml;
    proc.reset();
    voiceLane.proc.reset();
    guitarLane.proc.reset();
}

bool LiveEngine::loadSource (const juce::File& wav)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (wav));
    if (reader == nullptr) return false;
    const int len = (int) std::min<juce::int64> (reader->lengthInSamples, std::numeric_limits<int>::max() / 2);
    const int chs = (int) juce::jlimit (1u, 2u, reader->numChannels);
    juce::AudioBuffer<float> b (chs, len);
    reader->read (&b, 0, len, 0, true, chs > 1);
    {
        std::lock_guard<std::mutex> g (settingsLock);
        std::lock_guard<std::mutex> g2 (stemLock); // a thread do som lê o original para se achar nas faixas
        source = std::move (b);
        sourceRate = reader->sampleRate;
        analyses.clear();
        sourceLoaded.store (true);
    }
    reconfigure (getSettings()); // agora com a análise
    return true;
}

const dsp::AnalysisResult* LiveEngine::analysisFor (int mode)
{
    if (! sourceLoaded.load() || source.getNumSamples() < (int) (sourceRate * 0.5)) return nullptr;
    auto it = analyses.find (mode);
    if (it == analyses.end()) it = analyses.emplace (mode, analyse (source, sourceRate, mode)).first;
    return &it->second;
}

MixSettings LiveEngine::getSettings() const
{
    std::lock_guard<std::mutex> g (settingsLock);
    return settings;
}

juce::String LiveEngine::lastSummary() const
{
    std::lock_guard<std::mutex> g (settingsLock);
    return summary;
}

void LiveEngine::reconfigure (const MixSettings& s)
{
    if (wantsStems (s) && stemsLoaded.load())
    {
        configureLanes (s);
        applied = s;
        configured = true;
        return;
    }
    stemsWanted.store (false);
    const dsp::AnalysisResult* a = nullptr;
    {
        std::lock_guard<std::mutex> g (settingsLock);
        a = s.analyse ? analysisFor (s.mode) : nullptr; // a análise (se nova) roda aqui, fora da trava de mensagens
        summary = a != nullptr ? analysisSummary (*a, s) : juce::String();
    }
    auto withTrim = s;
    withTrim.outTrimDb = trimDb;
    const juce::MessageManagerLock mml;
    configure (*proc, withTrim, a);
    applied = s;
    manualActive.store (s.manualTuning && s.mode == VoiceMode && s.tune && s.notes != nullptr && ! s.notes->empty());
    configured = true;
}

void LiveEngine::setSettings (const MixSettings& s)
{
    {
        std::lock_guard<std::mutex> g (settingsLock);
        settings = s;
    }
    if (! configured || ! sameSound (s, applied))
    {
        if (s.mode != applied.mode || s.preset != applied.preset) trimDb = 0; // o volume muda: mede de novo
        reconfigure (s);
        return;
    }
    const juce::MessageManagerLock mml;
    if (stemsWanted.load())
    {
        if (voiceLane.proc != nullptr && ! samePitch (s, applied)) applyPitch (*voiceLane.proc, voiceSettings (s));
        if (voiceLane.proc != nullptr) setMacros (*voiceLane.proc, voiceSettings (s));
        if (guitarLane.proc != nullptr) setMacros (*guitarLane.proc, guitarSettings (s));
        if (s.voiceDb != applied.voiceDb) updateStemGains (s);
    }
    else
    {
        if (! samePitch (s, applied)) applyPitch (*proc, s);
        setMacros (*proc, s);
        manualActive.store (s.manualTuning && s.mode == VoiceMode && s.tune && s.notes != nullptr && ! s.notes->empty());
    }
    applied = s;
}

float LiveEngine::matchLoudness (double maxSeconds)
{
    if (wantsStems (getSettings()) && stemsLoaded.load())
    {
        // Mede cada faixa mixada (num trecho) para o equilíbrio voz x violão e o volume final.
        juce::AudioBuffer<float> v, g;
        double sr;
        MixSettings s;
        {
            std::lock_guard<std::mutex> g2 (stemLock);
            sr = stemRate;
            const int n = std::min (stemVoice.getNumSamples(), (int) (maxSeconds * sr));
            v.makeCopyOf (stemVoice); v.setSize (v.getNumChannels(), n, true);
            g.makeCopyOf (stemGuitar); g.setSize (g.getNumChannels(), n, true);
        }
        s = getSettings();
        juce::AudioBuffer<float> ov, og;
        const auto rv = render (v, sr, voiceSettings (s), ov, {}, false);
        const auto rg = render (g, sr, guitarSettings (s), og, {}, false);
        if (! rv.ok || ! rg.ok) return 0;
        measuredVoiceLufs = rv.outputLufs;
        measuredGuitarLufs = rg.outputLufs;
        const auto [gv, gg] = stemGains (rv.outputLufs, rg.outputLufs, s.voiceDb);
        juce::AudioBuffer<float> sum (2, ov.getNumSamples());
        for (int c = 0; c < 2; ++c) { sum.copyFrom (c, 0, ov, c, 0, sum.getNumSamples()); sum.applyGain (c, 0, sum.getNumSamples(), gv); sum.addFrom (c, 0, og, c, 0, sum.getNumSamples(), gg); }
        const float lufs = integratedLufs (sum, sr);
        const float trim = lufs > -69.f ? juce::jlimit (-24.f, 24.f, s.loudnessLufs - lufs) : 0.f;
        gainVoice.store (gv); gainGuitar.store (gg);
        stemTrim.store (juce::Decibels::decibelsToGain (trim));
        return trim;
    }
    juce::AudioBuffer<float> part;
    double sr;
    MixSettings s;
    {
        std::lock_guard<std::mutex> g (settingsLock);
        if (! sourceLoaded.load()) return 0;
        sr = sourceRate;
        const int n = std::min (source.getNumSamples(), (int) (maxSeconds * sr));
        part.setSize (source.getNumChannels(), n);
        for (int c = 0; c < source.getNumChannels(); ++c) part.copyFrom (c, 0, source, c, 0, n);
        s = settings;
    }
    // A mesma mixagem da exportação, num trecho, só para medir quanto falta até o volume final.
    juce::AudioBuffer<float> out;
    s.outTrimDb = 0;
    const auto r = render (part, sr, s, out, {}, false);
    if (! r.ok || r.outputLufs < -69.f) return trimDb;
    trimDb = juce::jlimit (-24.f, 24.f, s.loudnessLufs - r.outputLufs);
    reconfigure (getSettings());
    return trimDb;
}

// ---------------------------------------------------------------- thread do som

void LiveEngine::prepare (double sampleRate, int maxFrames)
{
    rate = sampleRate;
    maxBlock = 512;
    juce::ignoreUnused (maxFrames);
    proc->setPlayConfigDetails (2, 2, sampleRate, maxBlock);
    proc->prepareToPlay (sampleRate, maxBlock);
    work.setSize (2, maxBlock);
    dryOut.setSize (2, maxBlock);
    alignedLatency = proc->getLatencySamples();
    pendingDrop = alignedLatency;
    dryDelay.setSize (2, std::max (1, alignedLatency + 1));
    dryDelay.clear();
    dryPos = 0;
    flushRequested.store (false);
    limiter.prepare (sampleRate);
    limiter.setLookahead (false);
    std::lock_guard<std::mutex> g (stemLock);
    for (auto* lane : { &voiceLane, &guitarLane })
        if (lane->proc != nullptr)
        {
            lane->proc->setPlayConfigDetails (2, 2, sampleRate, maxBlock);
            lane->proc->prepareToPlay (sampleRate, maxBlock);
            lane->next = -1;
        }
    playPos = -1;
}

void LiveEngine::flush()
{
    flushRequested.store (true);
}

int LiveEngine::process (const int16_t* in, int frames, int inChannels, int16_t* out, int outCapacityFrames)
{
    if (rate <= 0) return 0;
    if (stemsActive())
    {
        const int r = processStems (in, frames, inChannels, out, outCapacityFrames);
        if (r >= 0) return r;
    }
    if (flushRequested.exchange (false)) { pendingDrop = alignedLatency; playPos = -1; } // o que está na fila é de antes do pulo
    constexpr float toFloat = 1.f / 32768.f;
    juce::MidiBuffer midi;
    int written = 0;
    const bool dry = bypass.load();
    for (int pos = 0; pos < frames; pos += maxBlock)
    {
        const int n = std::min (maxBlock, frames - pos);
        work.setSize (2, n, false, false, true);
        for (int c = 0; c < 2; ++c)
        {
            const int src = std::min (c, inChannels - 1);
            float* w = work.getWritePointer (c);
            for (int i = 0; i < n; ++i) w[i] = (float) in[(size_t) ((pos + i) * inChannels + src)] * toFloat;
        }
        // O original passa pelo mesmo atraso, para "Original"/"Milion" trocar sem pular.
        const int dlen = dryDelay.getNumSamples();
        dryOut.setSize (2, n, false, false, true);
        for (int c = 0; c < 2; ++c)
        {
            const float* w = work.getReadPointer (c);
            float* d = dryDelay.getWritePointer (c);
            float* o = dryOut.getWritePointer (c);
            int p = dryPos;
            for (int i = 0; i < n; ++i)
            {
                const int readAt = (p + dlen - std::min (alignedLatency, dlen - 1)) % dlen;
                d[p] = w[i];
                o[i] = d[readAt];
                p = (p + 1) % dlen;
            }
        }
        dryPos = (dryPos + n) % dlen;

        // Afinação à mão: o afinador segue as notas pelo tempo do vídeo, que se acha pelo som.
        if (manualActive.load())
        {
            const auto found = locate (in + (size_t) pos * (size_t) inChannels, n, inChannels);
            if (found >= 0) playPos = found;
            else if (playPos < 0)
            {
                const double hint = hintMs.load();
                playPos = hint >= 0 ? (juce::int64) (hint * 0.001 * sourceRate) : 0;
            }
            mainHead.seconds = (double) playPos / sourceRate;
            mainHead.active = true;
            playPos += n;
        }
        else
            mainHead.active = false;
        proc->processBlock (work, midi);

        // A latência pode mudar (ex.: afinação ligada): descarta ou completa com silêncio.
        const int lat = proc->getLatencySamples();
        if (lat != alignedLatency)
        {
            if (lat > alignedLatency) pendingDrop += lat - alignedLatency;
            else
            {
                const int pad = std::min (alignedLatency - lat, outCapacityFrames - written);
                std::fill (out + written * 2, out + (written + pad) * 2, (int16_t) 0);
                written += pad;
            }
            alignedLatency = lat;
            dryDelay.setSize (2, std::max (1, lat + 1), false, true);
            dryPos = 0;
        }

        const auto& src = dry ? dryOut : work;
        int start = std::min (pendingDrop, n);
        pendingDrop -= start;
        for (int i = start; i < n && written < outCapacityFrames; ++i, ++written)
            for (int c = 0; c < 2; ++c)
            {
                const float v = juce::jlimit (-1.f, 1.f, src.getSample (c, i));
                out[written * 2 + c] = (int16_t) std::lrint (v * 32767.f);
            }
    }
    return written;
}

int LiveEngine::drain (int16_t* out, int outCapacityFrames)
{
    if (stemsActive()) return 0; // nas faixas separadas nada fica retido
    const int n = std::min (alignedLatency, outCapacityFrames);
    if (n <= 0) return 0;
    std::vector<int16_t> silence ((size_t) n * 2, 0);
    return process (silence.data(), n, 2, out, outCapacityFrames);
}

// ---------------------------------------------------------------- voz e violão separados

bool LiveEngine::loadStems (const juce::File& voiceWav, const juce::File& guitarWav)
{
    juce::AudioBuffer<float> v, g;
    double sv = 0, sg = 0;
    if (! readWav (voiceWav, v, sv) || ! readWav (guitarWav, g, sg) || std::abs (sv - sg) > 0.5) return false;
    {
        std::lock_guard<std::mutex> lk (stemLock);
        stemVoice = std::move (v);
        stemGuitar = std::move (g);
        stemRate = sv;
        stemAnalyses.clear();
        playPos = -1;
        voiceLane.next = guitarLane.next = -1;
        stemsLoaded.store (true);
    }
    reconfigure (getSettings());
    return true;
}

void LiveEngine::clearStems()
{
    stemsWanted.store (false);
    std::lock_guard<std::mutex> lk (stemLock);
    stemsLoaded.store (false);
    stemVoice.setSize (0, 0);
    stemGuitar.setSize (0, 0);
    stemAnalyses.clear();
}

bool LiveEngine::stemsActive() const
{
    return stemsWanted.load() && stemsLoaded.load() && rate > 0 && std::abs (rate - stemRate) < 1.0;
}

const dsp::AnalysisResult* LiveEngine::stemAnalysisFor (int which)
{
    const auto& b = which == 0 ? stemVoice : stemGuitar;
    if (b.getNumSamples() < (int) (stemRate * 0.5)) return nullptr;
    auto it = stemAnalyses.find (which);
    if (it == stemAnalyses.end()) it = stemAnalyses.emplace (which, analyse (b, stemRate, which == 0 ? VoiceMode : GuitarMode)).first;
    return &it->second;
}

void LiveEngine::updateStemGains (const MixSettings& s)
{
    const auto [gv, gg] = stemGains (measuredVoiceLufs, measuredGuitarLufs, s.voiceDb);
    gainVoice.store (gv);
    gainGuitar.store (gg);
}

void LiveEngine::configureLanes (const MixSettings& s)
{
    const auto vs = voiceSettings (s), gs = guitarSettings (s);
    const dsp::AnalysisResult* av = nullptr;
    const dsp::AnalysisResult* ag = nullptr;
    {
        // A análise de cada faixa (se nova) roda aqui, fora da trava de mensagens.
        std::lock_guard<std::mutex> lk (stemLock);
        if (s.analyse) { av = stemAnalysisFor (0); ag = stemAnalysisFor (1); }
    }
    {
        std::lock_guard<std::mutex> g (settingsLock);
        juce::StringArray parts;
        if (av != nullptr && analysisSummary (*av, vs).isNotEmpty()) parts.add ("Voz: " + analysisSummary (*av, vs));
        if (ag != nullptr && analysisSummary (*ag, gs).isNotEmpty()) parts.add (juce::String::fromUTF8 ("Violão: ") + analysisSummary (*ag, gs));
        summary = parts.joinIntoString ("\n");
    }
    std::lock_guard<std::mutex> lk (stemLock); // a thread do som não usa as faixas enquanto isso
    const juce::MessageManagerLock mml;
    for (auto* lane : { &voiceLane, &guitarLane })
        if (lane->proc == nullptr)
        {
            lane->proc = std::make_unique<MilionProcessor>();
            lane->proc->setPlayHead (&lane->head);
            lane->proc->setPlayConfigDetails (2, 2, rate > 0 ? rate : 48000.0, maxBlock);
            if (rate > 0) lane->proc->prepareToPlay (rate, maxBlock);
        }
    configure (*voiceLane.proc, vs, av);
    configure (*guitarLane.proc, gs, ag);
    voiceLane.next = guitarLane.next = -1; // começa de novo do ponto atual
    updateStemGains (s);
    stemsWanted.store (true);
}

// Acha em que ponto das faixas está o bloco que o player mandou: o som do vídeo é a soma exata das
// faixas, então basta procurar as mesmas amostras no original.
juce::int64 LiveEngine::locate (const int16_t* in, int frames, int inChannels)
{
    const int len = source.getNumSamples();
    const int m = std::min (frames, 256);
    if (len <= 0 || m < 16) return -1;
    int loud = 0;
    for (int i = 0; i < m; ++i) loud = std::max (loud, std::abs ((int) in[(size_t) (i * inChannels)]));
    if (loud < 64) return -1; // quase silêncio: qualquer lugar serviria
    const float* x = source.getReadPointer (0);
    auto at = [x] (juce::int64 p) { return (int) std::lrint (x[p] * 32768.f); };
    auto matches = [&] (juce::int64 p)
    {
        if (p < 0 || p + m > len) return false;
        for (int i = 0; i < m; ++i)
            if (std::abs (at (p + i) - (int) in[(size_t) (i * inChannels)]) > 2) return false;
        return true;
    };
    if (playPos >= 0 && matches (playPos)) return playPos;
    const double hint = hintMs.load();
    const int first = (int) in[0];
    auto scan = [&] (juce::int64 from, juce::int64 to) -> juce::int64
    {
        from = std::max<juce::int64> (0, from);
        to = std::min<juce::int64> (len - m, to);
        for (juce::int64 p = from; p <= to; ++p)
            if (std::abs (at (p) - first) <= 2 && matches (p)) return p;
        return -1;
    };
    if (hint >= 0)
    {
        const auto c = (juce::int64) (hint * 0.001 * sourceRate);
        const auto w = (juce::int64) (2.0 * sourceRate);
        if (auto p = scan (c - w, c + w); p >= 0) return p;
    }
    return scan (0, len - m);
}

void LiveEngine::renderLane (Lane& lane, const juce::AudioBuffer<float>& stem, juce::int64 pos, int n)
{
    juce::MidiBuffer midi;
    const int stemLen = stem.getNumSamples(), stemCh = stem.getNumChannels();
    auto feed = [&] (juce::int64 from, int k)
    {
        lane.buf.setSize (2, k, false, false, true);
        for (int c = 0; c < 2; ++c)
        {
            float* d = lane.buf.getWritePointer (c);
            const float* src = stem.getReadPointer (std::min (c, stemCh - 1));
            for (int i = 0; i < k; ++i)
            {
                const auto p = from + i;
                d[i] = (p >= 0 && p < stemLen) ? src[p] : 0.f;
            }
        }
        lane.head.seconds = (double) from / stemRate;
        lane.proc->processBlock (lane.buf, midi);
    };
    // A saída do Milion vem "lat" amostras atrasada: entra sempre lat à frente do que sai.
    const int lat = lane.proc->getLatencySamples();
    if (lane.next != pos + lat)
    {
        lane.next = pos;
        while (lane.next < pos + lat)
        {
            const int k = (int) std::min<juce::int64> (maxBlock, pos + lat - lane.next);
            feed (lane.next, k);
            lane.next += k;
        }
    }
    feed (lane.next, n);
    lane.next += n;
}

int LiveEngine::processStems (const int16_t* in, int frames, int inChannels, int16_t* out, int outCapacityFrames)
{
    std::unique_lock<std::mutex> lk (stemLock, std::try_to_lock);
    if (! lk.owns_lock() || ! stemsLoaded.load() || voiceLane.proc == nullptr || guitarLane.proc == nullptr) return -1;
    if (flushRequested.exchange (false)) { playPos = -1; pendingDrop = alignedLatency; }
    const bool dry = bypass.load();
    const int only = listen.load();
    const float gv = only == 2 ? 0.f : gainVoice.load(), gg = only == 1 ? 0.f : gainGuitar.load(), trim = stemTrim.load();
    int written = 0;
    for (int pos = 0; pos < frames && written < outCapacityFrames; pos += maxBlock)
    {
        const int n = std::min ({ maxBlock, frames - pos, outCapacityFrames - written });
        const int16_t* blockIn = in + (size_t) pos * (size_t) inChannels;
        const auto found = locate (blockIn, n, inChannels);
        if (found >= 0) playPos = found;
        else if (playPos < 0)
        {
            const double hint = hintMs.load();
            playPos = hint >= 0 ? (juce::int64) (hint * 0.001 * stemRate) : 0;
        }
        if (dry)
        {
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c) out[(written + i) * 2 + c] = blockIn[(size_t) (i * inChannels + std::min (c, inChannels - 1))];
        }
        else
        {
            renderLane (voiceLane, stemVoice, playPos, n);
            renderLane (guitarLane, stemGuitar, playPos, n);
            work.setSize (2, n, false, false, true);
            for (int c = 0; c < 2; ++c)
            {
                float* w = work.getWritePointer (c);
                const float* v = voiceLane.buf.getReadPointer (c);
                const float* g = guitarLane.buf.getReadPointer (c);
                for (int i = 0; i < n; ++i) w[i] = (gv * v[i] + gg * g[i]) * trim;
            }
            limiter.process (work.getArrayOfWritePointers(), 2, n, -1.0f);
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c)
                    out[(written + i) * 2 + c] = (int16_t) std::lrint (juce::jlimit (-1.f, 1.f, work.getSample (c, i)) * 32767.f);
        }
        playPos += n;
        written += n;
    }
    return written;
}
} // namespace milion::mobile
