#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Text.h"

namespace milion
{
// Escalas usadas pela afinação. Cada uma é uma máscara de 12 bits (bit 0 = tônica).
struct ScaleDef { juce::String name; int mask; };

inline const std::array<ScaleDef, 12>& scales()
{
    static const std::array<ScaleDef, 12> s {{
        { "Cromática"_u,          0b111111111111 },
        { "Maior",              0b101010110101 },
        { "Menor natural",      0b010110101101 },
        { "Menor harmônica"_u,    0b100110101101 },
        { "Menor melódica"_u,     0b101010101101 },
        { "Dórica"_u,             0b011010101101 },
        { "Mixolídia"_u,          0b011010110101 },
        { "Lídia"_u,              0b101011010101 },
        { "Frígia"_u,             0b010110101011 },
        { "Pentatônica maior"_u,  0b001010010101 },
        { "Pentatônica menor"_u,  0b010010101001 },
        { "Blues",              0b010011101001 },
    }};
    return s;
}

inline juce::StringArray noteNames()
{
    return { "Dó"_u, "Dó#"_u, "Ré"_u, "Ré#"_u, "Mi", "Fá"_u, "Fá#"_u, "Sol", "Sol#", "Lá"_u, "Lá#"_u, "Si" };
}

// Perfis de microfone: curvas de compensação aplicadas antes do resto da cadeia.
enum class BandType { LowShelf, Peak, HighShelf };
struct MicBand { BandType type; float freq, gainDb, q; };
struct MicProfileDef { juce::String name; std::array<MicBand, 5> bands; float noiseHintDb; };

inline const std::array<MicProfileDef, 4>& micProfiles()
{
    static const std::array<MicProfileDef, 4> p {{
        { "Nenhum", {{ { BandType::Peak, 1000.f, 0.f, 1.f }, { BandType::Peak, 1000.f, 0.f, 1.f },
                       { BandType::Peak, 1000.f, 0.f, 1.f }, { BandType::Peak, 1000.f, 0.f, 1.f },
                       { BandType::Peak, 1000.f, 0.f, 1.f } }}, 0.f },
        // Condensador barato: graves magros, caixa em ~350 Hz, pico áspero em 5-9 kHz.
        { "BM-800", {{ { BandType::LowShelf, 120.f, 2.0f, 0.7f }, { BandType::Peak, 350.f, -2.0f, 1.2f },
                       { BandType::Peak, 5500.f, -3.0f, 1.5f }, { BandType::Peak, 8500.f, -2.0f, 2.0f },
                       { BandType::HighShelf, 14000.f, 1.5f, 0.7f } }}, 3.f },
        // Lapela no peito: ressonância torácica, presença e ar perdidos fora do eixo da boca.
        { "Hollyland Lark A1 (lapela)", {{ { BandType::LowShelf, 180.f, -2.0f, 0.7f }, { BandType::Peak, 750.f, -3.0f, 1.4f },
                       { BandType::Peak, 3500.f, 3.0f, 0.9f }, { BandType::Peak, 1800.f, -1.0f, 1.2f },
                       { BandType::HighShelf, 10000.f, 3.0f, 0.7f } }}, 6.f },
        // Celular: filtro de graves e processamento interno deixam a voz fina e áspera.
        { "Samsung S25 Ultra", {{ { BandType::LowShelf, 150.f, 3.0f, 0.7f }, { BandType::Peak, 400.f, -1.5f, 1.0f },
                       { BandType::Peak, 2800.f, -2.5f, 1.2f }, { BandType::Peak, 6500.f, -1.5f, 2.0f },
                       { BandType::HighShelf, 11000.f, 2.0f, 0.7f } }}, 8.f },
    }};
    return p;
}

// Curvas para violão: índice = corda (0 aço, 1 nylon) * 2 + captação (0 microfonado, 1 plugado).
inline const std::array<MicProfileDef, 4>& guitarProfiles()
{
    static const std::array<MicProfileDef, 4> p {{
        { "Aço microfonado"_u, {{ { BandType::LowShelf, 90.f, -1.0f, 0.7f }, { BandType::Peak, 220.f, -2.5f, 1.2f },
                       { BandType::Peak, 800.f, -1.0f, 1.0f }, { BandType::Peak, 3000.f, 1.0f, 0.8f },
                       { BandType::HighShelf, 12000.f, 2.0f, 0.7f } }}, 0.f },
        // Piezo: grave embolado, "quack" fanhoso em ~1 kHz, aspereza em ~2,6 kHz, sem ar.
        { "Aço plugado"_u, {{ { BandType::LowShelf, 110.f, 1.5f, 0.7f }, { BandType::Peak, 250.f, -2.0f, 1.0f },
                       { BandType::Peak, 1100.f, -3.5f, 1.4f }, { BandType::Peak, 2600.f, -2.0f, 1.6f },
                       { BandType::HighShelf, 10000.f, 3.0f, 0.7f } }}, 0.f },
        { "Nylon microfonado", {{ { BandType::LowShelf, 80.f, 0.0f, 0.7f }, { BandType::Peak, 200.f, -2.0f, 1.1f },
                       { BandType::Peak, 700.f, -1.0f, 1.0f }, { BandType::Peak, 3500.f, 1.5f, 0.9f },
                       { BandType::HighShelf, 9000.f, 1.5f, 0.7f } }}, 0.f },
        { "Nylon plugado", {{ { BandType::LowShelf, 120.f, 2.0f, 0.7f }, { BandType::Peak, 300.f, -1.5f, 1.0f },
                       { BandType::Peak, 1400.f, -3.0f, 1.3f }, { BandType::Peak, 3000.f, -1.0f, 1.5f },
                       { BandType::HighShelf, 9000.f, 2.5f, 0.7f } }}, 0.f },
    }};
    return p;
}

// Intervalos das vozes extras (mesma ordem de dsp::HarmonyInterval).
inline juce::StringArray harmonyIntervals()
{
    return { "Oitava abaixo", "6ª abaixo"_u, "5ª abaixo"_u, "4ª abaixo"_u, "3ª abaixo"_u, "Uníssono (dobra)"_u,
             "3ª acima"_u, "4ª acima"_u, "5ª acima"_u, "6ª acima"_u, "Oitava acima" };
}

inline juce::StringArray delayDivisions()
{
    return { "1/2", "1/4 pontuada", "1/4", "1/4 tercina", "1/8 pontuada", "1/8", "1/8 tercina", "1/16" };
}

// Duração de cada divisão em semínimas.
inline double delayDivisionBeats (int index)
{
    static const double b[] = { 2.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.25 };
    return b[juce::jlimit (0, 7, index)];
}

// Tempo do delay que toca: com "Sincronizar" vem da divisão e do andamento da DAW.
inline float effectiveDelayMs (bool sync, int division, double bpm, float timeMs)
{
    return sync ? (float) (60000.0 / juce::jlimit (30.0, 300.0, bpm) * delayDivisionBeats (division)) : timeMs;
}

// Divisão mais próxima de um tempo (ms) no andamento dado; usada ao arrastar o delay sincronizado.
inline int nearestDelayDivision (float ms, double bpm)
{
    int best = 0;
    float bestD = 1e9f;
    for (int i = 0; i < 8; ++i)
    {
        const float d = std::abs (std::log (effectiveDelayMs (true, i, bpm, 0.f) / juce::jmax (1.f, ms)));
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

namespace id
{
#define MILION_ID(name) inline constexpr const char* name = #name;
    MILION_ID (source)  MILION_ID (inGain)  MILION_ID (autoLevel)  MILION_ID (autoLevelTarget)
    MILION_ID (outGain) MILION_ID (mix)

    MILION_ID (micProfile) MILION_ID (micAmount)
    MILION_ID (gtrString) MILION_ID (gtrPickup) MILION_ID (gtrAmount)

    MILION_ID (popOn) MILION_ID (popFreq) MILION_ID (popAmount)
    MILION_ID (humOn) MILION_ID (humFreq)
    MILION_ID (dnOn) MILION_ID (dnReduction) MILION_ID (dnSensitivity) MILION_ID (dnHiss)

    MILION_ID (hpfOn) MILION_ID (hpfFreq) MILION_ID (hpfSlope)
    MILION_ID (gateOn) MILION_ID (gateThresh) MILION_ID (gateRange) MILION_ID (gateAuto)

    MILION_ID (pitchOn) MILION_ID (pitchMode) MILION_ID (pitchKey) MILION_ID (pitchScale)
    MILION_ID (pitchSpeed) MILION_ID (pitchHumanize) MILION_ID (pitchTolerance) MILION_ID (pitchAmount)
    MILION_ID (pitchVibrato) MILION_ID (pitchTranspose) MILION_ID (pitchFormant)

    MILION_ID (eqcOn) MILION_ID (mudFreq) MILION_ID (mudGain) MILION_ID (mudQ)
    MILION_ID (nasalFreq) MILION_ID (nasalGain) MILION_ID (nasalQ)

    MILION_ID (compOn) MILION_ID (compStyle) MILION_ID (compThresh) MILION_ID (compRatio)
    MILION_ID (compAttack) MILION_ID (compRelease) MILION_ID (compAutoRelease) MILION_ID (compKnee)
    MILION_ID (compMakeup) MILION_ID (compAutoMakeup) MILION_ID (compScHpf)

    MILION_ID (dsOn) MILION_ID (dsFreq) MILION_ID (dsThresh) MILION_ID (dsRange) MILION_ID (dsListen) MILION_ID (dsMode)

    MILION_ID (toneOn) MILION_ID (warmthFreq) MILION_ID (warmthGain) MILION_ID (presFreq) MILION_ID (presGain)
    MILION_ID (presQ) MILION_ID (airFreq) MILION_ID (airGain)

    MILION_ID (gritOn) MILION_ID (gritDrive) MILION_ID (gritFreq) MILION_ID (gritWidth) MILION_ID (gritCharacter)
    MILION_ID (gritDynamic) MILION_ID (gritBlend)

    MILION_ID (punchOn) MILION_ID (punchAmount) MILION_ID (punchDrive)

    MILION_ID (ampOn) MILION_ID (ampType) MILION_ID (ampDrive) MILION_ID (ampTone) MILION_ID (ampMid)
    MILION_ID (ampLevel) MILION_ID (ampMix) MILION_ID (ampCab)
    MILION_ID (chMode) MILION_ID (dlyMode)
    MILION_ID (matchOn) MILION_ID (matchAmount)
    MILION_ID (chOn) MILION_ID (chRate) MILION_ID (chDepth) MILION_ID (chMix) MILION_ID (chWidth)

    MILION_ID (dblOn) MILION_ID (dblAmount) MILION_ID (dblWidth) MILION_ID (dblDetune) MILION_ID (dblDelay)

    MILION_ID (dlyOn) MILION_ID (dlySync) MILION_ID (dlyDiv) MILION_ID (dlyTime) MILION_ID (dlyFeedback)
    MILION_ID (dlyPingPong) MILION_ID (dlyHP) MILION_ID (dlyLP) MILION_ID (dlyDuck) MILION_ID (dlyMix)

    MILION_ID (rvbOn) MILION_ID (rvbType) MILION_ID (rvbPredelay) MILION_ID (rvbDecay) MILION_ID (rvbSize)
    MILION_ID (rvbDamp) MILION_ID (rvbLowCut) MILION_ID (rvbMod) MILION_ID (rvbDuck) MILION_ID (rvbMix)
    MILION_ID (rvbBassMult) MILION_ID (rvbHighMult)

    MILION_ID (width) MILION_ID (limOn) MILION_ID (limCeiling)
    MILION_ID (veqOn)

    // Harmonias: 2ª, 3ª e 4ª vozes.
    MILION_ID (harmOn) MILION_ID (harmMode)
    MILION_ID (hv1On) MILION_ID (hv1Interval) MILION_ID (hv1Level) MILION_ID (hv1Pan) MILION_ID (hv1Formant) MILION_ID (hv1Humanize)
    MILION_ID (hv2On) MILION_ID (hv2Interval) MILION_ID (hv2Level) MILION_ID (hv2Pan) MILION_ID (hv2Formant) MILION_ID (hv2Humanize)
    MILION_ID (hv3On) MILION_ID (hv3Interval) MILION_ID (hv3Level) MILION_ID (hv3Pan) MILION_ID (hv3Formant) MILION_ID (hv3Humanize)
    // Modo "um botão" (macros por cima da cadeia; 0 = sem efeito)
    MILION_ID (macroPresence) MILION_ID (macroRasp) MILION_ID (macroSpace) MILION_ID (macroBright) MILION_ID (macroControl)
    MILION_ID (riderOn) MILION_ID (riderAmount) MILION_ID (riderRange) MILION_ID (riderSpeed) MILION_ID (riderMusic)
    MILION_ID (breathOn) MILION_ID (breathSens) MILION_ID (breathGain) MILION_ID (breathListen)
#undef MILION_ID

// Parâmetros de cada voz extra (índice 0 = 2ª voz).
struct HarmonyVoiceIds { const char *on, *interval, *level, *pan, *formant, *humanize; };
inline const std::array<HarmonyVoiceIds, 3>& harmonyVoices()
{
    static const std::array<HarmonyVoiceIds, 3> v {{
        { hv1On, hv1Interval, hv1Level, hv1Pan, hv1Formant, hv1Humanize },
        { hv2On, hv2Interval, hv2Level, hv2Pan, hv2Formant, hv2Humanize },
        { hv3On, hv3Interval, hv3Level, hv3Pan, hv3Formant, hv3Humanize } }};
    return v;
}
}

// EQ visual: bandas livres, editadas arrastando os pontos no gráfico da aba EQ.
constexpr int kVeqBands = 6;
enum class VeqField { On, Type, Freq, Gain, Q, Dyn, Thresh };
enum VeqType { VeqBell = 0, VeqLowShelf, VeqHighShelf, VeqLowCut, VeqHighCut, VeqNotch };

inline juce::StringArray veqTypeNames()
{
    return { "Sino", "Prateleira grave", "Prateleira aguda", "Corta graves", "Corta agudos", "Notch" };
}

// IDs das bandas: veq1On, veq1Type, veq1Freq, veq1Gain, veq1Q, veq1Dyn, veq1Thr ... (banda de 0 a kVeqBands-1).
inline const char* veqId (int band, VeqField field)
{
    static const auto table = []
    {
        std::array<std::array<std::string, 7>, kVeqBands> t;
        const char* names[] = { "On", "Type", "Freq", "Gain", "Q", "Dyn", "Thr" };
        for (int b = 0; b < kVeqBands; ++b)
            for (int f = 0; f < 7; ++f) t[(size_t) b][(size_t) f] = "veq" + std::to_string (b + 1) + names[f];
        return t;
    }();
    return table[(size_t) juce::jlimit (0, kVeqBands - 1, band)][(size_t) field].c_str();
}

// Ponto de partida de cada banda (tipo, frequência, Q). Com ganho 0 o EQ visual não muda o som.
struct VeqDefault { int type; float freq, q; bool on; };
inline const std::array<VeqDefault, kVeqBands>& veqDefaults()
{
    static const std::array<VeqDefault, kVeqBands> d {{
        { VeqLowCut, 30.f, 0.71f, false }, { VeqLowShelf, 120.f, 0.71f, true }, { VeqBell, 400.f, 1.0f, true },
        { VeqBell, 1500.f, 1.0f, true }, { VeqBell, 4000.f, 1.0f, true }, { VeqHighShelf, 10000.f, 0.71f, true } }};
    return d;
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
} // namespace milion
