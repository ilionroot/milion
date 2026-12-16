#include "LiveEngine.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include "../PluginProcessor.h"

namespace milion::mobile
{
namespace
{
bool sameSound (const MixSettings& a, const MixSettings& b)
{
    return a.mode == b.mode && a.preset == b.preset && a.analyse == b.analyse && a.tune == b.tune
        && a.cleanup == b.cleanup;
}
} // namespace

LiveEngine::LiveEngine()
{
    const juce::MessageManagerLock mml;
    proc = std::make_unique<MilionProcessor>();
    proc->setPlayConfigDetails (2, 2, 48000.0, 512);
    configure (*proc, settings, nullptr);
    applied = settings;
    configured = true;
}

LiveEngine::~LiveEngine()
{
    const juce::MessageManagerLock mml;
    proc.reset();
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
    setMacros (*proc, s);
    applied = s;
}

float LiveEngine::matchLoudness (double maxSeconds)
{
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
}

void LiveEngine::flush()
{
    flushRequested.store (true);
}

int LiveEngine::process (const int16_t* in, int frames, int inChannels, int16_t* out, int outCapacityFrames)
{
    if (rate <= 0) return 0;
    if (flushRequested.exchange (false)) pendingDrop = alignedLatency; // o que está na fila é de antes do pulo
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
    const int n = std::min (alignedLatency, outCapacityFrames);
    if (n <= 0) return 0;
    std::vector<int16_t> silence ((size_t) n * 2, 0);
    return process (silence.data(), n, 2, out, outCapacityFrames);
}
} // namespace milion::mobile
