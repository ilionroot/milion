#pragma once
#include "Pitch.h"
#include "Harmony.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <memory>

namespace milion::dsp
{
// Prévia da afinação manual que toca direto na saída de som do computador.
// Não depende da DAW: muitas DAWs (como o GarageBand) não deixam o som de uma faixa sair com a reprodução parada.
// Usa um afinador próprio (independente do áudio da DAW) lendo a voz guardada na gravação da melodia.
class PreviewPlayer : private juce::AudioIODeviceCallback
{
public:
    PreviewPlayer (PitchCapture& c, NoteStore& n) : capture (c), notes (n) { engine.notes = &notes; }
    ~PreviewPlayer() override { stop(); }

    // Harmonias na prévia (aba Harmonias): as vozes extras, como soam no plugin, e os trechos
    // marcados (em tempos; o tempo da gravação vira tempos pelo andamento).
    struct HarmonyPreview
    {
        HarmonySettings settings;
        std::array<float, HarmonySettings::kVoices> levelDb {}, pan {}, humanize {};
        bool keepMain = true;                     // modo de escuta: sem a voz principal
        const HarmonySections* sections = nullptr;
        double bpm = 120;
    };

    // Chamar na thread de mensagens. harm: com harmonias (nullptr = só a voz, como na aba Afinação).
    bool start (double fromTime, const PitchCorrector::Settings& s, float formantSemis, const HarmonyPreview* harm = nullptr)
    {
        stop();
        if (! capture.hasAudio()) return false;
        arm (fromTime, s, formantSemis, harm);
        playing.store (false);
        if (! deviceOpen)
        {
            const auto err = devices.initialiseWithDefaultDevices (0, 2);
            if (err.isNotEmpty()) { lastError = err; return false; }
            deviceOpen = true;
        }
        devices.addAudioCallback (this);
        playing.store (true);
        return true;
    }

    // Sem dispositivo de som (testes): prepara, arma e depois chama renderBlock().
    void prepareOffline (double sampleRate, int maxBlock) { prepareFor (sampleRate, maxBlock); }
    bool startOffline (double fromTime, const PitchCorrector::Settings& s, float formantSemis, const HarmonyPreview* harm = nullptr)
    {
        if (! capture.hasAudio()) return false;
        arm (fromTime, s, formantSemis, harm);
        return true;
    }
    void renderBlock (float* const* out, int numOut, int n) { render (out, numOut, n); }

    void stop()
    {
        if (deviceOpen) devices.removeAudioCallback (this);
        playing.store (false);
    }

    // Fecha o dispositivo de som (quando o editor some).
    void shutdown()
    {
        stop();
        if (deviceOpen) { devices.closeAudioDevice(); deviceOpen = false; }
    }

    // Acompanhamento (ex.: o violão separado na aba Separar) tocado junto na prévia, alinhado com o
    // áudio guardado (o tempo 0 do acompanhamento é "startTime" da gravação). nullptr tira.
    void setBacking (std::shared_ptr<const juce::AudioBuffer<float>> b, double sampleRate, double startTime = 0.0)
    {
        stop(); // o áudio não está lendo enquanto troca
        backing = std::move (b);
        backingSr = sampleRate;
        backingStart = startTime;
    }
    bool hasBacking() const { return backing != nullptr; }
    std::atomic<float> backingGain { 1.0f }; // 0 = sem acompanhamento

    bool isPlaying() const { return playing.load(); }
    double position() const { return time.load(); }
    juce::String error() const { return lastError; }

private:
    void arm (double fromTime, const PitchCorrector::Settings& s, float formantSemis, const HarmonyPreview* harm)
    {
        settings = s; settings.manual = true; formant = formantSemis;
        withHarmony = harm != nullptr && harm->settings.enabled;
        if (withHarmony) harmony = *harm;
        pendingStart.store (fromTime);
        playing.store (true);
    }

    void audioDeviceAboutToStart (juce::AudioIODevice* d) override
    {
        prepareFor (d->getCurrentSampleRate(), d->getCurrentBufferSizeSamples());
    }

    void prepareFor (double sampleRate, int bufferSize)
    {
        deviceSr = sampleRate;
        engine.prepare (deviceSr);
        const int maxBlock = std::max (32, bufferSize);
        mono.assign ((size_t) maxBlock * 4, 0.f);
        hv.setSize (HarmonySettings::kVoices, maxBlock * 4);
        gates.setSize (HarmonySettings::kVoices, maxBlock * 4);
        side.setSize (2, maxBlock * 4);
        mixer.prepare (deviceSr, maxBlock * 4);
        restart = true;
    }

    void audioDeviceStopped() override {}

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n,
                                           const juce::AudioIODeviceCallbackContext&) override
    {
        render (out, numOut, n);
    }

    void render (float* const* out, int numOut, int n)
    {
        for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], n);
        if (! playing.load()) return;
        if ((size_t) n > mono.size()) return; // o dispositivo nunca passa blocos maiores que o anunciado

        if (restart || pendingStart.load() >= 0)
        {
            double s = pendingStart.exchange (-1.0);
            if (s < 0) s = time.load();
            // Começa um pouco antes para descontar a latência do afinador.
            readTime = s - (double) engine.getLatency() / deviceSr;
            time.store (s);
            engine.reset();
            mixer.reset();
            restart = false;
        }

        engine.settings = settings;
        engine.formantSemis = formant;
        engine.harmony = harmony.settings;
        engine.harmony.enabled = withHarmony;
        if (withHarmony)
            for (int k = 0; k < HarmonySettings::kVoices; ++k)
                mixer.setVoice (k, harmony.settings.voices[(size_t) k].on, harmony.levelDb[(size_t) k], harmony.pan[(size_t) k], harmony.humanize[(size_t) k]);
        engine.setHostTime (readTime, true);

        // Lê a voz guardada (com conversão de taxa se o dispositivo for diferente da gravação).
        const double step = 1.0 / deviceSr;
        bool more = false;
        for (int i = 0; i < n; ++i)
        {
            float v = 0;
            more |= capture.readAudioInterpolated (readTime + i * step, v);
            mono[(size_t) i] = v;
        }
        const double outTime = readTime - (double) engine.getLatency() / deviceSr; // tempo do que sai agora
        engine.process (mono.data(), n, withHarmony ? hv.getArrayOfWritePointers() : nullptr);
        readTime += n * step;
        time.store (readTime - (double) engine.getLatency() / deviceSr);

        if (! withHarmony)
        {
            for (int c = 0; c < numOut; ++c)
                if (out[c] != nullptr) juce::FloatVectorOperations::copy (out[c], mono.data(), n);
        }
        else
        {
            // Voz principal (ou nada, no modo de escuta) + vozes extras nos trechos marcados.
            const float mainGain = harmony.keepMain ? 1.0f : 0.0f;
            for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::copyWithMultiply (side.getWritePointer (c), mono.data(), mainGain, n);
            std::array<const float*, HarmonySettings::kVoices> g {};
            const double ppqPerSample = harmony.bpm / 60.0 / deviceSr;
            for (int k = 0; k < HarmonySettings::kVoices; ++k)
                if (harmony.sections != nullptr && harmony.sections->fill (k, outTime * harmony.bpm / 60.0, ppqPerSample, gates.getWritePointer (k), n))
                    g[(size_t) k] = gates.getReadPointer (k);
            mixer.process (hv.getArrayOfReadPointers(), side.getWritePointer (0), side.getWritePointer (1), n, g.data());
            for (int c = 0; c < numOut; ++c)
                if (out[c] != nullptr) juce::FloatVectorOperations::copy (out[c], side.getReadPointer (std::min (c, 1)), n);
        }

        if (backing != nullptr && backingGain.load() > 0.0001f)
        {
            // O que sai agora é o tempo outTime da gravação: o acompanhamento entra no mesmo ponto.
            const float g = backingGain.load();
            const int bch = backing->getNumChannels(), blen = backing->getNumSamples();
            for (int c = 0; c < numOut; ++c)
            {
                if (out[c] == nullptr || bch == 0) continue;
                const float* src = backing->getReadPointer (std::min (c, bch - 1));
                for (int i = 0; i < n; ++i)
                {
                    const double pos = (outTime + i * step - backingStart) * backingSr;
                    if (pos < 0 || pos >= (double) (blen - 1)) continue;
                    const int i0 = (int) pos; const float f = (float) (pos - i0);
                    out[c][i] += g * (src[i0] + f * (src[i0 + 1] - src[i0]));
                }
            }
        }

        if (! more && time.load() > capture.audioEndTime()) playing.store (false);
    }

    PitchCapture& capture;
    NoteStore& notes;
    PitchEngine engine;
    PitchCorrector::Settings settings;
    HarmonyPreview harmony;
    bool withHarmony = false;
    HarmonyMixer mixer;
    juce::AudioBuffer<float> hv, gates, side;
    float formant = 0;
    juce::AudioDeviceManager devices;
    bool deviceOpen = false, restart = true;
    double deviceSr = 48000, readTime = 0;
    std::vector<float> mono;
    std::atomic<bool> playing { false };
    std::atomic<double> time { 0 }, pendingStart { -1.0 };
    juce::String lastError;
    std::shared_ptr<const juce::AudioBuffer<float>> backing;
    double backingSr = 44100, backingStart = 0;
};
} // namespace milion::dsp
