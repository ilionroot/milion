#pragma once
// Motor do Milion para o app de celular: mixa offline (depois de gravar) o áudio de um vídeo
// com a mesma cadeia do plugin. Não depende de interface nem de JNI (testado em Tests/MilionTests.cpp).
#include <juce_audio_basics/juce_audio_basics.h>
#include <functional>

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
};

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

// Mixa "in" (1 ou 2 canais) e devolve em "out" (2 canais, mesmo tamanho, latência compensada).
// progress recebe 0..1 e devolve false para cancelar.
RenderResult render (const juce::AudioBuffer<float>& in, double sampleRate, const MixSettings& settings,
                     juce::AudioBuffer<float>& out, std::function<bool (float)> progress = {});

// Lê um WAV, mixa e grava outro WAV (16 bits) — o caminho usado pelo app Android.
RenderResult renderFile (const juce::File& inWav, const juce::File& outWav, const MixSettings& settings,
                         std::function<bool (float)> progress = {});
} // namespace milion::mobile
