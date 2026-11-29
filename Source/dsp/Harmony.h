#pragma once
#include "Effects.h"
#include "Pitch.h"
#include <juce_core/juce_core.h>
#include <vector>

namespace milion::dsp
{
// Modo de escuta das harmonias: serve para conferir as vozes extras sem a voz principal.
// Não é parâmetro: não vai para presets nem para o projeto, e volta ao normal ao reabrir.
enum class HarmonyListen { Normal = 0, OnlyHarmonies = 1, Solo2 = 2, Solo3 = 3, Solo4 = 4 };

// A voz principal soa? (some em qualquer modo de escuta)
inline bool harmonyListenKeepsMain (int mode) { return mode == (int) HarmonyListen::Normal; }
// A voz extra k (0 = 2ª voz) soa neste modo?
inline bool harmonyListenKeepsVoice (int mode, int k)
{
    return mode <= (int) HarmonyListen::OnlyHarmonies || mode == (int) HarmonyListen::Solo2 + k;
}

// Mistura das vozes extras: atraso "humano", volume e posição no estéreo de cada uma.
class HarmonyMixer
{
public:
    static constexpr int kVoices = HarmonySettings::kVoices;

    void prepare (double sampleRate, int maxBlock = 4096)
    {
        sr = sampleRate;
        maxN = std::max (1, maxBlock);
        for (auto& d : lines) d.prepare ((int) (0.08 * sr));
        reset();
    }
    void reset()
    {
        for (auto& d : lines) d.reset();
        for (size_t k = 0; k < (size_t) kVoices; ++k) { phase[k] = 0.31 * (double) k; gSm[k] = gain[k]; }
        gateFresh.fill (true);
    }

    // levelDb: volume da voz; pan: -1 (esquerda) a 1 (direita); humanize 0..1 (atraso e variação).
    void setVoice (int k, bool on, float levelDb, float pan, float humanize)
    {
        const size_t kk = (size_t) k;
        gain[kk] = on ? std::pow (10.0f, levelDb / 20.0f) : 0.0f;
        pans[kk] = std::clamp (pan, -1.0f, 1.0f);
        human[kk] = std::clamp (humanize, 0.0f, 1.0f);
    }

    // Soma as vozes (mono) no par estéreo. gates (opcional): um por voz, por amostra; 1 = trecho
    // com harmonia, 0 = sem (nullptr = sempre com). A passagem é uma rampa curta (kGateFadeMs),
    // para não dar clique.
    void process (const float* const* voices, float* l, float* r, int n, const float* const* gates = nullptr)
    {
        static const double rate[] = { 0.21, 0.27, 0.17 };
        const float step = 1.0f / (float) std::max (1.0, kGateFadeMs * 0.001 * sr);
        n = std::min (n, maxN); // o processador nunca passa blocos maiores que o preparado
        for (size_t k = 0; k < (size_t) kVoices; ++k)
        {
            const float* gate = gates != nullptr ? gates[k] : nullptr;
            if (gateFresh[k]) { gateSm[k] = gate != nullptr ? gate[0] : 1.0f; gateFresh[k] = false; }
            auto nextGate = [&] (int i)
            {
                const float t = gate != nullptr ? gate[i] : 1.0f;
                gateSm[k] = t > gateSm[k] ? std::min (t, gateSm[k] + step) : std::max (t, gateSm[k] - step);
                return gateSm[k];
            };
            const float g0 = gSm[k], g1 = gain[k];
            gSm[k] = g1;
            if (g0 < 1e-6f && g1 < 1e-6f) { for (int i = 0; i < n; ++i) { lines[k].push (voices[k][i]); nextGate (i); } continue; }
            const float ang = (pans[k] + 1.0f) * 0.25f * (float) kPi; // pan de potência constante
            const float pl = std::cos (ang), pr = std::sin (ang);
            // Cada voz entra um pouco atrasada (8-30 ms) e esse atraso oscila devagar, como outra pessoa cantando junto.
            const double base = human[k] * (0.008 + 0.007 * (double) k) * sr;
            const double wander = human[k] * 0.003 * sr;
            for (int i = 0; i < n; ++i)
            {
                lines[k].push (voices[k][i]);
                const double d = 1.0 + base + wander * (0.5 + 0.5 * std::sin (2.0 * kPi * phase[k]));
                phase[k] += rate[k] / sr; if (phase[k] >= 1.0) phase[k] -= 1.0;
                const float g = g0 + (g1 - g0) * (float) i / (float) n;
                const float v = lines[k].read ((float) d) * g * nextGate (i);
                l[i] += v * pl; r[i] += v * pr;
            }
        }
    }

    static constexpr double kGateFadeMs = 25.0;
    // Ganho atual dos trechos da voz k (0 = sem harmonia, 1 = com).
    float sectionGain (int k) const { return gateSm[(size_t) k]; }

private:
    double sr = 44100;
    int maxN = 4096;
    std::array<float, kVoices> gateSm { 1.0f, 1.0f, 1.0f };
    std::array<bool, kVoices> gateFresh { true, true, true };
    std::array<DelayLine, kVoices> lines;
    std::array<double, kVoices> phase {};
    std::array<float, kVoices> gain {}, gSm {}, pans {}, human {};
};

// Volume da voz principal com rampa curta (sem clique ao entrar e sair do modo de escuta).
class MainVoiceGate
{
public:
    void reset (bool open) { g = open ? 1.0f : 0.0f; }
    void process (float* const* data, int channels, int n, bool open)
    {
        const float target = open ? 1.0f : 0.0f;
        if (g == target && open) return;
        const float g0 = g;
        g = target;
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < n; ++i) data[c][i] *= g0 + (target - g0) * (float) (i + 1) / (float) n;
    }

private:
    float g = 1.0f;
};

// Trechos da música em que as harmonias tocam. As posições são em tempos (semínimas), como o
// "ppq" da DAW: assim os trechos acompanham a música mesmo se o andamento mudar.
// Cada voz extra tem a própria lista. Desligado (padrão), as harmonias tocam na faixa toda. Sem posição da DAW (parada, ou o app
// independente), também tocam sempre, como antes.
struct HarmonySection
{
    double start = 0, end = 0;
    bool operator== (const HarmonySection& o) const { return start == o.start && end == o.end; }
};

class HarmonySections
{
public:
    static constexpr int kMax = 256;
    static constexpr int kVoices = HarmonySettings::kVoices; // uma linha por voz extra (2ª, 3ª, 4ª)

    // Ordena, junta trechos que se encostam ou se cruzam e descarta os vazios.
    static std::vector<HarmonySection> normalised (std::vector<HarmonySection> v)
    {
        for (auto& s : v) { s.start = std::max (0.0, s.start); s.end = std::max (0.0, s.end); if (s.end < s.start) std::swap (s.start, s.end); }
        v.erase (std::remove_if (v.begin(), v.end(), [] (const HarmonySection& s) { return s.end - s.start < 1e-6; }), v.end());
        std::sort (v.begin(), v.end(), [] (const HarmonySection& a, const HarmonySection& b) { return a.start < b.start; });
        std::vector<HarmonySection> out;
        for (const auto& s : v)
        {
            if (! out.empty() && s.start <= out.back().end + 1e-6) out.back().end = std::max (out.back().end, s.end);
            else out.push_back (s);
        }
        if ((int) out.size() > kMax) out.resize ((size_t) kMax);
        return out;
    }

    // ---- Interface (thread de mensagens). voice: 0 = 2ª voz, 1 = 3ª, 2 = 4ª.
    void setEnabled (bool b) { enabled.store (b); }
    bool isEnabled() const { return enabled.load(); }
    void set (int voice, std::vector<HarmonySection> v)
    {
        if (voice < 0 || voice >= kVoices) return;
        v = normalised (std::move (v));
        auto& L = lanes[(size_t) voice];
        const juce::SpinLock::ScopedLockType sl (L.lock);
        L.count = (int) v.size();
        std::copy (v.begin(), v.end(), L.data.begin());
    }
    void setAll (const std::vector<HarmonySection>& v) { for (int k = 0; k < kVoices; ++k) set (k, v); }
    std::vector<HarmonySection> get (int voice) const
    {
        if (voice < 0 || voice >= kVoices) return {};
        const auto& L = lanes[(size_t) voice];
        const juce::SpinLock::ScopedLockType sl (L.lock);
        return { L.data.begin(), L.data.begin() + L.count };
    }
    bool allEmpty() const { for (int k = 0; k < kVoices; ++k) if (! get (k).empty()) return false; return true; }
    void clear() { setAll ({}); }

    // Tem harmonia neste tempo? (o fim do trecho já é "sem")
    static bool contains (const std::vector<HarmonySection>& v, double ppq)
    {
        auto it = std::upper_bound (v.begin(), v.end(), ppq, [] (double x, const HarmonySection& s) { return x < s.start; });
        return it != v.begin() && ppq < std::prev (it)->end;
    }

    // ---- Áudio: preenche gate[i] (1 = com, 0 = sem) da voz para n amostras a partir de ppq0,
    // andando ppqPerSample por amostra. Desligado ou com a lista em edição: devolve false e não
    // mexe em gate (quem chama usa "sempre com", ou o último estado no caso da edição).
    bool fill (int voice, double ppq0, double ppqPerSample, float* gate, int n) const
    {
        if (! enabled.load() || voice < 0 || voice >= kVoices) return false;
        const auto& L = lanes[(size_t) voice];
        const juce::SpinLock::ScopedTryLockType sl (L.lock);
        if (! sl.isLocked()) return false;
        const auto* b = L.data.data();
        const auto* e = b + L.count;
        for (int i = 0; i < n; ++i)
        {
            const double x = ppq0 + ppqPerSample * (double) i;
            const auto* it = std::upper_bound (b, e, x, [] (double v, const HarmonySection& s) { return v < s.start; });
            gate[i] = (it != b && x < (it - 1)->end) ? 1.0f : 0.0f;
        }
        return true;
    }

private:
    struct Lane
    {
        mutable juce::SpinLock lock;
        std::array<HarmonySection, kMax> data {};
        int count = 0;
    };
    std::array<Lane, kVoices> lanes;
    std::atomic<bool> enabled { false };
};
} // namespace milion::dsp
