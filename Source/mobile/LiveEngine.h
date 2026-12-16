#pragma once
// Prévia ao vivo do app de celular: o vídeo toca e o áudio passa pelo Milion na hora, como no
// plugin. Mexer num ajuste muda o som enquanto toca. A exportação usa a mesma configuração
// (MobileEngine::configure), então o arquivo salvo soa como a prévia.
#include "MobileEngine.h"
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
    bool isBypassed() const { return bypass.load(); }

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
    std::atomic<bool> flushRequested { false };

    const dsp::AnalysisResult* analysisFor (int mode);
    void reconfigure (const MixSettings& s);
};
} // namespace milion::mobile
