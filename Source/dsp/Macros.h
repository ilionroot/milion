#pragma once
#include <algorithm>

// Modo "um botão": cinco macros que agem por cima da cadeia completa.
// Com todas no zero nada muda: o som é exatamente o do preset. Cada macro só soma ou multiplica
// em cima dos ajustes do preset (nunca grava nos parâmetros), então dá para automatizar sem
// estragar o preset e voltar ao zero a qualquer momento.
namespace milion::dsp
{
struct Macros
{
    float presence = 0; // -1..1  voz mais à frente (ou mais recuada)
    float rasp = 0;     //  0..1  rouquidão / textura
    float space = 0;    //  0..1  reverb (e delay, se estiver ligado)
    float bright = 0;   // -1..1  ar e brilho (ou mais escuro)
    float control = 0;  //  0..1  compressão: voz mais constante

    // Valores dos parâmetros (-100..100 e 0..100) para a escala interna.
    static Macros fromPercent (float presencePct, float raspPct, float spacePct, float brightPct, float controlPct)
    {
        auto c = [] (float v, float lo) { return std::clamp (v / 100.f, lo, 1.f); };
        return { c (presencePct, -1.f), c (raspPct, 0.f), c (spacePct, 0.f), c (brightPct, -1.f), c (controlPct, 0.f) };
    }

    // ---- Presença: realce em ~3 kHz e, para cima, um pouco menos de "abafado".
    float presGainDb (float base) const { return std::clamp (base + 9.f * presence, -15.f, 15.f); }
    float mudGainDb (float base) const  { return std::clamp (base - 3.f * std::max (presence, 0.f), -12.f, 6.f); }

    // ---- Brilho: prateleira própria em 4,5 kHz (onde a voz tem energia de verdade) mais um toque no Ar.
    // Para cima, o de-esser trabalha mais para o "s" não estourar.
    static constexpr float brightHz = 4500.f;
    float brightShelfDb() const         { return 8.f * bright; }
    float airGainDb (float base) const  { return std::clamp (base + 4.f * bright, -12.f, 12.f); }
    float dsThreshDb (float base) const { return std::clamp (base - 6.f * std::max (bright, 0.f), -30.f, 0.f); }

    // ---- Rouquidão: liga a textura e aumenta força e mistura.
    struct Grit { bool on; float drive01, blend01; };
    Grit grit (bool on, float drive01, float blend01) const
    {
        if (rasp <= 0.f) return { on, drive01, on ? blend01 : 0.f };
        if (on) return { true, drive01 + (1.f - drive01) * 0.8f * rasp, blend01 + (1.f - blend01) * 0.8f * rasp };
        return { true, drive01 + (1.f - drive01) * 0.5f * rasp, 0.8f * rasp }; // mistura começa do zero: sem salto ao sair do 0
    }

    // ---- Espaço: mais reverb (ligando se preciso), decaimento mais longo e menos ducking (senão o reverb
    // some enquanto a pessoa canta); mais delay se ele estiver ligado.
    struct Reverb { bool on; float mix01, decayS; };
    Reverb reverb (bool on, float mix01, float decayS) const
    {
        if (space <= 0.f) return { on, mix01, decayS };
        const float decay = std::clamp (decayS * (1.f + 1.2f * space), 0.2f, 10.f);
        if (on) return { true, mix01 + (1.f - mix01) * 0.45f * space, decay };
        return { true, 0.45f * space, decay };
    }
    float reverbDuck01 (float base01) const { return base01 * (1.f - 0.8f * space); }
    float delayMix01 (float base01) const { return std::clamp (base01 + 0.15f * space, 0.f, 1.f); }

    // ---- Controle: limiar mais baixo e razão maior; liga o compressor se estiver desligado.
    struct Comp { bool on; float threshDb, ratio; };
    // Com o vocal rider ligado, o nível já chega quase constante: apertar muito o compressor só
    // faz a voz "bombear". Aí o Controle empurra o rider e mexe pouco no compressor.
    Comp comp (bool on, float threshDb, float ratio, bool riderOn = false) const
    {
        const float c = riderOn ? 0.3f * control : control;
        if (c <= 0.f) return { on, threshDb, ratio };
        const float thresh = std::clamp (threshDb - 14.f * c, -60.f, 0.f);
        if (on) return { true, thresh, std::clamp (ratio * (1.f + 2.f * c), 1.f, 20.f) };
        return { true, thresh, 1.f + 7.f * c }; // razão parte de 1:1, sem salto
    }
    // Intensidade do rider (0..1), só quando o preset já usa o rider.
    float riderAmount01 (float base01) const { return std::clamp (base01 + (1.f - base01) * control, 0.f, 1.f); }
};
} // namespace milion::dsp
