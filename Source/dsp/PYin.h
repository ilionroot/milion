#pragma once
#include "Pitch.h"
#include <vector>
#include <cmath>
#include <algorithm>

namespace milion::dsp
{
// pYIN (YIN probabilístico) para a edição manual, fora do tempo real.
// 1) Em cada quadro, o YIN é rodado com uma distribuição de limiares (beta, média 0,1): cada vale da
//    diferença normalizada vira um candidato com uma probabilidade, em vez de um único palpite.
// 2) Um HMM (estados = altura em passos de 20 cents, com voz ou sem voz) escolhe pelo Viterbi o
//    caminho mais provável: saltos de oitava de um quadro só e buracos curtos somem, e trechos
//    soprados (onde o YIN comum desiste) continuam com nota.
// Implementação própria a partir do artigo (Mauch & Dixon, 2014).
class PYin
{
public:
    static constexpr float kMinHz = 70.f, kMaxHz = 1100.f, kBinSemis = 0.2f;
    static constexpr double kHopSec = 0.01;

    // x: áudio mono em sampleRate; t0: tempo (s) da primeira amostra. Devolve um quadro a cada 10 ms,
    // com a altura em MIDI (-1 = sem voz), o tempo do centro da janela e o RMS.
    static std::vector<CaptureFrame> analyse (const float* x, int n, double sampleRate, double t0)
    {
        std::vector<CaptureFrame> out;
        if (n <= 0 || sampleRate <= 0) return out;

        // Decimação para ~16 kHz (passa-baixa antes) para o custo caber na thread de mensagens.
        const int decim = std::max (1, (int) std::lround (sampleRate / 16000.0));
        const double dsr = sampleRate / decim;
        std::vector<float> d;
        d.reserve ((size_t) (n / decim + 1));
        {
            Biquad a, b;
            const auto lp = BiquadCoeffs::lowPass (sampleRate, std::min (dsr * 0.45, 7000.0), 0.707);
            a.set (lp); b.set (lp);
            for (int i = 0; i < n; ++i)
            {
                const float y = b.process (a.process (x[i]));
                if (i % decim == 0) d.push_back (y);
            }
        }

        const int tauMin = std::max (2, (int) std::floor (dsr / kMaxHz));
        const int tauMax = (int) std::ceil (dsr / kMinHz);
        const int integ = std::max (256, tauMax);
        const int win = integ + tauMax + 2;
        const int hop = std::max (1, (int) std::lround (kHopSec * dsr));
        if ((int) d.size() < win) return out;

        const int nBins = (int) std::floor ((hzToMidi (kMaxHz) - hzToMidi (kMinHz)) / kBinSemis) + 1;
        const float midiLo = hzToMidi (kMinHz);
        const auto thresholds = thresholdPrior();

        struct Obs { std::vector<std::pair<int, float>> cand; float voicedP = 0; std::vector<float> midiAt; };
        std::vector<Obs> obs;
        std::vector<float> diff ((size_t) tauMax + 2), cmnd ((size_t) tauMax + 2);

        for (int start = 0; start + win <= (int) d.size(); start += hop)
        {
            const float* w = d.data() + start;
            CaptureFrame f;
            f.time = t0 + ((double) start + win * 0.5) * decim / sampleRate;
            double e = 0;
            for (int j = 0; j < win; ++j) e += (double) w[j] * w[j];
            f.rms = (float) std::sqrt (e / win);
            f.midi = -1;
            out.push_back (f);

            Obs o;
            if (e / win > 1.0e-7) // abaixo de ~ -70 dBFS: silêncio
            {
                for (int tau = 1; tau <= tauMax; ++tau)
                {
                    float s = 0; // float: o compilador vetoriza (a soma é curta, a precisão sobra)
                    const float* wt = w + tau;
                    for (int j = 0; j < integ; ++j) { const float v = w[j] - wt[j]; s += v * v; }
                    diff[(size_t) tau] = s;
                }
                double run = 0;
                cmnd[0] = 1;
                for (int tau = 1; tau <= tauMax; ++tau)
                {
                    run += diff[(size_t) tau];
                    cmnd[(size_t) tau] = run > 0 ? (float) (diff[(size_t) tau] * tau / run) : 1.f;
                }
                // Vales (mínimos locais) em ordem de período.
                std::vector<int> troughs;
                for (int tau = tauMin; tau < tauMax; ++tau)
                    if (cmnd[(size_t) tau] < cmnd[(size_t) tau - 1] && cmnd[(size_t) tau] <= cmnd[(size_t) tau + 1]) troughs.push_back (tau);
                if (! troughs.empty())
                {
                    std::vector<float> prob (troughs.size(), 0.f);
                    int globalMin = 0;
                    for (size_t k = 1; k < troughs.size(); ++k)
                        if (cmnd[(size_t) troughs[k]] < cmnd[(size_t) troughs[(size_t) globalMin]]) globalMin = (int) k;
                    for (auto& [thr, pw] : thresholds)
                    {
                        int pick = -1;
                        for (size_t k = 0; k < troughs.size(); ++k)
                            if (cmnd[(size_t) troughs[k]] < thr) { pick = (int) k; break; }
                        if (pick >= 0) prob[(size_t) pick] += pw;
                        else prob[(size_t) globalMin] += pw * 0.01f; // nenhum abaixo: chance pequena no menor vale
                    }
                    for (size_t k = 0; k < troughs.size(); ++k)
                    {
                        if (prob[k] < 1e-4f) continue;
                        const int tau = troughs[k];
                        float t = (float) tau;
                        const float a = cmnd[(size_t) tau - 1], b = cmnd[(size_t) tau], c = cmnd[(size_t) tau + 1];
                        const float den = a - 2 * b + c;
                        if (std::abs (den) > 1e-9f) t += std::clamp (0.5f * (a - c) / den, -1.f, 1.f);
                        const float m = hzToMidi ((float) (dsr / t));
                        const int bin = (int) std::lround ((m - midiLo) / kBinSemis);
                        if (bin < 0 || bin >= nBins) continue;
                        o.cand.push_back ({ bin, prob[k] });
                        o.midiAt.push_back (m);
                        o.voicedP += prob[k];
                    }
                }
            }
            obs.push_back (std::move (o));
        }

        // ---- Viterbi. Estados 0..nBins-1 = com voz; nBins..2*nBins-1 = sem voz (guardam a altura).
        const int S = 2 * nBins, T = (int) obs.size();
        constexpr int maxJump = 25;                       // 5 semitons por quadro
        constexpr float pStay = 0.99f, pVoicedObs = 0.5f;
        std::vector<float> trans ((size_t) maxJump + 1);
        {
            float sum = 0;
            for (int j = -maxJump; j <= maxJump; ++j) sum += (float) (maxJump + 1 - std::abs (j));
            for (int j = 0; j <= maxJump; ++j) trans[(size_t) j] = std::log ((float) (maxJump + 1 - j) / sum);
        }
        const float lStay = std::log (pStay), lSwitch = std::log (1.0f - pStay);
        std::vector<float> score ((size_t) S), next ((size_t) S), emit ((size_t) S);
        std::vector<int> back ((size_t) S * (size_t) T);
        std::vector<float> toV ((size_t) nBins), toU ((size_t) nBins);
        std::vector<int> argV ((size_t) nBins), argU ((size_t) nBins);
        auto emission = [&] (const Obs& o)
        {
            const float unv = std::max (1e-6f, (1.0f - std::min (1.0f, o.voicedP)) / (float) nBins);
            std::fill (emit.begin(), emit.begin() + nBins, std::log (1e-6f / (float) nBins));
            std::vector<float> pv ((size_t) nBins, 0.f);
            for (auto& [b, p] : o.cand) pv[(size_t) b] += p;
            for (int b = 0; b < nBins; ++b)
            {
                if (pv[(size_t) b] > 0) emit[(size_t) b] = std::log (pVoicedObs * pv[(size_t) b] + 1e-6f / (float) nBins);
                emit[(size_t) (nBins + b)] = std::log (unv);
            }
        };
        emission (obs[0]);
        for (int s = 0; s < S; ++s) score[(size_t) s] = emit[(size_t) s] - std::log ((float) S);
        for (int t = 1; t < T; ++t)
        {
            emission (obs[(size_t) t]);
            int* bk = back.data() + (size_t) t * (size_t) S;
            // Melhor origem de cada altura j para um destino com voz e para um sem voz.
            for (int j = 0; j < nBins; ++j)
            {
                const float v = score[(size_t) j], u = score[(size_t) (nBins + j)];
                const bool vv = v + lStay >= u + lSwitch, uu = u + lStay >= v + lSwitch;
                toV[(size_t) j] = vv ? v + lStay : u + lSwitch;   argV[(size_t) j] = vv ? j : nBins + j;
                toU[(size_t) j] = uu ? u + lStay : v + lSwitch;   argU[(size_t) j] = uu ? nBins + j : j;
            }
            for (int b = 0; b < nBins; ++b)
            {
                float bestV = -1e30f, bestU = -1e30f; int aV = 0, aU = 0;
                for (int j = std::max (0, b - maxJump); j <= std::min (nBins - 1, b + maxJump); ++j)
                {
                    const float tr = trans[(size_t) std::abs (j - b)];
                    if (toV[(size_t) j] + tr > bestV) { bestV = toV[(size_t) j] + tr; aV = argV[(size_t) j]; }
                    if (toU[(size_t) j] + tr > bestU) { bestU = toU[(size_t) j] + tr; aU = argU[(size_t) j]; }
                }
                next[(size_t) b] = bestV + emit[(size_t) b];                  bk[b] = aV;
                next[(size_t) (nBins + b)] = bestU + emit[(size_t) (nBins + b)]; bk[nBins + b] = aU;
            }
            const float mx = *std::max_element (next.begin(), next.end());
            for (int s = 0; s < S; ++s) score[(size_t) s] = next[(size_t) s] - mx; // evita estourar
        }
        int s = (int) (std::max_element (score.begin(), score.end()) - score.begin());
        for (int t = T - 1; t >= 0; --t)
        {
            if (s < nBins)
            {
                // Altura exata do candidato mais perto do passo escolhido (o passo só guia o caminho).
                const auto& o = obs[(size_t) t];
                float m = midiLo + (float) s * kBinSemis, bestD = 1e9f;
                for (size_t k = 0; k < o.cand.size(); ++k)
                {
                    const float dd = std::abs ((float) (o.cand[k].first - s));
                    if (dd <= 2 && dd < bestD) { bestD = dd; m = o.midiAt[k]; }
                }
                out[(size_t) t].midi = m;
            }
            if (t > 0) s = back[(size_t) t * (size_t) S + (size_t) s];
        }
        return out;
    }

private:
    // Limiares 0,01..1 com pesos de uma beta(2, 18) (média 0,1), como no artigo.
    static std::vector<std::pair<float, float>> thresholdPrior()
    {
        std::vector<std::pair<float, float>> t;
        float sum = 0;
        for (int i = 1; i <= 100; ++i)
        {
            const float x = (float) i / 100.f;
            const float w = x * std::pow (1.0f - x, 17.0f);
            t.push_back ({ x, w });
            sum += w;
        }
        for (auto& p : t) p.second /= sum;
        return t;
    }
};
} // namespace milion::dsp
