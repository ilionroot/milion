#pragma once
// Aba Separar: abre um áudio com voz e violão juntos, separa com IA (dsp/Separation.h) em duas
// faixas, guarda as duas em WAV e toca as duas juntas (volume, mudo e solo por faixa).
//
// O modelo de IA (~320 MB) é baixado na primeira vez da release "modelo-separacao-v1" do GitHub
// e fica em ~/Music/Milion/Modelos. As faixas vão para ~/Music/Milion/Separações/<nome do áudio>.
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <memory>
#include "dsp/Separation.h"

namespace milion
{
// As duas faixas de uma separação (só leitura depois de prontas).
struct Stems
{
    juce::File source, folder, voiceFile, guitarFile;
    double sampleRate = 44100;
    juce::AudioBuffer<float> voice, guitar;
    int length() const { return voice.getNumSamples(); }
    double seconds() const { return length() / std::max (1.0, sampleRate); }
    // Voz em mono (para a afinação).
    std::vector<float> voiceMono() const;
};

class SeparationSession : public juce::ChangeBroadcaster, private juce::Thread, private juce::AsyncUpdater
{
public:
    SeparationSession();
    ~SeparationSession() override;

    enum class State { Idle, Downloading, Separating, Done, Failed, Cancelled };

    // Começa a separar "audio" (baixa o modelo antes se precisar). bestQuality: trechos com 50% de
    // sobreposição (o dobro do tempo, um pouco mais limpo).
    bool start (const juce::File& audio, bool bestQuality = true);
    void cancel();
    bool isBusy() const { return isThreadRunning(); }

    State getState() const { return state.load(); }
    float getProgress() const { return progress.load(); }
    juce::String getStatus() const;  // frase para a tela (português)
    double secondsLeft() const;      // estimativa (-1 = ainda não dá para saber)

    std::shared_ptr<const Stems> getStems() const;
    // Abre uma separação já feita (pasta com Voz.wav e Violão.wav).
    bool openFolder (const juce::File& folder, juce::String& error);

    // Grava "Voz afinada.wav" e "Mix com a voz afinada.wav" na pasta da separação.
    // tunedVoice: mono ou estéreo, na taxa das faixas, mesmo começo da voz.
    bool saveTuned (const juce::AudioBuffer<float>& tunedVoice, float voiceGain, float guitarGain, juce::String& error) const;

    // Modelo de IA
    static juce::File modelFile();
    static juce::String modelUrl();
    static juce::String modelSha256();
    static bool modelInstalled();
    static constexpr double modelSizeMb = 320.0;
    static juce::File outputRoot();
    static juce::File uniqueFolderFor (const juce::File& audio);

    // Para os testes: separa com um modelo já carregado, sem baixar nada (na thread de quem chama).
    bool separateNow (const sep::Model& model, const juce::File& audio, const juce::File& outFolder,
                      bool bestQuality, juce::String& error);

    static bool readAudio (const juce::File& f, juce::AudioBuffer<float>& out, double& sampleRate, juce::String& error);
    static bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double sampleRate);

private:
    void run() override;
    void handleAsyncUpdate() override { sendChangeMessage(); }
    bool downloadModel (juce::String& error);
    void setStatus (State s, const juce::String& text);

    std::atomic<State> state { State::Idle };
    std::atomic<float> progress { 0 };
    std::atomic<double> startedAt { 0 };
    juce::File pendingAudio;
    bool pendingBest = true;
    mutable juce::CriticalSection lock;
    juce::String status;
    std::shared_ptr<const Stems> stems;
};

// Toca as duas faixas juntas na saída de som do computador (sem depender da DAW).
class StemPlayer : private juce::AudioIODeviceCallback
{
public:
    ~StemPlayer() override { shutdown(); }
    void setStems (std::shared_ptr<const Stems> s);
    bool play (juce::String& error);
    void pause();
    void shutdown();
    bool isPlaying() const { return playing.load(); }
    double position() const { return pos.load(); }       // segundos
    void seek (double seconds) { pendingSeek.store (std::max (0.0, seconds)); pos.store (std::max (0.0, seconds)); }
    // Volume (0..2), mudo e solo da Voz (0) e do Violão (1).
    std::atomic<float> gain[2] { 1.0f, 1.0f };
    std::atomic<bool> mute[2] { false, false }, solo[2] { false, false };
    float effectiveGain (int track) const;
    // Sem dispositivo (testes): escreve n amostras na taxa sr a partir da posição atual.
    void renderForTests (float* const* out, int numOut, int n, double sr) { deviceSr = sr; playing.store (true); render (out, numOut, n); }

private:
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n,
                                           const juce::AudioIODeviceCallbackContext&) override { render (out, numOut, n); }
    void audioDeviceAboutToStart (juce::AudioIODevice* d) override { deviceSr = d->getCurrentSampleRate(); }
    void audioDeviceStopped() override {}
    void render (float* const* out, int numOut, int n);

    std::shared_ptr<const Stems> stems;
    juce::AudioDeviceManager devices;
    bool deviceOpen = false;
    double deviceSr = 48000;
    std::atomic<bool> playing { false };
    std::atomic<double> pos { 0 }, pendingSeek { -1.0 };
};
} // namespace milion
