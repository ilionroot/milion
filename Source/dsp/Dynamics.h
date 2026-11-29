#pragma once
#include "Biquad.h"
#include <atomic>

namespace milion::dsp
{
// ---------------------------------------------------------------------------------------------
// Compressor com três estilos e compensação de ganho que aprende a redução média.
class Compressor
{
public:
    enum Style { Clean = 0, Opto = 1, Vintage = 2, Fet = 3, Bus = 4, Limit = 5 };

    struct Settings
    {
        float threshDb = -20, ratio = 4, attackMs = 10, releaseMs = 80, kneeDb = 6, makeupDb = 0;
        bool autoRelease = true, autoMakeup = true;
        int style = Opto;
    };

    void prepare (double sampleRate) { sr = sampleRate; reset(); }
    void reset() { grDb = 0; sustain = 0; avgGr = 0; rms = 0; lastOut = 0; }
    void set (const Settings& s) { st = s; }
    float getGainReductionDb() const { return grDb; }
    float getMakeupDb() const { return currentMakeup; }

    // Controles que o estilo realmente usa: cada estilo ajusta ataque, razão, joelho e relaxamento
    // a partir do que o usuário escolheu. A interface usa isto para desenhar a curva verdadeira.
    static Settings effective (const Settings& user)
    {
        Settings e = user;
        switch (user.style)
        {
            case Opto:  e.attackMs = user.attackMs * 1.5f; e.kneeDb = std::max (user.kneeDb, 10.0f); e.autoRelease = true; break;
            case Fet:   e.attackMs = std::max (0.05f, user.attackMs * 0.3f); e.kneeDb = std::min (user.kneeDb, 3.0f); break;
            case Bus:   e.attackMs = std::max (10.0f, user.attackMs); e.ratio = std::min (user.ratio, 4.0f);
                        e.kneeDb = std::max (user.kneeDb, 8.0f); e.autoRelease = true; break;
            case Limit: e.attackMs = 0.1f; e.ratio = 100.0f; e.kneeDb = 1.0f; e.autoRelease = true; break;
            default: break;
        }
        return e;
    }

    // Redução estática (dB, positiva) para um nível de entrada, com joelho suave.
    static float reductionDb (const Settings& e, float inDb)
    {
        const float over = inDb - e.threshDb;
        const float slope = 1.0f - 1.0f / std::max (1.0f, e.ratio);
        const float knee = e.kneeDb;
        if (knee > 0 && std::abs (over) <= knee * 0.5f)
            return slope * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);
        return over > 0 ? slope * over : 0.0f;
    }

    // Nível que o detector viu no último bloco (dB), para o ponto ao vivo do gráfico.
    float getDetectorDb() const { return detectorDb; }

    void process (float* const* data, int numCh, int n)
    {
        const Settings user = st;
        st = effective (user);
        const bool peakDetector = st.style == Clean || st.style == Fet || st.style == Limit;
        const float att = onePoleCoef (sr, st.attackMs);
        const float rmsCoef = onePoleCoef (sr, peakDetector ? 2.0 : st.style == Bus ? 30.0 : 12.0);
        const float avgCoef = onePoleCoef (sr, 1500.0);
        const float susCoef = onePoleCoef (sr, 400.0);
        float blockDb = -100.0f;

        for (int i = 0; i < n; ++i)
        {
            float in = 0;
            for (int c = 0; c < numCh; ++c) in = std::max (in, std::abs (data[c][i]));
            if (st.style == Vintage) in = std::max (in * 0.5f, lastOut); // detector parcialmente realimentado

            rms = in * in + rmsCoef * (rms - in * in);
            const float levelDb = peakDetector ? gainToDb (in) : gainToDb (std::sqrt (rms) * 1.414f);
            const float target = reductionDb (st, levelDb); // redução positiva em dB
            blockDb = std::max (blockDb, levelDb);

            float relMs = st.releaseMs;
            if (st.autoRelease)
                relMs *= 1.0f + 3.0f * sustain; // reduções longas relaxam devagar, transientes rápido
            const float rel = onePoleCoef (sr, relMs);

            grDb = target > grDb ? target + att * (grDb - target) : target + rel * (grDb - target);
            sustain = std::min (1.0f, grDb / 6.0f) + susCoef * (sustain - std::min (1.0f, grDb / 6.0f));
            avgGr = grDb + avgCoef * (avgGr - grDb);

            currentMakeup = st.autoMakeup ? std::min (12.0f, avgGr * 0.85f) + st.makeupDb : st.makeupDb;
            const float g = dbToGain (currentMakeup - grDb);

            float outPeak = 0;
            for (int c = 0; c < numCh; ++c)
            {
                float y = data[c][i] * g;
                if (st.style == Vintage) y = std::tanh (y * 1.2f) / 1.2f;        // leve cor de válvula
                else if (st.style == Fet) y = std::tanh (y * 1.6f) / 1.6f;       // cor ímpar, mais agressiva
                data[c][i] = y;
                outPeak = std::max (outPeak, std::abs (y));
            }
            lastOut = outPeak;
        }
        detectorDb = blockDb;
        st = user; // devolve os controles do usuário
    }

private:
    double sr = 44100;
    Settings st;
    float detectorDb = -100, grDb = 0, sustain = 0, avgGr = 0, rms = 0, lastOut = 0, currentMakeup = 0;
};

// ---------------------------------------------------------------------------------------------
// De-esser em banda dividida, com limiar relativo ao nível geral da voz (adapta-se ao volume).
class DeEsser
{
public:
    void prepare (double sampleRate) { sr = sampleRate; reset(); }
    void reset() { split.reset(); for (auto& d : detect) d.reset(); sib.reset(); full.reset(); grDb = 0; }

    void set (float freq, float threshDb, float rangeDb, bool listenOnly)
    {
        thresh = threshDb; range = rangeDb; listen = listenOnly;
        split.set (BiquadCoeffs::highPass (sr, freq * 0.7, 0.707));
        for (auto& d : detect) d.set (BiquadCoeffs::bandPass (sr, freq, 1.4));
        sib.setTimes (sr, 0.5, 60.0);
        full.setTimes (sr, 5.0, 150.0);
    }

    float getGainReductionDb() const { return grDb; }

    void process (float* const* data, int numCh, int n)
    {
        const float grRel = onePoleCoef (sr, 50.0), grAtt = onePoleCoef (sr, 0.5);
        for (int i = 0; i < n; ++i)
        {
            float s = 0, f = 0;
            for (int c = 0; c < numCh; ++c)
            {
                s = std::max (s, std::abs (detect[(size_t) c].process (data[c][i])));
                f = std::max (f, std::abs (data[c][i]));
            }
            const float sDb = gainToDb (sib.process (s)), fDb = gainToDb (full.process (f));
            const float over = fDb > -60.0f ? (sDb - fDb) - thresh : -1.0f; // só age quando há voz
            const float target = over > 0 ? std::min (range, over * 0.75f) : 0.0f;
            grDb = target > grDb ? target + grAtt * (grDb - target) : target + grRel * (grDb - target);
            const float g = dbToGain (-grDb);

            for (int c = 0; c < numCh; ++c)
            {
                const float x = data[c][i];
                const float band = split.ch[(size_t) c].process (x);
                data[c][i] = listen ? band * g : (x - band) + band * g;
            }
        }
    }

private:
    double sr = 44100;
    StereoBiquad split;
    std::array<Biquad, 2> detect;
    EnvelopeFollower sib, full;
    float thresh = -12, range = 6, grDb = 0;
    bool listen = false;
};

// ---------------------------------------------------------------------------------------------
// Gate/expansor que aprende o piso de ruído e se ajusta sozinho.
class AdaptiveGate
{
public:
    void prepare (double sampleRate) { sr = sampleRate; reset(); }
    void reset() { env.reset(); gain = 1; noiseFloorDb = -70; holdCount = 0; open = false; rmsAcc = 0; rmsN = 0; }

    void set (float threshDb, float rangeDb, bool adaptive)
    {
        userThresh = threshDb; range = rangeDb; autoMode = adaptive;
        env.setTimes (sr, 1.0, 40.0);
    }

    float getNoiseFloorDb() const { return noiseFloorDb; }
    float getThresholdDb() const { return effThresh; }
    float getLevelDb() const { return levelDb; }

    // Limiar que o gate usa: no modo adaptativo nunca fica abaixo do piso de ruído + 8 dB.
    static float effectiveThresholdDb (float userThreshDb, float noiseFloor, bool adaptive)
    {
        return adaptive ? std::max (userThreshDb, noiseFloor + 8.0f) : userThreshDb;
    }
    // Curva estática: acima do limiar passa igual, abaixo cai "range" dB.
    static float outputDb (float inDb, float threshDb, float rangeDb)
    {
        return inDb >= threshDb ? inDb : inDb - rangeDb;
    }
    bool isOpen() const { return open; }

    // Atualiza só o detector (para o piso de ruído) sem aplicar ganho.
    void analyse (const float* const* data, int numCh, int n) { run (const_cast<float* const*> (data), numCh, n, false); }
    void process (float* const* data, int numCh, int n) { run (data, numCh, n, true); }

private:
    void run (float* const* data, int numCh, int n, bool apply)
    {
        const float attC = onePoleCoef (sr, 2.0), relC = onePoleCoef (sr, 120.0);
        const int holdLen = (int) (0.06 * sr);
        const int win = std::max (1, (int) (0.05 * sr));
        const float risePerWin = 2.0f * 0.05f; // piso sobe 2 dB/s se não houver silêncio
        float blockDb = -100.0f;

        for (int i = 0; i < n; ++i)
        {
            float x = 0;
            for (int c = 0; c < numCh; ++c) x = std::max (x, std::abs (data[c][i]));
            const float lvl = gainToDb (env.process (x));
            blockDb = std::max (blockDb, lvl);

            rmsAcc += x * x;
            if (++rmsN >= win)
            {
                const float r = gainToDb (std::sqrt (rmsAcc / (float) rmsN));
                noiseFloorDb = r < noiseFloorDb ? r : std::min (noiseFloorDb + risePerWin, r);
                noiseFloorDb = std::clamp (noiseFloorDb, -100.0f, -20.0f);
                rmsAcc = 0; rmsN = 0;
            }

            effThresh = effectiveThresholdDb (userThresh, noiseFloorDb, autoMode);
            if (lvl > effThresh) { open = true; holdCount = holdLen; }
            else if (lvl < effThresh - 4.0f) { if (holdCount > 0) --holdCount; else open = false; }

            if (apply)
            {
                const float target = open ? 1.0f : dbToGain (-range);
                gain = target + (target > gain ? attC : relC) * (gain - target);
                for (int c = 0; c < numCh; ++c) data[c][i] *= gain;
            }
        }
        levelDb = blockDb;
    }

    double sr = 44100;
    EnvelopeFollower env;
    float userThresh = -60, range = 12, gain = 1, levelDb = -100, noiseFloorDb = -70, effThresh = -60, rmsAcc = 0;
    int holdCount = 0, rmsN = 0;
    bool autoMode = true, open = false;
};

// ---------------------------------------------------------------------------------------------
// Nivelador lento: leva a voz a um nível médio alvo para os presets soarem iguais em qualquer gravação.
class AutoLeveler
{
public:
    void prepare (double sampleRate) { sr = sampleRate; reset(); }
    void reset() { rmsDb = -30; gainDb = 0; ms = 0; }
    float getGainDb() const { return gainDb; }

    void process (float* const* data, int numCh, int n, float targetDb, float activityThreshDb, bool enabled)
    {
        const float msC = onePoleCoef (sr, 300.0), lvlC = onePoleCoef (sr, 1500.0), gC = onePoleCoef (sr, 800.0);
        for (int i = 0; i < n; ++i)
        {
            float x = 0;
            for (int c = 0; c < numCh; ++c) x += data[c][i] * data[c][i];
            x /= (float) std::max (1, numCh);
            ms = x + msC * (ms - x);
            const float shortDb = 10.0f * std::log10 (ms + 1e-12f);
            if (shortDb > activityThreshDb) // só aprende enquanto há canto/toque
                rmsDb = shortDb + lvlC * (rmsDb - shortDb);
            const float want = enabled ? std::clamp (targetDb - rmsDb, -12.0f, 12.0f) : 0.0f;
            gainDb = want + gC * (gainDb - want);
            const float g = dbToGain (gainDb);
            for (int c = 0; c < numCh; ++c) data[c][i] *= g;
        }
    }

private:
    double sr = 44100;
    float rmsDb = -30, gainDb = 0, ms = 0;
};

// ---------------------------------------------------------------------------------------------
// Anti-pop: detecta o estouro súbito de graves de "p"/"b" e abaixa só a banda grave.
class AntiPop
{
public:
    void prepare (double sampleRate) { sr = sampleRate; reset(); }
    void reset() { lp.reset(); fast.reset(); slow.reset(); mid.reset(); grDb = 0; }

    void set (float freq, float sensitivity01)
    {
        lp.set (BiquadCoeffs::lowPass (sr, freq, 0.707));
        fast.setTimes (sr, 0.3, 25.0);
        slow.setTimes (sr, 60.0, 300.0);
        mid.setTimes (sr, 1.0, 40.0);
        triggerDb = 12.0f - 9.0f * sensitivity01; // mais sensível = dispara com salto menor
    }
    float getGainReductionDb() const { return grDb; }

    void process (float* const* data, int numCh, int n)
    {
        const float att = onePoleCoef (sr, 0.3), rel = onePoleCoef (sr, 70.0);
        for (int i = 0; i < n; ++i)
        {
            float lo = 0, hi = 0;
            std::array<float, 2> low {};
            for (int c = 0; c < std::min (numCh, 2); ++c)
            {
                low[(size_t) c] = lp.ch[(size_t) c].process (data[c][i]);
                lo = std::max (lo, std::abs (low[(size_t) c]));
                hi = std::max (hi, std::abs (data[c][i] - low[(size_t) c]));
            }
            const float fDb = gainToDb (fast.process (lo)), sDb = gainToDb (slow.process (lo)), mDb = gainToDb (mid.process (hi));
            // Pop = grave que salta muito acima da própria média e domina os médios.
            const float jump = fDb - sDb - triggerDb;
            const float dominance = fDb - mDb;
            const float target = (jump > 0 && dominance > 0) ? std::min (18.0f, jump * 1.5f + dominance * 0.5f) : 0.0f;
            grDb = target > grDb ? target + att * (grDb - target) : target + rel * (grDb - target);
            const float g = dbToGain (-grDb);
            for (int c = 0; c < std::min (numCh, 2); ++c)
                data[c][i] = (data[c][i] - low[(size_t) c]) + low[(size_t) c] * g;
        }
    }

private:
    double sr = 44100;
    StereoBiquad lp;
    EnvelopeFollower fast, slow, mid;
    float triggerDb = 7, grDb = 0;
};

// ---------------------------------------------------------------------------------------------
// Limitador de pico com ataque instantâneo e teto rígido de segurança.
class Limiter
{
public:
    void prepare (double sampleRate) { sr = sampleRate; gain = 1; }
    float getGainReductionDb() const { return -gainToDb (gain); }

    void process (float* const* data, int numCh, int n, float ceilingDb)
    {
        const float ceil = dbToGain (ceilingDb);
        const float rel = onePoleCoef (sr, 80.0);
        for (int i = 0; i < n; ++i)
        {
            float pk = 0;
            for (int c = 0; c < numCh; ++c) pk = std::max (pk, std::abs (data[c][i]));
            const float want = pk > ceil ? ceil / pk : 1.0f;
            gain = want < gain ? want : want + rel * (gain - want);
            for (int c = 0; c < numCh; ++c)
                data[c][i] = std::clamp (data[c][i] * gain, -ceil, ceil);
        }
    }

private:
    double sr = 44100;
    float gain = 1;
};
} // namespace milion::dsp
