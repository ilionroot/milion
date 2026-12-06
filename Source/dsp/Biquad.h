#pragma once
#include <cmath>
#include <algorithm>
#include <array>

namespace milion::dsp
{
constexpr double kPi = 3.14159265358979323846;

inline float dbToGain (float db) { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g)  { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }

// Coeficientes RBJ (Audio EQ Cookbook), normalizados por a0.
struct BiquadCoeffs
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

    static BiquadCoeffs identity() { return {}; }

    static BiquadCoeffs highPass (double sr, double f, double q)
    {
        const auto P = prep (sr, f, q);
        const double c = P.c, al = P.alpha;
        return norm ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    static BiquadCoeffs lowPass (double sr, double f, double q)
    {
        const auto P = prep (sr, f, q);
        const double c = P.c, al = P.alpha;
        return norm ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    static BiquadCoeffs bandPass (double sr, double f, double q) // ganho 0 dB no pico
    {
        const auto P = prep (sr, f, q);
        const double c = P.c, al = P.alpha;
        return norm (al, 0, -al, 1 + al, -2 * c, 1 - al);
    }
    static BiquadCoeffs notch (double sr, double f, double q)
    {
        const auto P = prep (sr, f, q);
        const double c = P.c, al = P.alpha;
        return norm (1, -2 * c, 1, 1 + al, -2 * c, 1 - al);
    }
    // Sino e prateleiras "casados" com o filtro analógico (Vicanek, "Matched Second Order Digital
    // Filters", 2016): os polos vêm do analógico por invariância ao impulso e os zeros são escolhidos
    // para a magnitude bater com a do analógico em 0 Hz, na frequência central e em Nyquist. Assim a
    // curva não "achata" perto de 20 kHz como na transformada bilinear (cookbook), e um sino em 12 kHz
    // soa com a largura que o gráfico mostra.
    static BiquadCoeffs peak (double sr, double f, double q, double gainDb)
    {
        if (std::abs (gainDb) < 1.0e-9) return identity();
        const double A = std::pow (10.0, gainDb / 40.0), Q = std::max (q, 0.05);
        auto mag2 = [=] (double r) { const double u = 1 - r * r; return (u * u + (r * A / Q) * (r * A / Q)) / (u * u + (r / (A * Q)) * (r / (A * Q))); };
        return matched (sr, f, 1.0, 1.0 / (2.0 * A * Q), mag2);
    }
    static BiquadCoeffs lowShelf (double sr, double f, double q, double gainDb)
    {
        if (std::abs (gainDb) < 1.0e-9) return identity();
        const double A = std::pow (10.0, gainDb / 40.0), Q = std::max (q, 0.05), k = std::sqrt (A) / Q;
        auto mag2 = [=] (double r) { const double n = A - r * r, d = 1 - A * r * r; return A * A * (n * n + (r * k) * (r * k)) / (d * d + (r * k) * (r * k)); };
        return matched (sr, f, std::sqrt (1.0 / A), 1.0 / (2.0 * Q), mag2);
    }
    static BiquadCoeffs highShelf (double sr, double f, double q, double gainDb)
    {
        if (std::abs (gainDb) < 1.0e-9) return identity();
        const double A = std::pow (10.0, gainDb / 40.0), Q = std::max (q, 0.05), k = std::sqrt (A) / Q;
        auto mag2 = [=] (double r) { const double n = 1 - A * r * r, d = A - r * r; return A * A * (n * n + (r * k) * (r * k)) / (d * d + (r * k) * (r * k)); };
        return matched (sr, f, std::sqrt (A), 1.0 / (2.0 * Q), mag2);
    }

    // Versões do cookbook (transformada bilinear), mantidas para comparação nos testes.
    static BiquadCoeffs peakBilinear (double sr, double f, double q, double gainDb)
    {
        const auto P = prep (sr, f, q);
        const double c = P.c, al = P.alpha;
        const double A = std::pow (10.0, gainDb / 40.0);
        return norm (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    static BiquadCoeffs highShelfBilinear (double sr, double f, double q, double gainDb)
    {
        const auto P = prep (sr, f, q);
        const double c = P.c, al = P.alpha;
        const double A = std::pow (10.0, gainDb / 40.0);
        const double sq = 2 * std::sqrt (A) * al;
        return norm (A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq),
                     (A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq);
    }

    // Magnitude (dB) do protótipo analógico de cada tipo numa frequência: o que o filtro deveria dar.
    static double analogPeakDb (double f0, double q, double gainDb, double f)
    {
        const double A = std::pow (10.0, gainDb / 40.0), r = f / f0, u = 1 - r * r;
        return 10 * std::log10 ((u * u + (r * A / q) * (r * A / q)) / (u * u + (r / (A * q)) * (r / (A * q))));
    }

    // Magnitude em dB numa frequência (usada pela interface e pelo assistente).
    double magnitudeDb (double sr, double f) const
    {
        const double w = 2 * kPi * f / sr;
        const double cw = std::cos (w), c2w = std::cos (2 * w), sw = std::sin (w), s2w = std::sin (2 * w);
        const double nr = b0 + b1 * cw + b2 * c2w, ni = -(b1 * sw + b2 * s2w);
        const double dr = 1 + a1 * cw + a2 * c2w, di = -(a1 * sw + a2 * s2w);
        const double m = (nr * nr + ni * ni) / std::max (1e-30, dr * dr + di * di);
        return 10 * std::log10 (std::max (1e-30, m));
    }

private:
    // Polos do denominador analógico s^2 + 2*zeta*wn*s + wn^2 (wn relativo a f0) por invariância ao
    // impulso; numerador que iguala |H|^2 ao analógico (mag2, função de f/f0) em 0, f0 e Nyquist.
    template <typename Mag2>
    static BiquadCoeffs matched (double sr, double f, double wn, double zeta, Mag2 mag2)
    {
        f = std::clamp (f, 10.0, sr * 0.49);
        const double w0 = 2 * kPi * f / sr, wp = wn * w0;
        BiquadCoeffs k;
        const double e = std::exp (-zeta * wp);
        if (zeta < 1.0) k.a1 = -2 * e * std::cos (wp * std::sqrt (1 - zeta * zeta));
        else            k.a1 = -2 * e * std::cosh (wp * std::sqrt (zeta * zeta - 1));
        k.a2 = e * e;

        const double A0 = (1 + k.a1 + k.a2) * (1 + k.a1 + k.a2), A1 = (1 - k.a1 + k.a2) * (1 - k.a1 + k.a2), A2 = -4 * k.a2;
        const double wm = std::min (w0, 0.9 * kPi); // ponto do meio: a própria frequência (longe de Nyquist)
        const double p1 = std::sin (wm / 2) * std::sin (wm / 2), p0 = 1 - p1, p2 = 4 * p0 * p1;
        const double B0 = mag2 (0.0) * A0;
        const double B1 = mag2 (kPi / w0) * A1;
        const double Dm = A0 * p0 + A1 * p1 + A2 * p2;
        const double B2 = (mag2 (wm / w0) * Dm - B0 * p0 - B1 * p1) / p2;
        const double s0 = std::sqrt (B0), s1 = std::sqrt (B1);
        const double W = 0.5 * (s0 + s1);
        k.b1 = 0.5 * (s0 - s1);
        k.b0 = 0.5 * (W + std::sqrt (std::max (0.0, W * W + B2)));
        k.b2 = W - k.b0;
        return k;
    }

    struct Prep { double w, c, s, alpha; };
    static Prep prep (double sr, double f, double q)
    {
        f = std::clamp (f, 10.0, sr * 0.49);
        q = std::max (q, 0.05);
        const double w = 2 * kPi * f / sr;
        const double s = std::sin (w);
        return { w, std::cos (w), s, s / (2 * q) };
    }
    static BiquadCoeffs norm (double b0, double b1, double b2, double a0, double a1, double a2)
    {
        BiquadCoeffs k;
        k.b0 = b0 / a0; k.b1 = b1 / a0; k.b2 = b2 / a0; k.a1 = a1 / a0; k.a2 = a2 / a0;
        return k;
    }
};

// Filtro de graves: um estágio (12 dB/oit) ou dois em Butterworth (24 dB/oit).
inline std::array<BiquadCoeffs, 2> highPassStages (double sr, double f, bool steep)
{
    return { BiquadCoeffs::highPass (sr, f, steep ? 0.541 : 0.707),
             steep ? BiquadCoeffs::highPass (sr, f, 1.307) : BiquadCoeffs::identity() };
}

// Biquad em Forma Direta Transposta II, por canal.
struct Biquad
{
    BiquadCoeffs k;
    double z1 = 0, z2 = 0;

    void reset() { z1 = z2 = 0; }
    void set (const BiquadCoeffs& c) { k = c; }

    inline float process (float x)
    {
        const double y = k.b0 * x + z1;
        z1 = k.b1 * x - k.a1 * y + z2;
        z2 = k.b2 * x - k.a2 * y;
        return (float) y;
    }
};

// Um filtro estéreo (dois estados com os mesmos coeficientes).
struct StereoBiquad
{
    std::array<Biquad, 2> ch;
    bool active = true;

    void reset() { for (auto& c : ch) c.reset(); }
    void set (const BiquadCoeffs& k) { for (auto& c : ch) c.set (k); }
    void process (float* const* data, int numCh, int n)
    {
        if (! active) return;
        for (int c = 0; c < std::min (numCh, 2); ++c)
        {
            auto& f = ch[(size_t) c];
            float* d = data[c];
            for (int i = 0; i < n; ++i) d[i] = f.process (d[i]);
        }
    }
};

// Seguidor de envelope de um polo com ataque e relaxamento independentes.
struct EnvelopeFollower
{
    float attCoef = 0, relCoef = 0, env = 0;

    void setTimes (double sr, double attackMs, double releaseMs)
    {
        attCoef = (float) std::exp (-1.0 / (std::max (0.01, attackMs) * 0.001 * sr));
        relCoef = (float) std::exp (-1.0 / (std::max (0.01, releaseMs) * 0.001 * sr));
    }
    inline float process (float x)
    {
        const float c = x > env ? attCoef : relCoef;
        env = x + c * (env - x);
        return env;
    }
    void reset() { env = 0; }
};

inline float onePoleCoef (double sr, double ms) { return (float) std::exp (-1.0 / (std::max (0.001, ms) * 0.001 * sr)); }
} // namespace milion::dsp
