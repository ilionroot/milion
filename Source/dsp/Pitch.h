#pragma once
#include "Biquad.h"
#include <juce_core/juce_core.h>
#include <vector>
#include <atomic>
#include <optional>
#include <array>
#include <algorithm>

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

    // analysisRate: taxa (aprox.) do sinal decimado. minInteg: janela mínima de integração (amostras decimadas).
    void prepare (double sampleRate, float minHz = 70.0f, float maxHz = 1100.0f, double analysisRate = 22050.0, int minInteg = 256)
    {
        decim = std::max (1, (int) std::lround (sampleRate / analysisRate));
        dsr = sampleRate / decim;
        tauMin = std::max (2, (int) std::floor (dsr / maxHz));
        tauMax = (int) std::ceil (dsr / minHz);
        integ = std::max (minInteg, tauMax / 2);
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
    float flatten = 0.0f;         // deriva: 0 = mantém os deslizes lentos, 1 = centra tudo no alvo
    bool enabled = true;
    bool forced = false;          // criada à mão (onde o detector não gerou nota)
    float vibrato = 1.0f;         // vibrato (oscilação rápida): 0 = reto, 1 = como cantou, 2 = o dobro
    float gainDb = 0.0f;          // volume da nota
    float formant = 0.0f;         // formante da nota (semitons, soma com o Formante geral)

    // Notas geradas a partir da afinação automática. Enquanto ninguém mexe, elas tocam exatamente
    // como no modo Automático; cada edição solta só o que foi editado.
    bool fromAuto = false;        // nasceu da automática: os vãos em volta também seguem a automática
    bool autoTarget = false;      // a automática escolhe a altura (target é só o que aparece na tela)
    bool autoShape = false;       // velocidade/humanizar/vibrato da automática; false = Deriva e Vibrato da nota

    static constexpr float kMaxGainDb = 12.f, kMaxFormant = 6.f, kMaxVibrato = 2.f;

    // Altura corrigida: a curva cantada se divide em deriva (lenta, < ~2,5 Hz) e vibrato (o resto).
    // sung = altura cantada agora, slow = a mesma altura passada pelo DriftFilter.
    float corrected (float sung, float slow) const
    {
        return target + (slow - detected) * (1.0f - flatten) + (sung - slow) * vibrato;
    }
};

// Separa a deriva (variação lenta da altura) do vibrato: dois passa-baixas de 1 polo em 2,5 Hz.
// Em 5,5 Hz (vibrato típico) sobra ~1/8 da oscilação; a deriva passa inteira. É reiniciado no
// começo de cada nota, para a escorregada de entrada não contaminar a nota toda.
struct DriftFilter
{
    static constexpr float kHz = 2.5f;
    float a = 0, b = 0;
    bool started = false;
    void reset() { started = false; }
    float process (float m, float dt)
    {
        if (! started) { a = b = m; started = true; return m; }
        const float k = 1.0f - std::exp (-2.0f * (float) kPi * kHz * dt);
        a += (m - a) * k;
        b += (a - b) * k;
        return b;
    }
};

class NoteStore
{
public:
    juce::SpinLock lock;
    std::vector<PitchNote> notes; // sempre ordenadas por início

    // Busca para o áudio: devolve false se o editor estiver mexendo nas notas agora.
    // followAuto (opcional): fora das notas, a voz segue a afinação automática? Sim sem nota nenhuma e
    // em volta das notas que nasceram da automática; não numa nota desligada nem em projetos antigos.
    bool find (double t, PitchNote& out, bool& found, bool* followAuto = nullptr)
    {
        const juce::SpinLock::ScopedTryLockType sl (lock);
        if (! sl.isLocked()) return false;
        found = false;
        if (followAuto != nullptr) *followAuto = notes.empty() || notes.front().fromAuto;
        auto it = std::upper_bound (notes.begin(), notes.end(), t, [] (double v, const PitchNote& n) { return v < n.start; });
        if (it != notes.begin())
        {
            --it;
            if (t <= it->end && it->enabled) { out = *it; found = true; }
            if (followAuto != nullptr) *followAuto = it->fromAuto && t > it->end;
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
    // Troca o áudio guardado por um arquivo inteiro (ex.: a voz separada na aba Separar), como se
    // tivesse sido gravado começando no tempo "startTime". Chamar na thread de mensagens, sem gravar.
    void loadAudio (const float* x, int n, double sampleRate, double startTime = 0.0)
    {
        armed.store (false);
        count.store (0);
        audioLen.store (0);
        audioStarted.store (false);
        audio.assign (x, x + std::max (0, n));
        audioSr = sampleRate;
        audioStart = startTime;
        audioLen.store (std::max (0, n));
        audioStarted.store (n > 0);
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
    // Cópia do áudio gravado (para a análise pYIN depois de parar de gravar).
    std::vector<float> copyAudio() const
    {
        if (! hasAudio()) return {};
        return std::vector<float> (audio.begin(), audio.begin() + audioLen.load());
    }
    double audioSampleRate() const { return audioSr; }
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
// Filtro de saltos em tempo real. O YIN às vezes erra a oitava (ou pega um sub-harmônico) por uma
// a três análises, sobretudo onde a voz é fraca, no começo e no fim das notas. Isso aparecia como
// "agulhas" que despencam na curva e dava um tranco curto no som (a correção e o PSOLA seguiam o erro).
// Regras: no começo de um trecho com voz, espera duas análises concordarem; depois disso, um salto
// maior que 3 semitons só vale se a nova altura se mantiver por ~25 ms. Até lá, segura a anterior.
class PitchGuard
{
public:
    static constexpr float jumpSemis = 3.0f, agreeSemis = 1.0f, confirmSec = 0.025f, holdGapSec = 0.06f;

    void reset() { have = false; prevRaw = -1; last = 0; pending = 0; settled = 0; gap = 1; }

    YinDetector::Result process (const YinDetector::Result& r, float dt)
    {
        if (! r.voiced)
        {
            gap += dt; prevRaw = -1; pending = 0;
            if (gap > holdGapSec) have = false;
            return r;
        }
        const float m = hzToMidi (r.hz);
        const bool agreesPrev = prevRaw >= 0 && std::abs (m - prevRaw) < agreeSemis;
        prevRaw = m;
        gap = 0;
        if (! have)
        {
            if (! agreesPrev) return {}; // primeira análise do trecho: ainda não dá para confiar
            have = true; last = m; pending = 0; settled = 0;
            return r;
        }
        settled += dt;
        // Perto do começo do trecho a altura ainda não firmou: aceita a mudança na hora.
        if (std::abs (m - last) <= jumpSemis || settled < confirmSec) { last = m; pending = 0; return r; }
        pending = agreesPrev ? pending + dt : dt;
        if (pending >= confirmSec) { last = m; pending = 0; settled = 0; return r; } // salto de verdade
        auto held = r;
        held.hz = midiToHz (last);
        return held;
    }

private:
    bool have = false;
    float prevRaw = -1, last = 0, pending = 0, settled = 0, gap = 1;
};

// Limpa a curva gravada para desenhar e dividir em notas. Fora do tempo real dá para olhar os dois
// lados: pedaços curtos (< 35 ms) que pulam mais de 3 semitons em relação aos vizinhos viram
// "sem voz", e ilhas de voz soltas com menos de 25 ms somem.
inline std::vector<CaptureFrame> cleanPitchTrace (std::vector<CaptureFrame> f)
{
    const size_t n = f.size();
    if (n < 2) return f;
    const double hop = std::clamp (f[1].time - f[0].time, 0.001, 0.02);
    constexpr double shortSec = 0.035, isolatedSec = 0.025, joinSec = 0.05;
    constexpr float jump = 3.0f;

    struct Run { size_t a, b; double dur; };
    std::vector<Run> runs;
    for (size_t i = 0; i < n;)
    {
        if (f[i].midi < 0) { ++i; continue; }
        size_t j = i;
        while (j + 1 < n && f[j + 1].midi >= 0 && f[j + 1].time - f[j].time < 0.03
               && std::abs (f[j + 1].midi - f[j].midi) < 1.0f)
            ++j;
        runs.push_back ({ i, j, f[j].time - f[i].time + hop });
        i = j + 1;
    }

    std::vector<bool> drop (runs.size(), false);
    for (size_t k = 0; k < runs.size(); ++k)
    {
        const auto& r = runs[k];
        if (r.dur >= shortSec) continue;
        const bool hasPrev = k > 0 && f[r.a].time - f[runs[k - 1].b].time < joinSec;
        const bool hasNext = k + 1 < runs.size() && f[runs[k + 1].a].time - f[r.b].time < joinSec;
        if (! hasPrev && ! hasNext) { drop[k] = r.dur < isolatedSec; continue; }
        // Compara com as pontas dos vizinhos firmes (os curtos não servem de referência).
        bool anyRef = false, near = false;
        if (hasPrev && runs[k - 1].dur >= shortSec)
        {
            anyRef = true;
            near = near || std::abs (f[r.a].midi - f[runs[k - 1].b].midi) <= jump;
        }
        if (hasNext && runs[k + 1].dur >= shortSec)
        {
            anyRef = true;
            near = near || std::abs (f[r.b].midi - f[runs[k + 1].a].midi) <= jump;
        }
        drop[k] = anyRef && ! near;
    }
    for (size_t k = 0; k < runs.size(); ++k)
        if (drop[k])
            for (size_t i = runs[k].a; i <= runs[k].b; ++i) f[i].midi = -1.0f;
    return f;
}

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

    void reset() { currentNote = -1; held = 0; corr = 0; centre = 0; unvoicedTime = 1; wasVoiced = false; lastFound = false; lastFollow = true; pinHeld = 0; pinStart = -1; drift.reset(); driftNoteStart = -1; noteGainDb = noteFormant = 0; }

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

            // A escolha da automática roda sempre, também no modo Manual: é a base das notas não editadas.
            {
                const int cand = nearestAllowed (ref, s.key, s.scaleMask);
                if (currentNote < 0) { currentNote = cand; held = 0; }
                else if (cand != currentNote && std::abs (ref - (float) cand) < std::abs (ref - (float) currentNote) - 0.2f)
                { currentNote = cand; held = 0; }
                held += dt;
            }
            // Puxa para "goal" com o jeito da automática (tolerância e vibrato preservado).
            auto pullTo = [&] (float goal)
            {
                const float d = goal - ref;
                const float tol = s.toleranceCents / 100.0f;
                const float fade = std::clamp ((std::abs (d) - tol) / 0.15f, 0.0f, 1.0f); // entra suave após a tolerância
                desired = d * fade;
                lastTarget = goal;
            };
            const float speed = s.speedMs * 0.001f;
            auto autoTau = [&] (float heldFor) { return speed * (1.0f + 4.0f * s.humanize * std::min (heldFor / 0.5f, 1.0f)); };
            float tau = std::max (speed, 0.01f);

            if (s.manual)
            {
                PitchNote n; bool found = false, follow = true;
                if (hostTime && store.find (*hostTime, n, found, &follow)) { lastFound = found; lastFollow = follow; lastNote = n; }
                else if (! hostTime)
                {
                    lastFound = false; // DAW parada: não há nota tocando
                    if (store.find (-1.0, n, found, &follow)) lastFollow = follow;
                }
                if (! lastFound || ! lastNote.autoShape || lastNote.autoTarget) pinStart = -1;
                if (lastFound && lastNote.autoShape)
                {
                    driftNoteStart = -1;
                    if (lastNote.autoTarget) { pullTo ((float) currentNote); tau = autoTau (held); }
                    else
                    {
                        // Altura escolhida à mão, com o mesmo jeito da automática.
                        if (lastNote.start != pinStart) { pinStart = lastNote.start; pinHeld = 0; }
                        pinHeld += dt;
                        pullTo (lastNote.target); tau = autoTau (pinHeld);
                    }
                    noteGainDb = lastNote.gainDb; noteFormant = lastNote.formant;
                }
                else if (lastFound)
                {
                    if (lastNote.start != driftNoteStart) { drift.reset(); driftNoteStart = lastNote.start; }
                    const float slow = drift.process (m, dt);
                    desired = lastNote.corrected (m, slow) - m;
                    lastTarget = m + desired;
                    noteGainDb = lastNote.gainDb; noteFormant = lastNote.formant;
                }
                else
                {
                    noteGainDb = 0; noteFormant = 0; driftNoteStart = -1;
                    if (lastFollow) { pullTo ((float) currentNote); tau = autoTau (held); }
                }
            }
            else { pullTo ((float) currentNote); tau = autoTau (held); }

            corr = tau <= 0.0005f ? desired : corr + (desired - corr) * (1.0f - std::exp (-dt / tau));
        }
        else
        {
            unvoicedTime += dt;
            if (unvoicedTime > 0.1f) { currentNote = -1; wasVoiced = false; }
            corr += (0.0f - corr) * (1.0f - std::exp (-dt / 0.05f));
            lastDetected = -1;
            drift.reset(); driftNoteStart = -1;
            // Volume/formante da nota continuam nas consoantes dentro dela (só a altura não existe).
            if (s.manual && hostTime)
            {
                PitchNote n; bool found = false;
                if (store.find (*hostTime, n, found)) { noteGainDb = found ? n.gainDb : 0; noteFormant = found ? n.formant : 0; }
            }
            else { noteGainDb = 0; noteFormant = 0; }
        }
        if (! s.manual) { noteGainDb = 0; noteFormant = 0; }
        return corr * s.amount + s.transpose;
    }

    float lastDetected = -1, lastTarget = -1;
    float noteGainDb = 0, noteFormant = 0; // da nota manual tocando agora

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
    float pinHeld = 0;      // há quanto tempo toca a nota editada atual
    double pinStart = -1;
    bool wasVoiced = false, lastFound = false, lastFollow = true;
    PitchNote lastNote;
    DriftFilter drift;
    double driftNoteStart = -1;
};

// ---------------------------------------------------------------------------------------------
// Harmonias: escolha das notas das vozes extras.

// Intervalos oferecidos para cada voz (na ordem do parâmetro). Graus da escala; a oitava é sempre 12 semitons.
enum class HarmonyInterval { OctaveDown = 0, SixthDown, FifthDown, FourthDown, ThirdDown, Unison,
                             ThirdUp, FourthUp, FifthUp, SixthUp, OctaveUp, Count };

inline int harmonyDegrees (int interval)
{
    static const int d[] = { 0, -5, -4, -3, -2, 0, 2, 3, 4, 5, 0 };
    return d[std::clamp (interval, 0, (int) HarmonyInterval::Count - 1)];
}

// Máscara usada pelas harmonias: na escala cromática não há "graus", então usa a maior do tom.
inline int harmonyMask (int mask) { return (mask == 0 || mask == 0xFFF) ? 0b101010110101 : mask; }

// Nota que fica "degrees" graus acima (ou abaixo) de "note" na escala (tom + máscara).
inline int diatonicShift (int note, int degrees, int key, int mask)
{
    mask = harmonyMask (mask);
    auto inScale = [&] (int n) { return ((mask >> (((n - key) % 12 + 12) % 12)) & 1) != 0; };
    int n = note;
    if (! inScale (n)) n = PitchCorrector::nearestAllowed ((float) n, key, mask);
    const int dir = degrees > 0 ? 1 : -1;
    for (int k = 0; k < std::abs (degrees); ++k)
        do n += dir; while (! inScale (n));
    return n;
}

inline int harmonyTarget (int leadNote, int interval, int key, int mask)
{
    if (interval == (int) HarmonyInterval::OctaveDown) return leadNote - 12;
    if (interval == (int) HarmonyInterval::OctaveUp) return leadNote + 12;
    if (interval == (int) HarmonyInterval::Unison) return leadNote;
    return diatonicShift (leadNote, harmonyDegrees (interval), key, mask);
}

struct HarmonyVoiceSettings { bool on = false; int interval = (int) HarmonyInterval::ThirdUp; float formantSemis = 0, humanize = 0.4f; };
struct HarmonySettings
{
    static constexpr int kVoices = 3;
    bool enabled = false, midi = false;
    int key = 4, scaleMask = 0xFFF;
    std::array<HarmonyVoiceSettings, kVoices> voices {};
};

// Decide, a cada análise, quantos semitons cada voz extra fica da voz cantada.
class HarmonyPlanner
{
public:
    static constexpr int kVoices = HarmonySettings::kVoices;

    void reset()
    {
        lead = -1; unvoiced = 1; started = false;
        shift.fill (0); smooth.fill (0); drift.fill (0); driftTarget.fill (0); driftTimer.fill (0);
        active.fill (false); targetMidi.fill (-1);
    }
    void noteOn (int note)  { if (note >= 0 && note < 128) held[(size_t) note] = true; }
    void noteOff (int note) { if (note >= 0 && note < 128) held[(size_t) note] = false; }
    void allNotesOff()      { held.fill (false); }
    int heldCount() const   { return (int) std::count (held.begin(), held.end(), true); }

    // detectedMidi < 0 = sem voz. leadShift: semitons aplicados na voz principal (afinação + transpor).
    void update (float detectedMidi, float leadShift, float dt, const HarmonySettings& s)
    {
        const bool voiced = detectedMidi > 0;
        std::array<float, kVoices> desired = smooth;
        std::array<bool, kVoices> want {};
        for (int k = 0; k < kVoices; ++k) want[(size_t) k] = s.enabled && s.voices[(size_t) k].on;

        if (voiced)
        {
            unvoiced = 0;
            const float heard = detectedMidi + leadShift; // a nota que sai da voz principal
            if (s.midi)
            {
                // Modo MIDI: as notas seguradas no teclado viram as vozes (da mais grave para a mais aguda).
                const int leadChrom = (int) std::lround (heard);
                int k = 0;
                for (int note = 0; note < 128 && k < kVoices; ++note)
                {
                    if (! held[(size_t) note] || note == leadChrom) continue;
                    while (k < kVoices && ! want[(size_t) k]) { active[(size_t) k] = false; targetMidi[(size_t) k] = -1; ++k; }
                    if (k >= kVoices) break;
                    desired[(size_t) k] = (float) (note - leadChrom) + leadShift;
                    active[(size_t) k] = true; targetMidi[(size_t) k] = (float) note;
                    ++k;
                }
                for (; k < kVoices; ++k) { active[(size_t) k] = false; targetMidi[(size_t) k] = -1; }
            }
            else
            {
                const int mask = harmonyMask (s.scaleMask);
                const int cand = PitchCorrector::nearestAllowed (heard, s.key, mask);
                if (lead < 0 || std::abs (heard - (float) cand) < std::abs (heard - (float) lead) - 0.3f) lead = cand;
                for (int k = 0; k < kVoices; ++k)
                {
                    const int t = harmonyTarget (lead, s.voices[(size_t) k].interval, s.key, mask);
                    desired[(size_t) k] = (float) (t - lead) + leadShift;
                    active[(size_t) k] = want[(size_t) k];
                    targetMidi[(size_t) k] = want[(size_t) k] ? (float) t : -1.0f;
                }
            }
            const float a = started ? 1.0f - std::exp (-dt / 0.012f) : 1.0f; // troca de nota com um leve deslize
            for (int k = 0; k < kVoices; ++k) smooth[(size_t) k] += (desired[(size_t) k] - smooth[(size_t) k]) * a;
            started = true;
        }
        else
        {
            unvoiced += dt;
            if (unvoiced > 0.15f) lead = -1;
            if (! s.midi) for (int k = 0; k < kVoices; ++k) active[(size_t) k] = want[(size_t) k];
        }

        // Humanizar: desafinação lenta e própria de cada voz (até ~14 cents).
        for (int k = 0; k < kVoices; ++k)
        {
            auto& t = driftTimer[(size_t) k];
            t -= dt;
            if (t <= 0) { driftTarget[(size_t) k] = rnd.nextFloat() * 2.0f - 1.0f; t = 0.35f + 0.4f * rnd.nextFloat(); }
            drift[(size_t) k] += (driftTarget[(size_t) k] - drift[(size_t) k]) * (1.0f - std::exp (-dt / 0.25f));
            const float cents = 14.0f * s.voices[(size_t) k].humanize * drift[(size_t) k];
            shift[(size_t) k] = std::clamp (smooth[(size_t) k] + cents / 100.0f, -14.0f, 14.0f);
        }
    }

    std::array<float, kVoices> shift {};       // semitons de cada voz em relação à entrada
    std::array<bool, kVoices> active {};       // a voz deve soar agora
    std::array<float, kVoices> targetMidi {};  // nota de cada voz (para a tela); -1 = nenhuma

private:
    std::array<bool, 128> held {};
    std::array<float, kVoices> smooth {}, drift {}, driftTarget {}, driftTimer {};
    int lead = -1;
    float unvoiced = 1;
    bool started = false;
    juce::Random rnd { 0x4d696c };
};

// ---------------------------------------------------------------------------------------------
// Afinador completo: detecção + correção + deslocamento PSOLA (mono, latência fixa).
// A mesma análise alimenta até 3 vozes extras (harmonias), cada uma com a própria síntese.
class PitchEngine
{
public:
    static constexpr int ringSize = 1 << 15, ringMask = ringSize - 1;
    static constexpr int kHarmony = HarmonySettings::kVoices;

    // Modo de baixa latência: análise mais curta (YIN a ~11 kHz, janela menor), saltos menores e voz a
    // partir de 100 Hz. A latência cai de ~49 ms para ~32 ms a 44,1 kHz, com detecção um pouco menos estável.
    static constexpr float normalMinHz = 70.0f, lowLatencyMinHz = 100.0f;

    void prepare (double sampleRate, bool lowLatencyMode = false)
    {
        sr = sampleRate;
        lowLatency = lowLatencyMode;
        const float minHz = lowLatency ? lowLatencyMinHz : normalMinHz;
        if (lowLatency) yin.prepare (sr, minHz, 1100.0f, 11025.0, 96);
        else            yin.prepare (sr, minHz);
        hop = lowLatency ? std::max (32, (int) std::lround (64.0 * sr / 44100.0))
                         : std::max (128, (int) std::lround (256.0 * sr / 44100.0));
        maxPeriod = (int) std::ceil (sr / minHz);
        latency = yin.windowFullRate() / 2 + 2 * maxPeriod + hop + 64;
        inRing.assign (ringSize, 0.f); lpRing.assign (ringSize, 0.f);
        for (auto& v : voices) { v.out.assign (ringSize, 0.f); v.w.assign (ringSize, 0.f); }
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
        std::fill (lpRing.begin(), lpRing.end(), 0.f);
        for (auto& v : voices)
        {
            std::fill (v.out.begin(), v.out.end(), 0.f); std::fill (v.w.begin(), v.w.end(), 0.f);
            v.next = 0; v.head = 0; v.synced = false;
        }
        aaf.reset(); smooth.reset();
        std::fill (decRing.begin(), decRing.end(), 0.f); decPos = 0;
        tIn = 0; hopCount = 0; lastMark = 0; marks.clear();
        corrector.reset(); guard.reset(); planner.reset(); ratio = 1; noteGain = 1; noteFormant = 0; currentPeriod = (float) (0.005 * sr);
        hRatio.fill (1); hGain.fill (0);
    }

    int getLatency() const { return latency; }
    bool isLowLatency() const { return lowLatency; }

    PitchCorrector::Settings settings;
    float formantSemis = 0;
    HarmonySettings harmony;
    NoteStore* notes = nullptr;
    PitchCapture* capture = nullptr;

    // Notas MIDI para o modo MIDI das harmonias (chamar na thread de áudio).
    void noteOn (int n) { planner.noteOn (n); }
    void noteOff (int n) { planner.noteOff (n); }
    void allNotesOff() { planner.allNotesOff(); }

    std::atomic<float> detectedMidi { -1 }, targetMidi { -1 }, shiftSemis { 0 };
    std::array<std::atomic<float>, kHarmony> harmonyMidi { -1.f, -1.f, -1.f };

    // Chame uma vez por bloco antes de process(): tempo da DAW no início do bloco.
    void setHostTime (std::optional<double> t, bool playing) { blockHostTime = t; hostPlaying = playing; samplesInBlock = 0; }

    // Processa um canal mono no lugar (saída atrasada em getLatency() amostras).
    // harm: se não for nulo, recebe as 3 vozes extras (mono, alinhadas com a voz principal).
    void process (float* x, int n, float* const* harm = nullptr)
    {
        harmonyRunning = harm != nullptr && harmony.enabled;
        std::array<float, 1 + kHarmony> ff {};
        ff[0] = std::pow (2.0f, formantSemis / 12.0f);
        for (int k = 0; k < kHarmony; ++k) ff[(size_t) k + 1] = std::pow (2.0f, harmony.voices[(size_t) k].formantSemis / 12.0f);

        for (int i = 0; i < n; ++i)
        {
            const float s = x[i];
            inRing[(size_t) (tIn & ringMask)] = s;
            lpRing[(size_t) (tIn & ringMask)] = smooth.ch[0].process (s);
            const float a = aaf.ch[0].process (s);
            if ((tIn % yin.decimation()) == 0) pushDecimated (a);
            ++tIn; ++samplesInBlock;

            if (++hopCount >= hop)
            {
                hopCount = 0;
                analyseHop();
                synthesise (0, ff[0]);
                for (int k = 1; k <= kHarmony; ++k)
                {
                    if (voiceSounding (k)) synthesise (k, ff[(size_t) k]);
                    else voices[(size_t) k].head = voices[0].head; // parada: não segura marcas antigas
                }
            }

            const int64_t tOut = tIn - 1 - latency; // atraso exato de "latency" amostras
            const size_t idx = (size_t) (tOut & ringMask);
            float y = 0;
            if (tOut >= 0)
            {
                const float w = voices[0].w[idx];
                y = w > 1e-4f ? voices[0].out[idx] / std::max (w, 0.35f) : inRing[idx];
            }
            voices[0].out[idx] = 0; voices[0].w[idx] = 0; // limpa mesmo antes do início, para nada sobrar até a volta
            x[i] = y;
            for (int k = 1; k <= kHarmony; ++k)
            {
                auto& v = voices[(size_t) k];
                const float w = v.w[idx];
                const float h = (tOut >= 0 && w > 1e-4f) ? v.out[idx] / std::max (w, 0.35f) : 0.0f;
                v.out[idx] = 0; v.w[idx] = 0;
                if (harm != nullptr) harm[k - 1][i] = harmonyRunning ? h : 0.0f;
            }
        }
    }

private:
    struct Mark
    {
        int64_t t; float period; float ratio;
        std::array<float, kHarmony> hRatio, hGain; // razão e volume de cada voz extra neste ponto
        float gain = 1, ff = 1;                     // volume e formante da nota manual (voz principal)
    };
    struct Voice { std::vector<float> out, w; double next = 0; size_t head = 0; bool synced = false; };

    bool voiceSounding (int k) const
    {
        return harmonyRunning && (harmony.voices[(size_t) k - 1].on || hGain[(size_t) k - 1] > 1e-3f);
    }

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
        const float dt = (float) hop / (float) sr;
        const auto r = guard.process (yin.analyse (decBuf.data()), dt);

        std::optional<double> ht;
        if (blockHostTime && hostPlaying) ht = *blockHostTime + (double) samplesInBlock / sr - (double) yin.windowFullRate() * 0.5 / sr;

        const float semis = corrector.update (r, dt, settings, ht, *notes);
        ratio = std::clamp (std::pow (2.0f, semis / 12.0f), 0.5f, 2.0f);
        shiftSemis.store (semis);
        {
            // Volume e formante por nota (edição manual), suavizados para não estalar na troca de nota.
            const float k = 1.0f - std::exp (-dt / 0.015f);
            noteGain += (dbToGain (corrector.noteGainDb) - noteGain) * k;
            noteFormant += (corrector.noteFormant - noteFormant) * k;
        }
        detectedMidi.store (corrector.lastDetected);
        targetMidi.store (corrector.lastTarget);

        if (harmonyRunning)
        {
            planner.update (r.voiced ? hzToMidi (r.hz) : -1.0f, semis, dt, harmony);
            for (int k = 0; k < kHarmony; ++k)
            {
                const size_t kk = (size_t) k;
                hRatio[kk] = std::clamp (std::pow (2.0f, planner.shift[kk] / 12.0f), 0.45f, 2.2f);
                // Volume: some nas pausas e diminui nas consoantes (que soam artificiais quando deslocadas).
                const float want = planner.active[kk] ? (r.voiced ? 1.0f : 0.25f) : 0.0f;
                const float tau = want > hGain[kk] ? 0.02f : 0.06f;
                hGain[kk] += (want - hGain[kk]) * (1.0f - std::exp (-dt / tau));
                harmonyMidi[kk].store (planner.active[kk] ? planner.targetMidi[kk] : -1.0f);
            }
        }
        else
        {
            hGain.fill (0);
            for (auto& h : harmonyMidi) h.store (-1);
        }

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
            marks.push_back ({ cand, period, ratio, hRatio, hGain, noteGain, std::pow (2.0f, noteFormant / 12.0f) });
            lastMark = cand;
        }
        // Descarta marcas muito antigas (as que nenhuma voz usa mais).
        size_t minHead = voices[0].head;
        for (auto& v : voices) minHead = std::min (minHead, v.head);
        if (minHead > 2048)
        {
            marks.erase (marks.begin(), marks.begin() + (long) minHead);
            for (auto& v : voices) v.head -= minHead;
        }
    }

    // voice 0 = voz principal; 1..3 = harmonias.
    void synthesise (int voice, float ff)
    {
        if (marks.empty()) return;
        auto& v = voices[(size_t) voice];
        const int64_t limit = tIn - yin.windowFullRate() / 2;
        if (! v.synced || (int64_t) v.next < tIn - latency + maxPeriod)
        {
            // (Re)sincroniza a síntese numa marca de análise: com razão 1 a saída fica idêntica à entrada.
            const int64_t want = tIn - latency + maxPeriod;
            v.head = std::min (v.head, marks.size() - 1);
            while (v.head + 1 < marks.size() && marks[v.head].t < want) ++v.head;
            v.next = (double) marks[v.head].t;
            v.synced = true; // logo após o reset "want" pode ser negativo: sem isso a síntese começaria fora das marcas
        }

        while (true)
        {
            // Marca de análise mais próxima do instante de síntese.
            while (v.head + 1 < marks.size() && std::abs ((double) marks[v.head + 1].t - v.next) <= std::abs ((double) marks[v.head].t - v.next))
                ++v.head;
            if (v.head + 1 >= marks.size()) break; // espera a próxima marca para saber o passo exato
            const Mark& m = marks[v.head];
            const float ffv = voice == 0 ? ff * m.ff : ff;
            const int P = std::max (16, (int) std::lround (m.period));
            if (m.t + (int64_t) (P * std::max (1.0f, ffv)) + 2 > limit || (int64_t) v.next + P > limit) break;

            const float r = voice == 0 ? m.ratio : m.hRatio[(size_t) voice - 1];
            const float g = voice == 0 ? m.gain : m.hGain[(size_t) voice - 1];
            const int64_t ts = (int64_t) std::lround (v.next);
            for (int k = -P; k <= P; ++k)
            {
                const float w = 0.5f + 0.5f * std::cos ((float) kPi * (float) k / (float) P);
                const double src = (double) m.t + (double) k * ffv;
                const int64_t i0 = (int64_t) std::floor (src);
                const float frac = (float) (src - (double) i0);
                const float val = inRing[(size_t) (i0 & ringMask)] * (1 - frac) + inRing[(size_t) ((i0 + 1) & ringMask)] * frac;
                if (ts + k < 0 || ts + k <= tIn - 1 - latency) continue; // posição já tocada (ou antes do início): não deixar resto
                const size_t o = (size_t) ((ts + k) & ringMask);
                v.out[o] += w * val * g;
                v.w[o] += w;
            }
            // Avança pela distância real até a próxima marca (com razão 1, a síntese cai exatamente nas marcas).
            const double step = std::max (1.0, (double) (marks[v.head + 1].t - m.t));
            v.next += step / (double) r;
        }
    }

    double sr = 44100;
    YinDetector yin;
    PitchGuard guard;
    PitchCorrector corrector;
    HarmonyPlanner planner;
    StereoBiquad aaf, smooth;
    std::vector<float> inRing, lpRing, decBuf, decRing;
    std::array<Voice, 1 + kHarmony> voices;
    int64_t decPos = 0;
    std::vector<Mark> marks;
    int hop = 256, maxPeriod = 630, latency = 2400, hopCount = 0, samplesInBlock = 0;
    int64_t tIn = 0, lastMark = 0;
    float ratio = 1, currentPeriod = 220, noteGain = 1, noteFormant = 0;
    std::array<float, kHarmony> hRatio { 1, 1, 1 }, hGain { 0, 0, 0 };
    bool harmonyRunning = false;
    std::optional<double> blockHostTime;
    bool hostPlaying = false, lowLatency = false;
};
// Divide a curva cantada (já limpa) em notas: mudança de mais de 3/4 de semitom ou pausa abre outra.
inline std::vector<PitchNote> segmentNotes (const std::vector<CaptureFrame>& frames)
{
    std::vector<PitchNote> out;
    if (frames.size() < 3) return out;
    const double hop = frames.size() > 1 ? std::max (0.002, frames[1].time - frames[0].time) : 0.006;

    // Mediana de 5 nos quadros com voz, para tirar picos de detecção.
    std::vector<float> m (frames.size(), -1.f);
    for (size_t i = 0; i < frames.size(); ++i)
    {
        if (frames[i].midi < 0) continue;
        std::vector<float> w;
        for (size_t k = i >= 2 ? i - 2 : 0; k <= std::min (frames.size() - 1, i + 2); ++k)
            if (frames[k].midi >= 0) w.push_back (frames[k].midi);
        std::nth_element (w.begin(), w.begin() + (long) w.size() / 2, w.end());
        m[i] = w[w.size() / 2];
    }

    size_t i = 0;
    while (i < frames.size())
    {
        if (m[i] < 0) { ++i; continue; }
        size_t j = i; double mean = m[i]; int cnt = 1;
        std::vector<float> vals { m[i] };
        while (j + 1 < frames.size())
        {
            const size_t k = j + 1;
            if (frames[k].time - frames[j].time > 0.06) break; // salto no tempo (corte ou loop)
            if (m[k] < 0)
            {
                // tolera pequenos buracos sem voz
                size_t look = k; while (look < frames.size() && m[look] < 0 && frames[look].time - frames[j].time < 0.05) ++look;
                if (look < frames.size() && m[look] >= 0 && std::abs (m[look] - mean) < 0.75) { j = look; continue; }
                break;
            }
            if (std::abs (m[k] - (float) mean) > 0.75f) break; // mudou de nota
            j = k; vals.push_back (m[k]);
            mean += (m[k] - mean) / ++cnt;
        }
        const double start = frames[i].time - hop * 0.5, end = frames[j].time + hop * 0.5;
        if (end - start >= 0.06)
        {
            std::nth_element (vals.begin(), vals.begin() + (long) vals.size() / 2, vals.end());
            PitchNote n;
            n.start = start; n.end = end;
            n.detected = vals[vals.size() / 2];
            n.target = std::round (n.detected);
            n.flatten = 0.3f;
            out.push_back (n);
        }
        i = j + 1;
    }
    return out;
}

// A altura que o afinador em tempo real detecta neste áudio, quadro a quadro (é a que a automática usa;
// o pYIN da tela é mais estável, mas pode divergir dela nas passagens).
inline std::vector<CaptureFrame> engineTrace (const float* x, int n, double sampleRate, double startTime)
{
    if (x == nullptr || n <= 0) return {};
    PitchEngine engine;
    NoteStore none;
    PitchCapture cap;
    engine.notes = &none; engine.capture = &cap;
    engine.settings.amount = 0;
    engine.prepare (sampleRate);
    cap.armed.store (true);
    std::vector<float> buf (512);
    for (int pos = 0; pos < n; pos += (int) buf.size())
    {
        const int len = std::min ((int) buf.size(), n - pos);
        std::copy (x + pos, x + pos + len, buf.begin());
        engine.setHostTime (startTime + pos / sampleRate, true);
        engine.process (buf.data(), len);
    }
    std::vector<CaptureFrame> out;
    out.reserve ((size_t) cap.size());
    for (int i = 0; i < cap.size(); ++i) out.push_back (cap[i]);
    return out;
}

// Nota que a automática escolhe em cada quadro (-1 = sem voz).
inline std::vector<float> autoTargets (const std::vector<CaptureFrame>& frames, PitchCorrector::Settings s)
{
    s.manual = false;
    std::vector<float> out (frames.size(), -1.f);
    if (frames.size() < 2) return out;
    const float hop = (float) std::clamp (frames[1].time - frames[0].time, 0.001, 0.02);
    PitchCorrector c;
    NoteStore none;
    for (size_t i = 0; i < frames.size(); ++i)
    {
        YinDetector::Result r;
        if (frames[i].midi >= 0) { r.hz = midiToHz (frames[i].midi); r.voiced = true; r.confidence = 1; }
        c.update (r, hop, s, std::nullopt, none);
        out[i] = c.lastTarget;
    }
    return out;
}

// Divide a gravação nas notas da afinação automática: abre outra quando a automática troca de nota,
// quando a voz muda mais de 3/4 de semitom ou numa pausa. Sem edição, tocam igual ao Automático.
inline std::vector<PitchNote> autoNotes (const std::vector<CaptureFrame>& frames, const PitchCorrector::Settings& s)
{
    if (frames.size() < 3) return {};
    constexpr double minLen = 0.06, maxGap = 0.05;
    const double hop = std::clamp (frames[1].time - frames[0].time, 0.001, 0.02);
    const auto targets = autoTargets (frames, s);

    struct Piece { double a, b; float target; std::vector<float> vals; };
    std::vector<Piece> ps;
    double mean = 0;
    for (size_t i = 0; i < frames.size(); ++i)
    {
        const float m = frames[i].midi;
        if (m < 0) continue;
        const double a = frames[i].time - hop * 0.5, b = frames[i].time + hop * 0.5;
        const bool same = ! ps.empty() && a - ps.back().b < maxGap && targets[i] == ps.back().target
                          && std::abs (m - (float) mean) <= 0.75f;
        if (! same) { ps.push_back ({ a, b, targets[i], {} }); mean = m; }
        auto& p = ps.back();
        p.b = b; p.vals.push_back (m);
        mean += (m - mean) / (double) p.vals.size();
    }

    // Pedaços curtos demais para editar se juntam ao vizinho colado (o de mesma nota, ou o mais longo).
    for (size_t i = 0; i < ps.size();)
    {
        if (ps[i].b - ps[i].a >= minLen) { ++i; continue; }
        const bool prev = i > 0 && ps[i].a - ps[i - 1].b < maxGap;
        const bool next = i + 1 < ps.size() && ps[i + 1].a - ps[i].b < maxGap;
        if (! prev && ! next) { ps.erase (ps.begin() + (long) i); continue; }
        size_t k = prev ? i - 1 : i; // junta ps[k] e ps[k + 1]
        if (prev && next)
        {
            const bool sameP = ps[i - 1].target == ps[i].target, sameN = ps[i + 1].target == ps[i].target;
            if (sameP != sameN ? sameN : ps[i + 1].vals.size() > ps[i - 1].vals.size()) k = i;
        }
        auto& x = ps[k]; auto& y = ps[k + 1];
        if (y.vals.size() > x.vals.size()) x.target = y.target;
        x.b = y.b;
        x.vals.insert (x.vals.end(), y.vals.begin(), y.vals.end());
        ps.erase (ps.begin() + (long) k + 1);
        i = k;
    }

    std::vector<PitchNote> out;
    for (auto& p : ps)
    {
        std::nth_element (p.vals.begin(), p.vals.begin() + (long) p.vals.size() / 2, p.vals.end());
        PitchNote n;
        n.start = p.a; n.end = p.b;
        n.detected = p.vals[p.vals.size() / 2];
        n.target = p.target;
        n.fromAuto = n.autoTarget = n.autoShape = true;
        n.flatten = 1.0f; n.vibrato = s.vibrato; // o equivalente da automática, se a pessoa mexer na Deriva/Vibrato
        out.push_back (n);
    }
    return out;
}

} // namespace milion::dsp
