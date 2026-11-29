#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace milion::dsp
{
// Detecção de tom a partir das alturas da voz (uma nota por vez).
//
// 1. Acha a afinação geral do cantor (média circular dos desvios em cents) e compensa antes de
//    arredondar: quem canta 40 cents abaixo não "espalha" cada nota em duas vizinhas.
// 2. Junta quadros seguidos e estáveis em notas; glissando, vibrato e notas muito curtas pesam pouco.
//    Cada nota pesa pela duração. A última nota antes de uma pausa conta como final de frase.
// 3. Escolhe o conjunto de 7 notas (escala maior e a sua relativa menor, que para a afinação são
//    iguais) que mais cobre o que foi cantado. A confiança vem da cobertura e da folga para o
//    segundo conjunto, e não da diferença entre maior e relativa menor.
// 4. Dentro do conjunto, maior ou menor sai do perfil de Temperley (Kostka-Payne) e dos finais de frase.
struct KeyCandidate
{
    int key = -1, scaleIndex = -1; // scaleIndex como em scales(): 1 = maior, 2 = menor natural
    float coverage = 0;            // fração da duração cantada dentro das 7 notas
};

struct KeyEstimate
{
    bool valid = false, confident = false;
    int key = -1, scaleIndex = -1;
    float confidence = 0;   // 0 a 1
    float tuningCents = 0;  // afinação geral do cantor em relação ao Lá 440
    float notesSeconds = 0; // duração somada das notas estáveis
    std::vector<KeyCandidate> candidates; // até 3, a melhor primeiro, cada uma de um conjunto de notas diferente
};

// Durações acumuladas por classe de altura. Pode somar várias análises.
struct PitchClassStats
{
    std::array<double, 12> dur {}, ends {};
    double total() const { double t = 0; for (auto v : dur) t += v; return t; }
    PitchClassStats& operator+= (const PitchClassStats& o)
    {
        for (size_t i = 0; i < 12; ++i) { dur[i] += o.dur[i]; ends[i] += o.ends[i]; }
        return *this;
    }
};

class KeyDetector
{
public:
    static constexpr int majorMask = 0b101010110101;

    // midis[i] é a altura (MIDI fracionário) do quadro frames[i]; quadros com números seguidos são
    // contíguos no tempo e um salto de número é uma pausa. frameSeconds é o passo entre quadros.
    static PitchClassStats collect (const std::vector<int>& frames, const std::vector<float>& midis,
                                    double frameSeconds, float* tuningCentsOut = nullptr)
    {
        PitchClassStats st;
        const size_t n = std::min (frames.size(), midis.size());
        if (n == 0) return st;

        double sn = 0, cs = 0;
        for (size_t i = 0; i < n; ++i)
        {
            const double a = 2.0 * pi * (midis[i] - std::round (midis[i]));
            sn += std::sin (a); cs += std::cos (a);
        }
        const double offset = std::atan2 (sn, cs) / (2.0 * pi); // em semitons, de -0.5 a 0.5
        if (tuningCentsOut != nullptr) *tuningCentsOut = (float) (offset * 100.0);

        struct Note { int pc; double sec; int lastFrame; };
        std::vector<Note> notes;
        size_t i = 0;
        while (i < n)
        {
            // Nota = quadros contíguos perto da média do trecho.
            size_t j = i + 1;
            double sum = midis[i] - offset, sumSq = sum * sum;
            while (j < n && frames[j] == frames[j - 1] + 1)
            {
                const double m = midis[j] - offset, mean = sum / (double) (j - i);
                if (std::abs (m - mean) > 0.6) break;
                sum += m; sumSq += m * m; ++j;
            }
            const double cnt = (double) (j - i), mean = sum / cnt;
            const double sd = std::sqrt (std::max (0.0, sumSq / cnt - mean * mean));
            if (cnt >= minNoteFrames && sd < 0.4)
            {
                const int pc = (((int) std::lround (mean)) % 12 + 12) % 12;
                notes.push_back ({ pc, cnt * frameSeconds, frames[j - 1] });
            }
            i = j;
        }

        const int pauseFrames = std::max (2, (int) std::lround (0.25 / frameSeconds));
        for (size_t k = 0; k < notes.size(); ++k)
        {
            st.dur[(size_t) notes[k].pc] += notes[k].sec;
            const bool phraseEnd = k + 1 == notes.size()
                || nextFrameAfter (frames, notes[k].lastFrame) - notes[k].lastFrame > pauseFrames;
            if (phraseEnd) st.ends[(size_t) notes[k].pc] += 1.0;
        }
        return st;
    }

    // Violão/base: cromagrama dos espectros de potência (quadros em ordem, FFT com bins de binHz).
    // Separa o harmônico do percussivo (HPSS por medianas: no tempo = notas sustentadas, na
    // frequência = palhetada e ruído) e soma só os picos da parte harmônica, já com a afinação
    // geral compensada. Cada quadro soma frameSeconds dividido entre as classes que soam nele.
    static PitchClassStats collectChroma (const std::vector<std::vector<float>>& specs, double binHz,
                                          double frameSeconds, float* tuningCentsOut = nullptr)
    {
        PitchClassStats st;
        const int T = (int) specs.size();
        if (T == 0 || binHz <= 0) return st;
        const int nb = (int) specs[0].size();
        const int lo = std::max (2, (int) std::ceil (100.0 / binHz)), hi = std::min (nb - 2, (int) (2000.0 / binHz));
        if (hi <= lo) return st;

        const int span = 8;
        std::vector<std::vector<float>> harm ((size_t) T, std::vector<float> ((size_t) nb, 0.f));
        std::vector<float> tmp;
        auto median = [&tmp]() { auto mid = tmp.begin() + (std::ptrdiff_t) (tmp.size() / 2); std::nth_element (tmp.begin(), mid, tmp.end()); return *mid; };
        for (int t = 0; t < T; ++t)
            for (int b = lo - 1; b <= hi + 1; ++b)
            {
                tmp.clear();
                for (int u = std::max (0, t - span); u <= std::min (T - 1, t + span); ++u) tmp.push_back (specs[(size_t) u][(size_t) b]);
                const float h = median();
                tmp.clear();
                for (int c = std::max (0, b - span); c <= std::min (nb - 1, b + span); ++c) tmp.push_back (specs[(size_t) t][(size_t) c]);
                const float pc = median();
                const float h2 = h * h, p2 = pc * pc;
                harm[(size_t) t][(size_t) b] = h2 + p2 > 0 ? specs[(size_t) t][(size_t) b] * h2 / (h2 + p2) : 0.f;
            }

        struct Peak { int t; double midi, mag; };
        std::vector<Peak> peaks;
        for (int t = 0; t < T; ++t)
        {
            const auto& h = harm[(size_t) t];
            float mx = 0; for (int b = lo; b <= hi; ++b) mx = std::max (mx, h[(size_t) b]);
            if (mx <= 0) continue;
            for (int b = lo; b <= hi; ++b)
            {
                const float v = h[(size_t) b];
                if (v < mx * 1.0e-3f || v <= h[(size_t) (b - 1)] || v < h[(size_t) (b + 1)]) continue;
                const double a = std::log (h[(size_t) (b - 1)] + 1e-30), c = std::log (v + 1e-30), d = std::log (h[(size_t) (b + 1)] + 1e-30);
                const double den = a - 2 * c + d, off = std::abs (den) > 1e-12 ? std::clamp (0.5 * (a - d) / den, -0.5, 0.5) : 0.0;
                const double hz = (b + off) * binHz;
                peaks.push_back ({ t, 69.0 + 12.0 * std::log2 (hz / 440.0), std::sqrt ((double) v) });
            }
        }
        if (peaks.empty()) return st;

        double sn = 0, cs = 0;
        for (auto& pk : peaks)
        {
            const double a = 2.0 * pi * (pk.midi - std::round (pk.midi));
            sn += pk.mag * std::sin (a); cs += pk.mag * std::cos (a);
        }
        const double offset = std::atan2 (sn, cs) / (2.0 * pi);
        if (tuningCentsOut != nullptr) *tuningCentsOut = (float) (offset * 100.0);

        std::vector<std::array<double, 12>> chroma ((size_t) T);
        for (auto& pk : peaks)
        {
            const double m = pk.midi - offset, dev = m - std::round (m);
            const int pcl = (((int) std::lround (m)) % 12 + 12) % 12;
            chroma[(size_t) pk.t][(size_t) pcl] += pk.mag * std::exp (-(dev * dev) / (2 * 0.2 * 0.2));
        }
        for (auto& c : chroma)
        {
            double sum = 0; for (auto v : c) sum += v;
            if (sum <= 0) continue;
            for (size_t i = 0; i < 12; ++i) st.dur[i] += frameSeconds * c[i] / sum;
        }
        return st;
    }

    static KeyEstimate estimate (const PitchClassStats& st)
    {
        KeyEstimate e;
        const double total = st.total();
        e.notesSeconds = (float) total;
        if (total <= 0) return e;

        double endsTotal = 0; for (auto v : st.ends) endsTotal += v;
        std::array<double, 12> share {}, endShare {};
        for (size_t p = 0; p < 12; ++p)
        {
            share[p] = st.dur[p] / total;
            endShare[p] = endsTotal > 0 ? st.ends[p] / endsTotal : 0.0;
        }

        // Um conjunto por tônica maior t (a relativa menor é t + 9).
        struct SetScore { int t; double coverage, rank; int key, scale; };
        std::vector<SetScore> sets;
        for (int t = 0; t < 12; ++t)
        {
            double cov = 0;
            for (int p = 0; p < 12; ++p)
                if ((majorMask >> ((p - t + 12) % 12)) & 1) cov += share[(size_t) p];

            const int rel = (t + 9) % 12;
            const double sMaj = corr (share, tkpMajor, t) + 0.6 * endShare[(size_t) t] + 0.3 * share[(size_t) t];
            const double sMin = corr (share, tkpMinor, rel) + 0.6 * endShare[(size_t) rel] + 0.3 * share[(size_t) rel];
            const bool minor = sMin > sMaj;
            sets.push_back ({ t, cov, cov + 0.05 * std::max (sMaj, sMin), minor ? rel : t, minor ? 2 : 1 });
        }
        std::sort (sets.begin(), sets.end(), [] (const SetScore& a, const SetScore& b) { return a.rank > b.rank; });

        for (size_t k = 0; k < 3; ++k)
            e.candidates.push_back ({ sets[k].key, sets[k].scale, (float) sets[k].coverage });

        int distinct = 0;
        for (auto s : share) if (s >= 0.03) ++distinct;

        const double cov = sets[0].coverage, margin = cov - sets[1].coverage;
        e.valid = true;
        e.key = sets[0].key; e.scaleIndex = sets[0].scale;
        const double coverageScore = std::clamp ((cov - 0.75) / 0.2, 0.0, 1.0);
        const double marginScore = std::clamp (margin / 0.06, 0.0, 1.0);
        const double amountScore = std::clamp (total / minSeconds, 0.0, 1.0) * std::clamp (distinct / 5.0, 0.0, 1.0);
        e.confidence = (float) (coverageScore * marginScore * amountScore);
        e.confident = cov >= 0.88 && margin >= 0.03 && total >= minSeconds && distinct >= 5;
        return e;
    }

    static KeyEstimate estimate (const std::vector<int>& frames, const std::vector<float>& midis, double frameSeconds)
    {
        float tuning = 0;
        auto e = estimate (collect (frames, midis, frameSeconds, &tuning));
        e.tuningCents = tuning;
        return e;
    }

    static constexpr double minSeconds = 2.0; // de notas estáveis, para afirmar o tom
    static constexpr int minNoteFrames = 3;   // ~70 ms com passo de 1024 em 44,1-48 kHz

private:
    static constexpr double pi = 3.14159265358979323846;

    // Perfis de Temperley (Kostka-Payne), melhores que os de Krumhansl em música popular.
    static constexpr double tkpMajor[12] = { 0.748, 0.060, 0.488, 0.082, 0.670, 0.460, 0.096, 0.715, 0.104, 0.366, 0.057, 0.400 };
    static constexpr double tkpMinor[12] = { 0.712, 0.084, 0.474, 0.618, 0.049, 0.460, 0.105, 0.747, 0.404, 0.067, 0.133, 0.330 };

    static int nextFrameAfter (const std::vector<int>& frames, int f)
    {
        const auto it = std::upper_bound (frames.begin(), frames.end(), f);
        return it == frames.end() ? f + 1 : *it;
    }

    static double corr (const std::array<double, 12>& h, const double* prof, int key)
    {
        double mx = 0, my = 0;
        for (int i = 0; i < 12; ++i) { mx += h[(size_t) i]; my += prof[i]; }
        mx /= 12; my /= 12;
        double num = 0, dx = 0, dy = 0;
        for (int i = 0; i < 12; ++i)
        {
            const double a = h[(size_t) ((i + key) % 12)] - mx, b = prof[i] - my;
            num += a * b; dx += a * a; dy += b * b;
        }
        return num / std::sqrt (std::max (1e-12, dx * dy));
    }
};
} // namespace milion::dsp
