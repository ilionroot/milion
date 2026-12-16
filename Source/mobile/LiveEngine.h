#pragma once
// Prévia ao vivo do app de celular: o vídeo toca e o áudio passa pelo Milion na hora, como no
// plugin. Mexer num ajuste muda o som enquanto toca. A exportação usa a mesma configuração
// (MobileEngine::configure), então o arquivo salvo soa como a prévia.
#include "MobileEngine.h"
#include "../dsp/Dynamics.h"
#include <atomic>
#include <mutex>
#include <map>

class MilionProcessor;

namespace milion::mobile
{
class LiveEngine
{
public:
    LiveEngine();
    ~LiveEngine();

    // Áudio do vídeo inteiro (WAV), para a análise e a medição de volume. Pode demorar: chamar fora da thread do som.
    bool loadSource (const juce::File& wav);
    bool hasSource() const { return sourceLoaded.load(); }

    // Ajustes. Mudança de modo, preset, análise, afinação ou limpeza recarrega a configuração;
    // só as macros mudam na hora. Chamar fora da thread do som.
    void setSettings (const MixSettings& s);
    MixSettings getSettings() const;
    // Mede o volume com os ajustes atuais (até maxSeconds do começo) e acerta a prévia para tocar
    // perto do volume final. Devolve o ganho aplicado (dB). Demora: chamar fora da thread do som.
    float matchLoudness (double maxSeconds = 45.0);
    juce::String lastSummary() const;

    // ---- Thread do som (o player do app)
    void prepare (double sampleRate, int maxFrames);
    // Entrada PCM 16 bits intercalada (1 ou 2 canais) -> saída 16 bits estéreo. Devolve quantos
    // quadros saíram (no começo, depois de um flush, sai menos: a latência do Milion é descontada
    // para o som ficar junto da imagem).
    int process (const int16_t* in, int frames, int inChannels, int16_t* out, int outCapacityFrames);
    // Depois do fim do vídeo: solta o que ficou retido pela latência. Devolve quadros escritos.
    int drain (int16_t* out, int outCapacityFrames);
    void flush();                        // depois de pular para outro ponto do vídeo
    void setBypass (bool b) { bypass.store (b); } // "Original": o som do vídeo, alinhado igual
    // Faixas separadas: 0 = as duas, 1 = só a voz, 2 = só o violão.
    void setListen (int which) { listen.store (juce::jlimit (0, 2, which)); }
    bool isBypassed() const { return bypass.load(); }

    // ---- Voz e violão separados pela IA
    // As duas faixas (WAV, mesma taxa do áudio do vídeo). Com settings.separate, a prévia toca cada
    // faixa pelo seu Milion (voz com afinação) e soma. O som do player só serve para saber em que
    // ponto do vídeo estamos (as faixas são a mesma gravação, amostra por amostra).
    bool loadStems (const juce::File& voiceWav, const juce::File& guitarWav);
    void clearStems();
    bool hasStems() const { return stemsLoaded.load(); }
    // Posição do player (ms), avisada pelo app depois de cada pulo: ajuda a achar o ponto nas faixas.
    void setPositionHint (double ms) { hintMs.store (ms); }
    // Para testes: tocando pelas faixas separadas agora?
    bool isPlayingStems() const { return stemsActive(); }
    juce::int64 stemPosition() const { return playPos; }

    // Para testes: o processador em uso.
    MilionProcessor& processor() { return *proc; }

private:
    std::unique_ptr<MilionProcessor> proc;
    mutable std::mutex settingsLock;
    MixSettings settings, applied;
    bool configured = false;
    float trimDb = 0;
    juce::String summary;

    juce::AudioBuffer<float> source;
    double sourceRate = 44100;
    std::atomic<bool> sourceLoaded { false };
    std::map<int, dsp::AnalysisResult> analyses; // por modo

    // Thread do som
    double rate = 0;
    int maxBlock = 512;
    juce::AudioBuffer<float> work;
    juce::AudioBuffer<float> dryDelay, dryOut; // o som original atrasado pela mesma latência
    int dryPos = 0;
    int pendingDrop = 0;               // quadros ainda a descartar do começo
    int alignedLatency = 0;            // latência já compensada
    std::atomic<bool> bypass { false };
    std::atomic<int> listen { 0 };
    TimePlayHead mainHead;              // afinação à mão no caminho normal (voz sozinha)
    std::atomic<bool> manualActive { false };
    std::atomic<bool> flushRequested { false };

    const dsp::AnalysisResult* analysisFor (int mode);
    void reconfigure (const MixSettings& s);

    // Faixas separadas (protegidas por stemLock; a thread do som só tenta travar).
    struct Lane
    {
        std::unique_ptr<MilionProcessor> proc;
        juce::int64 next = -1;              // próxima amostra da faixa a entrar no processador
        juce::AudioBuffer<float> buf;
        TimePlayHead head;                  // tempo do bloco (afinação à mão)
    };
    mutable std::mutex stemLock;
    juce::AudioBuffer<float> stemVoice, stemGuitar;
    double stemRate = 0;
    std::atomic<bool> stemsLoaded { false };
    std::atomic<bool> stemsWanted { false };  // settings.separate e lanes configuradas
    Lane voiceLane, guitarLane;
    std::map<int, dsp::AnalysisResult> stemAnalyses; // 0 voz, 1 violão
    std::atomic<float> gainVoice { 1 }, gainGuitar { 1 }, stemTrim { 1 };
    float measuredVoiceLufs = -70, measuredGuitarLufs = -70;
    std::atomic<double> hintMs { -1 };
    juce::int64 playPos = -1;                 // posição (amostra) do próximo bloco; -1 = não sei
    dsp::Limiter limiter;                     // proteção na soma das faixas (sem antecipação)

    bool stemsActive() const;
    const dsp::AnalysisResult* stemAnalysisFor (int which);
    void configureLanes (const MixSettings& s);
    void updateStemGains (const MixSettings& s);
    juce::int64 locate (const int16_t* in, int frames, int inChannels);
    void renderLane (Lane& lane, const juce::AudioBuffer<float>& stem, juce::int64 pos, int n);
    int processStems (const int16_t* in, int frames, int inChannels, int16_t* out, int outCapacityFrames);
};
} // namespace milion::mobile
