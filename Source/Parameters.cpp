#include "Parameters.h"

namespace milion
{
namespace
{
using APF = juce::AudioParameterFloat;
using APB = juce::AudioParameterBool;
using APC = juce::AudioParameterChoice;
using Attr = juce::AudioParameterFloatAttributes;

juce::NormalisableRange<float> freqRange (float lo, float hi)
{
    juce::NormalisableRange<float> r (lo, hi, 1.0f);
    r.setSkewForCentre (std::sqrt (lo * hi));
    return r;
}

juce::NormalisableRange<float> skewed (float lo, float hi, float centre, float step = 0.0f)
{
    juce::NormalisableRange<float> r (lo, hi, step);
    r.setSkewForCentre (centre);
    return r;
}

float parseNumber (const juce::String& t)
{
    const float v = t.retainCharacters ("0123456789.,-").replaceCharacter (',', '.').getFloatValue();
    return t.containsIgnoreCase ("k") ? v * 1000.f : v;
}
Attr fmt (const juce::String& label, std::function<juce::String (float)> f)
{
    return Attr().withLabel (label)
                 .withStringFromValueFunction ([f] (float v, int) { return f (v); })
                 .withValueFromStringFunction ([] (const juce::String& t) { return parseNumber (t); });
}
Attr dB()    { return fmt ("dB", [] (float v) { return juce::String (v, 1) + " dB"; }); }
Attr hz()    { return fmt ("Hz", [] (float v) { return v < 1000.f ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000.f, v < 10000.f ? 2 : 1) + " kHz"; }); }
Attr ms()    { return fmt ("ms", [] (float v) { return (v < 10.f ? juce::String (v, 1) : juce::String (juce::roundToInt (v))) + " ms"; }); }
Attr pct()   { return fmt ("%", [] (float v) { return juce::String (juce::roundToInt (v)) + "%"; }); }
Attr signedPct() { return fmt ("%", [] (float v) { const int i = juce::roundToInt (v); return (i > 0 ? "+" : "") + juce::String (i) + "%"; }); }
Attr qf()    { return fmt ("", [] (float v) { return juce::String (v, 2); }); }
Attr ratio() { return fmt (":1", [] (float v) { return juce::String (v, 1) + ":1"; }); }
Attr secs()  { return fmt ("s", [] (float v) { return juce::String (v, 2) + " s"; }); }
Attr cents() { return fmt ("cents", [] (float v) { return juce::String (juce::roundToInt (v)) + " c"; }); }
Attr timesMult() { return fmt ("x", [] (float v) { return juce::String (v, 2) + juce::String::fromUTF8 ("\xc3\x97"); }); }
Attr semis() { return fmt ("st", [] (float v) { return (std::abs (v - std::round (v)) < 0.05f ? juce::String (juce::roundToInt (v)) : juce::String (v, 1)) + " st"; }); }

struct Builder
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    void f (const char* pid, const juce::String& name, juce::NormalisableRange<float> r, float def, Attr a = {})
    {
        layout.add (std::make_unique<APF> (juce::ParameterID { pid, 1 }, name, r, def, a));
    }
    void f (const char* pid, const juce::String& name, float lo, float hi, float def, Attr a = {}, float step = 0.0f)
    {
        f (pid, name, juce::NormalisableRange<float> (lo, hi, step), def, a);
    }
    void b (const char* pid, const juce::String& name, bool def)
    {
        layout.add (std::make_unique<APB> (juce::ParameterID { pid, 1 }, name, def));
    }
    void c (const char* pid, const juce::String& name, juce::StringArray items, int def)
    {
        layout.add (std::make_unique<APC> (juce::ParameterID { pid, 1 }, name, items, def));
    }
};
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    Builder p;
    using namespace id;

    // Geral
    p.c (source, "Fonte", { "Voz", "Violão/Guitarra"_u, "Voz e violão"_u }, 0);
    p.f (inGain, "Ganho de entrada", -24.f, 24.f, 0.f, dB(), 0.1f);
    p.b (autoLevel, "Ganho automático"_u, true);
    p.f (autoLevelTarget, "Alvo do nível"_u, -30.f, -10.f, -18.f, dB(), 0.5f);
    p.f (outGain, "Ganho de saída"_u, -24.f, 24.f, 0.f, dB(), 0.1f);
    p.f (mix, "Processado", 0.f, 100.f, 100.f, pct(), 1.f);

    // Microfone / violão
    juce::StringArray mics;
    for (auto& m : micProfiles()) mics.add (m.name);
    mics.add ("Meu microfone"); // curva do usuário (MicLibrary.h), guardada no estado do plugin
    p.c (micProfile, "Microfone", mics, 0);
    p.f (micAmount, "Correção do microfone"_u, 0.f, 100.f, 100.f, pct(), 1.f);
    p.c (gtrString, "Cordas", { "Aço"_u, "Nylon" }, 0);
    p.c (gtrPickup, "Captação"_u, { "Microfonado", "Plugado" }, 0);
    p.f (gtrAmount, "Correção do violão"_u, 0.f, 100.f, 100.f, pct(), 1.f);

    // Limpeza
    p.b (hpfOn, "Filtro de graves", true);
    p.f (hpfFreq, "Corte de graves", freqRange (20.f, 400.f), 80.f, hz());
    p.c (hpfSlope, "Inclinação"_u, { "12 dB/oit", "24 dB/oit" }, 1);
    p.b (popOn, "Anti-pop", true);
    p.f (popFreq, "Frequência do pop"_u, freqRange (60.f, 300.f), 150.f, hz());
    p.f (popAmount, "Sensibilidade do pop", 0.f, 100.f, 50.f, pct(), 1.f);
    p.b (humOn, "Anti-zumbido", false);
    p.c (humFreq, "Rede elétrica"_u, { "60 Hz", "50 Hz" }, 0);
    p.b (dnOn, "Redução de ruído"_u, false);
    p.f (dnReduction, "Redução"_u, 0.f, 30.f, 12.f, dB(), 0.5f);
    p.f (dnSensitivity, "Sensibilidade", 0.f, 100.f, 50.f, pct(), 1.f);
    p.f (dnHiss, "Foco no chiado", 0.f, 100.f, 50.f, pct(), 1.f);
    p.b (gateOn, "Gate", false);
    p.f (gateThresh, "Limiar do gate", -90.f, -20.f, -60.f, dB(), 0.5f);
    p.f (gateRange, "Atenuação do gate"_u, 0.f, 40.f, 12.f, dB(), 0.5f);
    p.b (gateAuto, "Gate adaptativo", true);

    // Afinação
    p.b (pitchOn, "Afinação"_u, false);
    p.c (pitchMode, "Modo", { "Automático"_u, "Manual" }, 0);
    p.c (pitchKey, "Tom", noteNames(), 4);
    juce::StringArray sc;
    for (auto& s : scales()) sc.add (s.name);
    p.c (pitchScale, "Escala", sc, 2);
    p.f (pitchSpeed, "Velocidade", skewed (0.f, 400.f, 60.f, 1.f), 40.f, ms());
    p.f (pitchHumanize, "Humanizar", 0.f, 100.f, 40.f, pct(), 1.f);
    p.f (pitchTolerance, "Tolerância"_u, 0.f, 100.f, 10.f, cents(), 1.f);
    p.f (pitchAmount, "Intensidade", 0.f, 100.f, 100.f, pct(), 1.f);
    p.f (pitchVibrato, "Preservar vibrato", 0.f, 100.f, 30.f, pct(), 1.f);
    p.f (pitchTranspose, "Transpor", -12.f, 12.f, 0.f, semis(), 1.f);
    p.f (pitchFormant, "Formante", -6.f, 6.f, 0.f, semis(), 0.1f);

    // EQ corretivo
    p.b (eqcOn, "EQ corretivo", true);
    p.f (mudFreq, "Abafado - freq", freqRange (120.f, 600.f), 250.f, hz());
    p.f (mudGain, "Abafado - ganho", -12.f, 6.f, -2.f, dB(), 0.1f);
    p.f (mudQ, "Abafado - Q", skewed (0.3f, 4.f, 1.2f), 1.4f, qf());
    p.f (nasalFreq, "Nasal - freq", freqRange (600.f, 2000.f), 1000.f, hz());
    p.f (nasalGain, "Nasal - ganho", -12.f, 6.f, 0.f, dB(), 0.1f);
    p.f (nasalQ, "Nasal - Q", skewed (0.3f, 4.f, 1.2f), 1.5f, qf());

    // Compressor
    p.b (compOn, "Compressor", true);
    p.c (compStyle, "Estilo", { "Limpo", "Óptico"_u, "Vintage", "FET (rápido)"_u, "Bus / Glue", "Limitador de voz" }, 1);
    p.f (compThresh, "Limiar", -60.f, 0.f, -22.f, dB(), 0.1f);
    p.f (compRatio, "Razão"_u, skewed (1.f, 20.f, 4.f), 4.f, ratio());
    p.f (compAttack, "Ataque", skewed (0.1f, 100.f, 10.f), 10.f, ms());
    p.f (compRelease, "Relaxamento", skewed (10.f, 1000.f, 120.f), 80.f, ms());
    p.b (compAutoRelease, "Relaxamento automático"_u, true);
    p.f (compKnee, "Joelho", 0.f, 18.f, 6.f, dB(), 0.1f);
    p.f (compMakeup, "Compensação"_u, 0.f, 24.f, 0.f, dB(), 0.1f);
    p.b (compAutoMakeup, "Compensação automática"_u, true);
    p.f (compScHpf, "Compressor - filtro do detector", freqRange (20.f, 400.f), 100.f, hz());

    // De-esser
    p.b (dsOn, "De-esser", true);
    p.f (dsFreq, "De-esser - freq", freqRange (2500.f, 12000.f), 6000.f, hz());
    p.f (dsThresh, "De-esser - limiar", -30.f, 0.f, -12.f, dB(), 0.1f);
    p.f (dsRange, "De-esser - redução máx."_u, 0.f, 20.f, 6.f, dB(), 0.1f);
    p.b (dsListen, "Ouvir sibilância"_u, false);
    p.c (dsMode, "De-esser - modo", { "Só agudos"_u, "Banda inteira" }, 0);

    // Tom
    p.b (toneOn, "EQ de tom", true);
    p.f (warmthFreq, "Calor - freq", freqRange (80.f, 400.f), 180.f, hz());
    p.f (warmthGain, "Calor", -12.f, 12.f, 0.f, dB(), 0.1f);
    p.f (presFreq, "Presença - freq"_u, freqRange (1000.f, 6000.f), 3000.f, hz());
    p.f (presGain, "Presença"_u, -12.f, 12.f, 2.f, dB(), 0.1f);
    p.f (presQ, "Presença - Q"_u, skewed (0.3f, 3.f, 1.f), 1.0f, qf());
    p.f (airFreq, "Brilho - freq", freqRange (6000.f, 18000.f), 10000.f, hz());
    p.f (airGain, "Brilho", -12.f, 12.f, 2.f, dB(), 0.1f);

    // Textura / rouquidão
    p.b (gritOn, "Textura", false);
    p.f (gritDrive, "Rouquidão"_u, 0.f, 100.f, 35.f, pct(), 1.f);
    p.f (gritFreq, "Textura - freq", freqRange (800.f, 6000.f), 2500.f, hz());
    p.f (gritWidth, "Textura - Q", skewed (0.3f, 3.f, 1.f), 1.f, qf());
    p.f (gritCharacter, "Caráter"_u, 0.f, 100.f, 40.f, pct(), 1.f);
    p.f (gritDynamic, "Dinâmica"_u, 0.f, 100.f, 50.f, pct(), 1.f);
    p.f (gritBlend, "Textura - mistura", 0.f, 100.f, 30.f, pct(), 1.f);

    // Compressão paralela
    p.b (punchOn, "Punch", false);
    p.f (punchAmount, "Punch - mistura", 0.f, 100.f, 25.f, pct(), 1.f);
    p.f (punchDrive, "Punch - pressão"_u, 0.f, 100.f, 50.f, pct(), 1.f);

    // Amp / guitarra
    p.b (ampOn, "Amp", false);
    p.c (ampType, "Tipo de amp", { "Limpo", "Crunch", "Overdrive", "Distorção"_u, "Fuzz" }, 1);
    p.f (ampDrive, "Drive", 0.f, 100.f, 50.f, pct(), 1.f);
    p.f (ampTone, "Amp - agudos", 0.f, 100.f, 50.f, pct(), 1.f);
    p.f (ampMid, "Médios do amp"_u, -12.f, 12.f, 0.f, dB(), 0.1f);
    p.f (ampLevel, "Volume do amp", -24.f, 12.f, 0.f, dB(), 0.1f);
    p.f (ampMix, "Mistura do amp", 0.f, 100.f, 100.f, pct(), 1.f);
    p.c (ampCab, "Gabinete", { "Combo 1x12", "Stack 4x12", "Sem gabinete", "Arquivo (IR)" }, 0);

    // Chorus
    p.b (chOn, "Modulação"_u, false);
    p.c (chMode, "Tipo de modulação"_u, { "Chorus", "Flanger", "Phaser", "Vibrato" }, 0);
    p.f (chRate, "Chorus - velocidade", skewed (0.05f, 5.f, 0.8f), 0.8f, fmt ("Hz", [] (float v) { return juce::String (v, 2) + " Hz"; }));
    p.f (chDepth, "Chorus - profundidade", 0.f, 100.f, 50.f, pct(), 1.f);
    p.f (chMix, "Chorus - mistura", 0.f, 100.f, 40.f, pct(), 1.f);
    p.f (chWidth, "Chorus - abertura", 0.f, 100.f, 100.f, pct(), 1.f);

    // Doubler
    p.b (dblOn, "Doubler", false);
    p.f (dblAmount, "Doubler - mistura", 0.f, 100.f, 25.f, pct(), 1.f);
    p.f (dblWidth, "Doubler - estéreo"_u, 0.f, 100.f, 80.f, pct(), 1.f);
    p.f (dblDetune, "Doubler - desafinação"_u, 0.f, 30.f, 8.f, cents(), 0.1f);
    p.f (dblDelay, "Doubler - atraso", 5.f, 40.f, 18.f, ms(), 0.1f);

    // Delay
    p.b (dlyOn, "Delay", false);
    p.b (dlySync, "Sincronizar", true);
    p.c (dlyMode, "Tipo de delay", { "Digital", "Fita", "Analógico"_u, "Reverso" }, 0);
    p.c (dlyDiv, "Divisão"_u, delayDivisions(), 2);
    p.f (dlyTime, "Tempo", skewed (10.f, 2000.f, 300.f, 1.f), 300.f, ms());
    p.f (dlyFeedback, "Repetições"_u, 0.f, 95.f, 25.f, pct(), 1.f);
    p.b (dlyPingPong, "Ping-pong", true);
    p.f (dlyHP, "Delay - corte graves", freqRange (100.f, 2000.f), 300.f, hz());
    p.f (dlyLP, "Delay - corte agudos", freqRange (1000.f, 16000.f), 5000.f, hz());
    p.f (dlyDuck, "Delay - ducking", 0.f, 100.f, 50.f, pct(), 1.f);
    p.f (dlyMix, "Delay - mistura", 0.f, 100.f, 12.f, pct(), 1.f);

    // Reverb
    p.b (rvbOn, "Reverb", true);
    p.c (rvbType, "Tipo", { "Plate", "Sala", "Hall", "Câmara"_u, "Ambiente", "Catedral", "Mola", "Shimmer", "Gated (anos 80)" }, 0);
    p.f (rvbPredelay, "Pré-atraso"_u, 0.f, 200.f, 25.f, ms(), 0.1f);
    p.f (rvbDecay, "Decaimento", skewed (0.2f, 10.f, 1.5f), 1.2f, secs());
    p.f (rvbSize, "Tamanho", 0.f, 100.f, 50.f, pct(), 1.f);
    p.f (rvbDamp, "Reverb - corte agudos", freqRange (1000.f, 16000.f), 6500.f, hz());
    p.f (rvbLowCut, "Reverb - corte graves", freqRange (50.f, 1000.f), 250.f, hz());
    p.f (rvbBassMult, "Reverb - cauda grave", skewed (0.5f, 2.0f, 1.0f, 0.01f), 1.1f, timesMult());
    p.f (rvbHighMult, "Reverb - cauda aguda", skewed (0.1f, 1.0f, 0.4f, 0.01f), 0.5f, timesMult());
    p.f (rvbMod, "Modulação"_u, 0.f, 100.f, 30.f, pct(), 1.f);
    p.f (rvbDuck, "Reverb - ducking", 0.f, 100.f, 30.f, pct(), 1.f);
    p.f (rvbMix, "Reverb - mistura", 0.f, 100.f, 15.f, pct(), 1.f);

    // Referência (correspondência de sonoridade)
    p.b (matchOn, "EQ de referência"_u, false);
    p.f (matchAmount, "Intensidade da referência"_u, 0.f, 100.f, 100.f, pct(), 1.f);

    // Saída
    p.f (width, "Abertura estéreo"_u, 0.f, 200.f, 100.f, pct(), 1.f);
    p.b (limOn, "Proteção contra estouro"_u, true);
    p.f (limCeiling, "Teto", -12.f, 0.f, -1.f, dB(), 0.1f);

    // EQ visual (aba EQ)
    p.b (veqOn, "EQ visual", true);
    for (int b = 0; b < kVeqBands; ++b)
    {
        const auto& d = veqDefaults()[(size_t) b];
        const juce::String n = "EQ " + juce::String (b + 1) + " - ";
        p.b (veqId (b, VeqField::On), n + "ligada", d.on);
        p.c (veqId (b, VeqField::Type), n + "tipo", veqTypeNames(), d.type);
        p.f (veqId (b, VeqField::Freq), n + "freq", freqRange (20.f, 20000.f), d.freq, hz());
        p.f (veqId (b, VeqField::Gain), n + "ganho", -18.f, 18.f, 0.f, dB(), 0.1f);
        p.f (veqId (b, VeqField::Q), n + "Q", skewed (0.1f, 18.f, 1.f), d.q, qf());
        p.b (veqId (b, VeqField::Dyn), n + "dinâmica"_u, false);
        p.f (veqId (b, VeqField::Thresh), n + "limiar", -60.f, 0.f, -30.f, dB(), 0.1f);
    }

    // Harmonias (vozes extras geradas a partir da voz principal)
    p.b (harmOn, "Harmonias", false);
    p.c (harmMode, "Modo das harmonias", { "Escala (automático)"_u, "MIDI (teclado)" }, 0);
    const Attr panFmt = Attr().withLabel ("pan")
        .withStringFromValueFunction ([] (float v, int)
        {
            const int i = juce::roundToInt (v);
            return i == 0 ? juce::String ("C") : (i < 0 ? "E " : "D ") + juce::String (std::abs (i));
        })
        .withValueFromStringFunction ([] (const juce::String& t)
        {
            const float v = std::abs (parseNumber (t));
            return t.trimStart().startsWithIgnoreCase ("E") || t.contains ("-") ? -v : v;
        });
    struct VoiceDefault { const char* name; bool on; int interval; float level, pan, formant, humanize; };
    const VoiceDefault defs[] = { { "2ª voz", true, 6, -6.f, -45.f, 0.6f, 40.f },     // 3ª acima, à esquerda
                                  { "3ª voz", true, 8, -8.f, 45.f, -0.4f, 45.f },     // 5ª acima, à direita
                                  { "4ª voz", false, 4, -9.f, 0.f, -1.0f, 50.f } };   // 3ª abaixo, no centro
    for (size_t k = 0; k < 3; ++k)
    {
        const auto& ids = harmonyVoices()[k];
        const auto& d = defs[k];
        const juce::String n = juce::String::fromUTF8 (d.name);
        p.b (ids.on, n + " - ligada", d.on);
        p.c (ids.interval, n + " - intervalo", harmonyIntervals(), d.interval);
        p.f (ids.level, n + " - volume", -30.f, 6.f, d.level, dB(), 0.1f);
        p.f (ids.pan, n + " - pan", -100.f, 100.f, d.pan, panFmt, 1.f);
        p.f (ids.formant, n + " - formante", -6.f, 6.f, d.formant, semis(), 0.1f);
        p.f (ids.humanize, n + " - humanizar", 0.f, 100.f, d.humanize, pct(), 1.f);
    }

    // Modo "um botão": macros que agem por cima de tudo. No zero, o som é o do preset.
    p.f (macroPresence, "Macro: Presença"_u, -100.f, 100.f, 0.f, signedPct(), 1.f);
    p.f (macroRasp, "Macro: Rouquidão"_u, 0.f, 100.f, 0.f, pct(), 1.f);
    p.f (macroSpace, "Macro: Espaço"_u, 0.f, 100.f, 0.f, pct(), 1.f);
    p.f (macroBright, "Macro: Brilho", -100.f, 100.f, 0.f, signedPct(), 1.f);
    p.f (macroControl, "Macro: Controle", 0.f, 100.f, 0.f, pct(), 1.f);

    // Vocal rider e de-breath (antes do compressor). Novos parâmetros entram sempre no fim.
    p.b (riderOn, "Vocal rider", false);
    p.f (riderAmount, "Rider - intensidade", 0.f, 100.f, 70.f, pct(), 1.f);
    p.f (riderRange, "Rider - alcance", 1.f, 12.f, 6.f, dB(), 0.1f);
    p.f (riderSpeed, "Rider - velocidade", skewed (15.f, 400.f, 80.f, 1.f), 60.f, ms());
    p.f (riderMusic, "Rider - seguir a música"_u, 0.f, 100.f, 0.f, pct(), 1.f);
    p.b (breathOn, "De-breath", false);
    p.f (breathSens, "De-breath - sensibilidade", 0.f, 100.f, 50.f, pct(), 1.f);
    p.f (breathGain, "De-breath - volume da respiração"_u, -40.f, 12.f, -12.f, dB(), 0.5f);
    p.b (breathListen, "Ouvir respirações"_u, false);

    return std::move (p.layout);
}
} // namespace milion
