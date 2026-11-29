#pragma once
#include "Pitch.h"
#include <juce_audio_devices/juce_audio_devices.h>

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

    // Chamar na thread de mensagens.
    bool start (double fromTime, const PitchCorrector::Settings& s, float formantSemis)
    {
        stop();
        if (! capture.hasAudio()) return false;
        settings = s; settings.manual = true; formant = formantSemis;
        pendingStart.store (fromTime);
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

    bool isPlaying() const { return playing.load(); }
    double position() const { return time.load(); }
    juce::String error() const { return lastError; }

private:
    void audioDeviceAboutToStart (juce::AudioIODevice* d) override
    {
        deviceSr = d->getCurrentSampleRate();
        engine.prepare (deviceSr);
        const int maxBlock = std::max (32, d->getCurrentBufferSizeSamples());
        mono.assign ((size_t) maxBlock * 4, 0.f);
        restart = true;
    }

    void audioDeviceStopped() override {}

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n,
                                           const juce::AudioIODeviceCallbackContext&) override
    {
        for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], n);
        if (! playing.load()) return;
        if ((size_t) n > mono.size()) mono.assign ((size_t) n, 0.f);

        if (restart || pendingStart.load() >= 0)
        {
            double s = pendingStart.exchange (-1.0);
            if (s < 0) s = time.load();
            // Começa um pouco antes para descontar a latência do afinador.
            readTime = s - (double) engine.getLatency() / deviceSr;
            time.store (s);
            engine.reset();
            restart = false;
        }

        engine.settings = settings;
        engine.formantSemis = formant;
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
        engine.process (mono.data(), n);
        readTime += n * step;
        time.store (readTime - (double) engine.getLatency() / deviceSr);

        for (int c = 0; c < numOut; ++c)
            if (out[c] != nullptr) juce::FloatVectorOperations::copy (out[c], mono.data(), n);

        if (! more && time.load() > capture.audioEndTime()) playing.store (false);
    }

    PitchCapture& capture;
    NoteStore& notes;
    PitchEngine engine;
    PitchCorrector::Settings settings;
    float formant = 0;
    juce::AudioDeviceManager devices;
    bool deviceOpen = false, restart = true;
    double deviceSr = 48000, readTime = 0;
    std::vector<float> mono;
    std::atomic<bool> playing { false };
    std::atomic<double> time { 0 }, pendingStart { -1.0 };
    juce::String lastError;
};
} // namespace milion::dsp
