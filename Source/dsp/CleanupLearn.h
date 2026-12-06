#pragma once
#include "Dynamics.h"
#include "Effects.h"
#include "Pitch.h"
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include "../Text.h"

namespace milion::dsp
{
// Aprender da Limpeza: ouve um trecho escolhido pelo usuário (com a DAW tocando) e acerta só o
// problema pedido. Assim dá para aprender o pop num trecho que tem pop, o zumbido num trecho que
// tem zumbido etc., em vez de tudo de uma vez num trecho só.
enum class CleanupProblem { All = 0, Pop, Hum, Rumble };

struct CleanupLearnResult
{
    CleanupProblem problem = CleanupProblem::All;
    bool tooShort = false;
    // Pop
    bool popTried = false, popFound = false;
    int pops = 0;
    float popFreq = 150, popSensitivity = 50; // Hz e %
    // Zumbido
    bool humTried = false, humFound = false;
    int humMainsHz = 60; float humProminenceDb = 0;
    // Graves (ronco)
    bool rumbleTried = false, rumbleFound = false, fromNotes = false;
    float hpfHz = 80; bool steep = false;
    juce::String summary;
};

class CleanupLearner : public juce::Thread
{
public:
    static constexpr double kMaxSeconds = 10.0, kMinSeconds = 1.0;

    CleanupLearner() : juce::Thread ("Milion Aprender limpeza") {}
    ~CleanupLearner() override { stopThread (4000); }

    void prepare (double sampleRate)
    {
        stopThread (4000);
        sr = sampleRate;
        buffer.assign ((size_t) (kMaxSeconds * sr), 0.f);
        writePos.store (0); capturing.store (false); bufferFull.store (false);
    }

    // Thread de mensagens: começa a ouvir (até kMaxSeconds). Clicar de novo para antes (stop).
    void start (CleanupProblem p, bool guitarMode)
    {
        if (isThreadRunning() || buffer.empty()) return;
        problem = p; guitar = guitarMode;
        resultReady.store (false); bufferFull.store (false);
        writePos.store (0);
        capturing.store (true);
    }
    // Para de ouvir e aprende com o que já ouviu.
    void stop() { if (capturing.exchange (false)) bufferFull.store (true); }
    void cancel() { capturing.store (false); bufferFull.store (false); }

    bool isCapturing() const { return capturing.load(); }
    bool isAnalysing() const { return isThreadRunning() || bufferFull.load(); }
    bool isBusy() const { return isCapturing() || isAnalysing(); }
    CleanupProblem currentProblem() const { return problem; }
    float progress() const { return buffer.empty() ? 0.f : (float) writePos.load() / (float) buffer.size(); }
    double secondsHeard() const { return (double) writePos.load() / sr; }

    // Áudio: guarda o som cru (depois do ganho de entrada, antes da limpeza).
    void push (const float* mono, int n)
    {
        if (! capturing.load (std::memory_order_relaxed)) return;
        int w = writePos.load (std::memory_order_relaxed);
        const int cap = (int) buffer.size();
        for (int i = 0; i < n && w < cap; ++i) buffer[(size_t) w++] = mono[i];
        writePos.store (w, std::memory_order_relaxed);
        if (w >= cap) { capturing.store (false); bufferFull.store (true); }
    }

    // Thread de mensagens (timer do editor): começa a análise quando a captura termina.
    void poll()
    {
        if (! isThreadRunning() && bufferFull.exchange (false)) startThread();
    }

    bool takeResult (CleanupLearnResult& out)
    {
        if (! resultReady.exchange (false)) return false;
        out = result;
        return true;
    }

    void run() override
    {
        const auto n = (size_t) writePos.load();
        std::vector<float> x (buffer.begin(), buffer.begin() + (std::ptrdiff_t) std::min (n, buffer.size()));
        result = analyse (x, sr, problem, guitar);
        resultReady.store (true);
    }

    // ------------------------------------------------------------------------------------------
    static CleanupLearnResult analyse (const std::vector<float>& x, double sr, CleanupProblem p, bool guitarMode)
    {
        CleanupLearnResult r; r.problem = p;
        if ((double) x.size() < kMinSeconds * sr)
        {
            r.tooShort = true;
            r.summary = "Trecho curto demais: deixe tocar pelo menos 1 s antes de parar."_u;
            return r;
        }
        const bool all = p == CleanupProblem::All;
        juce::StringArray parts;
        if ((all && ! guitarMode) || p == CleanupProblem::Pop)
        {
            learnPop (x, sr, r);
            parts.add (r.popFound ? "Pop: " + juce::String (r.pops) + (r.pops == 1 ? " estouro" : " estouros")
                                        + juce::String (", até "_u) + juce::String (juce::roundToInt (r.popFreq)) + " Hz, sensibilidade "
                                        + juce::String (juce::roundToInt (r.popSensitivity)) + "%"
                                  : juce::String ("Pop: nenhum estouro neste trecho"));
        }
        if (all || p == CleanupProblem::Hum)
        {
            learnHum (x, sr, r);
            parts.add (r.humFound ? "Zumbido de "_u + juce::String (r.humMainsHz) + " Hz (" + juce::String (juce::roundToInt (r.humProminenceDb)) + " dB acima do fundo)"
                                  : juce::String ("Zumbido: nenhum neste trecho"_u));
        }
        if (all || p == CleanupProblem::Rumble)
        {
            learnRumble (x, sr, guitarMode, r);
            parts.add (r.rumbleFound ? "Corta graves em "_u + juce::String (juce::roundToInt (r.hpfHz)) + " Hz"
                                           + (r.fromNotes ? juce::String (" (abaixo da nota mais grave)"_u) : juce::String (" (só o ronco, sem voz no trecho)"_u))
                                     : juce::String ("Graves: nenhum ronco neste trecho"));
        }
        const bool any = r.popFound || r.humFound || r.rumbleFound;
        r.summary = (any ? "Aprendido. "_u : "Nada para corrigir. "_u) + parts.joinIntoString ("  |  ");
        return r;
    }

private:
    // ---- Pop: estouros de grave dos "p"/"b". Roda o próprio detector do Anti-pop no trecho e
    // marca os eventos em que o grave salta e domina os médios. Desses, tira a faixa do pop
    // (até onde vai a energia do estouro) e a sensibilidade que pega todos sem pegar o resto.
    static void learnPop (const std::vector<float>& x, double sr, CleanupLearnResult& r)
    {
        r.popTried = true;
        struct Event { int start = 0, peakAt = 0; float peak = 0; };
        auto detect = [&] (float freq)
        {
            AntiPop ap; ap.prepare (sr); ap.set (freq, 0.5f);
            std::vector<Event> ev;
            const int gap = (int) (0.08 * sr), skip = (int) (0.4 * sr); // o começo só acomoda as médias
            float buf[256];
            int lastHot = -gap - 1;
            for (int i = 0; i < (int) x.size(); i += 256)
            {
                const int n = std::min (256, (int) x.size() - i);
                std::copy (x.begin() + i, x.begin() + i + n, buf);
                for (int k = 0; k < n; k += 8) // 8 amostras por vez: o detector anda amostra a amostra
                {
                    float* sub[1] = { buf + k };
                    ap.process (sub, 1, std::min (8, n - k));
                    const int at = i + k;
                    if (at < skip) continue;
                    const float j = ap.getJumpDb(), d = ap.getDominanceDb();
                    if (d > 0 && j > 4.0f)
                    {
                        if (at - lastHot > gap) ev.push_back ({ at, at, j });
                        else if (j > ev.back().peak) { ev.back().peak = j; ev.back().peakAt = at; }
                        lastHot = at;
                    }
                }
            }
            return ev;
        };

        auto ev = detect (150.0f);
        float biggest = 0;
        for (auto& e : ev) biggest = std::max (biggest, e.peak);
        if (biggest < 9.0f) return;
        const float popLevel = std::max (9.0f, biggest - 12.0f);

        // Faixa do pop: espectro do estouro menos o de logo antes; vai até onde está 85% do excesso.
        const int order = 12, N = 1 << order, nb = N / 2 + 1;
        juce::dsp::FFT fft (order);
        std::vector<float> win ((size_t) N), a ((size_t) (2 * N)), b ((size_t) (2 * N));
        for (int i = 0; i < N; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPi * i / N));
        std::vector<double> excess ((size_t) nb, 0.0);
        auto spectrum = [&] (int start, std::vector<float>& s)
        {
            for (int i = 0; i < N; ++i)
            {
                const int k = start + i;
                s[(size_t) i] = k >= 0 && k < (int) x.size() ? x[(size_t) k] * win[(size_t) i] : 0.f;
            }
            std::fill (s.begin() + N, s.end(), 0.f);
            fft.performRealOnlyForwardTransform (s.data(), true);
        };
        for (auto& e : ev)
        {
            if (e.peak < popLevel) continue;
            spectrum (e.start - N / 4, a);           // o estouro (começa um pouco antes do pico)
            spectrum (e.start - N - N / 2, b);       // o som logo antes
            for (int k = 1; k < nb; ++k)
            {
                const double pa = (double) a[(size_t) (2 * k)] * a[(size_t) (2 * k)] + (double) a[(size_t) (2 * k + 1)] * a[(size_t) (2 * k + 1)];
                const double pb = (double) b[(size_t) (2 * k)] * b[(size_t) (2 * k)] + (double) b[(size_t) (2 * k + 1)] * b[(size_t) (2 * k + 1)];
                excess[(size_t) k] += std::max (0.0, pa - pb);
            }
        }
        const double binHz = sr / N;
        double total = 0;
        for (int k = std::max (1, (int) (30 / binHz)); k <= (int) (500 / binHz); ++k) total += excess[(size_t) k];
        float freq = 150.0f;
        if (total > 0)
        {
            double acc = 0;
            for (int k = std::max (1, (int) (30 / binHz)); k <= (int) (500 / binHz); ++k)
            {
                acc += excess[(size_t) k];
                if (acc >= 0.85 * total) { freq = (float) (k * binHz); break; }
            }
        }
        freq = std::clamp (std::round (freq * 1.15f / 5.0f) * 5.0f, 60.0f, 300.0f);

        // Com a faixa certa, mede de novo: os estouros e o maior salto que NÃO é pop.
        ev = detect (freq);
        biggest = 0;
        for (auto& e : ev) biggest = std::max (biggest, e.peak);
        if (biggest < 9.0f) return;
        const float level = std::max (9.0f, biggest - 12.0f);
        float minPop = 1e9f, maxOther = 0;
        int pops = 0;
        for (auto& e : ev)
        {
            if (e.peak >= level) { minPop = std::min (minPop, e.peak); ++pops; }
            else maxOther = std::max (maxOther, e.peak);
        }
        // Disparo: o mais sensível possível (pega também pops mais fracos em outros trechos)
        // sem pegar o que não é pop; nunca abaixo de 5,25 dB (75%) quando não há com o que comparar.
        float trigger = std::max (maxOther + 1.5f, 5.25f);
        trigger = std::min (trigger, minPop - 2.0f);
        trigger = std::clamp (trigger, 3.0f, 12.0f);
        r.popFound = true; r.pops = pops; r.popFreq = freq;
        r.popSensitivity = std::round (100.0f * std::clamp (AntiPop::sensitivityForJump (trigger), 0.0f, 1.0f));
    }

    // ---- Zumbido: picos fixos e estreitos na rede elétrica (50 ou 60 Hz) e nos harmônicos,
    // presentes no trecho todo (a voz muda de nota; o zumbido não).
    static void learnHum (const std::vector<float>& x, double sr, CleanupLearnResult& r)
    {
        r.humTried = true;
        int order = 14;
        while (order > 12 && (double) (1 << order) > (double) x.size() / 3.0) --order;
        const int N = 1 << order, nb = N / 2 + 1, hop = N / 2;
        const int frames = ((int) x.size() - N) / hop + 1;
        if (frames < 2) return;
        juce::dsp::FFT fft (order);
        std::vector<float> win ((size_t) N), s ((size_t) (2 * N));
        for (int i = 0; i < N; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPi * i / N));
        const double binHz = sr / N;
        // Só as faixas até 5 harmônicos de 60 Hz (mais a vizinhança) interessam.
        const int maxBin = std::min (nb - 1, (int) (360.0 / binHz) + 2);
        std::vector<std::vector<float>> frameP ((size_t) (maxBin + 1), std::vector<float> ((size_t) frames));
        for (int f = 0; f < frames; ++f)
        {
            for (int i = 0; i < N; ++i) s[(size_t) i] = x[(size_t) (f * hop + i)] * win[(size_t) i];
            std::fill (s.begin() + N, s.end(), 0.f);
            fft.performRealOnlyForwardTransform (s.data(), true);
            for (int k = 0; k <= maxBin; ++k)
                frameP[(size_t) k][(size_t) f] = s[(size_t) (2 * k)] * s[(size_t) (2 * k)] + s[(size_t) (2 * k + 1)] * s[(size_t) (2 * k + 1)];
        }
        // Mediana no tempo de cada faixa: o que é fixo (o zumbido) fica; estouros e notas que
        // passam, não.
        std::vector<double> p ((size_t) (maxBin + 1), 0.0);
        for (int k = 0; k <= maxBin; ++k)
        {
            auto& v = frameP[(size_t) k];
            std::nth_element (v.begin(), v.begin() + (std::ptrdiff_t) (v.size() / 2), v.end());
            p[(size_t) k] = v[v.size() / 2];
        }
        auto at = [&] (double hz) { const int k = (int) std::lround (hz / binHz); return k >= 1 && k <= maxBin ? p[(size_t) k] : 0.0; };
        // Proeminência (dB) do pico em hz sobre a mediana da vizinhança (8 a 25 Hz para cada lado).
        // Tem que ser um pico ali mesmo: mais alto que logo ao lado (senão é a beirada de uma nota).
        auto prominence = [&] (double hz)
        {
            const double half = std::max (2.0, 0.6 * binHz);
            const int c0 = (int) std::floor ((hz - half) / binHz), c1 = (int) std::ceil ((hz + half) / binHz);
            double peak = 0;
            for (int k = std::max (1, c0); k <= std::min (maxBin, c1); ++k) peak = std::max (peak, p[(size_t) k]);
            const double side = std::max (5.0, 2.0 * binHz);
            if (peak < 2.0 * at (hz - side) || peak < 2.0 * at (hz + side)) return 0.0;
            std::vector<double> nbh;
            for (double d = 8.0; d <= 25.0; d += binHz)
                for (double sgn : { -1.0, 1.0 })
                {
                    const int k = (int) std::lround ((hz + sgn * d) / binHz);
                    if (k >= 1 && k <= maxBin) nbh.push_back (p[(size_t) k]);
                }
            if (nbh.empty()) return 0.0;
            std::nth_element (nbh.begin(), nbh.begin() + (std::ptrdiff_t) (nbh.size() / 2), nbh.end());
            return 10.0 * std::log10 ((peak + 1e-20) / (nbh[nbh.size() / 2] + 1e-20));
        };
        int bestMains = 0; double bestScore = 0, bestProm = 0;
        for (int mains : { 60, 50 })
        {
            int count = 0; double score = 0, top = 0;
            for (int h = 1; h <= 5; ++h)
            {
                const double pr = prominence ((double) mains * h);
                if (pr > 10.0) { ++count; score += std::min (pr, 40.0); top = std::max (top, pr); }
            }
            const bool hum = count >= 2 || top > 18.0;
            if (hum && score > bestScore) { bestScore = score; bestMains = mains; bestProm = top; }
        }
        if (bestMains == 0) return;
        r.humFound = true; r.humMainsHz = bestMains; r.humProminenceDb = (float) bestProm;
    }

    // ---- Graves: com voz/instrumento no trecho, o corte fica abaixo da nota mais grave; sem
    // nota nenhuma (só ronco de ar-condicionado, pé no pedestal...), corta só até onde vai o ronco.
    static void learnRumble (const std::vector<float>& x, double sr, bool guitarMode, CleanupLearnResult& r)
    {
        r.rumbleTried = true;
        YinDetector yin; yin.prepare (sr);
        const int dec = yin.decimation(), w = yin.decimatedWindow(), hop = 1024;
        std::vector<float> d ((size_t) w), midis;
        // Quadros com som (para não procurar nota no silêncio).
        double peakRms = 0;
        std::vector<double> rms;
        for (int start = 0; start + w * dec < (int) x.size(); start += hop)
        {
            double e = 0;
            for (int i = 0; i < w * dec; ++i) e += (double) x[(size_t) (start + i)] * x[(size_t) (start + i)];
            rms.push_back (std::sqrt (e / (w * dec)));
            peakRms = std::max (peakRms, rms.back());
        }
        for (size_t f = 0; f < rms.size(); ++f)
        {
            if (rms[f] < peakRms * 0.1 || rms[f] < 1e-4) continue;
            const int start = (int) f * hop;
            for (int i = 0; i < w; ++i)
            {
                float s = 0;
                for (int k = 0; k < dec; ++k) s += x[(size_t) (start + i * dec + k)];
                d[(size_t) i] = s / (float) dec;
            }
            const auto y = yin.analyse (d.data(), 0.12f);
            if (y.voiced && y.confidence > 0.8f && y.hz > 60 && y.hz < 1100) midis.push_back (hzToMidi (y.hz));
        }
        if (midis.size() >= 10)
        {
            std::sort (midis.begin(), midis.end());
            const float lowest = midiToHz (midis[midis.size() / 20]);
            r.hpfHz = guitarMode ? std::clamp (lowest * 0.7f, 40.0f, 100.0f) : std::clamp (lowest * 0.75f, 50.0f, 160.0f);
            r.hpfHz = std::round (r.hpfHz);
            r.rumbleFound = true; r.fromNotes = true;
            return;
        }
        // Sem notas: onde está o ronco (energia abaixo de 300 Hz).
        const int order = 13, N = 1 << order, nb = N / 2 + 1;
        if ((int) x.size() < N) return;
        juce::dsp::FFT fft (order);
        std::vector<float> win ((size_t) N), s ((size_t) (2 * N));
        for (int i = 0; i < N; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPi * i / N));
        std::vector<double> avg ((size_t) nb, 0.0);
        int frames = 0;
        for (int start = 0; start + N <= (int) x.size(); start += N / 2, ++frames)
        {
            for (int i = 0; i < N; ++i) s[(size_t) i] = x[(size_t) (start + i)] * win[(size_t) i];
            std::fill (s.begin() + N, s.end(), 0.f);
            fft.performRealOnlyForwardTransform (s.data(), true);
            for (int k = 0; k < nb; ++k) avg[(size_t) k] += (double) s[(size_t) (2 * k)] * s[(size_t) (2 * k)] + (double) s[(size_t) (2 * k + 1)] * s[(size_t) (2 * k + 1)];
        }
        const double binHz = sr / N;
        double low = 0, all = 0;
        for (int k = 1; k < nb; ++k) { all += avg[(size_t) k]; if (k * binHz < 300) low += avg[(size_t) k]; }
        // Potência média por amostra (janela de Hann soma 3/8 de N em energia).
        const double lowDb = 10.0 * std::log10 (2.0 * low / ((double) frames * N * N * 0.375) + 1e-20);
        if (lowDb < -66.0 || low < 0.5 * all) return; // nada grave o bastante, ou o trecho não é ronco
        double acc = 0; float edge = 80.0f;
        for (int k = 1; k * binHz < 300; ++k)
        {
            acc += avg[(size_t) k];
            if (acc >= 0.9 * low) { edge = (float) (k * binHz); break; }
        }
        r.hpfHz = std::round (std::clamp (edge * 1.1f, 40.0f, guitarMode ? 80.0f : 120.0f));
        r.steep = true;
        r.rumbleFound = true;
    }

    double sr = 44100;
    CleanupProblem problem = CleanupProblem::All;
    bool guitar = false;
    std::vector<float> buffer;
    std::atomic<int> writePos { 0 };
    std::atomic<bool> capturing { false }, resultReady { false }, bufferFull { false };
    CleanupLearnResult result;
};
} // namespace milion::dsp
