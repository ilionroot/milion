#pragma once
#include "Biquad.h"
#include <atomic>
#include <vector>

namespace milion::dsp
{
// ---------------------------------------------------------------------------------------------
// Compressor com três estilos e compensação de ganho que aprende a redução média.
class Compressor
{
public:
    enum Style { Clean = 0, Opto = 1, Vintage = 2, Fet = 3, Bus = 4, Limit = 5 };
    static constexpr float kAutoMakeupShare = 0.75f, kMaxAutoMakeupDb = 9.0f;

    struct Settings
    {
        float threshDb = -20, ratio = 4, attackMs = 10, releaseMs = 80, kneeDb = 6, makeupDb = 0;
        float detectorHpHz = 0; // filtro de graves no detector (0 = desligado): graves e "p" não comandam a compressão
        bool autoRelease = true, autoMakeup = true;
        int style = Opto;
    };

    void prepare (double sampleRate) { sr = sampleRate; scHz = -1; reset(); }
    void reset()
    {
        grDb = 0; sustain = 0; avgGr = 0; rms = 0; lastOut = 0;
        for (auto& f : scHp) f.reset();
        prevY.fill (0); prevF.fill (0);
    }
    void set (const Settings& s)
    {
        st = s;
        if (s.detectorHpHz != scHz)
        {
            scHz = s.detectorHpHz;
            for (auto& f : scHp) f.set (scHz > 0 ? BiquadCoeffs::highPass (sr, scHz, 0.707) : BiquadCoeffs::identity());
        }
    }

    // Saturação suave tanh(k*y)/k com antialiasing por antiderivada (ADAA de 1ª ordem): a média
    // da curva entre duas amostras, que tira o aliasing que a tanh direta cria em vozes fortes.
    static float saturateAdaa (float y, float& py, float& pF, float k)
    {
        const float F = logCosh (k * y) / (k * k);
        const float dy = y - py;
        const float out = std::abs (dy) > 1.0e-5f ? (F - pF) / dy : std::tanh (k * 0.5f * (y + py)) / k;
        py = y; pF = F;
        return out;
    }
    static float logCosh (float x)
    {
        const float a = std::abs (x);
        return a + std::log1p (std::exp (-2.0f * a)) - 0.69314718f;
    }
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
            for (int c = 0; c < std::min (numCh, 2); ++c)
                in = std::max (in, std::abs (scHz > 0 ? scHp[(size_t) c].process (data[c][i]) : data[c][i]));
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

            // Automática conservadora: devolve 3/4 da redução média (até 9 dB). Ela vale também nos
            // ataques, antes de o compressor agir, e devolver tudo empurrava esses picos para a Proteção.
            currentMakeup = st.autoMakeup ? std::min (kMaxAutoMakeupDb, avgGr * kAutoMakeupShare) + st.makeupDb : st.makeupDb;
            const float g = dbToGain (currentMakeup - grDb);

            float outPeak = 0;
            for (int c = 0; c < numCh; ++c)
            {
                float y = data[c][i] * g;
                const size_t cc = (size_t) std::min (c, 1);
                if (st.style == Vintage) y = saturateAdaa (y, prevY[cc], prevF[cc], 1.2f);  // leve cor de válvula
                else if (st.style == Fet) y = saturateAdaa (y, prevY[cc], prevF[cc], 1.6f); // cor ímpar, mais agressiva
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
    float detectorDb = -100, grDb = 0, sustain = 0, avgGr = 0, rms = 0, lastOut = 0, currentMakeup = 0, scHz = -1;
    std::array<Biquad, 2> scHp;
    std::array<float, 2> prevY {}, prevF {};
};

// ---------------------------------------------------------------------------------------------
// De-esser com limiar relativo ao nível geral da voz (adapta-se ao volume), em dois modos: só os
// agudos (banda dividida) ou a voz inteira (banda inteira, mais natural em voz solo). No modo normal
// ele antecipa 5 ms: o detector ouve o som 5 ms antes de a redução ser aplicada, então o começo do
// "s" já sai reduzido. A antecipação vira latência fixa (o processador alinha o resto).
class DeEsser
{
public:
    static constexpr double kLookaheadMs = 5.0;
    enum Mode { HighsOnly = 0, Wideband = 1 };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        ahead = std::max (1, (int) std::lround (kLookaheadMs * 0.001 * sr));
        int size = 1;
        while (size < ahead + 2) size <<= 1;
        mask = size - 1;
        for (auto& r : ring) r.assign ((size_t) size, 0.f);
        reset();
    }
    void reset()
    {
        split.reset(); for (auto& d : detect) d.reset(); sib.reset(); full.reset(); grDb = 0;
        for (auto& r : ring) std::fill (r.begin(), r.end(), 0.f);
        pos = 0;
    }

    // Liga/desliga a antecipação (desligada na baixa latência). Não aloca.
    void setLookahead (bool on) { if (on != lookahead) { lookahead = on; reset(); } }
    int lookaheadLatency() const { return ahead; }
    int latencySamples() const { return lookahead ? ahead : 0; }

    void set (float freq, float threshDb, float rangeDb, bool listenOnly, int mode = HighsOnly)
    {
        thresh = threshDb; range = rangeDb; listen = listenOnly; wide = mode == Wideband;
        split.set (BiquadCoeffs::highPass (sr, freq * 0.7, 0.707));
        for (auto& d : detect) d.set (BiquadCoeffs::bandPass (sr, freq, 1.4));
        sib.setTimes (sr, 0.5, 60.0);
        full.setTimes (sr, 5.0, 150.0);
    }

    float getGainReductionDb() const { return grDb; }

    // enabled = false: passa o som sem mudança, só com o mesmo atraso (latência fixa).
    void process (float* const* data, int numCh, int n, bool enabled = true)
    {
        numCh = std::min (numCh, 2);
        // Com antecipação o ataque pode ser mais suave: a redução chega inteira no começo do "s".
        const float grRel = onePoleCoef (sr, 50.0), grAtt = onePoleCoef (sr, lookahead ? 1.5 : 0.5);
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
            const float target = enabled && over > 0 ? std::min (range, over * 0.75f) : 0.0f;
            grDb = target > grDb ? target + grAtt * (grDb - target) : target + grRel * (grDb - target);
            const float g = dbToGain (-grDb);

            for (int c = 0; c < numCh; ++c)
            {
                float x = data[c][i];
                if (lookahead)
                {
                    auto& r = ring[(size_t) c];
                    r[(size_t) pos] = x;
                    x = r[(size_t) ((pos - ahead) & mask)];
                }
                const float band = split.ch[(size_t) c].process (x);
                if (! enabled) { data[c][i] = x; continue; }
                if (listen) data[c][i] = band * g; // "Ouvir": a faixa do "s" que ele está pegando
                else data[c][i] = wide ? x * g : (x - band) + band * g;
            }
            if (lookahead) pos = (pos + 1) & mask;
        }
    }

private:
    double sr = 44100;
    StereoBiquad split;
    std::array<Biquad, 2> detect;
    EnvelopeFollower sib, full;
    std::array<std::vector<float>, 2> ring;
    float thresh = -12, range = 6, grDb = 0;
    int ahead = 220, mask = 255, pos = 0;
    bool listen = false, wide = false, lookahead = true;
};

// ---------------------------------------------------------------------------------------------
// Gate/expansor que aprende o piso de ruído e se ajusta sozinho.
// Dois detectores: um ouve a entrada crua (analyse: piso para o nivelador, rider e medidores) e
// outro ouve o sinal no ponto em que o gate age (process), depois do Ganho auto e da limpeza.
// Antes os dois dividiam o mesmo piso: com o Ganho auto subindo 8-12 dB numa gravação baixa,
// o limiar adaptativo ficava abaixo do ruído e o gate não fechava.
class AdaptiveGate
{
public:
    void prepare (double sampleRate) { sr = sampleRate; reset(); }
    void reset() { raw = {}; at = {}; gain = 1; appliedLast = false; }

    void set (float threshDb, float rangeDb, bool adaptive)
    {
        userThresh = threshDb; range = rangeDb; autoMode = adaptive;
        raw.env.setTimes (sr, 1.0, 40.0);
        at.env.setTimes (sr, 1.0, 40.0);
    }

    // Piso de ruído da entrada (antes do Ganho auto).
    float getNoiseFloorDb() const { return raw.noiseFloorDb; }
    // Piso no ponto em que o gate age.
    float getGateFloorDb() const { return at.noiseFloorDb; }
    float getThresholdDb() const { return shown().effThresh; }
    float getLevelDb() const { return shown().levelDb; }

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
    bool isOpen() const { return shown().open; }

    // Atualiza só o detector da entrada (para o piso de ruído) sem aplicar ganho.
    void analyse (const float* const* data, int numCh, int n) { appliedLast = false; run (raw, const_cast<float* const*> (data), numCh, n, false); }
    void process (float* const* data, int numCh, int n) { appliedLast = true; run (at, data, numCh, n, true); }

private:
    struct Detector
    {
        EnvelopeFollower env;
        float levelDb = -100, noiseFloorDb = -70, effThresh = -60, rmsAcc = 0;
        int holdCount = 0, rmsN = 0;
        bool open = false;
    };
    const Detector& shown() const { return appliedLast ? at : raw; }

    void run (Detector& d, float* const* data, int numCh, int n, bool apply)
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
            const float lvl = gainToDb (d.env.process (x));
            blockDb = std::max (blockDb, lvl);

            d.rmsAcc += x * x;
            if (++d.rmsN >= win)
            {
                const float r = gainToDb (std::sqrt (d.rmsAcc / (float) d.rmsN));
                d.noiseFloorDb = r < d.noiseFloorDb ? r : std::min (d.noiseFloorDb + risePerWin, r);
                d.noiseFloorDb = std::clamp (d.noiseFloorDb, -100.0f, -20.0f);
                d.rmsAcc = 0; d.rmsN = 0;
            }

            d.effThresh = effectiveThresholdDb (userThresh, d.noiseFloorDb, autoMode);
            if (lvl > d.effThresh) { d.open = true; d.holdCount = holdLen; }
            else if (lvl < d.effThresh - 4.0f) { if (d.holdCount > 0) --d.holdCount; else d.open = false; }

            if (apply)
            {
                const float target = d.open ? 1.0f : dbToGain (-range);
                gain = target + (target > gain ? attC : relC) * (gain - target);
                for (int c = 0; c < numCh; ++c) data[c][i] *= gain;
            }
        }
        d.levelDb = blockDb;
    }

    double sr = 44100;
    Detector raw, at;
    float userThresh = -60, range = 12, gain = 1;
    bool autoMode = true, appliedLast = false;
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
    // Detector na última amostra (para o Aprender pop): quanto o grave saltou acima da própria
    // média e quanto ele domina os médios, em dB. Pop = os dois altos ao mesmo tempo.
    float getJumpDb() const { return lastJump; }
    float getDominanceDb() const { return lastDominance; }
    // Sensibilidade (0..1) que faz o detector disparar num salto de jumpDb.
    static float sensitivityForJump (float jumpDb) { return (12.0f - jumpDb) / 9.0f; }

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
            lastJump = fDb - sDb; lastDominance = dominance;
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
    float triggerDb = 7, grDb = 0, lastJump = 0, lastDominance = -100;
};

// ---------------------------------------------------------------------------------------------
// Proteção contra estouro: limitador "true peak" (mede os picos entre as amostras com
// sobreamostragem 8x), com antecipação curta para segurar o pico sem distorcer e um teto rígido
// de segurança no fim. Sem antecipação (baixa latência) vira o limitador de ataque instantâneo,
// que mede só as amostras e não acrescenta latência.
// Relaxamento em dois estágios, conforme o material: um pico isolado solta rápido (40 ms, sem
// "buraco" depois dele); quando a Proteção trabalha o tempo todo (trecho denso e alto), solta
// devagar (até 300 ms), para o volume não bombear.
class Limiter
{
public:
    static constexpr int kPhases = 8, kTaps = 16, kAhead = kTaps / 2; // interpolação usa 8 amostras à frente

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        window = std::max (8, (int) std::lround (sr * 0.0015)); // 1,5 ms de antecipação
        int size = 1;
        while (size < window + kTaps + 4) size <<= 1;
        mask = size - 1;
        for (auto& r : ring) r.assign ((size_t) size, 0.f);
        reqRing.assign ((size_t) window, 1.f);
        holdRing.assign ((size_t) window, 1.f);
        for (int p = 1; p < kPhases; ++p)
        {
            const double f = (double) p / kPhases;
            double sum = 0;
            for (int j = 0; j < kTaps; ++j)
            {
                const double x = f - (double) (j - (kAhead - 1)); // distância até a amostra k-(kAhead-1)+j
                const double sinc = std::abs (x) < 1e-9 ? 1.0 : std::sin (kPi * x) / (kPi * x);
                const double win = std::abs (x) < kTaps * 0.5 + 0.5 ? 0.5 * (1.0 + std::cos (kPi * x / (kTaps * 0.5 + 0.5))) : 0.0;
                coef[(size_t) p - 1][(size_t) j] = (float) (sinc * win);
                sum += sinc * win;
            }
            for (auto& c : coef[(size_t) p - 1]) c = (float) (c / sum);
        }
        reset();
    }

    void reset()
    {
        for (auto& r : ring) std::fill (r.begin(), r.end(), 0.f);
        std::fill (reqRing.begin(), reqRing.end(), 1.f);
        std::fill (holdRing.begin(), holdRing.end(), 1.f);
        holdSum = (double) window; pos = 0; reqPos = 0; prevTp = 0; held = 1; gain = 1;
        inPeak = outPeak = 0; busy = 0;
    }

    // Liga/desliga a antecipação (desligada na baixa latência). Não aloca.
    void setLookahead (bool on) { if (on != lookahead) { lookahead = on; reset(); } }
    bool hasLookahead() const { return lookahead; }
    // Latência quando a antecipação está ligada (o modo normal sempre conta com ela).
    int lookaheadLatency() const { return kAhead + window - 1; }
    int latencySamples() const { return lookahead ? lookaheadLatency() : 0; }

    float getGainReductionDb() const { return -gainToDb (gain); }
    // Maior pico (true peak na antecipação) que chegou / saiu desde a última leitura.
    float takeInputPeak() { const float p = inPeak; inPeak = 0; return p; }
    float takeOutputPeak() { const float p = outPeak; outPeak = 0; return p; }

    // Desligado (enabled = false), o som passa sem mudança, só com o mesmo atraso.
    void process (float* const* data, int numCh, int n, float ceilingDb, bool enabled = true)
    {
        numCh = std::min (numCh, 2);
        const float ceil = dbToGain (ceilingDb);
        const float relFast = onePoleCoef (sr, kReleaseFastMs), relSlow = onePoleCoef (sr, kReleaseSlowMs);
        const float busyC = onePoleCoef (sr, 400.0);
        auto release = [&] (bool working)
        {
            busy = (working ? 1.0f : 0.0f) + busyC * (busy - (working ? 1.0f : 0.0f));
            return relFast + (relSlow - relFast) * std::min (1.0f, busy * 1.5f);
        };
        if (! lookahead)
        {
            for (int i = 0; i < n; ++i)
            {
                float pk = 0;
                for (int c = 0; c < numCh; ++c) pk = std::max (pk, std::abs (data[c][i]));
                inPeak = std::max (inPeak, pk);
                if (! enabled) { gain = 1; outPeak = std::max (outPeak, pk); continue; }
                const float want = pk > ceil ? ceil / pk : 1.0f;
                const float rel = release (want < 1.0f);
                gain = want < gain ? want : want + rel * (gain - want);
                for (int c = 0; c < numCh; ++c)
                {
                    data[c][i] = std::clamp (data[c][i] * gain, -ceil, ceil);
                    outPeak = std::max (outPeak, std::abs (data[c][i]));
                }
            }
            return;
        }

        const int delay = lookaheadLatency();
        const float invW = 1.0f / (float) window;
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < numCh; ++c) ring[(size_t) c][(size_t) pos] = data[c][i];
            // Pico verdadeiro do trecho entre k e k+1 (k = kAhead amostras atrás).
            float tp = 0;
            for (int c = 0; c < numCh; ++c)
            {
                const auto& r = ring[(size_t) c];
                float x[kTaps];
                for (int j = 0; j < kTaps; ++j) x[j] = r[(size_t) ((pos - (kTaps - 1) + j) & mask)];
                tp = std::max (tp, std::abs (x[kAhead - 1]));
                for (const auto& h : coef)
                {
                    float s = 0;
                    for (int j = 0; j < kTaps; ++j) s += h[(size_t) j] * x[j];
                    tp = std::max (tp, std::abs (s));
                }
            }
            inPeak = std::max (inPeak, tp);
            const float worst = std::max (tp, prevTp);
            prevTp = tp;
            // Margem de 0,15 dB: quando o ganho se mexe rápido o sinal resultante ganha um pouco de pico
            // entre as amostras, e a margem cobre isso (o teto vale para a saída real, não só para a medida).
            const float target = ceil * kMargin;
            const float req = enabled && worst > target ? target / worst : 1.0f;

            // Mínimo da janela -> relaxamento (só sobe devagar) -> média da janela: a curva de
            // ganho desce suave e chega ao valor necessário exatamente quando o pico sai.
            reqRing[(size_t) reqPos] = req;
            float m = 1.0f;
            for (float v : reqRing) m = std::min (m, v);
            const float rel = release (req < 1.0f);
            held = m < held ? m : m + rel * (held - m);
            holdSum += (double) held - (double) holdRing[(size_t) reqPos];
            holdRing[(size_t) reqPos] = held;
            if (++reqPos == window) { reqPos = 0; holdSum = 0; for (float v : holdRing) holdSum += v; }
            gain = enabled ? std::min (1.0f, (float) holdSum * invW) : 1.0f;

            for (int c = 0; c < numCh; ++c)
            {
                float y = ring[(size_t) c][(size_t) ((pos - delay) & mask)] * gain;
                if (enabled) y = std::clamp (y, -ceil, ceil);
                data[c][i] = y;
                outPeak = std::max (outPeak, std::abs (y));
            }
            pos = (pos + 1) & mask;
        }
    }

    // Pico verdadeiro (sobreamostragem 16x) de um sinal, medido nas amostras [from, to): usado pelos
    // testes. A interpolação usa o sinal todo, então as bordas do trecho não distorcem a medida.
    static float truePeak (const float* x, int n, int from = 0, int to = -1, int oversample = 16)
    {
        if (to < 0) to = n;
        constexpr int half = 32;
        float pk = 0;
        for (int i = std::max (0, from); i < std::min (n, to); ++i)
        {
            pk = std::max (pk, std::abs (x[i]));
            for (int p = 1; p < oversample; ++p)
            {
                const double f = (double) p / oversample;
                double s = 0;
                for (int d = -half + 1; d <= half; ++d)
                {
                    const int k = i + d;
                    if (k < 0 || k >= n) continue;
                    const double t = f - d;
                    const double u = t / (half + 0.5); // janela de Blackman
                    const double win = 0.42 + 0.5 * std::cos (kPi * u) + 0.08 * std::cos (2.0 * kPi * u);
                    s += x[k] * std::sin (kPi * t) / (kPi * t) * win;
                }
                pk = std::max (pk, (float) std::abs (s));
            }
        }
        return pk;
    }

private:
    static constexpr double kPi = 3.14159265358979323846;
    static constexpr float kMargin = 0.98288f; // -0,15 dB
public:
    static constexpr double kReleaseFastMs = 40.0, kReleaseSlowMs = 300.0;
private:
    double sr = 44100;
    int window = 66, mask = 127, pos = 0, reqPos = 0;
    bool lookahead = true;
    std::array<std::vector<float>, 2> ring;
    std::vector<float> reqRing, holdRing;
    std::array<std::array<float, kTaps>, kPhases - 1> coef {};
    double holdSum = 0;
    float prevTp = 0, held = 1, gain = 1, inPeak = 0, outPeak = 0, busy = 0;
};
} // namespace milion::dsp
