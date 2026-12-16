#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

namespace milion
{
struct Preset
{
    juce::String category, name, description;
    std::vector<std::pair<const char*, float>> values; // valores reais (Hz, dB, %, índice de escolha, 0/1)
};

const std::vector<Preset>& factoryPresets();

// Modo (Fonte) de cada modo de gravação: voz sozinha, violão/guitarra sozinho ou os dois no mesmo microfone.
enum SourceMode { VoiceMode = 0, GuitarMode = 1, BothMode = 2 };
// Modo a que um preset de fábrica pertence (pela categoria).
int presetMode (const Preset& p);
// Primeiro preset de fábrica de um modo (o ponto de partida ao entrar nele).
int firstPresetOfMode (int mode);

// Parâmetros que trocar de preset não volta ao padrão (Tom, Escala, microfone e volume de entrada).
bool keptAcrossPresets (const juce::String& paramId);

// Volta os parâmetros ao padrão (menos os de keptAcrossPresets) e aplica os valores do preset.
void applyPreset (juce::AudioProcessorValueTreeState& apvts, const Preset& p);

// Presets do usuário (arquivos .milionpreset em ~/Music/Milion/Presets).
juce::File userPresetFolder();
juce::Array<juce::File> userPresets();
bool saveUserPreset (juce::AudioProcessorValueTreeState& apvts, const juce::String& name);
bool loadUserPreset (juce::AudioProcessorValueTreeState& apvts, const juce::File& f);
} // namespace milion
