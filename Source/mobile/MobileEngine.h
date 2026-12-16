#pragma once
// Motor do Milion para o app de celular: mixa offline (depois de gravar) o áudio de um vídeo
// com a mesma cadeia do plugin. Não depende de interface nem de JNI (testado em Tests/MilionTests.cpp).
#include <juce_audio_basics/juce_audio_basics.h>
#include <functional>
#include "../dsp/Assistant.h"

class MilionProcessor;

namespace milion::mobile
{
// Ajustes que o app mostra na tela.
struct MixSettings
{
    int mode = 0;               // 0 Voz, 1 Violão/Guitarra, 2 Voz e violão (os dois no mesmo microfone)
    juce::String preset;        // nome do preset de fábrica (vazio = o primeiro do modo)
    bool analyse = true;        // Analisar antes (filtro, ressonâncias, de-esser, compressor, ruído, tom)
    bool tune = true;           // afinação automática (só no modo Voz e se o preset usar)
    float presence = 0, rasp = 0, space = 0, bright = 0, control = 0; // macros (-100..100 / 0..100)
    float cleanup = 0;          // 0..100: redução de ruído extra por cima do preset/análise (0 = nada a mais)
    float loudnessLufs = -14;   // volume final (integrado); -14 é o das redes sociais
    float outTrimDb = 0;        // ganho a mais na saída (a prévia ao vivo usa para tocar perto do volume final)

    // Voz e violão separados pela IA (só no modo 2): cada faixa passa pelo Milion com o seu preset,
    // a voz com afinação (tune), e as duas são somadas de novo.
    bool separate = false;
    juce::String voicePreset;   // preset do modo Voz (vazio = o primeiro)
    juce::String guitarPreset;  // preset do modo Violão (vazio = o primeiro)
    float voiceDb = 0;          // voz mais alta (+) ou mais baixa (-) que o equilíbrio padrão, em dB
    bool forceTune = false;     // liga a afinação (natural) mesmo se o preset não tiver
};

// Equilíbrio padrão das faixas separadas: voz 3 dB acima do violão (como numa mix de voz e violão).
constexpr float kVoiceOverGuitarDb = 3.0f;

struct RenderResult
{
    bool ok = false;
    bool cancelled = false;
    juce::String error;
    juce::String summary;       // o que a análise e o volume fizeram, em português
    float inputLufs = -70, outputLufs = -70;
};

// Volume integrado (ITU-R BS.1770, com os dois portões) em LUFS. -70 se não houver som.
float integratedLufs (const juce::AudioBuffer<float>& buffer, double sampleRate);

// Presets de fábrica de um modo: "categoria\tnome\tdescrição" para cada um.
juce::StringArray presetsForMode (int mode);

// Análise automática (o Analisar do plugin) do áudio todo, no modo dado.
dsp::AnalysisResult analyse (const juce::AudioBuffer<float>& in, double sampleRate, int mode);
// Resumo da análise para o app (sem o tom quando a afinação não está em uso).
juce::String analysisSummary (const dsp::AnalysisResult& r, const MixSettings& s);
// Põe o processador no modo, preset, análise e ajustes pedidos. Chamar com a thread de mensagens
// travada (ou nela). É a mesma conta na prévia ao vivo e na exportação.
void configure (MilionProcessor& proc, const MixSettings& s, const dsp::AnalysisResult* analysis);
// Só as macros (para mexer ao vivo sem recarregar o preset).
void setMacros (MilionProcessor& proc, const MixSettings& s);

// Mixa "in" (1 ou 2 canais) e devolve em "out" (2 canais, mesmo tamanho, latência compensada).
// progress recebe 0..1 e devolve false para cancelar.
RenderResult render (const juce::AudioBuffer<float>& in, double sampleRate, const MixSettings& settings,
                     juce::AudioBuffer<float>& out, std::function<bool (float)> progress = {},
                     bool normaliseLoudness = true); // false: só mede o volume (outputLufs), sem acertar

// Lê um WAV, mixa e grava outro WAV (16 bits) — o caminho usado pelo app Android.
RenderResult renderFile (const juce::File& inWav, const juce::File& outWav, const MixSettings& settings,
                         std::function<bool (float)> progress = {});

// ---------------------------------------------------------------- voz e violão separados (IA)

// Os ajustes de cada faixa quando separate = true.
MixSettings voiceSettings (const MixSettings& s);
MixSettings guitarSettings (const MixSettings& s);
// Ganhos (lineares) da voz e do violão para a soma, a partir do volume de cada faixa já mixada.
// Segue o equilíbrio padrão + voiceDb, mas corrige no máximo 12 dB (faixa quase vazia não explode).
std::pair<float, float> stemGains (float voiceLufs, float guitarLufs, float voiceDb);

// Separa a voz do violão em "inWav" com o modelo e grava as duas faixas (WAV 24 bits).
// Rápido o bastante para o celular (emendas de 1 s); progress 0..1, false cancela.
RenderResult separateFile (const juce::File& model, const juce::File& inWav,
                           const juce::File& voiceWav, const juce::File& guitarWav,
                           std::function<bool (float)> progress = {});

// Mixa as duas faixas separadas (cada uma com seus ajustes) e soma em "out" (2 canais).
RenderResult renderStems (const juce::AudioBuffer<float>& voice, const juce::AudioBuffer<float>& guitar, double sampleRate,
                          const MixSettings& settings, juce::AudioBuffer<float>& out,
                          std::function<bool (float)> progress = {}, bool normaliseLoudness = true);
RenderResult renderStemsFile (const juce::File& voiceWav, const juce::File& guitarWav, const juce::File& outWav,
                              const MixSettings& settings, std::function<bool (float)> progress = {});

// Lê um WAV inteiro (1 ou 2 canais). false se não der.
bool readWav (const juce::File& f, juce::AudioBuffer<float>& out, double& sampleRate);
bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double sampleRate, int bits = 16);
} // namespace milion::mobile
