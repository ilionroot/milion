#pragma once
#include "Biquad.h"
#include "../Parameters.h"
#include <vector>
#include <random>
#include <complex>
#include <cstdint>

namespace milion::dsp
{
// Linha de atraso com leitura fracionária.
struct DelayLine
{
    std::vector<float> buf;
    int mask = 0, w = 0;

    void prepare (int maxSamples)
    {
        int size = 1;
        while (size < maxSamples + 4) size <<= 1;
        buf.assign ((size_t) size, 0.f); mask = size - 1; w = 0;
    }
    void reset() { std::fill (buf.begin(), buf.end(), 0.f); w = 0; }
    inline void push (float x) { buf[(size_t) w] = x; w = (w + 1) & mask; }
    inline float read (float delay) const // delay >= 1 amostra
    {
        const float rp = (float) w - delay;
        const int i0 = (int) std::floor (rp);
        const float f = rp - (float) i0;
        const float a = buf[(size_t) (i0 & mask)], b = buf[(size_t) ((i0 + 1) & mask)];
        return a + f * (b - a);
    }
    inline float readInt (int delay) const { return buf[(size_t) ((w - 1 - delay) & mask)]; } // atraso exato de 'delay' amostras
};

// ---------------------------------------------------------------------------------------------
// Movimento aleatório suave (-1..1): vai de um ponto sorteado a outro com curva de cosseno, num
// ritmo que também varia um pouco. Usado na modulação do reverb e na dobra: ao contrário de um
// seno, não se repete, então o ouvido não percebe um "balanço" periódico.
struct SmoothRandom
{
    void seed (uint32_t s) { state = s ? s : 1u; a = next(); b = next(); phase = 0; }
    void setRate (double sampleRate, double hz) { inc = hz / sampleRate; }
    inline float process()
    {
        phase += inc * stretch;
        if (phase >= 1.0)
        {
            phase -= 1.0;
            a = b; b = next();
            stretch = 0.7 + 0.6 * (0.5 + 0.5 * next()); // cada trecho dura entre 0,6 e 1,4 período
        }
        const float p = (float) phase, w = p * p * (3.0f - 2.0f * p); // curva suave (smoothstep), sem cosseno
        return a + (b - a) * w;
    }
    // Maior inclinação possível (por amostra) para amplitude 1: |b-a| <= 2, smoothstep tem inclinação
    // máxima 1,5, e o trecho mais curto dura 1/1,3 do período.
    double maxSlopePerSample() const { return 2.0 * 1.5 * inc * 1.3; }

private:
    float next() // -1..1, gerador congruente (determinístico, sem alocação)
    {
        state = state * 1664525u + 1013904223u;
        return (float) ((double) (state >> 8) / 8388607.5 - 1.0);
    }
    uint32_t state = 1;
    float a = 0, b = 0;
    double phase = 0, inc = 0.0001, stretch = 1.0;
};

// ---------------------------------------------------------------------------------------------
// Textura / rouquidão: satura só a faixa da aspereza vocal, com anti-aliasing por antiderivada (ADAA).
class Grit
{
public:
    void prepare (double sampleRate) { sr = sampleRate; reset(); }
    void reset() { for (auto& b : band) b.reset(); env.reset(); prevX.fill (0); prevF.fill (0); }

    // Q do filtro da faixa a partir da "Largura".
    static double bandQ (float width) { return 1.4 / std::max (0.3f, width); }
    // Curva de saturação da faixa (sem anti-aliasing), com ganho de pequeno sinal 1. Para o gráfico.
    static float transfer (float b, float drive01, float character01)
    {
        const float g = dbToGain (drive01 * 30.0f), bias = 0.35f * character01;
        return (std::tanh (g * (b + bias)) - std::tanh (g * bias)) / g;
    }

    void set (float freq, float width, float drive01, float character01, float dynamic01, float blend01)
    {
        const double q = bandQ (width);
        for (auto& b : band) b.set (BiquadCoeffs::bandPass (sr, freq, q));
        drive = drive01; bias = 0.35f * character01; dyn = dynamic01; blend = blend01;
        env.setTimes (sr, 5.0, 120.0);
    }

    void process (float* const* data, int numCh, int n)
    {
        if (blend <= 0.0001f) return;
        const float baseDb = drive * 30.0f;
        for (int i = 0; i < n; ++i)
        {
            float pk = 0;
            for (int c = 0; c < numCh; ++c) pk = std::max (pk, std::abs (data[c][i]));
            const float e = std::clamp ((gainToDb (env.process (pk)) + 40.0f) / 40.0f, 0.0f, 1.0f);
            // Dinâmica: frases mais fortes ganham mais rouquidão (como numa voz real).
            const float g = dbToGain (baseDb * (1.0f + dyn * (e - 0.5f)));

            for (int c = 0; c < std::min (numCh, 2); ++c)
            {
                const float b = band[(size_t) c].process (data[c][i]);
                const float x = g * (b + bias);
                const float F = logCosh (x);
                const float dx = x - prevX[(size_t) c];
                // ADAA de 1ª ordem: média da tanh entre amostras = (F(x)-F(x-1))/(x-(x-1)).
                const float t = std::abs (dx) > 1.0e-4f ? (F - prevF[(size_t) c]) / dx : std::tanh (0.5f * (x + prevX[(size_t) c]));
                prevX[(size_t) c] = x; prevF[(size_t) c] = F;
                const float s = (t - std::tanh (g * bias)) / g; // ganho de pequeno sinal = 1
                data[c][i] += blend * (s - b);                  // troca a banda limpa pela saturada
            }
        }
    }

private:
    static float logCosh (float x)
    {
        const float a = std::abs (x);
        return a + std::log1p (std::exp (-2.0f * a)) - 0.69314718f;
    }

    double sr = 44100;
    std::array<Biquad, 2> band;
    EnvelopeFollower env;
    std::array<float, 2> prevX {}, prevF {};
    float drive = 0.35f, bias = 0.1f, dyn = 0.5f, blend = 0.3f;
};

// ---------------------------------------------------------------------------------------------
// Doubler: duas cópias levemente desafinadas e atrasadas, abertas em L/R. A desafinação e o atraso
// de cada cópia andam por movimento aleatório lento (não um seno), e o volume varia um pouco, como
// um segundo take cantado: sem o "balanço" periódico de chorus em notas longas.
class Doubler
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& d : lines) d.prepare ((int) (0.12 * sr));
        for (auto& f : hp) f.set (BiquadCoeffs::highPass (sr, 180.0, 0.707));
        for (auto& f : lp) f.set (BiquadCoeffs::lowPass (sr, 9000.0, 0.707));
        static const double rate[2] = { 0.61, 0.83 }, lvlRate[2] = { 0.37, 0.29 };
        for (size_t k = 0; k < 2; ++k)
        {
            drift[k].seed (0x1234567u + 977u * (uint32_t) k); drift[k].setRate (sr, rate[k]);
            level[k].seed (0x7654321u + 131u * (uint32_t) k); level[k].setRate (sr, lvlRate[k]);
        }
        reset();
    }
    void reset() { for (auto& d : lines) d.reset(); for (auto& f : hp) f.reset(); for (auto& f : lp) f.reset(); }

    void set (float amount01, float width01, float detuneCents, float delayMs)
    {
        amount = amount01; width = width01; cents = detuneCents; baseMs = delayMs;
    }

    // Excursão do atraso (amostras) que dá no máximo "cents" de desvio de afinação: o desvio é a
    // inclinação do atraso, e a maior inclinação do movimento aleatório é conhecida.
    double excursionSamples (size_t k) const
    {
        const double dev = std::pow (2.0, cents / 1200.0) - 1.0;
        return 2.0 * dev / drift[k].maxSlopePerSample();
    }
    // Atraso atual da cópia k (amostras): para os testes.
    double currentDelay (size_t k) const { return lastDelay[k]; }

    // data deve ter 2 canais.
    void process (float* const* data, int n)
    {
        if (amount <= 0.0001f) return;
        const std::array<float, 2> mult { 1.0f, 1.37f };
        const std::array<double, 2> exc { excursionSamples (0), excursionSamples (1) };
        for (int i = 0; i < n; ++i)
        {
            const float mono = 0.5f * (data[0][i] + data[1][i]);
            std::array<float, 2> v {};
            for (size_t k = 0; k < 2; ++k)
            {
                lines[k].push (mono);
                const double dly = baseMs * mult[k] * 0.001 * sr + exc[k] * 0.5 * (1.0 + drift[k].process());
                lastDelay[k] = dly;
                const float s = lines[k].read ((float) std::max (2.0, dly));
                const float g = 1.0f + 0.08f * level[k].process(); // ~±0,7 dB
                v[k] = g * lp[k].process (hp[k].process (s));
            }
            const float panL = 0.5f + 0.5f * width, panR = 0.5f - 0.5f * width;
            data[0][i] += amount * (v[0] * panL + v[1] * panR);
            data[1][i] += amount * (v[0] * panR + v[1] * panL);
        }
    }

private:
    double sr = 44100;
    std::array<DelayLine, 2> lines;
    std::array<Biquad, 2> hp, lp;
    std::array<SmoothRandom, 2> drift, level;
    std::array<double, 2> lastDelay { 0, 0 };
    float amount = 0.25f, width = 0.8f, cents = 8, baseMs = 18;
};

// ---------------------------------------------------------------------------------------------
// Chorus estéreo: duas linhas moduladas em quadratura (L/R), com mistura e abertura.
class Chorus
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& d : lines) d.prepare ((int) (0.05 * sr));
        reset();
    }
    void reset() { for (auto& d : lines) d.reset(); phase = 0; }
    enum Mode { ChorusMode = 0, Flanger, Phaser, Vibrato };
    void set (float rateHz, float depth01, float mix01, float width01, int modMode = ChorusMode)
    { rate = rateHz; depth = depth01; mix = mix01; width = width01; mode = modMode; }

    void process (float* const* data, int n)
    {
        if (mix <= 0.0001f) return;
        if (mode == Phaser) { processPhaser (data, n); return; }
        const double base = (mode == Flanger ? 0.001 : mode == Vibrato ? 0.005 : 0.007) * sr;
        const double dep = (mode == Flanger ? (0.0003 + 0.0037 * depth) : mode == Vibrato ? (0.0003 + 0.0050 * depth)
                                            : (0.0005 + 0.0045 * depth)) * sr;
        const float fbk = mode == Flanger ? 0.55f : 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float l = data[0][i], r = data[1][i];
            lines[0].push (l + fbk * fbState[0]); lines[1].push (r + fbk * fbState[1]);
            const double sL = std::sin (2.0 * kPi * phase);
            const double sR = mode == Vibrato ? sL : std::sin (2.0 * kPi * (phase + 0.25)); // vibrato: igual nos dois lados
            phase += rate / sr; if (phase >= 1.0) phase -= 1.0;
            const float wl = lines[0].read ((float) (base + dep * (0.5 + 0.5 * sL)));
            const float wr = lines[1].read ((float) (base + dep * (0.5 + 0.5 * sR)));
            fbState[0] = wl; fbState[1] = wr;
            if (mode == Vibrato)
            {
                // Vibrato: só o sinal modulado (mistura controla quanto).
                data[0][i] = l + (wl - l) * mix; data[1][i] = r + (wr - r) * mix;
                continue;
            }
            // Abertura: 0 = molhado no centro, 1 = L e R separados.
            const float m = 0.5f * (wl + wr);
            const float ol = m + (wl - m) * width, orr = m + (wr - m) * width;
            data[0][i] = l * (1.0f - 0.5f * mix) + ol * mix;
            data[1][i] = r * (1.0f - 0.5f * mix) + orr * mix;
        }
    }

private:
    // Phaser: 6 all-pass de 1ª ordem por canal com frequência varrida pelo LFO.
    void processPhaser (float* const* data, int n)
    {
        const double lo = 200.0, hi = 200.0 + 3000.0 * depth;
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < 2; ++c)
            {
                const double s = std::sin (2.0 * kPi * (phase + (c == 1 ? 0.25 * width : 0.0)));
                const double f = lo * std::pow (hi / lo, 0.5 + 0.5 * s);
                const float a = (float) ((std::tan (kPi * f / sr) - 1.0) / (std::tan (kPi * f / sr) + 1.0));
                float x = data[c][i] + 0.5f * phFb[(size_t) c];
                for (auto& st : phSt[(size_t) c]) { const float y = a * x + st.x1 - a * st.y1; st.x1 = x; st.y1 = y; x = y; }
                phFb[(size_t) c] = x;
                data[c][i] = data[c][i] * (1.0f - 0.5f * mix) + x * 0.5f * mix; // seco + defasado = entalhes
            }
            phase += rate / sr; if (phase >= 1.0) phase -= 1.0;
        }
    }

    double sr = 44100, phase = 0;
    std::array<DelayLine, 2> lines;
    float rate = 0.8f, depth = 0.5f, mix = 0.4f, width = 1.0f;
    int mode = ChorusMode;
    std::array<float, 2> fbState {}, phFb {};
    struct ApState { float x1 = 0, y1 = 0; };
    std::array<std::array<ApState, 6>, 2> phSt {};
};

// ---------------------------------------------------------------------------------------------
// Delay estéreo com filtros nas repetições, ping-pong e ducking pelo sinal seco.
class StereoDelay
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& d : lines) d.prepare ((int) (4.2 * sr));
        reset();
    }
    void reset() { for (auto& d : lines) d.reset(); for (auto& f : hp) f.reset(); for (auto& f : lp) f.reset(); smoothedDelay = -1; }

    enum Mode { Digital = 0, Tape, Analog, Reverse };

    // Fita e analógico escurecem as repetições: o corte de agudos usado nunca passa de 5,5 / 3 kHz.
    static float effectiveLowPassHz (float lpHz, int delayMode)
    {
        return delayMode == Tape ? std::min (lpHz, 5500.f) : delayMode == Analog ? std::min (lpHz, 3000.f) : lpHz;
    }

    void set (float delayMs, float feedback01, bool pingPong, float hpHz, float lpHz, int delayMode = Digital)
    {
        mode = delayMode;
        // O reverso lê blocos de trás para frente e precisa de até 2x o tempo no buffer.
        const double maxD = mode == Reverse ? 2.0 * sr : 4.0 * sr;
        targetDelay = (float) std::clamp (delayMs * 0.001 * sr, 1.0, maxD);
        fb = feedback01; pp = pingPong;
        const float lpEff = effectiveLowPassHz (lpHz, mode);
        for (auto& f : hp) f.set (BiquadCoeffs::highPass (sr, hpHz, 0.707));
        for (auto& f : lp) f.set (BiquadCoeffs::lowPass (sr, lpEff, 0.707));
    }

    // Lê in[] (2 canais) e escreve o retorno molhado em wet[] (2 canais). duck[] = ganho por amostra.
    void process (const float* const* in, float* const* wet, const float* duck, int n)
    {
        if (smoothedDelay < 0) smoothedDelay = targetDelay;
        const float glide = onePoleCoef (sr, 80.0);
        for (int i = 0; i < n; ++i)
        {
            smoothedDelay = targetDelay + glide * (smoothedDelay - targetDelay);
            float l, r;
            if (mode == Reverse)
            {
                // Duas cabeças lendo de trás para frente, defasadas meio bloco, com janelas que somam 1.
                const float Lb = std::max (64.0f, smoothedDelay);
                l = r = 0;
                for (int k = 0; k < 2; ++k)
                {
                    float ph = (float) std::fmod (revPhase + k * 0.5 * Lb, (double) Lb);
                    const float w = std::pow (std::sin ((float) kPi * ph / Lb), 2.0f);
                    const float d = 2.0f * ph + 1.0f;
                    l += w * lines[0].read (d);
                    r += w * lines[1].read (d);
                }
                revPhase += 1.0; if (revPhase >= Lb) revPhase -= Lb;
            }
            else
            {
                float d = smoothedDelay;
                if (mode == Tape || mode == Analog)
                {
                    // Wow (lento) e flutter (rápido) da fita; analógico só um leve balanço.
                    const double wow = std::sin (2.0 * kPi * modPh[0]), flut = std::sin (2.0 * kPi * modPh[1]);
                    d += (float) (smoothedDelay * (mode == Tape ? 0.0025 * wow + 0.0006 * flut : 0.0008 * wow));
                    modPh[0] += 0.55 / sr; modPh[1] += 6.3 / sr;
                    if (modPh[0] >= 1) modPh[0] -= 1; if (modPh[1] >= 1) modPh[1] -= 1;
                }
                l = lines[0].read (std::max (1.0f, d)); r = lines[1].read (std::max (1.0f, d));
            }
            float fl = lp[0].process (hp[0].process (l)), fr = lp[1].process (hp[1].process (r));
            if (mode == Tape || mode == Analog)
            {
                const float k = mode == Tape ? 1.4f : 1.15f; // saturação nas repetições
                fl = std::tanh (fl * k) / k; fr = std::tanh (fr * k) / k;
            }
            if (pp)
            {
                const float mono = 0.5f * (in[0][i] + in[1][i]);
                lines[0].push (mono + fr * fb);
                lines[1].push (fl * fb);
            }
            else
            {
                lines[0].push (in[0][i] + fl * fb);
                lines[1].push (in[1][i] + fr * fb);
            }
            wet[0][i] = fl * duck[i];
            wet[1][i] = fr * duck[i];
        }
    }

private:
    double sr = 44100;
    std::array<DelayLine, 2> lines;
    std::array<Biquad, 2> hp, lp;
    float targetDelay = 1000, smoothedDelay = -1, fb = 0.25f;
    bool pp = true;
    int mode = Digital;
    double revPhase = 0;
    std::array<double, 2> modPh { 0.0, 0.3 };
};

// ---------------------------------------------------------------------------------------------
// ---------------------------------------------------------------------------------------------
// Decaimento em três faixas (Jot e Chaigne): o ganho que uma linha de atraso de "len" amostras aplica
// por volta para que graves, médios e agudos caiam 60 dB nos tempos pedidos. Duas prateleiras de 1ª
// ordem (grave e aguda) em volta do ganho dos médios; a resposta fica sempre entre os três ganhos,
// então nunca passa de 1 (estável).
struct DecayFilter
{
    static float gainFor (double sr, double len, double rt60) { return (float) std::pow (10.0, -3.0 * len / (sr * std::max (0.05, rt60))); }

    void set (double sr, double len, double tLow, double tMid, double tHigh, double fLow, double fHigh)
    {
        gMid = gainFor (sr, len, tMid);
        const double kL = (double) gainFor (sr, len, tLow) / gMid, kH = (double) gainFor (sr, len, tHigh) / gMid;
        // Prateleira grave: H(s) = (s + w*sqrt(k)) / (s + w/sqrt(k)); aguda: (sqrt(k)*s + w) / (s/sqrt(k) + w).
        // Transformada bilinear com a frequência pré-distorcida (w = tan(pi f / sr)).
        {
            const double w = std::tan (kPi * std::min (fLow, sr * 0.45) / sr), sk = std::sqrt (kL);
            design (1.0, w * sk, 1.0, w / sk, lo);
        }
        {
            const double w = std::tan (kPi * std::min (fHigh, sr * 0.45) / sr), sk = std::sqrt (kH);
            design (sk, w, 1.0 / sk, w, hi);
        }
    }
    void reset() { lo.x1 = lo.y1 = hi.x1 = hi.y1 = 0; }
    inline float process (float x) { return hi.run (lo.run (x * gMid)); }

    // Resposta (ganho linear) numa frequência: para os testes e o gráfico.
    double magnitude (double sr, double f) const
    {
        const std::complex<double> z = std::polar (1.0, -2.0 * kPi * f / sr);
        auto h = [&] (const Stage& s) { return ((double) s.b0 + (double) s.b1 * z) / (1.0 + (double) s.a1 * z); };
        return std::abs ((double) gMid * h (lo) * h (hi));
    }

private:
    struct Stage
    {
        float b0 = 1, b1 = 0, a1 = 0, x1 = 0, y1 = 0;
        inline float run (float x) { const float y = b0 * x + b1 * x1 - a1 * y1; x1 = x; y1 = y; return y; }
    };
    // H(s) = (nb1*s + nb0) / (na1*s + na0)  ->  digital, com s = (1 - z^-1) / (1 + z^-1).
    static void design (double nb1, double nb0, double na1, double na0, Stage& s)
    {
        const double a0 = na0 + na1;
        s.b0 = (float) ((nb0 + nb1) / a0); s.b1 = (float) ((nb0 - nb1) / a0); s.a1 = (float) ((na0 - na1) / a0);
    }
    float gMid = 1;
    Stage lo, hi;
};

// ---------------------------------------------------------------------------------------------
// Reverb: rede de 16 linhas de atraso (FDN) com matriz de Hadamard, todas moduladas por movimento
// aleatório lento, decaimento separado para graves, médios e agudos em cada linha (Jot), entrada
// estéreo com difusores próprios para cada lado e reflexões iniciais. O tipo Plate usa o anel de
// all-pass de Dattorro (1997), o desenho público clássico de plate, com o mesmo decaimento por faixa.
class FdnReverb
{
public:
    static constexpr int L = 16;
    static constexpr double kBassCrossoverHz = 250.0;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& p : predelay) p.prepare ((int) (0.25 * sr));
        for (auto& d : lines) d.prepare ((int) (0.32 * sr));
        for (auto& side : ap) for (auto& a : side) a.prepare ((int) (0.03 * sr));
        for (auto& e : early) e.prepare ((int) (0.2 * sr));
        plate.prepare (sr);
        for (size_t k = 0; k < (size_t) L; ++k) mod[k].seed (0x9E3779B9u * (uint32_t) (k + 1));
        lastSizeMul = -1; lastType = -1;
        reset();
    }

    void reset()
    {
        for (auto& p : predelay) p.reset();
        for (auto& d : lines) d.reset();
        for (auto& side : ap) for (auto& a : side) a.reset();
        for (auto& e : early) e.reset();
        for (auto& f : decay) f.reset();
        for (auto& f : lowCut) f.reset();
        plate.reset();
        for (auto& a : springAp) a = {};
        springHp.reset(); springLp.reset(); gateEnv.reset();
        shimBuf.reset(); shimPh = 0; shimmerFb = 0; gateGain = 1;
    }

    // bassMult / highMult: tempo de decaimento dos graves (abaixo de ~250 Hz) e dos agudos (acima de
    // dampHz) em relação ao Decaimento, que vale para os médios.
    struct Settings { int type = 0; float predelayMs = 25, decayS = 1.2f, size01 = 0.5f, dampHz = 6500, lowCutHz = 250, mod01 = 0.3f,
                      bassMult = 1.1f, highMult = 0.5f; };

    enum Type { Plate = 0, Room, Hall, Chamber, Ambience, Cathedral, Spring, Shimmer, Gated };

    // Tempos de decaimento (s) de graves, médios e agudos para um ajuste.
    struct Times { double low, mid, high; };
    static Times times (const Settings& s)
    {
        const double mid = std::max (0.1f, s.decayS);
        return { std::clamp (mid * s.bassMult, 0.1, 20.0), mid, std::clamp (mid * s.highMult, 0.05, mid * 1.5) };
    }

    void set (const Settings& s)
    {
        //                               Plate  Sala   Hall   Câmara Amb.   Catedral Mola  Shimmer Gated
        static const float typeSize[] = { 0.85f, 0.55f, 1.6f, 1.05f, 0.32f, 2.3f,   0.45f, 1.6f,  0.6f };
        static const float typeDiff[] = { 0.78f, 0.62f, 0.70f, 0.66f, 0.55f, 0.74f,  0.50f, 0.76f, 0.72f };
        // Reflexões iniciais: fortes em salas pequenas, discretas nos espaços grandes, nenhuma no plate e na mola.
        static const float typeEarly[] = { 0.0f, 0.55f, 0.35f, 0.5f, 0.7f, 0.3f, 0.0f, 0.15f, 0.45f };
        const int t = std::clamp (s.type, 0, 8);
        type = t;
        const float sizeMul = typeSize[t] * (0.5f + s.size01);
        diffusion = typeDiff[t];
        earlyLevel = typeEarly[t];
        // Ajuste fino de volume por tipo: o retorno fica no mesmo nível do reverb anterior, para os
        // presets manterem o equilíbrio entre voz e ambiente (medido com voz e ajustes padrão).
        static const float typeTrimDb[] = { -9.6f, 6.4f, 0.8f, -2.0f, 0.1f, 3.5f, -2.3f, 2.8f, 1.0f };
        outTrim = dbToGain (typeTrimDb[t]);
        const auto tm = times (s);

        if (t != lastType || std::abs (sizeMul - lastSizeMul) > 1e-4f)
        {
            lastType = t; lastSizeMul = sizeMul;
            // Comprimentos espalhados em progressão geométrica e arredondados para números primos:
            // assim as ressonâncias das linhas não coincidem (cauda sem "zumbido" metálico).
            for (int i = 0; i < L; ++i)
            {
                const double ms = 19.0 * std::pow (79.0 / 19.0, (double) i / (L - 1));
                const double jitter = 1.0 + 0.03 * std::sin (7.3 * (i + 1)); // desfaz a progressão perfeita
                len[(size_t) i] = (float) nextPrime ((int) std::max (8.0, ms * jitter * sizeMul * 0.001 * sr));
            }
            static const float apMs[2][4] = { { 4.77f, 3.59f, 12.73f, 9.31f }, { 5.21f, 3.17f, 11.87f, 9.93f } };
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 4; ++i)
                    apLen[(size_t) c][(size_t) i] = std::max (4.0f, apMs[c][i] * (0.6f + 0.4f * sizeMul) * 0.001f * (float) sr);
            static const float erMs[2][kTaps] = { { 7.1f, 11.3f, 13.7f, 19.1f, 23.3f, 29.9f, 37.1f, 43.7f },
                                                  { 8.3f, 10.1f, 15.7f, 17.9f, 25.1f, 31.3f, 35.9f, 47.3f } };
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < kTaps; ++i)
                    erLen[(size_t) c][(size_t) i] = std::max (1, (int) (erMs[c][i] * std::min (sizeMul, 3.5f) * 0.001f * (float) sr));
            plate.setSize (0.55 + 0.9 * s.size01);
        }
        for (size_t k = 0; k < (size_t) L; ++k)
            decay[k].set (sr, len[k], tm.low, tm.mid, tm.high, kBassCrossoverHz, s.dampHz);
        plate.setDecay (tm, kBassCrossoverHz, s.dampHz);
        plate.setMod (s.mod01);

        preSamples = std::max (1.0f, s.predelayMs * 0.001f * (float) sr);
        for (size_t k = 0; k < (size_t) L; ++k)
        {
            modDepth[k] = s.mod01 * 0.0008f * (float) sr * (0.6f + 0.4f * (float) k / (L - 1));
            mod[k].setRate (sr, 0.25 + 0.06 * (double) k); // 0,25 a 1,15 Hz, cada linha no seu ritmo
        }
        for (auto& f : lowCut) f.set (BiquadCoeffs::highPass (sr, s.lowCutHz, 0.707));
        // Mola: faixa estreita típica de reverb de amp.
        springHp.set (BiquadCoeffs::highPass (sr, 280.0, 0.707));
        springLp.set (BiquadCoeffs::lowPass (sr, 3800.0, 0.9));
        gateEnv.setTimes (sr, 1.0, 60.0);
    }

    // Lê in[] (2 canais), escreve o retorno 100% molhado em wet[] (2 canais).
    void process (const float* const* in, float* const* wet, const float* duck, int n)
    {
        static const float injSign[L] = { 1, -1, 1, 1, -1, 1, -1, -1, 1, 1, -1, 1, -1, -1, 1, -1 };
        // Saídas: L e R somam as linhas com padrões de sinal ortogonais (caudas descorrelacionadas).
        static const float outL[L] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
        static const float outR[L] = { 1, -1, 1, -1, -1, 1, -1, 1, 1, -1, 1, -1, -1, 1, -1, 1 };
        static const float erGain[kTaps] = { 0.9f, -0.8f, 0.72f, -0.62f, 0.55f, -0.47f, 0.4f, -0.33f };

        for (int i = 0; i < n; ++i)
        {
            const float dryIn = 0.5f * (in[0][i] + in[1][i]);
            float xin[2] = { in[0][i] + shimmerFb, in[1][i] + shimmerFb };
            if (type == Spring) { const float m = 0.5f * (xin[0] + xin[1]); xin[0] = xin[1] = m; }

            float x[2], er[2] = { 0, 0 };
            for (int c = 0; c < 2; ++c)
            {
                predelay[(size_t) c].push (xin[c]);
                x[c] = predelay[(size_t) c].read (preSamples);
                if (earlyLevel > 0)
                {
                    early[(size_t) c].push (x[c]);
                    for (int k = 0; k < kTaps; ++k) er[c] += erGain[k] * early[(size_t) c].readInt (erLen[(size_t) c][(size_t) k]);
                }
            }

            float l = 0, r = 0;
            if (type == Plate)
            {
                plate.process (x[0], x[1], l, r);
            }
            else
            {
                if (type == Spring)
                {
                    // Dispersão: cadeia de all-pass de 1ª ordem faz o "boing" metálico da mola.
                    float m = springHp.process (x[0]);
                    for (auto& a : springAp) { const float y = -0.62f * m + a.x1 + 0.62f * a.y1; a.x1 = m; a.y1 = y; m = y; }
                    x[0] = x[1] = m;
                }
                for (size_t c = 0; c < 2; ++c)
                    for (size_t a = 0; a < 4; ++a) // difusores all-pass em série, um conjunto por lado
                    {
                        const float d = ap[c][a].read (apLen[c][a]);
                        const float v = x[c] + diffusion * d;
                        ap[c][a].push (v);
                        x[c] = d - diffusion * v;
                    }

                std::array<float, L> o {};
                for (size_t k = 0; k < (size_t) L; ++k)
                {
                    const float dl = len[k] + modDepth[k] * (1.0f + mod[k].process()); // nunca abaixo do comprimento base
                    o[k] = decay[k].process (lines[k].read (dl));
                }
                for (size_t k = 0; k < (size_t) L; ++k) { l += o[k] * outL[k]; r += o[k] * outR[k]; }
                hadamard (o);
                // Linhas pares recebem a esquerda, ímpares a direita.
                for (size_t k = 0; k < (size_t) L; ++k) lines[k].push (o[k] + x[k & 1] * injSign[k] * kInject);
                l *= kOut; r *= kOut;
            }

            l += er[0] * earlyLevel * kEarly;
            r += er[1] * earlyLevel * kEarly;

            if (type == Spring) { l = springLp.process (l); r = l * 0.9f + r * 0.1f; }
            if (type == Shimmer)
            {
                // Uma oitava acima, realimentada na entrada: a cauda vai "subindo" e brilhando.
                const float m = 0.5f * (l + r);
                shimBuf.push (m);
                const float Lw = 2048.f;
                float up = 0;
                for (int k = 0; k < 2; ++k)
                {
                    const float ph = (float) std::fmod (shimPh + k * 0.5 * Lw, (double) Lw);
                    const float w = std::pow (std::sin ((float) kPi * ph / Lw), 2.0f);
                    up += w * shimBuf.read (Lw - ph + 1.0f);
                }
                shimPh += 1.0; if (shimPh >= Lw) shimPh -= Lw;
                shimmerFb = up * 0.42f;
                l += up * 0.5f; r += up * 0.5f;
            }
            if (type == Gated)
            {
                // Corta a cauda assim que o som de entrada para (o "reverb portão" dos anos 80).
                const float e = gateEnv.process (std::abs (dryIn));
                const float target = gainToDb (e) > -42.0f ? 1.0f : 0.0f;
                gateGain = target + (target > gateGain ? 0.2f : 0.9985f) * (gateGain - target);
                l *= gateGain; r *= gateGain;
            }
            wet[0][i] = lowCut[0].process (l) * duck[i] * outTrim;
            wet[1][i] = lowCut[1].process (r) * duck[i] * outTrim;
        }
    }

    // Comprimento de cada linha (amostras): para os testes.
    float lineLength (int k) const { return len[(size_t) k]; }

private:
    static constexpr int kTaps = 8;
    // Ganhos calibrados para o volume do retorno ficar perto do reverb anterior (presets mantêm o equilíbrio).
    static constexpr float kInject = 0.25f, kOut = 0.25f, kEarly = 0.3f;

    static void hadamard (std::array<float, L>& v)
    {
        for (size_t h = 1; h < (size_t) L; h <<= 1)
            for (size_t i = 0; i < (size_t) L; i += h * 2)
                for (size_t j = i; j < i + h; ++j)
                {
                    const float a = v[j], b = v[j + h];
                    v[j] = a + b; v[j + h] = a - b;
                }
        for (auto& x : v) x *= 0.25f; // 1/sqrt(16): matriz ortogonal
    }

    static int nextPrime (int v)
    {
        if (v < 3) return 3;
        if ((v & 1) == 0) ++v;
        for (;; v += 2)
        {
            bool prime = true;
            for (int d = 3; d * d <= v; d += 2) if (v % d == 0) { prime = false; break; }
            if (prime) return v;
        }
    }

    // Anel de all-pass de Dattorro ("Effect Design, Part 1", 1997). Atrasos do artigo (a 29 761 Hz)
    // escalados para a taxa atual e o tamanho; as saídas são as derivações publicadas no artigo.
    class DattorroPlate
    {
    public:
        void prepare (double sampleRate)
        {
            sr = sampleRate;
            const int maxLen = (int) (4500 * 1.5 * sr / kRef) + 64;
            for (auto& d : inAp) d.prepare (maxLen / 8);
            for (auto& h : half) { h.ap1.prepare (maxLen / 4); h.d1.prepare (maxLen); h.ap2.prepare (maxLen / 2); h.d2.prepare (maxLen); }
            lfo[0].seed (0xA5A5u); lfo[1].seed (0x5A5Au);
            setSize (1.0);
            reset();
        }
        void reset()
        {
            for (auto& d : inAp) d.reset();
            for (auto& h : half) { h.ap1.reset(); h.d1.reset(); h.ap2.reset(); h.d2.reset(); h.decay.reset(); h.last = 0; }
            bw = 0;
        }
        void setSize (double scale)
        {
            k = sr / kRef * scale;
            static const double inLen[4] = { 142, 107, 379, 277 };
            for (int i = 0; i < 4; ++i) inLenS[(size_t) i] = (float) std::max (2.0, inLen[i] * k);
            static const double hl[2][4] = { { 672, 4453, 1800, 3720 }, { 908, 4217, 2656, 3163 } };
            for (int h = 0; h < 2; ++h)
                for (int j = 0; j < 4; ++j) half[(size_t) h].lenS[(size_t) j] = (float) std::max (4.0, hl[h][j] * k);
            excursion = (float) (16.0 * k);
            for (auto& tp : taps) tp.d = std::max (1, (int) std::lround (tp.ref * k));
        }
        void setDecay (const Times& t, double fLow, double fHigh)
        {
            for (auto& h : half)
            {
                double total = 0;
                for (float v : h.lenS) total += v;
                h.decay.set (sr, total, t.low, t.mid, t.high, fLow, fHigh);
            }
            // Difusão da cauda segue o decaimento, como no artigo: ganho da volta + 0,15, entre 0,25 e 0,5.
            double total = 0;
            for (float v : half[0].lenS) total += v;
            diff2 = (float) std::clamp ((double) DecayFilter::gainFor (sr, total, t.mid) + 0.15, 0.25, 0.5);
        }
        void setMod (float mod01) { modAmt = 0.3f + 1.7f * mod01; lfo[0].setRate (sr, 0.9); lfo[1].setRate (sr, 0.7); }

        void process (float inL, float inR, float& outL, float& outR)
        {
            // Largura de banda da entrada e difusão (4 all-pass em série).
            float x = 0.5f * (inL + inR);
            bw += 0.9995f * (x - bw);
            x = bw;
            static const float inG[4] = { 0.75f, 0.75f, 0.625f, 0.625f };
            for (size_t i = 0; i < 4; ++i) x = allpass (inAp[i], inLenS[i], inG[i], x);

            const float fromA = half[0].last, fromB = half[1].last;
            for (size_t h = 0; h < 2; ++h)
            {
                auto& hh = half[h];
                float v = x + (h == 0 ? fromB : fromA);
                // All-pass modulado (difusão do decaimento 1, coeficiente negativo como no artigo).
                const float m = excursion * modAmt * (1.0f + lfo[h].process()) * 0.5f;
                v = allpass (hh.ap1, hh.lenS[0] + m, -0.7f, v);
                hh.d1.push (v);
                v = hh.d1.read (hh.lenS[1]);
                v = hh.decay.process (v); // decaimento por faixa (no lugar do amortecimento + ganho fixo)
                v = allpass (hh.ap2, hh.lenS[2], diff2, v);
                hh.d2.push (v);
                hh.last = hh.d2.read (hh.lenS[3]);
            }

            // Derivações de saída (tabela do artigo): cada lado lê sobretudo a metade oposta.
            float l = 0, r = 0;
            for (const auto& tp : taps)
            {
                const auto& hh = half[(size_t) tp.half];
                const DelayLine& line = tp.node == 0 ? hh.d1 : tp.node == 1 ? hh.ap2 : hh.d2;
                const float v = tp.sign * line.readInt (tp.d);
                (tp.left ? l : r) += v;
            }
            outL = 0.6f * l; outR = 0.6f * r;
        }

    private:
        static constexpr double kRef = 29761.0;
        struct Half { DelayLine ap1, d1, ap2, d2; DecayFilter decay; std::array<float, 4> lenS {}; float last = 0; };
        struct Tap { bool left; int half; int node; double ref; float sign; int d = 1; }; // node: 0 = atraso 1, 1 = all-pass 2, 2 = atraso 2

        static float allpass (DelayLine& d, float delay, float g, float x)
        {
            const float z = d.read (std::max (1.0f, delay));
            const float v = x - g * z;
            d.push (v);
            return z + g * v;
        }

        double sr = 44100, k = 1;
        std::array<DelayLine, 4> inAp;
        std::array<float, 4> inLenS {};
        std::array<Half, 2> half;
        std::array<SmoothRandom, 2> lfo;
        float bw = 0, diff2 = 0.5f, excursion = 16, modAmt = 1;
        std::array<Tap, 14> taps { {
            { true, 1, 0, 266, 1 }, { true, 1, 0, 2974, 1 }, { true, 1, 1, 1913, -1 }, { true, 1, 2, 1996, 1 },
            { true, 0, 0, 1990, -1 }, { true, 0, 1, 187, -1 }, { true, 0, 2, 1066, -1 },
            { false, 0, 0, 353, 1 }, { false, 0, 0, 3627, 1 }, { false, 0, 1, 1228, -1 }, { false, 0, 2, 2673, 1 },
            { false, 1, 0, 2111, -1 }, { false, 1, 1, 335, -1 }, { false, 1, 2, 121, -1 } } };
    };

    double sr = 44100;
    std::array<DelayLine, 2> predelay;
    std::array<DelayLine, L> lines;
    std::array<std::array<DelayLine, 4>, 2> ap;
    std::array<DelayLine, 2> early;
    std::array<DecayFilter, L> decay;
    std::array<SmoothRandom, L> mod;
    std::array<float, L> len {}, modDepth {};
    std::array<std::array<float, 4>, 2> apLen {};
    std::array<std::array<int, kTaps>, 2> erLen {};
    std::array<Biquad, 2> lowCut;
    DattorroPlate plate;
    float preSamples = 1000, diffusion = 0.7f, earlyLevel = 0, lastSizeMul = -1, outTrim = 1;
    int type = 0, lastType = -1;

    struct Ap1 { float x1 = 0, y1 = 0; };
    std::array<Ap1, 12> springAp {};
    Biquad springHp, springLp;
    DelayLine shimBuf { [] { DelayLine d; d.prepare (4096); return d; }() };
    double shimPh = 0;
    float shimmerFb = 0, gateGain = 1;
    EnvelopeFollower gateEnv;
};
// ---------------------------------------------------------------------------------------------
// Curva fixa de 5 bandas (perfis de microfone/violão), com intensidade ajustável.
class ProfileEq
{
public:
    void prepare (double sampleRate) { sr = sampleRate; for (auto& b : bands) b.reset(); }

    // Resposta da curva com a intensidade dada (para a interface).
    template <typename Profile>
    static double magnitudeDb (const Profile& p, float amount01, double sr, double f)
    {
        double db = 0;
        for (const auto& b : p.bands) db += coeffs (b, amount01, sr).magnitudeDb (sr, f);
        return db;
    }

    template <typename Profile>
    void set (const Profile& p, float amount01)
    {
        active = false;
        for (size_t i = 0; i < bands.size(); ++i)
        {
            const auto& b = p.bands[i];
            if (std::abs (b.gainDb * amount01) > 0.05) active = true;
            bands[i].set (coeffs (b, amount01, sr));
        }
    }

    void process (float* const* data, int numCh, int n)
    {
        if (! active) return;
        for (auto& b : bands) b.process (data, numCh, n);
    }

private:
    template <typename Band>
    static BiquadCoeffs coeffs (const Band& b, float amount01, double sr)
    {
        const double g = b.gainDb * amount01;
        switch (b.type)
        {
            case milion::BandType::LowShelf:  return BiquadCoeffs::lowShelf (sr, b.freq, b.q, g);
            case milion::BandType::HighShelf: return BiquadCoeffs::highShelf (sr, b.freq, b.q, g);
            case milion::BandType::Peak:
            default:                         return BiquadCoeffs::peak (sr, b.freq, b.q, g);
        }
    }

    double sr = 44100;
    std::array<StereoBiquad, 5> bands;
    bool active = false;
};

// Removedor de zumbido: entalhes estreitos na fundamental da rede e harmônicos.
class HumRemover
{
public:
    void prepare (double sampleRate) { sr = sampleRate; for (auto& b : notches) b.reset(); }
    static constexpr int kNotches = 4;
    // Entalhe i: na fundamental (i = 0) e nos harmônicos, cada vez mais estreito.
    static BiquadCoeffs notchFor (double sr, float mainsHz, int i)
    {
        return BiquadCoeffs::notch (sr, mainsHz * (double) (i + 1), 25.0 + 5.0 * (double) i);
    }
    void set (float mainsHz)
    {
        for (size_t i = 0; i < notches.size(); ++i) notches[i].set (notchFor (sr, mainsHz, (int) i));
    }
    void process (float* const* data, int numCh, int n) { for (auto& b : notches) b.process (data, numCh, n); }

private:
    double sr = 44100;
    std::array<StereoBiquad, kNotches> notches;
};
} // namespace milion::dsp
