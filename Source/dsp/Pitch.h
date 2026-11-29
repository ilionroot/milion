#pragma once
#include "Biquad.h"
#include <juce_core/juce_core.h>
#include <vector>
#include <atomic>
#include <optional>

namespace milion::dsp
{
inline float hzToMidi (float hz) { return 69.0f + 12.0f * std::log2 (std::max (hz, 1.0f) / 440.0f); }
inline float midiToHz (float m)  { return 440.0f * std::pow (2.0f, (m - 69.0f) / 12.0f); }

// ---------------------------------------------------------------------------------------------
// Detector YIN (de Cheveigné & Kawahara) sobre sinal decimado.
class YinDetector
{
public:
    struct Result { float hz = 0; float confidence = 0; bool voiced = false; };

    void prepare (double sampleRate, float minHz = 70.0f, float maxHz = 1100.0f)
    {
        decim = std::max (1, (int) std::lround (sampleRate / 22050.0));
        dsr = sampleRate / decim;
        tauMin = std::max (2, (int) std::floor (dsr / maxHz));
        tauMax = (int) std::ceil (dsr / minHz);
        integ = std::max (256, tauMax / 2);
        window = integ + tauMax + 2;
        d.assign ((size_t) tauMax + 2, 0.f);
        cmnd.assign ((size_t) tauMax + 2, 1.f);
    }

    int decimation() const { return decim; }
    // Tamanho da janela em amostras na taxa original.
    int windowFullRate() const { return window * decim; }
    int decimatedWindow() const { return window; }

    // x: janela decimada (mais antiga primeiro), tamanho decimatedWindow().
    Result analyse (const float* x, float threshold = 0.15f)
    {
        double energy = 0;
        for (int j = 0; j < window; ++j) energy += (double) x[j] * x[j];
        if (energy / window < 1.0e-6) return {}; // abaixo de ~ -60 dBFS: silêncio

        d[0] = 0;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            double s = 0;
            for (int j = 0; j < integ; ++j) { const double v = x[j] - x[j + tau]; s += v * v; }
            d[(size_t) tau] = (float) s;
        }
        double run = 0;
        cmnd[0] = 1;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            run += d[(size_t) tau];
            cmnd[(size_t) tau] = run > 0 ? (float) (d[(size_t) tau] * tau / run) : 1.f;
        }

        int best = -1;
        for (int tau = tauMin; tau < tauMax; ++tau)
        {
            if (cmnd[(size_t) tau] < threshold)
            {
                while (tau + 1 < tauMax && cmnd[(size_t) tau + 1] < cmnd[(size_t) tau]) ++tau;
                best = tau;
                break;
            }
        }
        if (best < 0) return {};

        // Interpolação parabólica para precisão sub-amostra.
        float t = (float) best;
        if (best > 1 && best < tauMax)
        {
            const float a = cmnd[(size_t) best - 1], b = cmnd[(size_t) best], c = cmnd[(size_t) best + 1];
            const float den = a - 2 * b + c;
            if (std::abs (den) > 1e-9f) t += 0.5f * (a - c) / den;
        }
        Result r;
        r.hz = (float) (dsr / t);
        r.confidence = 1.0f - cmnd[(size_t) best];
        r.voiced = true;
        return r;
    }

private:
    int decim = 2, tauMin = 20, tauMax = 315, integ = 256, window = 600;
    double dsr = 22050;
    std::vector<float> d, cmnd;
};

// ---------------------------------------------------------------------------------------------
// Notas da edição manual (compartilhadas entre editor e áudio).
struct PitchNote
{
    double start = 0, end = 0;    // segundos na linha do tempo da DAW
    float detected = 60;          // altura média cantada (MIDI)
    float target = 60;            // altura desejada (MIDI)
    float flatten = 0.0f;         // 0 = só move a nota, 1 = afina reto no alvo
    bool enabled = true;
};

class NoteStore
{
public:
    juce::SpinLock lock;
    std::vector<PitchNote> notes; // sempre ordenadas por início

    // Busca para o áudio: devolve false se o editor estiver mexendo nas notas agora.
    bool find (double t, PitchNote& out, bool& found)
    {
        const juce::SpinLock::ScopedTryLockType sl (lock);
        if (! sl.isLocked()) return false;
        found = false;
        auto it = std::upper_bound (notes.begin(), notes.end(), t, [] (double v, const PitchNote& n) { return v < n.start; });
        if (it != notes.begin())
        {
            --it;
            if (t <= it->end && it->enabled) { out = *it; found = true; }
        }
        return true;
    }
};

// Histórico de edições do piano-roll (Desfazer/Refazer). Guarda cópias inteiras das notas:
// são poucas (centenas) e assim cada ação desfaz exatamente o que fez.
class NoteHistory
{
public:
    static constexpr size_t kMaxSteps = 200;

    // Chame ANTES de mudar as notas, com o estado atual. Um `tag` diferente de zero junta
    // pushes seguidos com o mesmo tag numa única etapa (ex.: vários valores de um slider).
    void push (const std::vector<PitchNote>& before, int tag = 0)
    {
        if (tag != 0 && tag == lastTag && ! undoStack.empty()) { redoStack.clear(); return; }
        undoStack.push_back (before);
        if (undoStack.size() > kMaxSteps) undoStack.erase (undoStack.begin());
        redoStack.clear();
        lastTag = tag;
    }

    // Encerra a junção de pushes (ex.: a seleção mudou).
    void breakCoalescing() { lastTag = 0; }

    bool undo (std::vector<PitchNote>& current) { return swapTop (undoStack, redoStack, current); }
    bool redo (std::vector<PitchNote>& current) { return swapTop (redoStack, undoStack, current); }

    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    void clear() { undoStack.clear(); redoStack.clear(); lastTag = 0; }

private:
    bool swapTop (std::vector<std::vector<PitchNote>>& from, std::vector<std::vector<PitchNote>>& to,
                  std::vector<PitchNote>& current)
    {
        if (from.empty()) return false;
        to.push_back (std::move (current));
        current = std::move (from.back());
        from.pop_back();
        lastTag = 0;
        return true;
    }

    std::vector<std::vector<PitchNote>> undoStack, redoStack;
    int lastTag = 0;
};

// Gravação da melodia para o modo manual (um escritor: áudio; um leitor: editor).
struct CaptureFrame { double time; float midi; float rms; };

class PitchCapture
{
public:
    PitchCapture() { frames.resize (300000); }
    void clear()
    {
        count.store (0);
        std::fill (audio.begin(), audio.begin() + std::min<size_t> (audio.size(), (size_t) audioLen.load()), 0.f);
        audioLen.store (0);
        audioStarted.store (false);
    }

    // Áudio cru da voz, guardado durante a gravação para a prévia interna.
    // Alocar na thread de mensagens, antes de armar a gravação.
    void ensureAudio (double sampleRate, double seconds = 360.0)
    {
        if (audio.empty() || audioSr != sampleRate)
        {
            audio.assign ((size_t) (sampleRate * seconds), 0.f);
            audioSr = sampleRate;
            audioLen.store (0); audioStarted.store (false);
        }
    }
    void pushAudio (double t, const float* x, int n) // thread de áudio
    {
        if (audio.empty()) return;
        if (! audioStarted.load()) { audioStart = t; audioStarted.store (true); }
        const int64_t base = (int64_t) std::llround ((t - audioStart) * audioSr);
        for (int i = 0; i < n; ++i)
        {
            const int64_t k = base + i;
            if (k >= 0 && k < (int64_t) audio.size()) audio[(size_t) k] = x[i];
        }
        const int end = (int) std::min<int64_t> ((int64_t) audio.size(), base + n);
        if (end > audioLen.load()) audioLen.store (end);
    }
    // Lê o áudio guardado a partir do tempo t (segundos da DAW). Devolve false depois do fim.
    bool readAudio (double t, float* out, int n) const
    {
        const int len = audioLen.load();
        if (! audioStarted.load() || len <= 0) { std::fill (out, out + n, 0.f); return false; }
        const int64_t base = (int64_t) std::llround ((t - audioStart) * audioSr);
        for (int i = 0; i < n; ++i)
        {
            const int64_t k = base + i;
            out[i] = (k >= 0 && k < len) ? audio[(size_t) k] : 0.f;
        }
        return base < len;
    }
    // Leitura de uma amostra em tempo fracionário (para tocar em outra taxa de amostragem).
    bool readAudioInterpolated (double t, float& out) const
    {
        const int len = audioLen.load();
        out = 0;
        if (! audioStarted.load() || len <= 1) return false;
        const double pos = (t - audioStart) * audioSr;
        if (pos < 0 || pos >= (double) (len - 1)) return pos < 0;
        const int i0 = (int) pos; const float f = (float) (pos - i0);
        out = audio[(size_t) i0] + f * (audio[(size_t) i0 + 1] - audio[(size_t) i0]);
        return true;
    }
    bool hasAudio() const { return audioStarted.load() && audioLen.load() > 0; }
    double audioStartTime() const { return audioStart; }
    double audioEndTime() const { return audioStart + (double) audioLen.load() / std::max (1.0, audioSr); }
    void push (double t, float midi, float rms)
    {
        const int c = count.load (std::memory_order_relaxed);
        if (c >= (int) frames.size()) return;
        frames[(size_t) c] = { t, midi, rms };
        count.store (c + 1, std::memory_order_release);
    }
    int size() const { return count.load (std::memory_order_acquire); }
    const CaptureFrame& operator[] (int i) const { return frames[(size_t) i]; }
    std::atomic<bool> armed { false };

private:
    std::vector<CaptureFrame> frames;
    std::atomic<int> count { 0 };
    std::vector<float> audio;
    double audioSr = 44100, audioStart = 0;
    std::atomic<int> audioLen { 0 };
    std::atomic<bool> audioStarted { false };
};

// ---------------------------------------------------------------------------------------------
// Lógica de correção: transforma a altura detectada em deslocamento (semitons).
class PitchCorrector
{
public:
    struct Settings
    {
        bool manual = false;
        int key = 4, scaleMask = 0xFFF;
        float speedMs = 40, humanize = 0.4f, toleranceCents = 10, amount = 1, vibrato = 0.6f, transpose = 0;
    };

    void reset() { currentNote = -1; held = 0; corr = 0; centre = 0; unvoicedTime = 1; wasVoiced = false; }

    // dt: segundos desde a última chamada. hostTime: tempo da DAW (se tocando).
    float update (const YinDetector::Result& r, float dt, const Settings& s, std::optional<double> hostTime, NoteStore& store)
    {
        float desired = 0;
        lastTarget = -1;

        if (r.voiced)
        {
            const float m = hzToMidi (r.hz);
            unvoicedTime = 0;
            if (! wasVoiced) centre = m;
            centre += (m - centre) * (1.0f - std::exp (-dt / 0.08f));
            wasVoiced = true;
            const float ref = m * (1 - s.vibrato) + centre * s.vibrato;
            lastDetected = m;

            if (s.manual)
            {
                PitchNote n; bool found = false;
                if (hostTime && store.find (*hostTime, n, found)) { lastFound = found; lastNote = n; }
                else if (! hostTime) lastFound = false;
                if (lastFound)
                {
                    desired = (lastNote.target - m) * lastNote.flatten + (lastNote.target - lastNote.detected) * (1 - lastNote.flatten);
                    lastTarget = m + desired;
                }
            }
            else
            {
                const int cand = nearestAllowed (ref, s.key, s.scaleMask);
                if (currentNote < 0) { currentNote = cand; held = 0; }
                else if (cand != currentNote && std::abs (ref - (float) cand) < std::abs (ref - (float) currentNote) - 0.2f)
                { currentNote = cand; held = 0; }
                held += dt;

                float d = (float) currentNote - ref;
                const float tol = s.toleranceCents / 100.0f;
                const float ad = std::abs (d);
                const float fade = std::clamp ((ad - tol) / 0.15f, 0.0f, 1.0f); // entra suave após a tolerância
                desired = d * fade;
                lastTarget = (float) currentNote;
            }

            float tau = s.speedMs * 0.001f;
            if (! s.manual) tau *= 1.0f + 4.0f * s.humanize * std::min (held / 0.5f, 1.0f);
            else tau = std::max (tau, 0.01f);
            corr = tau <= 0.0005f ? desired : corr + (desired - corr) * (1.0f - std::exp (-dt / tau));
        }
        else
        {
            unvoicedTime += dt;
            if (unvoicedTime > 0.1f) { currentNote = -1; wasVoiced = false; }
            corr += (0.0f - corr) * (1.0f - std::exp (-dt / 0.05f));
            lastDetected = -1;
        }
        return corr * s.amount + s.transpose;
    }

    float lastDetected = -1, lastTarget = -1;

    static int nearestAllowed (float m, int key, int mask)
    {
        if (mask == 0) mask = 0xFFF;
        const int base = (int) std::lround (m);
        int best = base; float bestD = 1e9f;
        for (int n = base - 7; n <= base + 7; ++n)
        {
            const int pc = ((n - key) % 12 + 12) % 12;
            if ((mask >> pc) & 1)
            {
                const float dd = std::abs ((float) n - m);
                if (dd < bestD) { bestD = dd; best = n; }
            }
        }
        return best;
    }

private:
    int currentNote = -1;
    float held = 0, corr = 0, centre = 0, unvoicedTime = 1;
    bool wasVoiced = false, lastFound = false;
    PitchNote lastNote;
};

// ---------------------------------------------------------------------------------------------
// Afinador completo: detecção + correção + deslocamento PSOLA (mono, latência fixa).
class PitchEngine
{
public:
    static constexpr int ringSize = 1 << 15, ringMask = ringSize - 1;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        yin.prepare (sr);
        hop = std::max (128, (int) std::lround (256.0 * sr / 44100.0));
        maxPeriod = (int) std::ceil (sr / 70.0);
        latency = yin.windowFullRate() / 2 + 2 * maxPeriod + hop + 64;
        inRing.assign (ringSize, 0.f); outRing.assign (ringSize, 0.f); wRing.assign (ringSize, 0.f); lpRing.assign (ringSize, 0.f);
        decBuf.assign ((size_t) yin.decimatedWindow(), 0.f);
        decRing.assign (4096, 0.f);
        aaf.set (BiquadCoeffs::lowPass (sr, std::min (5000.0, sr / (2.0 * yin.decimation()) * 0.9), 0.707));
        smooth.set (BiquadCoeffs::lowPass (sr, 900.0, 0.707));
        marks.clear(); marks.reserve (4096);
        reset();
    }

    void reset()
    {
        std::fill (inRing.begin(), inRing.end(), 0.f);
        std::fill (outRing.begin(), outRing.end(), 0.f);
        std::fill (wRing.begin(), wRing.end(), 0.f);
        std::fill (lpRing.begin(), lpRing.end(), 0.f);
        aaf.reset(); smooth.reset();
        std::fill (decRing.begin(), decRing.end(), 0.f); decPos = 0;
        tIn = 0; hopCount = 0; lastMark = 0; nextSynth = 0; marks.clear(); markHead = 0;
        corrector.reset(); ratio = 1; currentPeriod = (float) (0.005 * sr);
    }

    int getLatency() const { return latency; }

    PitchCorrector::Settings settings;
    float formantSemis = 0;
    NoteStore* notes = nullptr;
    PitchCapture* capture = nullptr;

    std::atomic<float> detectedMidi { -1 }, targetMidi { -1 }, shiftSemis { 0 };

    // Chame uma vez por bloco antes de process(): tempo da DAW no início do bloco.
    void setHostTime (std::optional<double> t, bool playing) { blockHostTime = t; hostPlaying = playing; samplesInBlock = 0; }

    // Processa um canal mono no lugar (saída atrasada em getLatency() amostras).
    void process (float* x, int n)
    {
        const float ff = std::pow (2.0f, formantSemis / 12.0f);
        for (int i = 0; i < n; ++i)
        {
            const float s = x[i];
            inRing[(size_t) (tIn & ringMask)] = s;
            lpRing[(size_t) (tIn & ringMask)] = smooth.ch[0].process (s);
            const float a = aaf.ch[0].process (s);
            if ((tIn % yin.decimation()) == 0) pushDecimated (a);
            ++tIn; ++samplesInBlock;

            if (++hopCount >= hop) { hopCount = 0; analyseHop(); synthesise (ff); }

            const int64_t tOut = tIn - 1 - latency; // atraso exato de "latency" amostras
            float y = 0;
            if (tOut >= 0)
            {
                const size_t idx = (size_t) (tOut & ringMask);
                const float w = wRing[idx];
                y = w > 1e-4f ? outRing[idx] / std::max (w, 0.35f) : inRing[idx];
                outRing[idx] = 0; wRing[idx] = 0;
            }
            else
            {
                // Antes do início: limpa a posição mesmo assim, para nada sobrar até a volta do buffer.
                const size_t idx = (size_t) (tOut & ringMask);
                outRing[idx] = 0; wRing[idx] = 0;
            }
            x[i] = y;
        }
    }

private:
    struct Mark { int64_t t; float period; float ratio; };

    void pushDecimated (float a)
    {
        decRing[(size_t) (decPos++ & 4095)] = a;
    }

    void fillDecBuf()
    {
        const int w = (int) decBuf.size();
        for (int j = 0; j < w; ++j) decBuf[(size_t) j] = decRing[(size_t) ((decPos - w + j) & 4095)];
    }

    void analyseHop()
    {
        fillDecBuf();
        const auto r = yin.analyse (decBuf.data());
        const float dt = (float) hop / (float) sr;

        std::optional<double> ht;
        if (blockHostTime && hostPlaying) ht = *blockHostTime + (double) samplesInBlock / sr - (double) yin.windowFullRate() * 0.5 / sr;

        const float semis = corrector.update (r, dt, settings, ht, *notes);
        ratio = std::clamp (std::pow (2.0f, semis / 12.0f), 0.5f, 2.0f);
        shiftSemis.store (semis);
        detectedMidi.store (corrector.lastDetected);
        targetMidi.store (corrector.lastTarget);

        if (capture != nullptr && capture->armed.load() && ht)
        {
            double e = 0;
            const int w = yin.decimatedWindow();
            for (int j = w - w / 4; j < w; ++j) e += (double) decBuf[(size_t) j] * decBuf[(size_t) j];
            capture->push (*ht, r.voiced ? hzToMidi (r.hz) : -1.0f, (float) std::sqrt (e / (w / 4)));
        }

        const float period = r.voiced ? (float) sr / r.hz : (float) (0.005 * sr);
        currentPeriod = period;

        // Posiciona marcas de análise até o centro da janela analisada.
        const int64_t limit = tIn - yin.windowFullRate() / 2;
        if (lastMark < limit - 4 * maxPeriod) lastMark = std::max<int64_t> (0, limit - 4 * maxPeriod); // após silêncio longo
        while (lastMark + (int64_t) period <= limit)
        {
            int64_t cand = lastMark + (int64_t) std::lround (period);
            if (r.voiced)
            {
                // Alinha a marca ao pico mais próximo (pulso glotal) para grãos coerentes.
                const int span = (int) (period * 0.25f);
                float best = -1e9f; int64_t bt = cand;
                for (int64_t t = cand - span; t <= cand + span; ++t)
                {
                    const float v = lpRing[(size_t) (t & ringMask)];
                    if (v > best) { best = v; bt = t; }
                }
                if (bt - lastMark >= (int64_t) (period * 0.7f)) cand = bt;
            }
            marks.push_back ({ cand, period, ratio });
            lastMark = cand;
        }
        // Descarta marcas muito antigas.
        if (markHead > 2048) { marks.erase (marks.begin(), marks.begin() + (long) markHead); markHead = 0; }
    }

    void synthesise (float ff)
    {
        if (marks.empty()) return;
        const int64_t limit = tIn - yin.windowFullRate() / 2;
        if ((int64_t) nextSynth < tIn - latency + maxPeriod)
        {
            // (Re)sincroniza a síntese numa marca de análise: com razão 1 a saída fica idêntica à entrada.
            const int64_t want = tIn - latency + maxPeriod;
            while (markHead + 1 < marks.size() && marks[markHead].t < want) ++markHead;
            nextSynth = (double) marks[markHead].t;
        }

        while (true)
        {
            // Marca de análise mais próxima do instante de síntese.
            while (markHead + 1 < marks.size() && std::abs ((double) marks[markHead + 1].t - nextSynth) <= std::abs ((double) marks[markHead].t - nextSynth))
                ++markHead;
            if (markHead + 1 >= marks.size()) break; // espera a próxima marca para saber o passo exato
            const Mark& m = marks[markHead];
            const int P = std::max (16, (int) std::lround (m.period));
            if (m.t + (int64_t) (P * std::max (1.0f, ff)) + 2 > limit || (int64_t) nextSynth + P > limit) break;

            const int64_t ts = (int64_t) std::lround (nextSynth);
            for (int k = -P; k <= P; ++k)
            {
                const float w = 0.5f + 0.5f * std::cos ((float) kPi * (float) k / (float) P);
                const double src = (double) m.t + (double) k * ff;
                const int64_t i0 = (int64_t) std::floor (src);
                const float frac = (float) (src - (double) i0);
                const float v = inRing[(size_t) (i0 & ringMask)] * (1 - frac) + inRing[(size_t) ((i0 + 1) & ringMask)] * frac;
                if (ts + k < 0 || ts + k <= tIn - 1 - latency) continue; // posição já tocada (ou antes do início): não deixar resto
                const size_t o = (size_t) ((ts + k) & ringMask);
                outRing[o] += w * v;
                wRing[o] += w;
            }
            // Avança pela distância real até a próxima marca (com razão 1, a síntese cai exatamente nas marcas).
            const double step = std::max (1.0, (double) (marks[markHead + 1].t - m.t));
            nextSynth += step / (double) m.ratio;
        }
    }

    double sr = 44100;
    YinDetector yin;
    PitchCorrector corrector;
    StereoBiquad aaf, smooth;
    std::vector<float> inRing, outRing, wRing, lpRing, decBuf, decRing;
    int64_t decPos = 0;
    std::vector<Mark> marks;
    size_t markHead = 0;
    int hop = 256, maxPeriod = 630, latency = 2400, hopCount = 0, samplesInBlock = 0;
    int64_t tIn = 0, lastMark = 0;
    double nextSynth = 0;
    float ratio = 1, currentPeriod = 220;
    std::optional<double> blockHostTime;
    bool hostPlaying = false;
};
} // namespace milion::dsp
