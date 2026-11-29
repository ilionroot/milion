#pragma once
#include "Widgets.h"
#include "../PluginProcessor.h"

// Edição manual: gráficos interativos que mostram a curva real de cada módulo e deixam arrastar
// os pontos. Cada ponto está ligado aos mesmos parâmetros dos botões giratórios (e à automação da DAW).
namespace milion::ui
{
// Liga um ponto do gráfico a um parâmetro do plugin.
class ParamLink
{
public:
    ParamLink (juce::AudioProcessorValueTreeState& s, const juce::String& pid) : prm (s.getParameter (pid)) { jassert (prm != nullptr); }

    float get() const { return prm->convertFrom0to1 (prm->getValue()); }
    void set (float v) { prm->setValueNotifyingHost (prm->convertTo0to1 (range().snapToLegalValue (v))); }
    void begin() { prm->beginChangeGesture(); }
    void end() { prm->endChangeGesture(); }
    void reset() { begin(); prm->setValueNotifyingHost (prm->getDefaultValue()); end(); }
    juce::String text() const { return prm->getCurrentValueAsText(); }
    juce::String name() const { return prm->getName (64); }
    const juce::NormalisableRange<float>& range() const { return prm->getNormalisableRange(); }

private:
    juce::RangedAudioParameter* prm;
};

// Eixo linear, logarítmico ou de raiz quadrada (para tempos curtos não ficarem espremidos).
struct Axis
{
    enum Kind { Linear, Log, Sqrt };
    float lo = 0, hi = 1, p0 = 0, p1 = 1;
    Kind kind = Linear;

    float norm (float v) const
    {
        v = juce::jlimit (std::min (lo, hi), std::max (lo, hi), v);
        if (kind == Log)  return std::log (v / lo) / std::log (hi / lo);
        if (kind == Sqrt) return std::sqrt ((v - lo) / (hi - lo));
        return (v - lo) / (hi - lo);
    }
    float denorm (float u) const
    {
        u = juce::jlimit (0.f, 1.f, u);
        if (kind == Log)  return lo * std::pow (hi / lo, u);
        if (kind == Sqrt) return lo + (hi - lo) * u * u;
        return lo + (hi - lo) * u;
    }
    float toPx (float v) const { return p0 + norm (v) * (p1 - p0); }
    float fromPx (float px) const { return denorm ((px - p0) / (p1 - p0)); }
};

// Base dos gráficos: desenha os pontos, cuida do arrastar, ajuste fino (Shift), duplo clique
// (volta ao padrão) e roda do mouse.
class GraphView : public juce::Component, private juce::Timer
{
public:
    struct Handle
    {
        juce::String label;
        std::vector<ParamLink*> links;                       // parâmetros que o ponto mexe
        std::function<juce::Point<float>()> position;        // onde está (pixels)
        std::function<void (juce::Point<float>)> dragTo;     // para onde o usuário levou
        std::function<juce::String()> readout;               // texto ao passar o mouse
        std::function<bool()> enabled = [] { return true; };
        std::function<void (float)> wheel;                   // opcional
    };

    GraphView() { startTimerHz (30); setRepaintsOnMouseActivity (true); }

    // Para os testes e para a interface: arrasta um ponto como se fosse o mouse.
    int numHandles() const { return (int) handles.size(); }
    const Handle& handle (int i) const { return handles[(size_t) i]; }
    void simulateDrag (int i, juce::Point<float> to)
    {
        auto& h = handles[(size_t) i];
        for (auto* l : h.links) l->begin();
        h.dragTo (to);
        for (auto* l : h.links) l->end();
    }

protected:
    virtual void drawGraph (juce::Graphics&) = 0;
    void addHandle (Handle h) { handles.push_back (std::move (h)); }

    // Fundo do painel e de uma área de gráfico.
    static void drawFrame (juce::Graphics& g, juce::Rectangle<float> r)
    {
        g.setColour (juce::Colour (0xff1a1512));
        g.fillRoundedRectangle (r, 6);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (r, 6, 1);
    }
    static void gridLine (juce::Graphics& g, float x0, float y0, float x1, float y1, bool strong = false)
    {
        g.setColour (strong ? juce::Colour (0xff4a3c32) : juce::Colour (0xff2c241f));
        g.drawLine (x0, y0, x1, y1, 1.f);
    }
    static void caption (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r,
                         juce::Justification j = juce::Justification::centredLeft, juce::Colour c = colours::dim, float size = 11.f)
    {
        g.setColour (c);
        g.setFont (juce::FontOptions (size));
        g.drawText (t, r, j);
    }

    void paint (juce::Graphics& g) override
    {
        drawGraph (g);
        for (int i = 0; i < (int) handles.size(); ++i)
        {
            auto& h = handles[(size_t) i];
            const auto p = h.position();
            const bool on = h.enabled(), hot = i == hover || i == active;
            const float rad = hot ? 7.f : 5.5f;
            g.setColour (on ? (hot ? colours::amber : colours::ember) : colours::dim);
            g.fillEllipse (p.x - rad, p.y - rad, rad * 2, rad * 2);
            g.setColour (juce::Colours::white.withAlpha (on ? 0.9f : 0.4f));
            g.drawEllipse (p.x - rad, p.y - rad, rad * 2, rad * 2, 1.3f);
        }
        const int shown = active >= 0 ? active : hover;
        if (shown >= 0)
        {
            auto& h = handles[(size_t) shown];
            const auto p = h.position();
            const auto t = h.label + ": " + (h.readout ? h.readout() : juce::String());
            juce::GlyphArrangement ga;
            ga.addLineOfText (juce::FontOptions (12.5f), t, 0, 0);
            const float w = ga.getBoundingBox (0, -1, true).getWidth() + 16;
            auto box = juce::Rectangle<float> (p.x + 12, p.y - 30, w, 22);
            if (box.getRight() > (float) getWidth() - 4) box.setX (p.x - 12 - w);
            if (box.getY() < 4) box.setY (p.y + 10);
            g.setColour (juce::Colour (0xee2b211b));
            g.fillRoundedRectangle (box, 4);
            g.setColour (colours::panelEdge);
            g.drawRoundedRectangle (box, 4, 1);
            caption (g, t, box, juce::Justification::centred, colours::text, 12.5f);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { setHover (hit (e.position)); }
    void mouseExit (const juce::MouseEvent&) override { setHover (-1); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        active = hit (e.position);
        if (active < 0) return;
        downMouse = e.position;
        downHandle = handles[(size_t) active].position();
        for (auto* l : handles[(size_t) active].links) l->begin();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (active < 0) return;
        const float k = e.mods.isShiftDown() ? 0.2f : 1.0f; // Shift = ajuste fino
        handles[(size_t) active].dragTo (downHandle + (e.position - downMouse) * k);
        if (e.mods.isShiftDown()) { downHandle = handles[(size_t) active].position(); downMouse = e.position; }
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (active >= 0)
            for (auto* l : handles[(size_t) active].links) l->end();
        active = -1;
        repaint();
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (const int i = hit (e.position); i >= 0)
            for (auto* l : handles[(size_t) i].links) l->reset();
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const int i = hit (e.position);
        if (i < 0) return;
        auto& h = handles[(size_t) i];
        for (auto* l : h.links) l->begin();
        if (h.wheel) h.wheel (w.deltaY);
        else if (! h.links.empty())
        {
            // Padrão: anda 2% da faixa do primeiro parâmetro por "clique" da roda.
            auto* l = h.links.front();
            const auto& r = l->range();
            l->set (r.convertFrom0to1 (juce::jlimit (0.f, 1.f, r.convertTo0to1 (l->get()) + (w.deltaY > 0 ? 0.02f : -0.02f))));
        }
        for (auto* l : h.links) l->end();
    }

private:
    int hit (juce::Point<float> p) const
    {
        int best = -1;
        float bestD = 12.f;
        for (int i = 0; i < (int) handles.size(); ++i)
        {
            if (! handles[(size_t) i].enabled()) continue;
            const float d = handles[(size_t) i].position().getDistanceFrom (p);
            if (d < bestD) { bestD = d; best = i; }
        }
        return best;
    }
    void setHover (int h) { if (h != hover) { hover = h; repaint(); } }
    void timerCallback() override { repaint(); }

    std::vector<Handle> handles;
    int hover = -1, active = -1;
    juce::Point<float> downMouse, downHandle;
};

// ---------------------------------------------------------------------------------------------
// Compressor: curva entrada x saída (limiar, razão, joelho) e envelope de ataque/relaxamento.
class CompressorGraph : public GraphView
{
public:
    explicit CompressorGraph (MilionProcessor& p)
        : proc (p), thresh (p.apvts, id::compThresh), ratio (p.apvts, id::compRatio), knee (p.apvts, id::compKnee),
          attack (p.apvts, id::compAttack), release (p.apvts, id::compRelease)
    {
        addHandle ({ "Limiar", { &thresh },
                     [this] { return pt (thresh.get(), outDb (thresh.get())); },
                     [this] (juce::Point<float> m) { thresh.set (xIn.fromPx (m.x)); },
                     [this] { return thresh.text(); } });
        addHandle ({ "Razão"_u, { &ratio },
                     [this] { return pt (0.f, outDb (0.f)); },
                     [this] (juce::Point<float> m)
                     {
                         // A curva passa pelo limiar; a altura em 0 dB define a razão.
                         const float t = thresh.get(), out = juce::jmin (0.f, yOut.fromPx (m.y));
                         ratio.set (out <= t + 0.01f ? ratio.range().end : -t / juce::jmax (0.01f, out - t));
                     },
                     [this] { return ratio.text(); },
                     [this] { return style() != dsp::Compressor::Limit; } });
        addHandle ({ "Joelho", { &knee },
                     [this] { return juce::Point<float> (xIn.toPx (thresh.get() + eff().kneeDb * 0.5f), yOut.p0); },
                     [this] (juce::Point<float> m) { knee.set (2.f * (xIn.fromPx (m.x) - thresh.get())); },
                     [this] { return knee.text(); },
                     [this] { return style() != dsp::Compressor::Limit; } });
        addHandle ({ "Ataque", { &attack },
                     [this] { return juce::Point<float> (tA.toPx (eff().attackMs), yEnv.toPx (1.f - std::exp (-1.f))); },
                     [this] (juce::Point<float> m) { attack.set (userAttackFor (tA.fromPx (m.x))); },
                     [this] { return attack.text() + (style() == dsp::Compressor::Clean || style() == dsp::Compressor::Vintage ? juce::String()
                                                       : "  (usado: " + ms (eff().attackMs) + ")"); },
                     [this] { return style() != dsp::Compressor::Limit; } });
        addHandle ({ "Relaxamento", { &release },
                     [this] { return juce::Point<float> (tR.toPx (release.get()), yEnv.toPx (std::exp (-1.f))); },
                     [this] (juce::Point<float> m) { release.set (tR.fromPx (m.x)); },
                     [this] { return release.text(); } });
    }

    // Converte o ataque que o estilo usa de volta para o valor do botão.
    float userAttackFor (float effMs) const
    {
        switch (style())
        {
            case dsp::Compressor::Opto: return effMs / 1.5f;
            case dsp::Compressor::Fet:  return effMs / 0.3f;
            case dsp::Compressor::Bus:  return juce::jmax (10.f, effMs);
            default:                    return effMs;
        }
    }

    dsp::Compressor::Settings user() const
    {
        dsp::Compressor::Settings s;
        s.threshDb = thresh.get(); s.ratio = ratio.get(); s.kneeDb = knee.get();
        s.attackMs = attack.get(); s.releaseMs = release.get();
        s.autoRelease = raw (id::compAutoRelease) > 0.5f; s.style = style();
        return s;
    }
    dsp::Compressor::Settings eff() const { return dsp::Compressor::effective (user()); }

    void resized() override
    {
        auto r = getLocalBounds().toFloat().reduced (8);
        auto left = r.removeFromLeft (juce::jmin (r.getHeight(), r.getWidth() * 0.55f));
        curveArea = left;
        r.removeFromLeft (12);
        envArea = r;

        auto plot = left.reduced (40, 30).withTrimmedTop (6);
        xIn = { -60.f, 0.f, plot.getX(), plot.getRight() };
        yOut = { -60.f, 0.f, plot.getBottom(), plot.getY() };

        auto env = envArea.reduced (16, 30).withTrimmedTop (6).withTrimmedBottom (14);
        const float split = env.getX() + env.getWidth() * 0.4f;
        tA = { 0.f, 150.f, env.getX(), split - 8, Axis::Sqrt };
        tR = { 0.f, 1000.f, split + 8, env.getRight(), Axis::Sqrt };
        yEnv = { 0.f, 1.f, env.getBottom(), env.getY() };
    }

protected:
    void drawGraph (juce::Graphics& g) override
    {
        const auto e = eff(), u = user();
        const bool on = raw (id::compOn) > 0.5f;

        // ---- Curva de transferência
        drawFrame (g, curveArea);
        caption (g, "CURVA (entrada x saída)"_u, curveArea.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        for (float db = -60.f; db <= 0.f; db += 12.f)
        {
            gridLine (g, xIn.toPx (db), yOut.p1, xIn.toPx (db), yOut.p0, db == 0.f);
            gridLine (g, xIn.p0, yOut.toPx (db), xIn.p1, yOut.toPx (db), db == 0.f);
            caption (g, juce::String ((int) db), { xIn.toPx (db) - 16, yOut.p0 + 4, 32, 12 }, juce::Justification::centred);
            caption (g, juce::String ((int) db), { xIn.p0 - 34, yOut.toPx (db) - 6, 30, 12 }, juce::Justification::centredRight);
        }
        caption (g, "entrada (dB)", { xIn.p0, yOut.p0 + 15, xIn.p1 - xIn.p0, 12 }, juce::Justification::centred);
        g.setColour (juce::Colour (0xff4a3c32));
        g.drawLine (xIn.p0, yOut.p0, xIn.p1, yOut.p1, 1.f); // 1:1 (sem compressão)

        if (e.ratio != u.ratio || e.kneeDb != u.kneeDb)
        {
            // Curva pedida pelos botões, quando o estilo muda algo.
            juce::Path d;
            tracePath (d, u);
            juce::Path dashed;
            const float dash[] = { 4.f, 4.f };
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, d, dash, 2);
            g.setColour (colours::dim);
            g.fillPath (dashed);
        }
        juce::Path c;
        tracePath (c, e);
        g.setColour (on ? colours::amber : colours::dim);
        g.strokePath (c, juce::PathStrokeType (2.2f));

        // Faixa do joelho
        const float k0 = xIn.toPx (e.threshDb - e.kneeDb * 0.5f), k1 = xIn.toPx (e.threshDb + e.kneeDb * 0.5f);
        g.setColour (colours::ember.withAlpha (0.12f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (k0, yOut.p1, juce::jmax (k0 + 1, k1), yOut.p0));

        // Ponto ao vivo: nível que o detector vê e a redução real.
        const float in = proc.meters.compInDb.load();
        if (on && in > -59.f)
        {
            const float gr = proc.meters.compGr.load();
            const auto p = pt (in, in - gr);
            g.setColour (colours::ok);
            g.fillEllipse (p.x - 4, p.y - 4, 8, 8);
        }

        auto info = curveArea.reduced (12, 8).removeFromTop (14);
        juce::String note;
        switch (u.style)
        {
            case dsp::Compressor::Opto:  note = "Óptico: joelho mínimo de 10 dB"_u; break;
            case dsp::Compressor::Fet:   note = "FET: joelho máximo de 3 dB"_u; break;
            case dsp::Compressor::Bus:   note = "Bus: razão até 4:1, joelho mín. 8 dB"_u; break;
            case dsp::Compressor::Limit: note = "Limitador: razão e joelho fixos"_u; break;
            default: break;
        }
        caption (g, note, info, juce::Justification::centredRight);

        // ---- Envelope (ataque e relaxamento)
        drawFrame (g, envArea);
        caption (g, "TEMPO (como a redução entra e sai)"_u, envArea.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        for (float t : { 1.f, 10.f, 50.f, 100.f, 150.f })
        {
            gridLine (g, tA.toPx (t), yEnv.p1, tA.toPx (t), yEnv.p0);
            caption (g, juce::String ((int) t), { tA.toPx (t) - 14, yEnv.p0 + 4, 28, 12 }, juce::Justification::centred);
        }
        for (float t : { 10.f, 100.f, 300.f, 600.f, 1000.f })
        {
            gridLine (g, tR.toPx (t), yEnv.p1, tR.toPx (t), yEnv.p0);
            caption (g, juce::String ((int) t), { tR.toPx (t) - 16, yEnv.p0 + 4, 32, 12 }, juce::Justification::centred);
        }
        caption (g, "voz entra: ataque (ms)", { tA.p0, yEnv.p0 + 16, tA.p1 - tA.p0, 12 }, juce::Justification::centred);
        caption (g, "voz para: relaxamento (ms)", { tR.p0, yEnv.p0 + 16, tR.p1 - tR.p0, 12 }, juce::Justification::centred);
        caption (g, "redução"_u, { tA.p0, yEnv.p1 - 14, 80, 12 });

        juce::Path env;
        for (int i = 0; i <= 80; ++i)
        {
            const float x = tA.p0 + (tA.p1 - tA.p0) * (float) i / 80.f, t = tA.fromPx (x);
            const float y = yEnv.toPx (1.f - std::exp (-t / juce::jmax (0.05f, e.attackMs)));
            if (i == 0) env.startNewSubPath (x, y); else env.lineTo (x, y);
        }
        for (int i = 0; i <= 80; ++i)
        {
            const float x = tR.p0 + (tR.p1 - tR.p0) * (float) i / 80.f, t = tR.fromPx (x);
            env.lineTo (x, yEnv.toPx (std::exp (-t / juce::jmax (1.f, e.releaseMs))));
        }
        g.setColour (on ? colours::amber : colours::dim);
        g.strokePath (env, juce::PathStrokeType (2.f));
        if (e.autoRelease)
            caption (g, "automático: até 4x mais lento em reduções longas"_u,
                     { tR.p0 - 40, yEnv.p1 - 14, tR.p1 - tR.p0 + 40, 12 }, juce::Justification::centredRight);
    }

private:
    float raw (const char* pid) const { return proc.apvts.getRawParameterValue (pid)->load(); }
    int style() const { return (int) raw (id::compStyle); }
    float outDb (float inDb) const { const auto e = eff(); return inDb - dsp::Compressor::reductionDb (e, inDb); }
    juce::Point<float> pt (float in, float out) const { return { xIn.toPx (in), yOut.toPx (juce::jlimit (-60.f, 0.f, out)) }; }
    void tracePath (juce::Path& p, const dsp::Compressor::Settings& s) const
    {
        for (int i = 0; i <= 120; ++i)
        {
            const float in = -60.f + 60.f * (float) i / 120.f;
            const auto q = pt (in, in - dsp::Compressor::reductionDb (s, in));
            if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
        }
    }
    static juce::String ms (float v) { return (v < 10.f ? juce::String (v, 1) : juce::String (juce::roundToInt (v))) + " ms"; }

    MilionProcessor& proc;
    ParamLink thresh, ratio, knee, attack, release;
    juce::Rectangle<float> curveArea, envArea;
    Axis xIn, yOut, tA, tR, yEnv;
};

// ---------------------------------------------------------------------------------------------
// Gate: curva do expansor (limiar e atenuação), com o piso de ruído que o modo adaptativo aprendeu.
class GateGraph : public GraphView
{
public:
    explicit GateGraph (MilionProcessor& p)
        : proc (p), thresh (p.apvts, id::gateThresh), range (p.apvts, id::gateRange)
    {
        addHandle ({ "Limiar", { &thresh },
                     [this] { return pt (thresh.get(), thresh.get()); },
                     [this] (juce::Point<float> m) { thresh.set (xIn.fromPx (m.x)); },
                     [this] { return thresh.text(); } });
        addHandle ({ "Atenuação"_u, { &range },
                     [this] { const float x = rangeX(); return pt (x, x - range.get()); },
                     [this] (juce::Point<float> m) { const float x = rangeX(); range.set (x - yOut.fromPx (m.y)); },
                     [this] { return range.text(); } });
    }

    void resized() override
    {
        area = getLocalBounds().toFloat().reduced (8);
        auto plot = area.reduced (44, 30).withTrimmedTop (6);
        const float side = juce::jmin (plot.getWidth(), plot.getHeight());
        plot = plot.withSizeKeepingCentre (side * 1.4f > plot.getWidth() ? plot.getWidth() : side * 1.4f, side);
        xIn = { -90.f, 0.f, plot.getX(), plot.getRight() };
        yOut = { kOutLo, 0.f, plot.getBottom(), plot.getY() }; // vai abaixo de -90 para caber a atenuação máxima
    }

protected:
    void drawGraph (juce::Graphics& g) override
    {
        const bool on = raw (id::gateOn) > 0.5f, adaptive = raw (id::gateAuto) > 0.5f;
        const float floorDb = proc.meters.noiseFloorDb.load();
        const float t = dsp::AdaptiveGate::effectiveThresholdDb (thresh.get(), floorDb, adaptive), rg = range.get();

        drawFrame (g, area);
        caption (g, "GATE (entrada x saída)"_u, area.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        for (float db = -90.f; db <= 0.f; db += 15.f)
        {
            gridLine (g, xIn.toPx (db), yOut.p1, xIn.toPx (db), yOut.p0, db == 0.f);
            caption (g, juce::String ((int) db), { xIn.toPx (db) - 16, yOut.p0 + 4, 32, 12 }, juce::Justification::centred);
        }
        for (float db = -120.f; db <= 0.f; db += 15.f)
        {
            gridLine (g, xIn.p0, yOut.toPx (db), xIn.p1, yOut.toPx (db), db == 0.f);
            caption (g, juce::String ((int) db), { xIn.p0 - 36, yOut.toPx (db) - 6, 32, 12 }, juce::Justification::centredRight);
        }
        caption (g, "entrada (dB)", { xIn.p0, yOut.p0 + 15, xIn.p1 - xIn.p0, 12 }, juce::Justification::centred);

        // Piso de ruído aprendido
        g.setColour (colours::ok.withAlpha (0.5f));
        const float fx = xIn.toPx (floorDb);
        g.drawLine (fx, yOut.p1, fx, yOut.p0, 1.f);
        caption (g, "piso de ruído "_u + juce::String (juce::roundToInt (floorDb)) + " dB", { fx + 4, yOut.p1 + 2, 140, 12 },
                 juce::Justification::centredLeft, colours::ok.withAlpha (0.8f));

        if (adaptive && t > thresh.get() + 0.1f)
        {
            const float ux = xIn.toPx (thresh.get());
            juce::Path d; d.startNewSubPath (ux, yOut.p1); d.lineTo (ux, yOut.p0);
            juce::Path dashed;
            const float dash[] = { 4.f, 4.f };
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, d, dash, 2);
            g.setColour (colours::dim);
            g.fillPath (dashed);
            caption (g, "adaptativo: limiar subiu para "_u + juce::String (t, 1) + " dB (piso + 8 dB)",
                     area.reduced (12, 8).removeFromTop (14), juce::Justification::centredRight);
        }

        juce::Path c;
        for (int i = 0; i <= 180; ++i)
        {
            const float in = -90.f + 90.f * (float) i / 180.f;
            const auto q = pt (in, dsp::AdaptiveGate::outputDb (in, t, rg));
            if (i == 0) c.startNewSubPath (q); else c.lineTo (q);
        }
        g.setColour (on ? colours::amber : colours::dim);
        g.strokePath (c, juce::PathStrokeType (2.2f));

        const float lvl = proc.meters.gateLevelDb.load();
        if (on && lvl > -89.f)
        {
            const auto p = pt (lvl, dsp::AdaptiveGate::outputDb (lvl, t, rg));
            g.setColour (proc.meters.gateOpen.load() ? colours::ok : juce::Colours::red.withAlpha (0.8f));
            g.fillEllipse (p.x - 4, p.y - 4, 8, 8);
        }
        if (! on)
            caption (g, "Gate desligado: ligue em \"Gate\" ao lado para ouvir.", { xIn.p0, yOut.p1 + 4, xIn.p1 - xIn.p0, 14 },
                     juce::Justification::centred, colours::text);
    }

private:
    float raw (const char* pid) const { return proc.apvts.getRawParameterValue (pid)->load(); }
    float rangeX() const { return juce::jmax (-88.f, thresh.get() - 15.f); }
    juce::Point<float> pt (float in, float out) const { return { xIn.toPx (in), yOut.toPx (juce::jlimit (kOutLo, 0.f, out)) }; }

    static constexpr float kOutLo = -130.f;
    MilionProcessor& proc;
    ParamLink thresh, range;
    juce::Rectangle<float> area;
    Axis xIn, yOut;
};

// ---------------------------------------------------------------------------------------------
// Tela de edição manual: gráfico grande à esquerda e os controles do módulo à direita.
class ManualEditor : public juce::Component
{
public:
    ManualEditor()
    {
        closeButton.onClick = [this] { close(); };
        closeButton.setTooltip ("Volta para a página Mix (Esc)."_u);
        addAndMakeVisible (closeButton);
        setWantsKeyboardFocus (true);
    }

    void open (const juce::String& t, std::unique_ptr<GraphView> g, std::unique_ptr<ModulePanel> p)
    {
        title = t;
        graph = std::move (g);
        panel = std::move (p);
        addAndMakeVisible (*graph);
        addAndMakeVisible (*panel);
        setVisible (true);
        toFront (true);
        resized();
        grabKeyboardFocus();
    }
    void close()
    {
        setVisible (false);
        graph.reset();
        panel.reset();
    }
    bool isOpen() const { return isVisible() && graph != nullptr; }
    GraphView* getGraph() const { return graph.get(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::bg);
        auto head = getLocalBounds().reduced (12, 6).removeFromTop (28).toFloat();
        g.setColour (colours::text);
        g.setFont (juce::FontOptions (16.f, juce::Font::bold));
        g.drawText (upperPt ("Edição manual: "_u + title), head, juce::Justification::centredLeft);
        g.setColour (colours::dim);
        g.setFont (juce::FontOptions (12.f));
        g.drawText ("Arraste os pontos. Shift = ajuste fino. Duplo clique = valor padrão. Roda do mouse = passo a passo."_u,
                    head.withTrimmedRight (110), juce::Justification::centredRight);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (6);
        auto head = r.removeFromTop (34);
        closeButton.setBounds (head.removeFromRight (96).reduced (4, 3));
        if (panel) panel->setBounds (r.removeFromRight (320));
        if (graph) graph->setBounds (r);
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey) { close(); return true; }
        return false;
    }

private:
    juce::String title;
    juce::TextButton closeButton { "Fechar" };
    std::unique_ptr<GraphView> graph;
    std::unique_ptr<ModulePanel> panel;
};
} // namespace milion::ui
