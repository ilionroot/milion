#pragma once
#include "Biquad.h"
#include "../Parameters.h"
#include <vector>
#include <random>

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
// Doubler: duas cópias levemente desafinadas e atrasadas, abertas em L/R.
class Doubler
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& d : lines) d.prepare ((int) (0.12 * sr));
        for (auto& f : hp) f.set (BiquadCoeffs::highPass (sr, 180.0, 0.707));
        for (auto& f : lp) f.set (BiquadCoeffs::lowPass (sr, 9000.0, 0.707));
        reset();
    }
    void reset() { for (auto& d : lines) d.reset(); for (auto& f : hp) f.reset(); for (auto& f : lp) f.reset(); phase = { 0.0, 0.37 }; }

    void set (float amount01, float width01, float detuneCents, float delayMs)
    {
        amount = amount01; width = width01; cents = detuneCents; baseMs = delayMs;
    }

    // data deve ter 2 canais.
    void process (float* const* data, int n)
    {
        if (amount <= 0.0001f) return;
        const std::array<double, 2> rate { 0.43, 0.57 };
        const std::array<float, 2> mult { 1.0f, 1.37f };
        for (int i = 0; i < n; ++i)
        {
            const float mono = 0.5f * (data[0][i] + data[1][i]);
            std::array<float, 2> v {};
            for (size_t k = 0; k < 2; ++k)
            {
                lines[k].push (mono);
                // Profundidade em ms que produz o desvio de afinação pedido.
                const double depth = (std::pow (2.0, cents / 1200.0) - 1.0) / (2.0 * kPi * rate[k]);
                const double dly = (baseMs * mult[k]) * 0.001 + depth * std::sin (2.0 * kPi * phase[k]);
                phase[k] += rate[k] / sr; if (phase[k] >= 1.0) phase[k] -= 1.0;
                const float s = lines[k].read ((float) std::max (2.0, dly * sr));
                v[k] = lp[k].process (hp[k].process (s));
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
    std::array<double, 2> phase { 0.0, 0.37 };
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
// Reverb FDN de 8 linhas com matriz de Hadamard, difusão de entrada, amortecimento e modulação.
class FdnReverb
{
public:
    static constexpr int L = 8;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        predelay.prepare ((int) (0.25 * sr));
        for (auto& d : lines) d.prepare ((int) (0.25 * sr));
        for (auto& a : ap) a.prepare ((int) (0.03 * sr));
        reset();
    }

    void reset()
    {
        predelay.reset();
        for (auto& d : lines) d.reset();
        for (auto& a : ap) a.reset();
        damp.fill (0); lfo = { 0.0, 0.5 };
        for (auto& f : lowCut) f.reset();
    }

    struct Settings { int type = 0; float predelayMs = 25, decayS = 1.2f, size01 = 0.5f, dampHz = 6500, lowCutHz = 250, mod01 = 0.3f; };

    void set (const Settings& s)
    {
        //                               Plate  Sala   Hall   Câmara Amb.   Catedral Mola  Shimmer Gated
        static const float typeSize[] = { 0.85f, 0.55f, 1.6f, 1.05f, 0.32f, 2.3f,   0.45f, 1.6f,  0.6f };
        static const float typeDiff[] = { 0.78f, 0.62f, 0.70f, 0.66f, 0.55f, 0.74f,  0.50f, 0.76f, 0.72f };
        const int t = std::clamp (s.type, 0, 8);
        type = t;
        const float sizeMul = typeSize[t] * (0.5f + s.size01);
        diffusion = typeDiff[t];
        static const float baseMs[L] = { 31.7f, 37.1f, 41.1f, 43.7f, 47.9f, 53.3f, 59.0f, 61.7f };
        for (int i = 0; i < L; ++i)
        {
            len[(size_t) i] = std::max (8.0f, baseMs[i] * sizeMul * 0.001f * (float) sr);
            gain[(size_t) i] = std::pow (10.0f, -3.0f * len[(size_t) i] / ((float) sr * std::max (0.1f, s.decayS)));
        }
        static const float apMs[4] = { 4.77f, 3.59f, 12.73f, 9.31f };
        for (int i = 0; i < 4; ++i) apLen[(size_t) i] = std::max (4.0f, apMs[i] * (0.6f + 0.4f * sizeMul) * 0.001f * (float) sr);
        preSamples = std::max (1.0f, s.predelayMs * 0.001f * (float) sr);
        dampCoef = (float) std::exp (-2.0 * kPi * s.dampHz / sr);
        modDepth = s.mod01 * 0.0012f * (float) sr;
        for (auto& f : lowCut) f.set (BiquadCoeffs::highPass (sr, s.lowCutHz, 0.707));
        // Mola: faixa estreita típica de reverb de amp.
        springHp.set (BiquadCoeffs::highPass (sr, 280.0, 0.707));
        springLp.set (BiquadCoeffs::lowPass (sr, 3800.0, 0.9));
        gateEnv.setTimes (sr, 1.0, 60.0);
    }

    // Lê in[] (2 canais), escreve o retorno 100% molhado em wet[] (2 canais).
    void process (const float* const* in, float* const* wet, const float* duck, int n)
    {
        const double lfoRate[2] = { 0.71, 0.93 };
        for (int i = 0; i < n; ++i)
        {
            const float dryIn = 0.5f * (in[0][i] + in[1][i]);
            predelay.push (dryIn + shimmerFb);
            float x = predelay.read (preSamples);

            if (type == Spring)
            {
                // Dispersão: cadeia de all-pass de 1ª ordem faz o "boing" metálico da mola.
                x = springHp.process (x);
                for (auto& a : springAp) { const float y = -0.62f * x + a.x1 + 0.62f * a.y1; a.x1 = x; a.y1 = y; x = y; }
            }

            for (size_t a = 0; a < 4; ++a) // difusores all-pass em série
            {
                const float d = ap[a].read (apLen[a]);
                const float v = x + diffusion * d;
                ap[a].push (v);
                x = d - diffusion * v;
            }

            std::array<float, L> o {};
            for (size_t k = 0; k < (size_t) L; ++k)
            {
                float dl = len[k];
                if (k == 0 || k == 5)
                {
                    const size_t li = k == 0 ? 0 : 1;
                    dl += modDepth * (float) std::sin (2.0 * kPi * lfo[li]);
                }
                float v = lines[k].read (dl);
                damp[k] = v + dampCoef * (damp[k] - v); // amortecimento de agudos na cauda
                o[k] = damp[k] * gain[k];
            }
            for (size_t li = 0; li < 2; ++li) { lfo[li] += lfoRate[li] / sr; if (lfo[li] >= 1.0) lfo[li] -= 1.0; }

            // Hadamard 8x8 rápido.
            hadamard (o);
            static const float sign[L] = { 1, -1, 1, -1, 1, 1, -1, -1 };
            for (size_t k = 0; k < (size_t) L; ++k) lines[k].push (o[k] + x * sign[k] * 0.35f);

            float l = (o[0] + o[2] + o[4] + o[6]) * 0.5f;
            float r = (o[1] + o[3] + o[5] + o[7]) * 0.5f;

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
            wet[0][i] = lowCut[0].process (l) * duck[i];
            wet[1][i] = lowCut[1].process (r) * duck[i];
        }
    }

private:
    static void hadamard (std::array<float, L>& v)
    {
        for (size_t h = 1; h < (size_t) L; h <<= 1)
            for (size_t i = 0; i < (size_t) L; i += h * 2)
                for (size_t j = i; j < i + h; ++j)
                {
                    const float a = v[j], b = v[j + h];
                    v[j] = a + b; v[j + h] = a - b;
                }
        const float s = 1.0f / std::sqrt ((float) L);
        for (auto& x : v) x *= s;
    }

    double sr = 44100;
    DelayLine predelay;
    std::array<DelayLine, L> lines;
    std::array<DelayLine, 4> ap;
    std::array<float, L> len {}, gain {}, damp {};
    std::array<float, 4> apLen {};
    std::array<Biquad, 2> lowCut;
    std::array<double, 2> lfo { 0.0, 0.5 };
    float preSamples = 1000, dampCoef = 0.5f, modDepth = 0, diffusion = 0.7f;

    enum { Spring = 6, Shimmer = 7, Gated = 8 };
    int type = 0;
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
