#pragma once
#include "Pitch.h"
#include "KeyDetect.h"
#include <juce_dsp/juce_dsp.h>
#include <numeric>
#include <functional>
#include "../Text.h"

namespace milion::dsp
{
// Resultado da análise automática.
struct AnalysisResult
{
    bool valid = false;
    bool guitar = false;
    float noiseFloorDb = -80, activeRmsDb = -30, lowestHz = 100;
    float hpfHz = 80, mudHz = 250, mudGainDb = -2, nasalHz = 1000, nasalGainDb = 0;
    float sibilanceHz = 6500, dsThreshDb = -12;
    float presDeltaDb = 0, airDeltaDb = 0, warmthDeltaDb = 0;
    int key = -1, scaleIndex = -1; float keyConfidence = 0;
    bool keyConfident = false;              // só então o Analisar troca o tom da afinação
    std::vector<KeyCandidate> keyCandidates; // até 3 tons prováveis, o melhor primeiro
    bool noiseMeasured = true; // false quando o trecho não tinha pausas (piso estimado)
    PitchClassStats keyStats; int keyAnalyses = 0; // notas somadas desta e das análises anteriores
    juce::String summary;
};

// Ouve ~10 s de áudio e calcula ajustes. A captura é sem travas; a análise roda numa thread própria.
class Assistant : public juce::Thread
{
public:
    Assistant() : juce::Thread ("Milion Assistente") {}
    ~Assistant() override { stopThread (4000); }

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        buffer.assign ((size_t) (seconds * sr), 0.f);
        writePos.store (0); capturing.store (false);
    }

    // inputEqDb: curva (dB por Hz) que o plugin já aplica depois do ponto em que o assistente ouve
    // (correção do microfone/violão). A análise conta com ela para não corrigir duas vezes.
    using EqCurve = std::function<double (double)>;
    void start (bool guitarMode, EqCurve inputEqDb = {})
    {
        if (isThreadRunning()) return;
        guitar = guitarMode;
        preEq = std::move (inputEqDb);
        resultReady.store (false);
        writePos.store (0);
        capturing.store (true);
    }

    bool isCapturing() const { return capturing.load(); }
    float progress() const { return buffer.empty() ? 0.f : (float) writePos.load() / (float) buffer.size(); }
    bool isAnalysing() const { return isThreadRunning(); }

    // Chamado no áudio: acumula amostras com atividade.
    void push (const float* mono, int n)
    {
        if (! capturing.load (std::memory_order_relaxed)) return;
        int w = writePos.load (std::memory_order_relaxed);
        const int cap = (int) buffer.size();
        for (int i = 0; i < n && w < cap; ++i) buffer[(size_t) w++] = mono[i];
        writePos.store (w, std::memory_order_relaxed);
        if (w >= cap) { capturing.store (false); bufferFull.store (true); }
    }

    // Chamado na thread de mensagens (timer do editor): inicia a análise quando a captura termina.
    void poll()
    {
        if (bufferFull.exchange (false)) startThread();
    }

    bool takeResult (AnalysisResult& out)
    {
        if (! resultReady.exchange (false)) return false;
        out = result;
        return true;
    }

    void run() override
    {
        if (resetKey.exchange (false)) { keyHistory = {}; keyCount.store (0); }
        result = analyse (buffer, sr, guitar, &keyHistory, keyCount.load(), preEq);
        if (result.keyAnalyses > keyCount.load()) { keyHistory = result.keyStats; keyCount.store (result.keyAnalyses); }
        resultReady.store (true);
    }

    // O tom soma as notas de todas as análises (voz e violão da mesma música) até recomeçar.
    int keyHistoryCount() const { return keyCount.load(); }
    void resetKeyHistory() { resetKey.store (true); keyCount.store (0); }

    static AnalysisResult analyse (const std::vector<float>& x, double sr, bool guitarMode,
                                   const PitchClassStats* keyHistoryIn = nullptr, int keyHistoryAnalyses = 0,
                                   const EqCurve& inputEqDb = {})
    {
        AnalysisResult res; res.guitar = guitarMode;
        const int frame = 2048, hopF = 1024;
        const int nFrames = ((int) x.size() - frame) / hopF;
        if (nFrames < 20) return res;

        std::vector<float> rmsDb ((size_t) nFrames);
        for (int f = 0; f < nFrames; ++f)
        {
            double e = 0;
            for (int i = 0; i < frame; ++i) { const double v = x[(size_t) (f * hopF + i)]; e += v * v; }
            rmsDb[(size_t) f] = (float) (10.0 * std::log10 (e / frame + 1e-12));
        }
        auto sorted = rmsDb; std::sort (sorted.begin(), sorted.end());
        const float quietDb = sorted[(size_t) (nFrames / 10)];      // trechos mais baixos
        const float loudDb = sorted[(size_t) (nFrames * 9 / 10)];   // trechos mais altos
        // Material contínuo (base em loop, violão sem pausas) não tem silêncio: os trechos mais
        // baixos ainda são música. Aí o "piso" medido não é ruído e não serve de régua. Só
        // confiamos nele quando há pelo menos 15 dB entre os trechos baixos e os altos.
        const bool hasSilence = loudDb - quietDb >= 15.0f;
        res.noiseMeasured = hasSilence;
        res.noiseFloorDb = hasSilence ? quietDb : std::min (quietDb, loudDb - 45.0f);
        // Ativo: acima do ruído (quando há silêncio) ou perto dos trechos altos (quando não há),
        // nunca abaixo de -55 dB, para chiado sozinho não virar "sinal".
        const float activeThr = std::max (std::min (quietDb + 15.0f, loudDb - 20.0f), -55.0f);
        std::vector<int> active;
        double sumE = 0;
        for (int f = 0; f < nFrames; ++f)
            if (rmsDb[(size_t) f] > activeThr) { active.push_back (f); sumE += std::pow (10.0, rmsDb[(size_t) f] / 10.0); }
        if (active.size() < 10) { res.summary = "Pouco sinal para analisar: toque ou cante durante a análise."_u; return res; }
        res.activeRmsDb = (float) (10.0 * std::log10 (sumE / (double) active.size()));

        // ---- Espectro médio dos quadros ativos (FFT 4096) e dos quadros sibilantes.
        const int order = 12, N = 1 << order, nb = N / 2 + 1;
        juce::dsp::FFT fft (order);
        std::vector<float> win ((size_t) N), buf ((size_t) (2 * N));
        for (int i = 0; i < N; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPi * i / N));
        std::vector<double> avg ((size_t) nb, 0.0), sib ((size_t) nb, 0.0);
        std::vector<std::pair<float, int>> centroids;
        std::vector<std::vector<float>> specs;
        for (int f : active)
        {
            const int start = f * hopF + frame / 2 - N / 2;
            if (start < 0 || start + N > (int) x.size()) continue;
            for (int i = 0; i < N; ++i) buf[(size_t) i] = x[(size_t) (start + i)] * win[(size_t) i];
            std::fill (buf.begin() + N, buf.end(), 0.f);
            fft.performRealOnlyForwardTransform (buf.data(), true);
            std::vector<float> p ((size_t) nb);
            double num = 0, den = 0;
            for (int b = 0; b < nb; ++b)
            {
                p[(size_t) b] = buf[(size_t) (2 * b)] * buf[(size_t) (2 * b)] + buf[(size_t) (2 * b + 1)] * buf[(size_t) (2 * b + 1)];
                avg[(size_t) b] += p[(size_t) b];
                num += (double) b * p[(size_t) b]; den += p[(size_t) b];
            }
            centroids.push_back ({ (float) (num / std::max (den, 1e-12)), (int) specs.size() });
            specs.push_back (std::move (p));
        }
        if (specs.empty()) return res;
        std::sort (centroids.begin(), centroids.end(), [] (auto& a, auto& b) { return a.first > b.first; });
        const size_t nSib = std::max<size_t> (1, centroids.size() / 10);
        for (size_t i = 0; i < nSib; ++i)
            for (int b = 0; b < nb; ++b) sib[(size_t) b] += specs[(size_t) centroids[i].second][(size_t) b];

        const double binHz = sr / N;
        auto bandDb = [&] (const std::vector<double>& s, double lo, double hi)
        {
            double e = 0; int c = 0;
            for (int b = std::max (1, (int) (lo / binHz)); b <= std::min (nb - 1, (int) (hi / binHz)); ++b) { e += s[(size_t) b]; ++c; }
            return 10.0 * std::log10 (e / std::max (1, c) + 1e-20);
        };

        // Bandas de 1/6 de oitava, 50 Hz a 16 kHz, e reta de referência ajustada em 150 Hz-8 kHz.
        std::vector<double> fc, lv;
        for (double f = 50; f < std::min (16000.0, sr * 0.45); f *= std::pow (2.0, 1.0 / 6.0))
        {
            fc.push_back (f);
            // O que o EQ da tela vai corrigir é o som já com a correção do microfone aplicada.
            lv.push_back (bandDb (avg, f / std::pow (2.0, 1.0 / 12.0), f * std::pow (2.0, 1.0 / 12.0)) + (inputEqDb ? inputEqDb (f) : 0.0));
        }
        double sx = 0, sy = 0, sxx = 0, sxy = 0; int cnt = 0;
        for (size_t i = 0; i < fc.size(); ++i)
            if (fc[i] >= 150 && fc[i] <= 8000)
            { const double lx = std::log2 (fc[i]); sx += lx; sy += lv[i]; sxx += lx * lx; sxy += lx * lv[i]; ++cnt; }
        const double slope = (cnt * sxy - sx * sy) / std::max (1e-9, cnt * sxx - sx * sx);
        const double icpt = (sy - slope * sx) / std::max (1, cnt);
        auto residual = [&] (size_t i) { return lv[i] - (icpt + slope * std::log2 (fc[i])); };
        auto peakIn = [&] (double lo, double hi, double& atHz)
        {
            double best = -1e9; atHz = std::sqrt (lo * hi);
            for (size_t i = 0; i < fc.size(); ++i)
                if (fc[i] >= lo && fc[i] <= hi && residual (i) > best) { best = residual (i); atHz = fc[i]; }
            return best;
        };
        auto meanIn = [&] (double lo, double hi)
        {
            double s = 0; int c = 0;
            for (size_t i = 0; i < fc.size(); ++i) if (fc[i] >= lo && fc[i] <= hi) { s += residual (i); ++c; }
            return c ? s / c : 0.0;
        };

        double at = 0;
        if (guitarMode)
        {
            const double boom = peakIn (80, 260, at);
            res.mudHz = (float) at; res.mudGainDb = boom > 1.5 ? (float) -std::clamp (boom * 0.8, 1.0, 7.0) : -1.0f;
        }
        else
        {
            const double mud = peakIn (150, 500, at);
            res.mudHz = (float) at; res.mudGainDb = mud > 1.5 ? (float) -std::clamp (mud * 0.8, 1.0, 7.0) : -1.0f;
        }
        const double nasal = peakIn (700, 1800, at);
        res.nasalHz = (float) at; res.nasalGainDb = nasal > 2.0 ? (float) -std::clamp (nasal * 0.5, 1.0, 4.0) : 0.0f;
        res.presDeltaDb = (float) std::clamp (-meanIn (2000, 5000) * 0.6, -3.0, 4.0);
        res.airDeltaDb = (float) std::clamp (-meanIn (8000, 13000) * 0.5, -3.0, 4.0);
        res.warmthDeltaDb = (float) std::clamp (-meanIn (150, 300) * 0.3, -2.0, 2.0);

        // Sibilância: pico em 4-10 kHz nos quadros mais brilhantes.
        double bestS = -1e9;
        for (double f = 4000; f <= std::min (10000.0, sr * 0.45); f *= std::pow (2.0, 1.0 / 12.0))
        {
            const double v = bandDb (sib, f / 1.06, f * 1.06);
            if (v > bestS) { bestS = v; res.sibilanceHz = (float) f; }
        }
        const double sibRel = bandDb (sib, res.sibilanceHz / 1.26, res.sibilanceHz * 1.26) - bandDb (sib, 60, 16000);
        res.dsThreshDb = (float) std::clamp (sibRel - 6.0, -30.0, 0.0);

        // ---- Altura: nota mais grave e tom (ver KeyDetect.h).
        YinDetector yin; yin.prepare (sr);
        const int dec = yin.decimation(), w = yin.decimatedWindow();
        std::vector<float> d ((size_t) w), midis, frameMidis;
        std::vector<int> pitchFrames;
        juce::ignoreUnused (dec);
        for (int f : active)
        {
            const int start = f * hopF;
            if (start + w * dec >= (int) x.size()) continue;
            for (int i = 0; i < w; ++i) // decimação simples por média
            {
                float s = 0;
                for (int k = 0; k < dec; ++k) s += x[(size_t) (start + i * dec + k)];
                d[(size_t) i] = s / (float) dec;
            }
            const auto r = yin.analyse (d.data(), 0.12f);
            if (r.voiced && r.confidence > 0.8f && r.hz > 60 && r.hz < 1100)
            {
                const float m = hzToMidi (r.hz);
                midis.push_back (m);
                pitchFrames.push_back (f);
                frameMidis.push_back (m);
            }
        }
        if (midis.size() > 10)
        {
            std::sort (midis.begin(), midis.end());
            res.lowestHz = midiToHz (midis[midis.size() / 20]);
        }
        if (guitarMode) res.hpfHz = 60.0f;
        else res.hpfHz = std::clamp (res.lowestHz * 0.75f, 60.0f, 140.0f);

        {
            // Voz: notas da melodia. Violão: cromagrama dos acordes.
            const auto now = guitarMode ? KeyDetector::collectChroma (specs, binHz, hopF / sr)
                                        : KeyDetector::collect (pitchFrames, frameMidis, hopF / sr);
            res.keyStats = now;
            res.keyAnalyses = keyHistoryAnalyses + (now.total() >= 0.5 ? 1 : 0);
            if (keyHistoryIn != nullptr && keyHistoryAnalyses > 0) res.keyStats += *keyHistoryIn;
            const auto ke = KeyDetector::estimate (res.keyStats);
            if (ke.valid)
            {
                res.key = ke.key; res.scaleIndex = ke.scaleIndex;
                res.keyConfidence = ke.confidence; res.keyConfident = ke.confident;
                res.keyCandidates = ke.candidates;
            }
        }

        // ---- Resumo legível.
        static const juce::String nn[12] = { "Dó"_u, "Dó#"_u, "Ré"_u, "Ré#"_u, "Mi", "Fá"_u, "Fá#"_u, "Sol", "Sol#", "Lá"_u, "Lá#"_u, "Si" };
        juce::String s;
        auto keyName = [&] (int k, int sc) { return nn[k] + (sc == 1 ? " maior" : " menor"); };
        const juce::String summed = res.keyAnalyses > 1 ? ", somando " + juce::String (res.keyAnalyses) + juce::String (" análises"_u) : juce::String();
        if (guitarMode && res.key >= 0)
            s << (res.keyConfident ? "Tom do violão: "_u : "Tom do violão incerto: "_u) << keyName (res.key, res.scaleIndex)
              << " (vale para a voz" << summed << ")  |  "_u;
        else if (res.key >= 0 && res.keyConfident)
            s << "Tom: " << keyName (res.key, res.scaleIndex) << (summed.isEmpty() ? juce::String() : " (" + summed.substring (2) + ")") << "  |  ";
        else if (res.key >= 0)
        {
            s << "Tom incerto (parece " << keyName (res.key, res.scaleIndex);
            if (res.keyCandidates.size() > 1)
                s << " ou " << keyName (res.keyCandidates[1].key, res.keyCandidates[1].scaleIndex);
            s << "; mantive o seu, escolha em Tom)  |  "_u;
        }
        if (! guitarMode && midis.size() > 10)
        {
            const int ln = (int) std::lround (hzToMidi (res.lowestHz));
            s << "Nota mais grave: " << nn[(ln % 12 + 12) % 12] << (ln / 12 - 1) << "  |  ";
        }
        if (res.noiseMeasured) s << "Ruído: "_u << juce::String (juce::roundToInt (res.noiseFloorDb)) << " dB  |  ";
        else s << "Ruído: sem pausas para medir  |  "_u;
        s << (guitarMode ? "Boom: " : "Abafado: ") << juce::String (juce::roundToInt (res.mudHz)) << " Hz  |  ";
        s << "Sibilância: "_u << juce::String (res.sibilanceHz / 1000.0f, 1) << " kHz";
        res.summary = s;
        res.valid = true;
        return res;
    }

private:
    static constexpr double seconds = 10.0;
    double sr = 44100;
    bool guitar = false;
    EqCurve preEq;
    std::vector<float> buffer;
    std::atomic<int> writePos { 0 };
    std::atomic<bool> capturing { false }, resultReady { false }, bufferFull { false };
    AnalysisResult result;
    PitchClassStats keyHistory;         // só a thread de análise mexe
    std::atomic<int> keyCount { 0 };
    std::atomic<bool> resetKey { false };
};
} // namespace milion::dsp
