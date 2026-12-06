#pragma once
#include "Biquad.h"

namespace milion::dsp
{
// ---------------------------------------------------------------------------------------------
// De-breath: acha as respirações (som de sopro, sem grave de voz, bem mais baixo que o canto)
// e abaixa (ou realça) só esses trechos. Não tem latência: decide amostra a amostra.
class DeBreath
{
public:
    void prepare (double sampleRate) { sr = sampleRate; reset(); set (sens01, gainDbSetting, listen); }
    void reset()
    {
        for (auto* f : { &lo, &hi }) f->reset();
        full.reset(); loEnv.reset(); hiEnv.reset();
        voiceDb = -30; gainDb = 0; hold = 0; breath = false; learned = 0;
    }

    // sensitivity01: 0 = só pega respirações bem baixas e claras; 1 = pega até as mais fortes.
    // breathGainDb: negativo abaixa, positivo realça. listenOnly: toca só o que foi detectado.
    void set (float sensitivity01, float breathGainDb, bool listenOnly)
    {
        sens01 = std::clamp (sensitivity01, 0.0f, 1.0f);
        gainDbSetting = breathGainDb;
        listen = listenOnly;
        lo.set (BiquadCoeffs::bandPass (sr, 320.0, 0.6));   // corpo da voz (fundamental e 1º formante)
        hi.set (BiquadCoeffs::bandPass (sr, 3500.0, 0.6));  // sopro
        full.setTimes (sr, 2.0, 50.0);
        loEnv.setTimes (sr, 2.0, 40.0);
        hiEnv.setTimes (sr, 2.0, 40.0);
    }

    bool isBreath() const { return breath; }
    float getGainDb() const { return gainDb; }
    float getVoiceLevelDb() const { return voiceDb; }

    // floorDb: piso de ruído atual (do gate), para não confundir silêncio com respiração.
    // maskOut (opcional, n posições): true nas amostras em que há respiração.
    void process (float* const* data, int numCh, int n, float floorDb, bool* maskOut = nullptr)
    {
        const float voiceC = onePoleCoef (sr, 1500.0), fastVoiceC = onePoleCoef (sr, 150.0);
        const float att = onePoleCoef (sr, 6.0), rel = onePoleCoef (sr, 45.0);
        const int holdLen = (int) (0.05 * sr);
        const float belowVoice = 20.0f - 14.0f * sens01;   // quantos dB abaixo do canto uma respiração fica
        const float tilt = 3.0f - 9.0f * sens01;            // quanto o sopro precisa dominar o grave
        const int learnLen = (int) (0.5 * sr);

        for (int i = 0; i < n; ++i)
        {
            float x = 0;
            for (int c = 0; c < numCh; ++c) x += data[c][i];
            x /= (float) std::max (1, numCh);

            const float fDb = gainToDb (full.process (std::abs (x)));
            const float lDb = gainToDb (loEnv.process (std::abs (lo.process (x))));
            const float hDb = gainToDb (hiEnv.process (std::abs (hi.process (x))));

            // Nível do canto: só aprende com som "de voz" (grave presente) bem acima do ruído.
            const bool voiced = lDb - hDb > 6.0f && fDb > floorDb + 12.0f;
            if (voiced && fDb > voiceDb - 12.0f)
            {
                const float c = learned < learnLen ? fastVoiceC : voiceC;
                voiceDb = fDb + c * (voiceDb - fDb);
                learned = std::min (learned + 1, learnLen);
            }

            const bool candidate = learned >= learnLen
                                && fDb > floorDb + 4.0f          // há algo além do ruído de fundo
                                && fDb < voiceDb - belowVoice    // bem mais baixo que o canto
                                && hDb - lDb > tilt;             // sopro, sem o grave da voz
            if (candidate) { breath = true; hold = holdLen; }
            else if (hold > 0) --hold;
            else breath = false;
            if (maskOut != nullptr) maskOut[i] = breath;

            const float target = breath ? gainDbSetting : 0.0f;
            const bool movingAway = std::abs (target) > std::abs (gainDb);
            gainDb = target + (movingAway ? att : rel) * (gainDb - target);

            const float g = dbToGain (gainDb);
            // "Ouvir": só o que está sendo tratado (o resto some).
            const float lg = listen ? std::clamp (std::abs (gainDb) / std::max (1.0f, std::abs (gainDbSetting)), 0.0f, 1.0f) : 1.0f;
            for (int c = 0; c < numCh; ++c) data[c][i] *= listen ? lg : g;
        }
    }

private:
    double sr = 44100;
    Biquad lo, hi;
    EnvelopeFollower full, loEnv, hiEnv;
    float sens01 = 0.5f, gainDbSetting = -12.0f, voiceDb = -30, gainDb = 0;
    int hold = 0, learned = 0;
    bool listen = false, breath = false;
};

// ---------------------------------------------------------------------------------------------
// Vocal rider: sobe as sílabas fracas e desce as fortes em volta do nível médio do canto,
// como um engenheiro no fader, antes do compressor. Não mexe nas pausas nem nas respirações.
// Com a música ligada na entrada lateral (sidechain), ele também acompanha a base: quando a música
// cresce em relação à média dela (um refrão mais cheio), o nível alvo da voz sobe junto, e desce
// quando a base fica mais vazia.
class VocalRider
{
public:
    void prepare (double sampleRate) { sr = sampleRate; reset(); }
    void reset()
    {
        hp.reset(); lp.reset(); lo.reset(); hi.reset(); loEnv.reset(); hiEnv.reset();
        ms = 0; fastMs = 0; refDb = -30; gainDb = 0; learned = 0;
        musicMs = 0; musicAvgDb = -100; musicSeen = 0;
    }

    // amount01: quanto da diferença corrigir. rangeDb: máximo que sobe ou desce. speedMs: rapidez.
    void set (float amount01, float rangeDb, float speedMs)
    {
        amount = std::clamp (amount01, 0.0f, 1.0f);
        range = std::max (0.0f, rangeDb);
        speed = std::max (5.0f, speedMs);
        hp.set (BiquadCoeffs::highPass (sr, 150.0, 0.707));
        lp.set (BiquadCoeffs::lowPass (sr, 5000.0, 0.707));
        lo.set (BiquadCoeffs::bandPass (sr, 320.0, 0.6));
        hi.set (BiquadCoeffs::bandPass (sr, 3500.0, 0.6));
        loEnv.setTimes (sr, 2.0, 60.0);
        hiEnv.setTimes (sr, 2.0, 60.0);
    }

    float getGainDb() const { return gainDb; }
    float getReferenceDb() const { return refDb; }

    // follow01: quanto o alvo acompanha a música (0 = não acompanha, 1 = dB por dB).
    void setMusicFollow (float follow01) { follow = std::clamp (follow01, 0.0f, 1.0f); }
    // Quanto o alvo está deslocado agora por causa da música (dB).
    float getMusicOffsetDb() const { return musicOffset; }

    // Entrada lateral com a música (chamar antes de process, com o mesmo bloco). Sem chamada no bloco
    // (sem sidechain), o deslocamento volta devagar para zero.
    void music (const float* const* sc, int numCh, int n)
    {
        const float msC = onePoleCoef (sr, 400.0), avgC = onePoleCoef (sr, 8000.0), fastAvgC = onePoleCoef (sr, 1000.0);
        for (int i = 0; i < n; ++i)
        {
            float x = 0;
            for (int c = 0; c < numCh; ++c) x += sc[c][i] * sc[c][i];
            x /= (float) std::max (1, numCh);
            musicMs = x + msC * (musicMs - x);
            const float db = 10.0f * std::log10 (musicMs + 1e-12f);
            if (db > -60.0f) // só aprende a média com música tocando
            {
                const float c = musicSeen < (int) (2.0 * sr) ? fastAvgC : avgC;
                musicAvgDb = musicAvgDb < -90.0f ? db : db + c * (musicAvgDb - db);
                ++musicSeen;
            }
        }
        const float level = 10.0f * std::log10 (musicMs + 1e-12f);
        musicNow = level > -60.0f && musicSeen > (int) (0.5 * sr) ? level - musicAvgDb : 0.0f;
        musicFresh = true;
    }

    // floorDb: piso de ruído; breathMask (opcional): true enquanto o de-breath vê uma respiração (não sobe).
    void process (float* const* data, int numCh, int n, float floorDb, const bool* breathMask = nullptr)
    {
        const float msC = onePoleCoef (sr, speed * 0.6f), fastC = onePoleCoef (sr, 5.0);
        const float refC = onePoleCoef (sr, 3000.0), fastRefC = onePoleCoef (sr, 250.0);
        const float up = onePoleCoef (sr, speed), down = onePoleCoef (sr, speed * 0.5f), idle = onePoleCoef (sr, 300.0);
        const int learnLen = (int) (0.6 * sr);
        if (! musicFresh) musicNow = 0.0f;
        musicFresh = false;
        const float wantOffset = std::clamp (follow * musicNow, -range, range);
        const float offC = onePoleCoef (sr, 300.0);

        for (int i = 0; i < n; ++i)
        {
            musicOffset = wantOffset + offC * (musicOffset - wantOffset);
            float x = 0;
            for (int c = 0; c < numCh; ++c) x += data[c][i];
            x /= (float) std::max (1, numCh);
            // Som de voz tem corpo no grave; sopro e chiado não (esses o rider não sobe).
            const float tilt = gainToDb (loEnv.process (std::abs (lo.process (x)))) - gainToDb (hiEnv.process (std::abs (hi.process (x))));
            x = lp.process (hp.process (x));
            ms = x * x + msC * (ms - x * x);
            fastMs = x * x + fastC * (fastMs - x * x);
            const float lvl = 10.0f * std::log10 (ms + 1e-12f) + 3.0f; // RMS da faixa da voz
            // Fim de frase: o nível rápido despenca abaixo do médio. Ali o rider não sobe o volume,
            // senão ele "puxa" a cauda das palavras e o que vem depois.
            const bool falling = 10.0f * std::log10 (fastMs + 1e-12f) + 3.0f < lvl - 4.0f;

            const bool breath = (breathMask != nullptr && breathMask[i]) || tilt < 0.0f;
            const bool singing = ! breath && lvl > floorDb + 12.0f && (learned < learnLen || lvl > refDb - 24.0f);
            if (singing && ! falling)
            {
                const float c = learned < learnLen ? fastRefC : refC;
                refDb = lvl + c * (refDb - lvl);
                learned = std::min (learned + 1, learnLen);
            }

            float target = 0.0f;
            if (singing && learned >= learnLen)
            {
                target = std::clamp (amount * (refDb - lvl) + musicOffset, -range, range);
                if (falling) target = std::min (target, gainDb);
            }
            else if (breath)
                target = std::min (gainDb, 0.0f); // nunca realça respiração; um corte em andamento pode ficar
            // Desce rápido, sobe na velocidade escolhida; nas pausas volta devagar para 0 dB.
            const float coef = target < gainDb ? down : (singing ? up : idle);
            gainDb = target + coef * (gainDb - target);

            const float g = dbToGain (gainDb);
            for (int c = 0; c < numCh; ++c) data[c][i] *= g;
        }
    }

private:
    double sr = 44100;
    Biquad hp, lp, lo, hi;
    EnvelopeFollower loEnv, hiEnv;
    float amount = 0.7f, range = 6.0f, speed = 60.0f, ms = 0, fastMs = 0, refDb = -30, gainDb = 0;
    float follow = 0, musicMs = 0, musicAvgDb = -100, musicNow = 0, musicOffset = 0;
    int learned = 0, musicSeen = 0;
    bool musicFresh = false;
};
} // namespace milion::dsp
