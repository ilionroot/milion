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
                     [this] (juce::Point<float> m)
                     {
                         // Se o estilo prende o joelho (Óptico >= 10, FET <= 3), não mexe no botão à toa.
                         auto cand = user();
                         cand.kneeDb = 2.f * (xIn.fromPx (m.x) - thresh.get());
                         if (std::abs (dsp::Compressor::effective (cand).kneeDb - eff().kneeDb) > 0.05f) knee.set (cand.kneeDb);
                     },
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
// Resposta de filtros de 2ª ordem (Q 0,707) para desenhar os cortes de grave/agudo.
inline float hpDb (float f, float fc) { const float x = f / fc; return 20.f * std::log10 (x * x / std::sqrt ((1 - x * x) * (1 - x * x) + 2 * x * x)); }
inline float lpDb (float f, float fc) { const float x = f / fc; return 20.f * std::log10 (1.f / std::sqrt ((1 - x * x) * (1 - x * x) + 2 * x * x)); }

// Faixa de frequência com corte de graves e de agudos arrastáveis (delay e reverb).
struct FilterStrip
{
    Axis f, y;
    juce::Rectangle<float> area;

    void layout (juce::Rectangle<float> r)
    {
        area = r;
        auto plot = r.reduced (40, 24).withTrimmedTop (4);
        f = { 20.f, 20000.f, plot.getX(), plot.getRight(), Axis::Log };
        y = { -24.f, 3.f, plot.getBottom(), plot.getY() };
    }
    void draw (juce::Graphics& g, const juce::String& title, float hp, float lp, float lpUsed, bool on) const
    {
        g.setColour (juce::Colour (0xff1a1512)); g.fillRoundedRectangle (area, 6);
        g.setColour (colours::panelEdge); g.drawRoundedRectangle (area, 6, 1);
        g.setColour (colours::text); g.setFont (juce::FontOptions (11.f));
        g.drawText (title, area.reduced (12, 6).removeFromTop (14), juce::Justification::centredLeft);
        g.setFont (juce::FontOptions (10.5f));
        for (float hz : { 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f })
        {
            g.setColour (juce::Colour (0xff2c241f)); g.drawVerticalLine ((int) f.toPx (hz), y.p1, y.p0);
            g.setColour (colours::dim);
            g.drawText (hz >= 1000 ? juce::String ((int) (hz / 1000)) + "k" : juce::String ((int) hz), (int) f.toPx (hz) - 16, (int) y.p0 + 3, 32, 12, juce::Justification::centred);
        }
        g.setColour (juce::Colour (0xff4a3c32)); g.drawHorizontalLine ((int) y.toPx (0.f), f.p0, f.p1);
        auto trace = [&] (float lpHz)
        {
            juce::Path p;
            for (int i = 0; i <= 160; ++i)
            {
                const float x = f.p0 + (f.p1 - f.p0) * (float) i / 160.f, hz = f.fromPx (x);
                const float db = juce::jlimit (-24.f, 3.f, hpDb (hz, hp) + lpDb (hz, lpHz));
                if (i == 0) p.startNewSubPath (x, y.toPx (db)); else p.lineTo (x, y.toPx (db));
            }
            return p;
        };
        if (lpUsed < lp - 1.f)
        {
            juce::Path dashed;
            const float dash[] = { 4.f, 4.f };
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, trace (lp), dash, 2);
            g.setColour (colours::dim); g.fillPath (dashed);
        }
        g.setColour (on ? colours::amber : colours::dim);
        g.strokePath (trace (lpUsed), juce::PathStrokeType (2.f));
    }
    juce::Point<float> handleAt (float hz) const { return { f.toPx (hz), y.toPx (-3.f) }; }
};

// ---------------------------------------------------------------------------------------------
// De-esser: onde ele age (frequência), a partir de quando (limiar) e quanto no máximo (redução).
class DeEsserGraph : public GraphView
{
public:
    explicit DeEsserGraph (MilionProcessor& p)
        : proc (p), freq (p.apvts, id::dsFreq), thresh (p.apvts, id::dsThresh), range (p.apvts, id::dsRange)
    {
        addHandle ({ "Frequência / limiar"_u, { &freq, &thresh },
                     [this] { return juce::Point<float> (fx.toPx (freq.get()), yDb.toPx (thresh.get())); },
                     [this] (juce::Point<float> m) { freq.set (fx.fromPx (m.x)); thresh.set (yDb.fromPx (m.y)); },
                     [this] { return freq.text() + ", limiar " + thresh.text(); } });
        addHandle ({ "Redução máxima"_u, { &range },
                     [this] { return juce::Point<float> (rangeX(), yDb.toPx (-range.get())); },
                     [this] (juce::Point<float> m) { range.set (-yDb.fromPx (m.y)); },
                     [this] { return range.text(); } });
    }

    void resized() override
    {
        area = getLocalBounds().toFloat().reduced (8);
        auto plot = area.reduced (48, 34).withTrimmedTop (6);
        fx = { 1000.f, 20000.f, plot.getX(), plot.getRight(), Axis::Log };
        yDb = { -30.f, 0.f, plot.getBottom(), plot.getY() };
    }

protected:
    void drawGraph (juce::Graphics& g) override
    {
        const bool on = proc.apvts.getRawParameterValue (id::dsOn)->load() > 0.5f;
        const float f0 = freq.get(), split = f0 * 0.7f;
        drawFrame (g, area);
        caption (g, "DE-ESSER (onde e quanto ele abaixa os 'S')", area.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        for (float hz : { 1000.f, 2000.f, 3000.f, 5000.f, 8000.f, 12000.f, 20000.f })
        {
            gridLine (g, fx.toPx (hz), yDb.p1, fx.toPx (hz), yDb.p0);
            caption (g, juce::String (hz / 1000.f, hz < 10000.f && hz != (int) hz ? 1 : 0) + "k", { fx.toPx (hz) - 16, yDb.p0 + 4, 32, 12 }, juce::Justification::centred);
        }
        for (float db = -30.f; db <= 0.f; db += 5.f)
        {
            gridLine (g, fx.p0, yDb.toPx (db), fx.p1, yDb.toPx (db), db == 0.f);
            caption (g, juce::String ((int) db) + " dB", { fx.p0 - 46, yDb.toPx (db) - 6, 42, 12 }, juce::Justification::centredRight);
        }
        caption (g, "frequência (Hz)"_u, { fx.p0, yDb.p0 + 17, fx.p1 - fx.p0, 12 }, juce::Justification::centred);

        // Faixa afetada (acima do divisor em 0,7 x frequência)
        g.setColour (colours::ember.withAlpha (0.10f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (fx.toPx (split), yDb.p1, fx.p1, yDb.p0));

        // Ganho com a redução máxima e com a redução de agora.
        auto curve = [&] (float red)
        {
            juce::Path p;
            for (int i = 0; i <= 160; ++i)
            {
                const float x = fx.p0 + (fx.p1 - fx.p0) * (float) i / 160.f, hz = fx.fromPx (x);
                const float band = std::pow (10.f, hpDb (hz, split) / 20.f); // parte que vai para a banda dos "S"
                const float db = 20.f * std::log10 (juce::jmax (1e-4f, 1.f - band + band * std::pow (10.f, -red / 20.f)));
                if (i == 0) p.startNewSubPath (x, yDb.toPx (db)); else p.lineTo (x, yDb.toPx (db));
            }
            return p;
        };
        juce::Path dashed;
        const float dash[] = { 4.f, 4.f };
        juce::PathStrokeType (1.4f).createDashedStroke (dashed, curve (range.get()), dash, 2);
        g.setColour (colours::dim); g.fillPath (dashed);
        const float gr = on ? proc.meters.dsGr.load() : 0.f;
        g.setColour (on ? colours::ok : colours::dim);
        g.strokePath (curve (gr), juce::PathStrokeType (2.f));

        // Linha do limiar
        g.setColour (on ? colours::amber : colours::dim);
        const float ty = yDb.toPx (thresh.get());
        g.drawLine (fx.toPx (split), ty, fx.p1, ty, 1.2f);
        caption (g, "limiar: o 'S' precisa passar tanto acima do resto da voz", { fx.toPx (split) + 6, ty - 15, 340, 12 });
        caption (g, "tracejado = redução máxima; verde = redução agora"_u, area.reduced (12, 8).removeFromTop (14), juce::Justification::centredRight);
    }

private:
    float rangeX() const { return juce::jmin (fx.p1 - 20.f, fx.toPx (freq.get()) + 60.f); }

    MilionProcessor& proc;
    ParamLink freq, thresh, range;
    juce::Rectangle<float> area;
    Axis fx, yDb;
};

// ---------------------------------------------------------------------------------------------
// Delay: as repetições no tempo (tempo, repetições, mistura) e os filtros das repetições.
class DelayGraph : public GraphView
{
public:
    explicit DelayGraph (MilionProcessor& p)
        : proc (p), time (p.apvts, id::dlyTime), div (p.apvts, id::dlyDiv), fb (p.apvts, id::dlyFeedback),
          mix (p.apvts, id::dlyMix), hp (p.apvts, id::dlyHP), lp (p.apvts, id::dlyLP)
    {
        addHandle ({ "Tempo / mistura", { &time, &div, &mix },
                     [this] { return juce::Point<float> (tx.toPx (delayMs()), yLvl.toPx (mix.get() / 100.f)); },
                     [this] (juce::Point<float> m)
                     {
                         const float ms = tx.fromPx (m.x);
                         if (synced()) div.set ((float) nearestDelayDivision (ms, proc.hostBpm.load()));
                         else time.set (ms);
                         mix.set (100.f * yLvl.fromPx (m.y));
                     },
                     [this] { return (synced() ? div.text() + " (" + juce::String (juce::roundToInt (delayMs())) + " ms)" : time.text())
                                     + ", mistura " + mix.text(); } });
        addHandle ({ "Repetições"_u, { &fb },
                     [this] { return juce::Point<float> (tx.toPx (2.f * delayMs()), yLvl.toPx (mix.get() / 100.f * fb.get() / 100.f)); },
                     [this] (juce::Point<float> m) { fb.set (100.f * yLvl.fromPx (m.y) / juce::jmax (0.01f, mix.get() / 100.f)); },
                     [this] { return fb.text(); } });
        addHandle ({ "Corta grave", { &hp },
                     [this] { return strip.handleAt (hp.get()); },
                     [this] (juce::Point<float> m) { hp.set (strip.f.fromPx (m.x)); },
                     [this] { return hp.text(); } });
        addHandle ({ "Corta agudo", { &lp },
                     [this] { return strip.handleAt (lp.get()); },
                     [this] (juce::Point<float> m) { lp.set (strip.f.fromPx (m.x)); },
                     [this] { return lp.text(); } });
    }

    float delayMs() const
    {
        return effectiveDelayMs (synced(), (int) div.get(), proc.hostBpm.load(), time.get());
    }

    void resized() override
    {
        auto r = getLocalBounds().toFloat().reduced (8);
        strip.layout (r.removeFromBottom (juce::jmax (140.f, r.getHeight() * 0.32f)));
        r.removeFromBottom (10);
        area = r;
        auto plot = area.reduced (44, 30).withTrimmedTop (6);
        tx = { 0.f, 4000.f, plot.getX(), plot.getRight(), Axis::Sqrt };
        yLvl = { 0.f, 1.f, plot.getBottom(), plot.getY(), Axis::Sqrt }; // mistura baixa continua visível
    }

protected:
    void drawGraph (juce::Graphics& g) override
    {
        const bool on = raw (id::dlyOn) > 0.5f, pingPong = raw (id::dlyPingPong) > 0.5f;
        const int mode = (int) raw (id::dlyMode);
        drawFrame (g, area);
        caption (g, "REPETIÇÕES NO TEMPO"_u, area.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        for (float t : { 100.f, 250.f, 500.f, 1000.f, 2000.f, 3000.f, 4000.f })
        {
            gridLine (g, tx.toPx (t), yLvl.p1, tx.toPx (t), yLvl.p0);
            caption (g, t >= 1000.f ? juce::String (t / 1000.f, 0) + " s" : juce::String ((int) t) + " ms", { tx.toPx (t) - 22, yLvl.p0 + 4, 44, 12 }, juce::Justification::centred);
        }
        for (float v : { 0.05f, 0.1f, 0.25f, 0.5f, 0.75f, 1.f })
        {
            gridLine (g, tx.p0, yLvl.toPx (v), tx.p1, yLvl.toPx (v));
            caption (g, juce::String (juce::roundToInt (v * 100)) + "%", { tx.p0 - 40, yLvl.toPx (v) - 6, 36, 12 }, juce::Justification::centredRight);
        }

        // Voz original e cada repetição (cai pelo fator de repetições).
        g.setColour (colours::text.withAlpha (0.6f));
        g.fillRect (juce::Rectangle<float> (tx.toPx (0.f), yLvl.p1, 4.f, yLvl.p0 - yLvl.p1));
        caption (g, "voz", { tx.toPx (0.f) + 6, yLvl.p1, 40, 12 });
        const float d = delayMs(), f = fb.get() / 100.f;
        float lvl = mix.get() / 100.f;
        for (int k = 1; lvl > 0.003f && k * d <= 4000.f && k < 200; ++k, lvl *= f)
        {
            const float x = tx.toPx (k * d);
            const bool right = pingPong && (k % 2 == 0);
            g.setColour ((on ? (right ? colours::ok : colours::amber) : colours::dim).withAlpha (0.85f));
            g.fillRect (juce::Rectangle<float> (x - 2.f, yLvl.toPx (lvl), 4.f, yLvl.p0 - yLvl.toPx (lvl)));
        }
        juce::String note;
        if (synced()) note << "sincronizado: " << div.text() << " a " << juce::roundToInt (proc.hostBpm.load()) << " BPM (arrastar escolhe a divisão)"_u;
        if (pingPong) note << (note.isEmpty() ? "" : "   ") << "ping-pong: laranja = esquerda, verde = direita";
        caption (g, note, area.reduced (12, 8).removeFromTop (14), juce::Justification::centredRight);
        if (mode == dsp::StereoDelay::Reverse)
            caption (g, "Reverso: cada repetição toca de trás para frente", { tx.p0, yLvl.p1 + 2, tx.p1 - tx.p0, 12 }, juce::Justification::centredRight);

        const float lpUsed = dsp::StereoDelay::effectiveLowPassHz (lp.get(), mode);
        strip.draw (g, lpUsed < lp.get() - 1.f ? "FILTROS DAS REPETIÇÕES (o tipo limita o agudo a "_u + juce::String (lpUsed / 1000.f, 1) + " kHz)"
                                               : "FILTROS DAS REPETIÇÕES"_u, hp.get(), lp.get(), lpUsed, on);
    }

private:
    float raw (const char* pid) const { return proc.apvts.getRawParameterValue (pid)->load(); }
    bool synced() const { return raw (id::dlySync) > 0.5f; }

    MilionProcessor& proc;
    ParamLink time, div, fb, mix, hp, lp;
    juce::Rectangle<float> area;
    Axis tx, yLvl;
    FilterStrip strip;
};

// ---------------------------------------------------------------------------------------------
// Reverb: cauda no tempo (pré-atraso, mistura, decaimento) e os filtros da cauda.
class ReverbGraph : public GraphView
{
public:
    explicit ReverbGraph (MilionProcessor& p)
        : proc (p), pre (p.apvts, id::rvbPredelay), decay (p.apvts, id::rvbDecay), mix (p.apvts, id::rvbMix),
          lowCut (p.apvts, id::rvbLowCut), damp (p.apvts, id::rvbDamp)
    {
        addHandle ({ "Pré-atraso / mistura"_u, { &pre, &mix },
                     [this] { return juce::Point<float> (tx.toPx (pre.get()), yDb.toPx (mixDb())); },
                     [this] (juce::Point<float> m) { pre.set (tx.fromPx (m.x)); mix.set (100.f * std::pow (10.f, yDb.fromPx (m.y) / 20.f)); },
                     [this] { return pre.text() + ", mistura " + mix.text(); } });
        addHandle ({ "Decaimento", { &decay },
                     // O ponto fica na metade da queda (-30 dB): o tempo até ele é metade do decaimento.
                     [this] { return juce::Point<float> (tx.toPx (pre.get() + 500.f * decay.get()), yDb.toPx (mixDb() - 30.f)); },
                     [this] (juce::Point<float> m) { decay.set ((tx.fromPx (m.x) - pre.get()) / 500.f); },
                     [this] { return decay.text() + " (cai 60 dB)"; } });
        addHandle ({ "Corta grave", { &lowCut },
                     [this] { return strip.handleAt (lowCut.get()); },
                     [this] (juce::Point<float> m) { lowCut.set (strip.f.fromPx (m.x)); },
                     [this] { return lowCut.text(); } });
        addHandle ({ "Corta agudo", { &damp },
                     [this] { return strip.handleAt (damp.get()); },
                     [this] (juce::Point<float> m) { damp.set (strip.f.fromPx (m.x)); },
                     [this] { return damp.text(); } });
    }

    void resized() override
    {
        auto r = getLocalBounds().toFloat().reduced (8);
        strip.layout (r.removeFromBottom (juce::jmax (140.f, r.getHeight() * 0.32f)));
        r.removeFromBottom (10);
        area = r;
        auto plot = area.reduced (48, 30).withTrimmedTop (6);
        tx = { 0.f, 10200.f, plot.getX(), plot.getRight(), Axis::Sqrt };
        yDb = { -72.f, 0.f, plot.getBottom(), plot.getY() };
    }

protected:
    void drawGraph (juce::Graphics& g) override
    {
        const bool on = proc.apvts.getRawParameterValue (id::rvbOn)->load() > 0.5f;
        const int type = (int) proc.apvts.getRawParameterValue (id::rvbType)->load();
        drawFrame (g, area);
        caption (g, "CAUDA DO REVERB NO TEMPO", area.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        for (float t : { 25.f, 100.f, 250.f, 500.f, 1000.f, 2000.f, 4000.f, 7000.f, 10000.f })
        {
            gridLine (g, tx.toPx (t), yDb.p1, tx.toPx (t), yDb.p0);
            caption (g, t >= 1000.f ? juce::String (t / 1000.f, 0) + " s" : juce::String ((int) t) + " ms", { tx.toPx (t) - 22, yDb.p0 + 4, 44, 12 }, juce::Justification::centred);
        }
        for (float db = -72.f; db <= 0.f; db += 12.f)
        {
            gridLine (g, tx.p0, yDb.toPx (db), tx.p1, yDb.toPx (db), db == 0.f);
            caption (g, juce::String ((int) db) + " dB", { tx.p0 - 46, yDb.toPx (db) - 6, 42, 12 }, juce::Justification::centredRight);
        }

        g.setColour (colours::text.withAlpha (0.6f));
        g.fillRect (juce::Rectangle<float> (tx.toPx (0.f), yDb.p1, 4.f, yDb.p0 - yDb.p1));
        caption (g, "voz", { tx.toPx (0.f) + 6, yDb.p1, 40, 12 });

        // Cauda: cai 60 dB em "decaimento" segundos depois do pré-atraso (o Gated corta de repente).
        const float p0 = pre.get(), dS = decay.get(), m = mixDb();
        juce::Path tail;
        tail.startNewSubPath (tx.toPx (p0), yDb.p0);
        for (int i = 0; i <= 120; ++i)
        {
            const float t = p0 + 1000.f * dS * 1.2f * (float) i / 120.f;
            float db = m - 60.f * (t - p0) / (1000.f * dS);
            if (type == 8 && t - p0 > 280.f) db = -72.f;
            tail.lineTo (tx.toPx (juce::jmin (t, 10200.f)), yDb.toPx (juce::jmax (-72.f, db)));
        }
        tail.lineTo (tx.toPx (juce::jmin (p0 + 1200.f * dS, 10200.f)), yDb.p0);
        tail.closeSubPath();
        g.setColour ((on ? colours::ember : colours::dim).withAlpha (0.18f));
        g.fillPath (tail);
        g.setColour (on ? colours::amber : colours::dim);
        g.strokePath (tail, juce::PathStrokeType (1.8f));
        if (type == 8)
            caption (g, "Gated (anos 80): a cauda é cortada logo que a voz para"_u, area.reduced (12, 8).removeFromTop (14), juce::Justification::centredRight);

        strip.draw (g, "FILTROS DA CAUDA", lowCut.get(), damp.get(), damp.get(), on);
    }

private:
    float mixDb() const { return juce::jmax (-60.f, 20.f * std::log10 (juce::jmax (0.001f, mix.get() / 100.f))); }

    MilionProcessor& proc;
    ParamLink pre, decay, mix, lowCut, damp;
    juce::Rectangle<float> area;
    Axis tx, yDb;
    FilterStrip strip;
};

// ---------------------------------------------------------------------------------------------
// Acha o valor de um parâmetro (entre lo e hi) que leva f(valor) até o alvo. f deve ser monotônica.
inline float solveMonotonic (float lo, float hi, float target, const std::function<float (float)>& f)
{
    const bool rising = f (hi) >= f (lo);
    for (int i = 0; i < 40; ++i)
    {
        const float m = 0.5f * (lo + hi);
        if ((f (m) < target) == rising) lo = m; else hi = m;
    }
    return 0.5f * (lo + hi);
}

// ---------------------------------------------------------------------------------------------
// Modulação: o LFO no tempo (velocidade e profundidade), os dois lados e a mistura.
class ModulationGraph : public GraphView
{
public:
    explicit ModulationGraph (MilionProcessor& p)
        : proc (p), rate (p.apvts, id::chRate), depth (p.apvts, id::chDepth), mix (p.apvts, id::chMix)
    {
        addHandle ({ "Velocidade / profundidade", { &rate, &depth },
                     [this] { return juce::Point<float> (tx.toPx (0.25f / rate.get()), yv.toPx (depth.get() / 100.f)); },
                     [this] (juce::Point<float> m)
                     {
                         rate.set (0.25f / juce::jmax (0.001f, tx.fromPx (m.x)));
                         depth.set (100.f * juce::jlimit (0.f, 1.f, yv.fromPx (m.y)));
                     },
                     [this] { return rate.text() + ", profundidade " + depth.text(); } });
        addHandle ({ "Mistura", { &mix },
                     [this] { return juce::Point<float> (mixX, ym.toPx (mix.get() / 100.f)); },
                     [this] (juce::Point<float> m) { mix.set (100.f * ym.fromPx (m.y)); },
                     [this] { return mix.text(); } });
    }

    void resized() override
    {
        area = getLocalBounds().toFloat().reduced (8);
        auto plot = area.reduced (44, 30).withTrimmedTop (6);
        auto mixBar = plot.removeFromRight (70);
        plot.removeFromRight (20);
        tx = { 0.f, 4.f, plot.getX(), plot.getRight() };
        yv = { -1.f, 1.f, plot.getBottom(), plot.getY() };
        ym = { 0.f, 1.f, mixBar.getBottom(), mixBar.getY() };
        mixArea = mixBar;
        mixX = mixBar.getCentreX();
    }

protected:
    void drawGraph (juce::Graphics& g) override
    {
        const bool on = raw (id::chOn) > 0.5f;
        const int mode = (int) raw (id::chMode);
        const float w = raw (id::chWidth) / 100.f;
        drawFrame (g, area);
        static const char* names[] = { "CHORUS", "FLANGER", "PHASER", "VIBRATO" };
        caption (g, juce::String ("LFO DO ") + names[juce::jlimit (0, 3, mode)] + " (como o efeito oscila no tempo)",
                 area.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        for (float t : { 0.25f, 0.5f, 1.f, 1.5f, 2.f, 3.f, 4.f })
        {
            gridLine (g, tx.toPx (t), yv.p1, tx.toPx (t), yv.p0);
            caption (g, juce::String (t, t < 1.f ? 2 : 0) + " s", { tx.toPx (t) - 20, yv.p0 + 4, 40, 12 }, juce::Justification::centred);
        }
        gridLine (g, tx.p0, yv.toPx (0.f), tx.p1, yv.toPx (0.f), true);

        // Lado direito: defasado 1/4 de ciclo (vibrato igual nos dois; phaser pela abertura).
        const float rOff = mode == 3 ? 0.f : mode == 2 ? 0.25f * w : 0.25f;
        auto wave = [&] (float off)
        {
            juce::Path p;
            for (int i = 0; i <= 400; ++i)
            {
                const float x = tx.p0 + (tx.p1 - tx.p0) * (float) i / 400.f, t = tx.fromPx (x);
                const float v = depth.get() / 100.f * std::sin (juce::MathConstants<float>::twoPi * (rate.get() * t + off));
                if (i == 0) p.startNewSubPath (x, yv.toPx (v)); else p.lineTo (x, yv.toPx (v));
            }
            return p;
        };
        if (rOff > 0.f)
        {
            g.setColour ((on ? colours::ok : colours::dim).withAlpha (0.6f));
            g.strokePath (wave (rOff), juce::PathStrokeType (1.4f));
        }
        g.setColour (on ? colours::amber : colours::dim);
        g.strokePath (wave (0.f), juce::PathStrokeType (2.f));
        caption (g, rOff > 0.f ? "laranja = esquerda, verde = direita" : "igual nos dois lados", area.reduced (12, 8).removeFromTop (14),
                 juce::Justification::centredRight);

        // Barra de mistura
        g.setColour (colours::track);
        g.fillRoundedRectangle (mixArea.withSizeKeepingCentre (14, mixArea.getHeight()), 4);
        auto fill = mixArea.withSizeKeepingCentre (14, mixArea.getHeight());
        fill = fill.withTop (ym.toPx (mix.get() / 100.f));
        g.setColour ((on ? colours::ember : colours::dim).withAlpha (0.7f));
        g.fillRoundedRectangle (fill, 4);
        caption (g, "mistura", { mixArea.getX() - 10, mixArea.getBottom() + 4, mixArea.getWidth() + 20, 12 }, juce::Justification::centred);
    }

private:
    float raw (const char* pid) const { return proc.apvts.getRawParameterValue (pid)->load(); }

    MilionProcessor& proc;
    ParamLink rate, depth, mix;
    juce::Rectangle<float> area, mixArea;
    Axis tx, yv, ym;
    float mixX = 0;
};

// ---------------------------------------------------------------------------------------------
// Amp: curva de saturação do tipo escolhido (drive) e o timbre de tom + médios + gabinete.
class AmpGraph : public GraphView
{
public:
    explicit AmpGraph (MilionProcessor& p)
        : proc (p), drive (p.apvts, id::ampDrive), tone (p.apvts, id::ampTone), mid (p.apvts, id::ampMid)
    {
        addHandle ({ "Drive", { &drive },
                     [this] { return juce::Point<float> (xin.toPx (kProbe), yout.toPx (shapeAt (kProbe, drive.get()))); },
                     [this] (juce::Point<float> m)
                     {
                         const float target = yout.fromPx (m.y);
                         drive.set (solveMonotonic (0.f, 100.f, target, [this] (float d) { return shapeAt (kProbe, d); }));
                     },
                     [this] { return drive.text(); } });
        addHandle ({ "Tom", { &tone },
                     [this] { return juce::Point<float> (fx.toPx (5000.f), ydb.toPx (respAt (5000.f, settings()))); },
                     [this] (juce::Point<float> m)
                     {
                         const float target = ydb.fromPx (m.y);
                         tone.set (solveMonotonic (0.f, 100.f, target, [this] (float v) { auto s = settings(); s.tone01 = v / 100.f; return respAt (5000.f, s); }));
                     },
                     [this] { return tone.text() + " (mais escuro / mais brilhante)"; } });
        addHandle ({ "Médios"_u, { &mid },
                     [this] { return juce::Point<float> (fx.toPx (750.f), ydb.toPx (respAt (750.f, settings()))); },
                     [this] (juce::Point<float> m)
                     {
                         const float target = ydb.fromPx (m.y);
                         mid.set (solveMonotonic (-12.f, 12.f, target, [this] (float v) { auto s = settings(); s.midDb = v; return respAt (750.f, s); }));
                     },
                     [this] { return mid.text(); } });
    }

    dsp::AmpSim::Settings settings() const
    {
        dsp::AmpSim::Settings s;
        s.type = (int) raw (id::ampType); s.drive01 = drive.get() / 100.f; s.tone01 = tone.get() / 100.f;
        s.midDb = mid.get(); s.cab = (int) raw (id::ampCab);
        return s;
    }

    void resized() override
    {
        auto r = getLocalBounds().toFloat().reduced (8);
        satArea = r.removeFromLeft (juce::jmin (r.getHeight(), r.getWidth() * 0.45f));
        r.removeFromLeft (12);
        toneArea = r;
        auto sp = satArea.reduced (40, 30).withTrimmedTop (6);
        xin = { -0.5f, 0.5f, sp.getX(), sp.getRight() };
        yout = { -1.1f, 1.1f, sp.getBottom(), sp.getY() };
        auto tp = toneArea.reduced (44, 30).withTrimmedTop (6);
        fx = { 40.f, 16000.f, tp.getX(), tp.getRight(), Axis::Log };
        ydb = { -30.f, 18.f, tp.getBottom(), tp.getY() };
    }

protected:
    void drawGraph (juce::Graphics& g) override
    {
        const bool on = raw (id::ampOn) > 0.5f;
        const auto s = settings();
        static const char* types[] = { "Limpo", "Crunch", "Overdrive", "Distorção", "Fuzz" };

        drawFrame (g, satArea);
        caption (g, "SATURAÇÃO: "_u + upperPt (juce::String::fromUTF8 (types[juce::jlimit (0, 4, s.type)])),
                 satArea.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        for (float v : { -0.5f, -0.25f, 0.f, 0.25f, 0.5f }) gridLine (g, xin.toPx (v), yout.p1, xin.toPx (v), yout.p0, v == 0.f);
        for (float v : { -1.f, -0.5f, 0.f, 0.5f, 1.f }) gridLine (g, xin.p0, yout.toPx (v), xin.p1, yout.toPx (v), v == 0.f);
        caption (g, "entrada", { xin.p0, yout.p0 + 4, xin.p1 - xin.p0, 12 }, juce::Justification::centred);
        caption (g, "quanto mais curva, mais distorção"_u, { xin.p0, yout.p0 + 16, xin.p1 - xin.p0, 12 }, juce::Justification::centred);
        juce::Path c;
        for (int i = 0; i <= 200; ++i)
        {
            const float x = -0.5f + (float) i / 200.f;
            const auto q = juce::Point<float> (xin.toPx (x), yout.toPx (juce::jlimit (-1.1f, 1.1f, shapeAt (x, drive.get()))));
            if (i == 0) c.startNewSubPath (q); else c.lineTo (q);
        }
        g.setColour (on ? colours::amber : colours::dim);
        g.strokePath (c, juce::PathStrokeType (2.2f));

        drawFrame (g, toneArea);
        caption (g, s.cab == dsp::AmpSim::NoCab ? "TIMBRE (tom e médios, sem gabinete)"_u : "TIMBRE (tom, médios e gabinete)"_u,
                 toneArea.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        for (float hz : { 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f })
        {
            gridLine (g, fx.toPx (hz), ydb.p1, fx.toPx (hz), ydb.p0);
            caption (g, hz >= 1000 ? juce::String ((int) (hz / 1000)) + "k" : juce::String ((int) hz), { fx.toPx (hz) - 16, ydb.p0 + 4, 32, 12 }, juce::Justification::centred);
        }
        for (float db = -24.f; db <= 12.f; db += 12.f)
        {
            gridLine (g, fx.p0, ydb.toPx (db), fx.p1, ydb.toPx (db), db == 0.f);
            caption (g, juce::String ((int) db) + " dB", { fx.p0 - 42, ydb.toPx (db) - 6, 38, 12 }, juce::Justification::centredRight);
        }
        const auto f = dsp::AmpSim::design (kSr, s);
        juce::Path t;
        for (int i = 0; i <= 200; ++i)
        {
            const float x = fx.p0 + (fx.p1 - fx.p0) * (float) i / 200.f;
            const float db = juce::jlimit (-30.f, 18.f, (float) f.magnitudeDb (kSr, fx.fromPx (x)));
            if (i == 0) t.startNewSubPath (x, ydb.toPx (db)); else t.lineTo (x, ydb.toPx (db));
        }
        g.setColour (on ? colours::amber : colours::dim);
        g.strokePath (t, juce::PathStrokeType (2.f));
    }

private:
    static constexpr float kProbe = 0.08f; // nível de entrada onde fica o ponto do drive
    static constexpr double kSr = 48000.0;
    float raw (const char* pid) const { return proc.apvts.getRawParameterValue (pid)->load(); }
    float shapeAt (float x, float drivePct) const
    {
        const int type = (int) raw (id::ampType);
        return dsp::AmpSim::shape (type, x * dsp::dbToGain (dsp::AmpSim::driveGainDb (type, drivePct / 100.f)));
    }
    static float respAt (float hz, const dsp::AmpSim::Settings& s) { return (float) dsp::AmpSim::design (kSr, s).magnitudeDb (kSr, hz); }

    MilionProcessor& proc;
    ParamLink drive, tone, mid;
    juce::Rectangle<float> satArea, toneArea;
    Axis xin, yout, fx, ydb;
};

// ---------------------------------------------------------------------------------------------
// Textura: a faixa onde ela age (frequência, largura, mistura) e a curva de saturação (rouquidão).
class TextureGraph : public GraphView
{
public:
    explicit TextureGraph (MilionProcessor& p)
        : proc (p), freq (p.apvts, id::gritFreq), width (p.apvts, id::gritWidth), blend (p.apvts, id::gritBlend), drive (p.apvts, id::gritDrive)
    {
        addHandle ({ "Faixa / mistura", { &freq, &blend },
                     [this] { return juce::Point<float> (fx.toPx (freq.get()), yb.toPx (blend.get() / 100.f)); },
                     [this] (juce::Point<float> m) { freq.set (fx.fromPx (m.x)); blend.set (100.f * yb.fromPx (m.y)); },
                     [this] { return freq.text() + ", mistura " + blend.text(); } });
        addHandle ({ "Largura", { &width },
                     [this]
                     {
                         const float r = edgeRatio (width.get());
                         return juce::Point<float> (fx.toPx (freq.get() * r), yb.toPx (blend.get() / 100.f * 0.7071f));
                     },
                     [this] (juce::Point<float> m)
                     {
                         const float r = juce::jmax (1.01f, fx.fromPx (m.x) / freq.get());
                         width.set (1.4f * (r - 1.f / r)); // borda de -3 dB do passa-faixa: r - 1/r = 1/Q
                     },
                     [this] { return width.text(); } });
        addHandle ({ "Rouquidão"_u, { &drive },
                     [this] { return juce::Point<float> (xs.toPx (kProbe), ys.toPx (curveAt (kProbe, drive.get()))); },
                     [this] (juce::Point<float> m)
                     {
                         const float target = ys.fromPx (m.y);
                         drive.set (solveMonotonic (0.f, 100.f, target, [this] (float d) { return curveAt (kProbe, d); }));
                     },
                     [this] { return drive.text(); } });
    }

    void resized() override
    {
        auto r = getLocalBounds().toFloat().reduced (8);
        satArea = r.removeFromRight (juce::jmin (r.getHeight(), r.getWidth() * 0.4f));
        r.removeFromRight (12);
        bandArea = r;
        auto bp = bandArea.reduced (44, 30).withTrimmedTop (6);
        fx = { 300.f, 12000.f, bp.getX(), bp.getRight(), Axis::Log };
        yb = { 0.f, 1.f, bp.getBottom(), bp.getY() };
        auto sp = satArea.reduced (40, 30).withTrimmedTop (6);
        xs = { -0.3f, 0.3f, sp.getX(), sp.getRight() };
        ys = { -0.3f, 0.3f, sp.getBottom(), sp.getY() };
    }

protected:
    void drawGraph (juce::Graphics& g) override
    {
        const bool on = raw (id::gritOn) > 0.5f;
        drawFrame (g, bandArea);
        caption (g, "ONDE A TEXTURA AGE"_u, bandArea.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        for (float hz : { 500.f, 1000.f, 2000.f, 3000.f, 5000.f, 8000.f })
        {
            gridLine (g, fx.toPx (hz), yb.p1, fx.toPx (hz), yb.p0);
            caption (g, hz >= 1000 ? juce::String (hz / 1000.f, 0) + "k" : juce::String ((int) hz), { fx.toPx (hz) - 16, yb.p0 + 4, 32, 12 }, juce::Justification::centred);
        }
        for (float v : { 0.25f, 0.5f, 0.75f, 1.f })
        {
            gridLine (g, fx.p0, yb.toPx (v), fx.p1, yb.toPx (v));
            caption (g, juce::String (juce::roundToInt (v * 100)) + "%", { fx.p0 - 40, yb.toPx (v) - 6, 36, 12 }, juce::Justification::centredRight);
        }
        caption (g, "mistura do efeito por frequência"_u, { fx.p0, yb.p0 + 16, fx.p1 - fx.p0, 12 }, juce::Justification::centred);
        const auto bp = dsp::BiquadCoeffs::bandPass (kSr, freq.get(), dsp::Grit::bandQ (width.get()));
        juce::Path c;
        c.startNewSubPath (fx.p0, yb.p0);
        for (int i = 0; i <= 200; ++i)
        {
            const float x = fx.p0 + (fx.p1 - fx.p0) * (float) i / 200.f;
            const float a = std::pow (10.f, (float) bp.magnitudeDb (kSr, fx.fromPx (x)) / 20.f);
            c.lineTo (x, yb.toPx (blend.get() / 100.f * a));
        }
        c.lineTo (fx.p1, yb.p0);
        c.closeSubPath();
        g.setColour ((on ? colours::ember : colours::dim).withAlpha (0.2f));
        g.fillPath (c);
        g.setColour (on ? colours::amber : colours::dim);
        g.strokePath (c, juce::PathStrokeType (2.f));

        drawFrame (g, satArea);
        caption (g, "SATURAÇÃO DA FAIXA"_u, satArea.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        gridLine (g, xs.toPx (0.f), ys.p1, xs.toPx (0.f), ys.p0, true);
        gridLine (g, xs.p0, ys.toPx (0.f), xs.p1, ys.toPx (0.f), true);
        g.setColour (juce::Colour (0xff4a3c32));
        g.drawLine (xs.p0, ys.p0, xs.p1, ys.p1, 1.f);
        juce::Path s;
        for (int i = 0; i <= 160; ++i)
        {
            const float x = -0.3f + 0.6f * (float) i / 160.f;
            const auto q = juce::Point<float> (xs.toPx (x), ys.toPx (juce::jlimit (-0.3f, 0.3f, curveAt (x, drive.get()))));
            if (i == 0) s.startNewSubPath (q); else s.lineTo (q);
        }
        g.setColour (on ? colours::amber : colours::dim);
        g.strokePath (s, juce::PathStrokeType (2.2f));
        caption (g, "Caráter deixa a curva torta (mais áspera)"_u, { xs.p0, ys.p0 + 4, xs.p1 - xs.p0, 12 }, juce::Justification::centred);
    }

private:
    static constexpr float kProbe = 0.2f;
    static constexpr double kSr = 48000.0;
    float raw (const char* pid) const { return proc.apvts.getRawParameterValue (pid)->load(); }
    float curveAt (float x, float drivePct) const { return dsp::Grit::transfer (x, drivePct / 100.f, raw (id::gritCharacter) / 100.f); }
    static float edgeRatio (float w)
    {
        const float q = (float) dsp::Grit::bandQ (w), k = 1.f / (2.f * q);
        return std::sqrt (1.f + k * k) + k;
    }

    MilionProcessor& proc;
    ParamLink freq, width, blend, drive;
    juce::Rectangle<float> bandArea, satArea;
    Axis fx, yb, xs, ys;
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
