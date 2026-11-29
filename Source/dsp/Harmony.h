#pragma once
#include "Effects.h"
#include "Pitch.h"

namespace milion::dsp
{
// Mistura das vozes extras: atraso "humano", volume e posição no estéreo de cada uma.
class HarmonyMixer
{
public:
    static constexpr int kVoices = HarmonySettings::kVoices;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& d : lines) d.prepare ((int) (0.08 * sr));
        reset();
    }
    void reset()
    {
        for (auto& d : lines) d.reset();
        for (size_t k = 0; k < (size_t) kVoices; ++k) { phase[k] = 0.31 * (double) k; gSm[k] = gain[k]; }
    }

    // levelDb: volume da voz; pan: -1 (esquerda) a 1 (direita); humanize 0..1 (atraso e variação).
    void setVoice (int k, bool on, float levelDb, float pan, float humanize)
    {
        const size_t kk = (size_t) k;
        gain[kk] = on ? std::pow (10.0f, levelDb / 20.0f) : 0.0f;
        pans[kk] = std::clamp (pan, -1.0f, 1.0f);
        human[kk] = std::clamp (humanize, 0.0f, 1.0f);
    }

    // Soma as vozes (mono) no par estéreo.
    void process (const float* const* voices, float* l, float* r, int n)
    {
        static const double rate[] = { 0.21, 0.27, 0.17 };
        for (size_t k = 0; k < (size_t) kVoices; ++k)
        {
            const float g0 = gSm[k], g1 = gain[k];
            gSm[k] = g1;
            if (g0 < 1e-6f && g1 < 1e-6f) { for (int i = 0; i < n; ++i) lines[k].push (voices[k][i]); continue; }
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
                const float v = lines[k].read ((float) d) * g;
                l[i] += v * pl; r[i] += v * pr;
            }
        }
    }

private:
    double sr = 44100;
    std::array<DelayLine, kVoices> lines;
    std::array<double, kVoices> phase {};
    std::array<float, kVoices> gain {}, gSm {}, pans {}, human {};
};
} // namespace milion::dsp
