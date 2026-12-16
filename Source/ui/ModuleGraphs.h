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
        bool hideWhenDisabled = false;                       // some em vez de ficar cinza
        std::function<void()> reset;                         // duplo clique em ponto sem parâmetro (opcional)
        std::function<void()> done;                          // fim de uma edição: soltar, duplo clique, roda (opcional)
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
        if (h.done) h.done();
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
            const bool on = h.enabled(), hot = i == hover || i == active;
            if (! on && h.hideWhenDisabled) continue;
            const auto p = h.position();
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
        {
            for (auto* l : handles[(size_t) active].links) l->end();
            if (handles[(size_t) active].done) handles[(size_t) active].done();
        }
        active = -1;
        repaint();
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (const int i = hit (e.position); i >= 0)
        {
            auto& h = handles[(size_t) i];
            for (auto* l : h.links) l->reset();
            if (h.reset) h.reset();
            if (h.done) h.done();
        }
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
        if (h.done) h.done();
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
            case dsp::Compressor::Limit: note = "Limitador de voz: razão e joelho fixos"_u; break;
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
        caption (g, proc.apvts.getRawParameterValue (id::source)->load() > 0.5f ? "som entra: ataque (ms)" : "voz entra: ataque (ms)", { tA.p0, yEnv.p0 + 16, tA.p1 - tA.p0, 12 }, juce::Justification::centred);
        caption (g, proc.apvts.getRawParameterValue (id::source)->load() > 0.5f ? "som para: relaxamento (ms)" : "voz para: relaxamento (ms)", { tR.p0, yEnv.p0 + 16, tR.p1 - tR.p0, 12 }, juce::Justification::centred);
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
        const float floorDb = proc.meters.gateFloorDb.load(); // piso onde o gate age (depois do Ganho auto)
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
        caption (g, proc.apvts.getRawParameterValue (id::source)->load() > 0.5f ? "limiar: o chiado precisa passar tanto acima do resto do som" : "limiar: o 'S' precisa passar tanto acima do resto da voz", { fx.toPx (split) + 6, ty - 15, 340, 12 });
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
        caption (g, proc.apvts.getRawParameterValue (id::source)->load() > 0.5f ? "som" : "voz", { tx.toPx (0.f) + 6, yLvl.p1, 40, 12 });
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
            caption (g, "Reverso: cada repetição toca de trás para frente"_u, { tx.p0, yLvl.p1 + 2, tx.p1 - tx.p0, 12 }, juce::Justification::centredRight);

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
        caption (g, proc.apvts.getRawParameterValue (id::source)->load() > 0.5f ? "som" : "voz", { tx.toPx (0.f) + 6, yDb.p1, 40, 12 });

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
            caption (g, proc.apvts.getRawParameterValue (id::source)->load() > 0.5f ? "Gated (anos 80): a cauda é cortada logo que o som para"_u : "Gated (anos 80): a cauda é cortada logo que a voz para"_u, area.reduced (12, 8).removeFromTop (14), juce::Justification::centredRight);

        // Caudas dos graves e dos agudos (Cauda grave / Cauda aguda): retas finas com o próprio tempo.
        if (type != 8)
        {
            const float tLow = dS * raw (id::rvbBassMult), tHigh = dS * raw (id::rvbHighMult);
            auto line = [&] (float t60, juce::Colour c, const juce::String& label)
            {
                const float tEnd = juce::jmin (p0 + 1000.f * t60 * 1.2f, 10200.f);
                const float dbEnd = juce::jmax (-72.f, m - 60.f * (tEnd - p0) / (1000.f * t60));
                g.setColour (c.withAlpha (on ? 0.85f : 0.4f));
                juce::Path pth; // eixo do tempo não é linear: a reta em dB vira curva, como a cauda
                pth.startNewSubPath (tx.toPx (p0), yDb.toPx (m));
                for (int i = 1; i <= 60; ++i)
                {
                    const float t = p0 + (tEnd - p0) * (float) i / 60.f;
                    pth.lineTo (tx.toPx (t), yDb.toPx (juce::jmax (-72.f, m - 60.f * (t - p0) / (1000.f * t60))));
                }
                const float dashes[] = { 4.f, 3.f };
                juce::PathStrokeType (1.2f).createDashedStroke (pth, pth, dashes, 2);
                g.fillPath (pth);
                caption (g, label, { tx.toPx (tEnd) - 60, yDb.toPx (dbEnd) - 14, 60, 12 }, juce::Justification::centredRight, c);
            };
            line (tLow, colours::text, "graves");
            line (tHigh, colours::dim.brighter (0.4f), "agudos");
        }

        strip.draw (g, "FILTROS DA CAUDA", lowCut.get(), damp.get(), damp.get(), on);
    }

private:
    float mixDb() const { return juce::jmax (-60.f, 20.f * std::log10 (juce::jmax (0.001f, mix.get() / 100.f))); }
    float raw (const char* pid) const { return proc.apvts.getRawParameterValue (pid)->load(); }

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
        addHandle ({ "Agudos", { &tone },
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
        caption (g, s.cab == dsp::AmpSim::NoCab ? "TIMBRE (tom e médios, sem gabinete)"_u : s.cab == dsp::AmpSim::FileIr ? "TIMBRE (tom e médios; gabinete do arquivo IR)"_u : "TIMBRE (tom, médios e gabinete)"_u,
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
        addHandle ({ "Q", { &width },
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
// Barra vertical arrastável (ganho, alvo, mistura...), desenhada dentro de um gráfico.
struct ValueBar
{
    juce::Rectangle<float> r;
    Axis y;
    // Rótulos dos extremos (ex.: "lento"/"rápido"). Ficam sempre fora da barra: o de cima acima dela,
    // o de baixo embaixo do nome, para nunca cobrir a faixa nem a alça.
    juce::String topLabel, bottomLabel;
    void layout (juce::Rectangle<float> area, float lo, float hi) { r = area; y = { lo, hi, area.getBottom(), area.getY() }; }
    juce::Point<float> handleAt (float v) const { return { r.getCentreX(), y.toPx (v) }; }
    juce::Rectangle<float> barBounds() const { return r.withSizeKeepingCentre (14, r.getHeight()); }
    juce::Rectangle<float> nameBox() const { return { r.getX() - 20, r.getBottom() + 4, r.getWidth() + 40, 12 }; }
    juce::Rectangle<float> topLabelBox() const { return { r.getX() - 10, r.getY() - 14, r.getWidth() + 20, 12 }; }
    juce::Rectangle<float> bottomLabelBox() const { return nameBox().translated (0, 13); }
    void draw (juce::Graphics& g, const juce::String& label, float v, float from, bool on, float live = -1000.f) const
    {
        auto bar = barBounds();
        g.setColour (colours::track);
        g.fillRoundedRectangle (bar, 4);
        const float a = y.toPx (from), b = y.toPx (v);
        g.setColour ((on ? colours::ember : colours::dim).withAlpha (0.7f));
        g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (bar.getX(), std::min (a, b), bar.getRight(), std::max (a, b) + 1), 4);
        if (live > -999.f)
        {
            g.setColour (colours::ok);
            const float ly = y.toPx (live);
            g.drawLine (bar.getX() - 4, ly, bar.getRight() + 4, ly, 2.f);
        }
        g.setColour (colours::dim);
        g.setFont (juce::FontOptions (10.5f));
        g.drawText (label, nameBox(), juce::Justification::centred);
        if (topLabel.isNotEmpty())    g.drawText (topLabel, topLabelBox(), juce::Justification::centred);
        if (bottomLabel.isNotEmpty()) g.drawText (bottomLabel, bottomLabelBox(), juce::Justification::centred);
    }
};

// Grade de frequência comum.
inline void freqGrid (juce::Graphics& g, const Axis& fx, const Axis& yd, std::initializer_list<float> hzs, std::initializer_list<float> dbs)
{
    g.setFont (juce::FontOptions (10.5f));
    for (float hz : hzs)
    {
        g.setColour (juce::Colour (0xff2c241f)); g.drawLine (fx.toPx (hz), yd.p1, fx.toPx (hz), yd.p0, 1.f);
        g.setColour (colours::dim);
        g.drawText (hz >= 1000 ? juce::String (hz / 1000.f, hz < 10000.f && hz != std::floor (hz / 1000.f) * 1000.f ? 1 : 0) + "k" : juce::String ((int) hz),
                    juce::Rectangle<float> (fx.toPx (hz) - 18, yd.p0 + 4, 36, 12), juce::Justification::centred);
    }
    for (float db : dbs)
    {
        g.setColour (db == 0.f ? juce::Colour (0xff4a3c32) : juce::Colour (0xff2c241f)); g.drawLine (fx.p0, yd.toPx (db), fx.p1, yd.toPx (db), 1.f);
        g.setColour (colours::dim);
        g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db) + " dB", juce::Rectangle<float> (fx.p0 - 46, yd.toPx (db) - 6, 42, 12), juce::Justification::centredRight);
    }
}

// ---------------------------------------------------------------------------------------------
// Entrada: curva de correção do microfone (e do violão), ganho de entrada e alvo do nível automático.
class InputGraph : public GraphView
{
public:
    explicit InputGraph (MilionProcessor& p)
        : proc (p), micAmt (p.apvts, id::micAmount), gtrAmt (p.apvts, id::gtrAmount), gain (p.apvts, id::inGain), target (p.apvts, id::autoLevelTarget)
    {
        addHandle ({ "Corr. mic", { &micAmt },
                     [this] { return juce::Point<float> (fx.toPx (micHz()), yd.toPx (micDb (micAmt.get()))); },
                     [this] (juce::Point<float> m)
                     {
                         const float t = yd.fromPx (m.y);
                         micAmt.set (solveMonotonic (0.f, 100.f, t, [this] (float a) { return micDb (a); }));
                     },
                     [this] { return micAmt.text(); },
                     // No "Meu microfone" os pontos são as bandas da curva; a intensidade fica no botão.
                     [this] { return micIndex() > 0 && ! custom(); }, {}, true });
        // Meu microfone: um ponto por banda. Arrastar = frequência e ganho, roda = largura (Q),
        // duplo clique = banda em 0 dB. Cada edição fica salva no arquivo do microfone.
        for (int b = 0; b < 5; ++b)
        {
            Handle h;
            h.label = CustomMic::bandLabel (b);
            h.position = [this, b] { const auto mic = proc.getCustomMic(); // cópia: getCustomMic() devolve por valor
                                     const auto& band = mic.bands[(size_t) b];
                                     return juce::Point<float> (fx.toPx (band.freq), yd.toPx (band.gainDb)); };
            h.dragTo = [this, b] (juce::Point<float> m)
            {
                auto mic = proc.getCustomMic();
                auto& band = mic.bands[(size_t) b];
                band.freq = fx.fromPx (m.x);
                band.gainDb = std::round (yd.fromPx (m.y) * 10.f) / 10.f;
                band = CustomMic::clamp (band);
                proc.setCustomMic (mic);
            };
            h.readout = [this, b]
            {
                const auto mic = proc.getCustomMic();
                const auto& band = mic.bands[(size_t) b];
                return (band.freq >= 1000.f ? juce::String (band.freq / 1000.f, 2) + " kHz" : juce::String (juce::roundToInt (band.freq)) + " Hz")
                       + ", " + (band.gainDb > 0 ? "+" : "") + juce::String (band.gainDb, 1) + " dB"
                       + (band.type == BandType::Peak ? ", Q " + juce::String (band.q, 2) : juce::String (" (prateleira)"));
            };
            h.enabled = [this] { return custom(); };
            h.wheel = [this, b] (float dy)
            {
                auto mic = proc.getCustomMic();
                auto& band = mic.bands[(size_t) b];
                band.q = band.q * (dy > 0 ? 1.12f : 1.f / 1.12f);
                band = CustomMic::clamp (band);
                proc.setCustomMic (mic);
            };
            h.reset = [this, b] { auto mic = proc.getCustomMic(); mic.bands[(size_t) b].gainDb = 0.f; proc.setCustomMic (mic); };
            h.done = [this] { saveUserMic (proc.getCustomMic()); };
            h.hideWhenDisabled = true;
            addHandle (std::move (h));
        }
        addHandle ({ "Corr. violão"_u, { &gtrAmt },
                     [this] { return juce::Point<float> (fx.toPx (gtrHz()), yd.toPx (gtrDb (gtrAmt.get()))); },
                     [this] (juce::Point<float> m)
                     {
                         const float t = yd.fromPx (m.y);
                         gtrAmt.set (solveMonotonic (0.f, 100.f, t, [this] (float a) { return gtrDb (a); }));
                     },
                     [this] { return gtrAmt.text(); },
                     [this] { return guitar(); }, {}, true });
        addHandle ({ "Ganho", { &gain },
                     [this] { return gainBar.handleAt (gain.get()); },
                     [this] (juce::Point<float> m) { gain.set (gainBar.y.fromPx (m.y)); },
                     [this] { return gain.text(); } });
        addHandle ({ "Alvo", { &target },
                     [this] { return targetBar.handleAt (target.get()); },
                     [this] (juce::Point<float> m) { target.set (targetBar.y.fromPx (m.y)); },
                     [this] { return target.text() + (raw (id::autoLevel) > 0.5f ? juce::String() : juce::String (" (nível auto desligado)"_u)); } });
    }

    void resized() override
    {
        area = getLocalBounds().toFloat().reduced (8);
        auto plot = area.reduced (48, 32).withTrimmedTop (6);
        auto bars = plot.removeFromRight (150);
        plot.removeFromRight (16);
        fx = { 40.f, 18000.f, plot.getX(), plot.getRight(), Axis::Log };
        yd = { -9.f, 9.f, plot.getBottom(), plot.getY() };
        gainBar.layout (bars.removeFromLeft (75), -24.f, 24.f);
        targetBar.layout (bars, -40.f, 0.f);
        gainBar.topLabel = "+24";
        targetBar.topLabel = "0 dB";
    }

protected:
    void drawGraph (juce::Graphics& g) override
    {
        drawFrame (g, area);
        caption (g, guitar() ? "CORREÇÃO DO MICROFONE E DO VIOLÃO"_u : "CORREÇÃO DO MICROFONE"_u, area.reduced (12, 8).removeFromTop (14),
                 juce::Justification::centredLeft, colours::text);
        freqGrid (g, fx, yd, { 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f }, { -6.f, -3.f, 0.f, 3.f, 6.f });
        auto trace = [&] (std::function<float (float)> dbAt)
        {
            juce::Path p;
            for (int i = 0; i <= 200; ++i)
            {
                const float x = fx.p0 + (fx.p1 - fx.p0) * (float) i / 200.f;
                const float y = yd.toPx (juce::jlimit (-9.f, 9.f, dbAt (fx.fromPx (x))));
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            return p;
        };
        const float ma = micAmt.get() / 100.f, ga = guitar() ? gtrAmt.get() / 100.f : 0.f;
        const auto mic = proc.activeMicCurve();
        const auto& gp = guitarProfiles()[(size_t) gtrIndex()];
        if (guitar())
        {
            g.setColour (colours::ok.withAlpha (0.7f));
            g.strokePath (trace ([&] (float hz) { return (float) dsp::ProfileEq::magnitudeDb (gp, ga, kSr, hz); }), juce::PathStrokeType (1.3f));
        }
        if (micIndex() > 0)
        {
            // No "Meu microfone" o cinza é o desenho da curva (100%), onde ficam os pontos das bandas.
            const float shown = custom() ? 1.f : ma;
            g.setColour (custom() ? colours::text.withAlpha (0.55f) : colours::dim);
            g.strokePath (trace ([&] (float hz) { return (float) dsp::ProfileEq::magnitudeDb (mic, shown, kSr, hz); }), juce::PathStrokeType (custom() ? 1.6f : 1.3f));
        }
        g.setColour (colours::amber);
        g.strokePath (trace ([&] (float hz) { return (float) (dsp::ProfileEq::magnitudeDb (mic, ma, kSr, hz) + dsp::ProfileEq::magnitudeDb (gp, ga, kSr, hz)); }),
                      juce::PathStrokeType (2.2f));
        juce::String legend = custom() ? "cinza = curva de " + mic.name + " (arraste as bandas)"
                            : micIndex() > 0 ? "cinza = microfone " + mic.name : juce::String ("microfone: Nenhum");
        if (guitar()) legend << "   verde = " << gp.name;
        legend << "   laranja = total";
        caption (g, legend, area.reduced (12, 8).removeFromTop (14), juce::Justification::centredRight);

        gainBar.draw (g, "ganho", gain.get(), 0.f, true);
        targetBar.draw (g, "alvo do nível"_u, target.get(), -40.f, raw (id::autoLevel) > 0.5f);
    }

private:
    static constexpr double kSr = 48000.0;
    float raw (const char* pid) const { return proc.apvts.getRawParameterValue (pid)->load(); }
    bool guitar() const { return (int) raw (id::source) == 1; }
    int micIndex() const { return juce::jlimit (0, kCustomMicIndex, (int) raw (id::micProfile)); }
    bool custom() const { return micIndex() == kCustomMicIndex; }
    int gtrIndex() const { return juce::jlimit (0, 1, (int) raw (id::gtrString)) * 2 + juce::jlimit (0, 1, (int) raw (id::gtrPickup)); }
    // Frequência onde a curva mais se afasta de 0 dB (é onde fica o ponto).
    template <typename Prof> static float peakHz (const Prof& pr)
    {
        float best = 1000.f, bestAbs = -1.f;
        for (float hz = 60.f; hz < 16000.f; hz *= 1.05f)
            if (const float a = (float) std::abs (dsp::ProfileEq::magnitudeDb (pr, 1.f, kSr, hz)); a > bestAbs) { bestAbs = a; best = hz; }
        return best;
    }
    float micHz() const { return peakHz (proc.activeMicCurve()); }
    float gtrHz() const { return peakHz (guitarProfiles()[(size_t) gtrIndex()]); }
    float micDb (float pct) const
    {
        return (float) (dsp::ProfileEq::magnitudeDb (proc.activeMicCurve(), pct / 100.f, kSr, micHz())
                        + (guitar() ? dsp::ProfileEq::magnitudeDb (guitarProfiles()[(size_t) gtrIndex()], gtrAmt.get() / 100.f, kSr, micHz()) : 0.0));
    }
    float gtrDb (float pct) const
    {
        return (float) (dsp::ProfileEq::magnitudeDb (guitarProfiles()[(size_t) gtrIndex()], pct / 100.f, kSr, gtrHz())
                        + dsp::ProfileEq::magnitudeDb (proc.activeMicCurve(), micAmt.get() / 100.f, kSr, gtrHz()));
    }

    MilionProcessor& proc;
    ParamLink micAmt, gtrAmt, gain, target;
    juce::Rectangle<float> area;
    Axis fx, yd;
    ValueBar gainBar, targetBar;
};

// ---------------------------------------------------------------------------------------------
// Limpeza: filtro de graves, faixa do anti-pop e entalhes do anti-zumbido.
class CleanupGraph : public GraphView
{
public:
    explicit CleanupGraph (MilionProcessor& p)
        : proc (p), hpf (p.apvts, id::hpfFreq), popFreq (p.apvts, id::popFreq), popAmt (p.apvts, id::popAmount)
    {
        addHandle ({ "Corte de graves", { &hpf },
                     [this] { return juce::Point<float> (fx.toPx (hpf.get()), yd.toPx (hpfDb (hpf.get()))); },
                     [this] (juce::Point<float> m) { hpf.set (fx.fromPx (m.x)); },
                     [this] { return hpf.text(); } });
        addHandle ({ "Anti-pop", { &popFreq, &popAmt },
                     [this] { return juce::Point<float> (fx.toPx (popFreq.get()), ySens.toPx (popAmt.get())); },
                     [this] (juce::Point<float> m) { popFreq.set (fx.fromPx (m.x)); popAmt.set (ySens.fromPx (m.y)); },
                     [this] { return popFreq.text() + ", sensibilidade " + popAmt.text(); },
                     [this] { return (int) raw (id::source) != 1; }, {}, true }); // anti-pop: na voz e na voz com violão
    }

    void resized() override
    {
        area = getLocalBounds().toFloat().reduced (8);
        auto plot = area.reduced (48, 32).withTrimmedTop (6);
        fx = { 20.f, 2000.f, plot.getX(), plot.getRight(), Axis::Log };
        yd = { -48.f, 6.f, plot.getBottom(), plot.getY() };
        ySens = { 0.f, 100.f, yd.toPx (-40.f), yd.toPx (-12.f) };
    }

protected:
    void drawGraph (juce::Graphics& g) override
    {
        const bool hpOn = raw (id::hpfOn) > 0.5f, humOn = raw (id::humOn) > 0.5f, popOn = raw (id::popOn) > 0.5f, voice = (int) raw (id::source) != 1;
        drawFrame (g, area);
        caption (g, "LIMPEZA DOS GRAVES", area.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        freqGrid (g, fx, yd, { 30.f, 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f }, { -36.f, -24.f, -12.f, 0.f });

        // Faixa vigiada pelo anti-pop (graves abaixo da frequência do pop).
        if (voice)
        {
            g.setColour ((popOn ? colours::ok : colours::dim).withAlpha (0.10f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (fx.p0, yd.p1, fx.toPx (popFreq.get()), yd.p0));
            caption (g, popOn ? "anti-pop: abaixa só estes graves quando vem um 'p' ou 'b'"_u : juce::String ("anti-pop desligado"),
                     { fx.p0 + 6, yd.toPx (-44.f), 360, 12 }, juce::Justification::centredLeft, popOn ? colours::ok : colours::dim);
            caption (g, "+ sensível"_u, { fx.toPx (popFreq.get()) + 8, ySens.p1 - 6, 70, 12 });
            caption (g, "- sensível"_u, { fx.toPx (popFreq.get()) + 8, ySens.p0 - 6, 70, 12 });
        }

        juce::Path c;
        for (int i = 0; i <= 300; ++i)
        {
            const float x = fx.p0 + (fx.p1 - fx.p0) * (float) i / 300.f, hz = fx.fromPx (x);
            float db = hpOn ? hpfDb (hz) : 0.f;
            if (humOn)
                for (int k = 0; k < dsp::HumRemover::kNotches; ++k)
                    db += (float) dsp::HumRemover::notchFor (kSr, mains(), k).magnitudeDb (kSr, hz);
            const float y = yd.toPx (juce::jlimit (-48.f, 6.f, db));
            if (i == 0) c.startNewSubPath (x, y); else c.lineTo (x, y);
        }
        g.setColour (hpOn || humOn ? colours::amber : colours::dim);
        g.strokePath (c, juce::PathStrokeType (2.2f));
        juce::String note = (raw (id::hpfSlope) > 0.5f ? "24 dB/oit" : "12 dB/oit");
        if (! hpOn) note = "filtro de graves desligado";
        if (humOn) note << "   anti-zumbido: entalhes em " << juce::roundToInt (mains()) << " Hz e harmônicos"_u;
        caption (g, note, area.reduced (12, 8).removeFromTop (14), juce::Justification::centredRight);
    }

private:
    static constexpr double kSr = 48000.0;
    float raw (const char* pid) const { return proc.apvts.getRawParameterValue (pid)->load(); }
    float mains() const { return raw (id::humFreq) > 0.5f ? 50.f : 60.f; }
    float hpfDb (float hz) const
    {
        const auto st = dsp::highPassStages (kSr, hpf.get(), raw (id::hpfSlope) > 0.5f);
        return (float) (st[0].magnitudeDb (kSr, hz) + st[1].magnitudeDb (kSr, hz));
    }

    MilionProcessor& proc;
    ParamLink hpf, popFreq, popAmt;
    juce::Rectangle<float> area;
    Axis fx, yd, ySens;
};

// ---------------------------------------------------------------------------------------------
// Punch e doubler: curva da compressão paralela e o campo estéreo das vozes dobradas.
class PunchDoublerGraph : public GraphView
{
public:
    explicit PunchDoublerGraph (MilionProcessor& p)
        : proc (p), amount (p.apvts, id::punchAmount), drive (p.apvts, id::punchDrive),
          dblAmt (p.apvts, id::dblAmount), dblWidth (p.apvts, id::dblWidth), dblDelay (p.apvts, id::dblDelay)
    {
        addHandle ({ "Pressão"_u, { &drive },
                     [this] { const float t = MilionProcessor::punchSettings (drive.get() / 100.f).threshDb; return pt (t, outDb (t, amount.get(), drive.get())); },
                     [this] (juce::Point<float> m) { drive.set (100.f * (-18.f - xIn.fromPx (m.x)) / 24.f); },
                     [this] { return drive.text() + " (limiar do punch)"; } });
        addHandle ({ "Punch (mistura)", { &amount },
                     [this] { return pt (kProbe, outDb (kProbe, amount.get(), drive.get())); },
                     [this] (juce::Point<float> m)
                     {
                         const float t = yOut.fromPx (m.y);
                         amount.set (solveMonotonic (0.f, 100.f, t, [this] (float a) { return outDb (kProbe, a, drive.get()); }));
                     },
                     [this] { return amount.text(); } });
        addHandle ({ "Dobra (estéreo / atraso)"_u, { &dblWidth, &dblDelay },
                     [this] { return juce::Point<float> (xPan.toPx (-dblWidth.get() / 100.f), yDly.toPx (dblDelay.get())); },
                     [this] (juce::Point<float> m) { dblWidth.set (-100.f * xPan.fromPx (m.x)); dblDelay.set (yDly.fromPx (m.y)); },
                     [this] { return "abertura " + dblWidth.text() + ", atraso " + dblDelay.text(); } });
        addHandle ({ "Dobra", { &dblAmt },
                     [this] { return amtBar.handleAt (dblAmt.get()); },
                     [this] (juce::Point<float> m) { dblAmt.set (amtBar.y.fromPx (m.y)); },
                     [this] { return dblAmt.text(); } });
    }

    void resized() override
    {
        auto r = getLocalBounds().toFloat().reduced (8);
        punchArea = r.removeFromLeft (juce::jmin (r.getHeight(), r.getWidth() * 0.5f));
        r.removeFromLeft (12);
        dblArea = r;
        auto pp = punchArea.reduced (40, 30).withTrimmedTop (6);
        xIn = { -60.f, 0.f, pp.getX(), pp.getRight() };
        yOut = { -60.f, 6.f, pp.getBottom(), pp.getY() };
        auto dp = dblArea.reduced (44, 30).withTrimmedTop (6);
        amtBar.layout (dp.removeFromRight (60), 0.f, 100.f);
        dp.removeFromRight (16);
        xPan = { -1.f, 1.f, dp.getX(), dp.getRight() };
        yDly = { 0.f, 60.f, dp.getY(), dp.getBottom() }; // atraso cresce para baixo (mais longe)
    }

protected:
    void drawGraph (juce::Graphics& g) override
    {
        const bool pOn = raw (id::punchOn) > 0.5f, dOn = raw (id::dblOn) > 0.5f;
        drawFrame (g, punchArea);
        caption (g, "PUNCH (seco + comprimido)", punchArea.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        for (float db = -60.f; db <= 0.f; db += 12.f)
        {
            gridLine (g, xIn.toPx (db), yOut.p1, xIn.toPx (db), yOut.p0, db == 0.f);
            gridLine (g, xIn.p0, yOut.toPx (db), xIn.p1, yOut.toPx (db), db == 0.f);
            caption (g, juce::String ((int) db), { xIn.toPx (db) - 16, yOut.p0 + 4, 32, 12 }, juce::Justification::centred);
            caption (g, juce::String ((int) db), { xIn.p0 - 34, yOut.toPx (db) - 6, 30, 12 }, juce::Justification::centredRight);
        }
        caption (g, "entrada (dB)", { xIn.p0, yOut.p0 + 15, xIn.p1 - xIn.p0, 12 }, juce::Justification::centred);
        g.setColour (juce::Colour (0xff4a3c32));
        g.drawLine (xIn.p0, yOut.toPx (-60.f), xIn.p1, yOut.toPx (0.f), 1.f);
        juce::Path c;
        for (int i = 0; i <= 120; ++i)
        {
            const float in = -60.f + 60.f * (float) i / 120.f;
            const auto q = pt (in, outDb (in, amount.get(), drive.get()));
            if (i == 0) c.startNewSubPath (q); else c.lineTo (q);
        }
        g.setColour (pOn ? colours::amber : colours::dim);
        g.strokePath (c, juce::PathStrokeType (2.2f));
        caption (g, "baixos sobem, picos quase não mudam"_u, punchArea.reduced (12, 8).removeFromTop (14), juce::Justification::centredRight);

        drawFrame (g, dblArea);
        caption (g, proc.apvts.getRawParameterValue (id::source)->load() > 0.5f ? "DOUBLER (onde as cópias dobradas ficam)" : "DOUBLER (onde as vozes dobradas ficam)", dblArea.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        gridLine (g, xPan.toPx (0.f), yDly.p0, xPan.toPx (0.f), yDly.p1, true);
        for (float ms : { 10.f, 20.f, 30.f, 40.f, 50.f })
        {
            gridLine (g, xPan.p0, yDly.toPx (ms), xPan.p1, yDly.toPx (ms));
            caption (g, juce::String ((int) ms) + " ms", { xPan.p0 - 40, yDly.toPx (ms) - 6, 36, 12 }, juce::Justification::centredRight);
        }
        caption (g, "esquerda", { xPan.p0, yDly.p1 + 4, 80, 12 });
        caption (g, "direita", { xPan.p1 - 80, yDly.p1 + 4, 80, 12 }, juce::Justification::centredRight);
        caption (g, "centro", { xPan.toPx (0.f) - 40, yDly.p1 + 4, 80, 12 }, juce::Justification::centred);
        // Voz original no centro; duas cópias abertas pela "Abertura", atrasos base e 1,37x.
        g.setColour (colours::text.withAlpha (0.7f));
        g.fillEllipse (xPan.toPx (0.f) - 6, yDly.toPx (0.f) - 6, 12, 12);
        const float w = dblWidth.get() / 100.f, d = dblDelay.get(), cents = raw (id::dblDetune);
        const float rad = 6.f + 14.f * dblAmt.get() / 100.f, wob = 2.f + cents * 0.8f;
        for (auto [pan, ms] : { std::pair<float, float> { -w, d }, { w, d * 1.37f } })
        {
            const auto c2 = juce::Point<float> (xPan.toPx (pan), yDly.toPx (ms));
            g.setColour ((dOn ? colours::ember : colours::dim).withAlpha (0.25f));
            g.fillEllipse (c2.x - rad - wob, c2.y - rad, (rad + wob) * 2, rad * 2);
            g.setColour (dOn ? colours::amber : colours::dim);
            g.drawEllipse (c2.x - rad, c2.y - rad, rad * 2, rad * 2, 1.5f);
        }
        caption (g, "tamanho = dobra; largura do halo = desafinação"_u, dblArea.reduced (12, 8).removeFromTop (14), juce::Justification::centredRight);
        amtBar.draw (g, "dobra", dblAmt.get(), 0.f, dOn);
    }

private:
    static constexpr float kProbe = -40.f;
    float raw (const char* pid) const { return proc.apvts.getRawParameterValue (pid)->load(); }
    juce::Point<float> pt (float in, float out) const { return { xIn.toPx (in), yOut.toPx (juce::jlimit (-60.f, 6.f, out)) }; }
    // Saída estática: seco + mistura x (comprimido com o ganho fixo do Punch).
    static float outDb (float inDb, float amountPct, float drivePct)
    {
        const auto s = MilionProcessor::punchSettings (drivePct / 100.f);
        const float comp = inDb - dsp::Compressor::reductionDb (s, inDb) + s.makeupDb;
        return dsp::gainToDb (dsp::dbToGain (inDb) + amountPct / 100.f * dsp::dbToGain (comp));
    }

    MilionProcessor& proc;
    ParamLink amount, drive, dblAmt, dblWidth, dblDelay;
    juce::Rectangle<float> punchArea, dblArea;
    Axis xIn, yOut, xPan, yDly;
    ValueBar amtBar;
};

// ---------------------------------------------------------------------------------------------
// Saída: volume e teto do limitador (entrada x saída), abertura estéreo e mix geral.
class OutputGraph : public GraphView
{
public:
    explicit OutputGraph (MilionProcessor& p)
        : proc (p), gain (p.apvts, id::outGain), ceiling (p.apvts, id::limCeiling), width (p.apvts, id::width), mix (p.apvts, id::mix)
    {
        addHandle ({ "Saída"_u, { &gain },
                     [this] { return pt (kProbe, kProbe + gain.get()); },
                     [this] (juce::Point<float> m) { gain.set (yOut.fromPx (m.y) - kProbe); },
                     [this] { return gain.text(); } });
        addHandle ({ "Teto", { &ceiling },
                     [this] { return pt (-3.f, ceiling.get()); },
                     [this] (juce::Point<float> m) { ceiling.set (yOut.fromPx (m.y)); },
                     [this] { return ceiling.text(); },
                     [this] { return raw (id::limOn) > 0.5f; } });
        addHandle ({ "Abertura estéreo"_u, { &width },
                     [this] { return juce::Point<float> (stereoCx + stereoR * width.get() / 200.f, stereoMid); },
                     [this] (juce::Point<float> m) { width.set (200.f * (m.x - stereoCx) / juce::jmax (1.f, stereoR)); },
                     [this] { return width.text() + (width.get() < 1.f ? " (mono)" : width.get() > 100.f ? " (mais largo)" : ""); } });
        addHandle ({ "Processado", { &mix },
                     [this] { return mixBar.handleAt (mix.get()); },
                     [this] (juce::Point<float> m) { mix.set (mixBar.y.fromPx (m.y)); },
                     [this] { return mix.text(); } });
    }

    void resized() override
    {
        auto r = getLocalBounds().toFloat().reduced (8);
        tfArea = r.removeFromLeft (juce::jmin (r.getHeight(), r.getWidth() * 0.5f));
        r.removeFromLeft (12);
        stArea = r;
        auto tp = tfArea.reduced (40, 30).withTrimmedTop (6);
        xIn = { -48.f, 0.f, tp.getX(), tp.getRight() };
        yOut = { -48.f, 12.f, tp.getBottom(), tp.getY() };
        auto sp = stArea.reduced (30, 30).withTrimmedTop (6);
        mixBar.layout (sp.removeFromRight (60), 0.f, 100.f);
        sp.removeFromRight (16);
        stereoBox = sp;
        stereoMid = sp.getBottom() - 30;
        stereoCx = sp.getCentreX() - sp.getWidth() * 0.35f; // o arco abre para a direita a partir do mono
        stereoR = sp.getWidth() * 0.7f;
    }

protected:
    void drawGraph (juce::Graphics& g) override
    {
        const bool limOn = raw (id::limOn) > 0.5f;
        drawFrame (g, tfArea);
        caption (g, "VOLUME E LIMITADOR", tfArea.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        for (float db = -48.f; db <= 12.f; db += 12.f)
        {
            gridLine (g, xIn.p0, yOut.toPx (db), xIn.p1, yOut.toPx (db), db == 0.f);
            caption (g, juce::String ((int) db), { xIn.p0 - 34, yOut.toPx (db) - 6, 30, 12 }, juce::Justification::centredRight);
        }
        for (float db = -48.f; db <= 0.f; db += 12.f)
        {
            gridLine (g, xIn.toPx (db), yOut.p1, xIn.toPx (db), yOut.p0, db == 0.f);
            caption (g, juce::String ((int) db), { xIn.toPx (db) - 16, yOut.p0 + 4, 32, 12 }, juce::Justification::centred);
        }
        caption (g, "entrada (dB)", { xIn.p0, yOut.p0 + 15, xIn.p1 - xIn.p0, 12 }, juce::Justification::centred);
        juce::Path c;
        for (int i = 0; i <= 120; ++i)
        {
            const float in = -48.f + 48.f * (float) i / 120.f;
            float out = in + gain.get();
            if (limOn) out = std::min (out, ceiling.get());
            if (i == 0) c.startNewSubPath (pt (in, out)); else c.lineTo (pt (in, out));
        }
        g.setColour (colours::amber);
        g.strokePath (c, juce::PathStrokeType (2.2f));
        if (limOn)
        {
            g.setColour (juce::Colours::red.withAlpha (0.5f));
            g.drawLine (xIn.p0, yOut.toPx (ceiling.get()), xIn.p1, yOut.toPx (ceiling.get()), 1.f);
            caption (g, "teto do limitador: nada passa daqui", { xIn.p0 + 4, yOut.toPx (ceiling.get()) - 14, 260, 12 });
        }
        const float lvl = proc.meters.outDb.load();
        if (lvl > -47.f)
        {
            g.setColour (colours::ok);
            g.drawLine (xIn.p1 + 4, yOut.toPx (lvl), xIn.p1 + 14, yOut.toPx (lvl), 3.f);
        }

        drawFrame (g, stArea);
        caption (g, "ABERTURA ESTÉREO E MIX GERAL"_u, stArea.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        // Campo estéreo: a área cresce para a direita com a abertura (0 = mono, 100% = como gravado).
        const float h = juce::jmin (stereoBox.getHeight() - 60.f, stereoR * 0.6f);
        auto shape = [&] (float w)
        {
            juce::Path p;
            const float rx = juce::jmax (1.f, stereoR * w / 200.f);
            p.startNewSubPath (stereoCx, stereoMid);
            for (int i = 0; i <= 60; ++i)
            {
                const float a = juce::MathConstants<float>::halfPi * (float) i / 60.f;
                p.lineTo (stereoCx + rx * std::sin (a), stereoMid - h * std::cos (a) * (0.35f + 0.65f * std::min (1.f, w / 100.f)));
            }
            p.closeSubPath();
            return p;
        };
        g.setColour (juce::Colour (0xff2c241f));
        g.strokePath (shape (100.f), juce::PathStrokeType (1.f));
        g.strokePath (shape (200.f), juce::PathStrokeType (1.f));
        g.setColour (colours::ember.withAlpha (0.2f));
        g.fillPath (shape (width.get()));
        g.setColour (colours::amber);
        g.strokePath (shape (width.get()), juce::PathStrokeType (2.f));
        g.setColour (juce::Colour (0xff4a3c32)); g.drawLine (stereoCx, stereoMid, stereoCx + stereoR, stereoMid, 1.f);
        caption (g, "mono", { stereoCx - 30, stereoMid + 6, 60, 12 }, juce::Justification::centred);
        caption (g, "como gravado", { stereoCx + stereoR * 0.5f - 50, stereoMid + 6, 100, 12 }, juce::Justification::centred);
        caption (g, "mais largo", { stereoCx + stereoR - 50, stereoMid + 6, 100, 12 }, juce::Justification::centred);
        mixBar.draw (g, "mix geral", mix.get(), 0.f, true);
    }

private:
    static constexpr float kProbe = -24.f;
    float raw (const char* pid) const { return proc.apvts.getRawParameterValue (pid)->load(); }
    juce::Point<float> pt (float in, float out) const { return { xIn.toPx (in), yOut.toPx (juce::jlimit (-48.f, 12.f, out)) }; }

    MilionProcessor& proc;
    ParamLink gain, ceiling, width, mix;
    juce::Rectangle<float> tfArea, stArea, stereoBox;
    Axis xIn, yOut;
    ValueBar mixBar;
    float stereoMid = 0, stereoCx = 0, stereoR = 1;
};

// ---------------------------------------------------------------------------------------------
// Vocal rider e de-breath: quanto o rider sobe ou desce conforme a frase está abaixo ou acima
// do seu nível de referência, a velocidade, e o volume que fica para as respirações.
class RiderGraph : public GraphView
{
public:
    explicit RiderGraph (MilionProcessor& p)
        : proc (p), amount (p.apvts, id::riderAmount), range (p.apvts, id::riderRange), speed (p.apvts, id::riderSpeed),
          breathGain (p.apvts, id::breathGain), breathSens (p.apvts, id::breathSens)
    {
        addHandle ({ "Intensidade / alcance", { &amount, &range },
                     [this] { return pt (-range.get() / juce::jmax (0.05f, amount.get() / 100.f), range.get()); },
                     [this] (juce::Point<float> m)
                     {
                         const float r = juce::jlimit (1.f, 12.f, yg.fromPx (m.y));
                         range.set (r);
                         amount.set (100.f * r / juce::jmax (0.1f, -xr.fromPx (m.x)));
                     },
                     [this] { return amount.text() + ", até ±"_u + range.text(); } });
        addHandle ({ "Velocidade", { &speed },
                     [this] { return speedBar.handleAt (speed.get()); },
                     [this] (juce::Point<float> m) { speed.set (speedBar.y.fromPx (m.y)); },
                     [this] { return speed.text(); } });
        addHandle ({ "Respiração (volume)"_u, { &breathGain },
                     [this] { return breathBar.handleAt (breathGain.get()); },
                     [this] (juce::Point<float> m) { breathGain.set (breathBar.y.fromPx (m.y)); },
                     [this] { return breathGain.text(); } });
        addHandle ({ "Respiração (sensibilidade)"_u, { &breathSens },
                     [this] { return sensBar.handleAt (breathSens.get()); },
                     [this] (juce::Point<float> m) { breathSens.set (sensBar.y.fromPx (m.y)); },
                     [this] { return breathSens.text(); } });
    }

    void resized() override
    {
        area = getLocalBounds().toFloat().reduced (8);
        auto plot = area.reduced (48, 32).withTrimmedTop (6);
        auto bars = plot.removeFromRight (230);
        plot.removeFromRight (20);
        xr = { -24.f, 24.f, plot.getX(), plot.getRight() };
        yg = { -13.f, 13.f, plot.getBottom(), plot.getY() };
        speedBar.layout (bars.removeFromLeft (76), 15.f, 400.f);
        speedBar.y.kind = Axis::Sqrt;
        breathBar.layout (bars.removeFromLeft (76), -40.f, 12.f);
        sensBar.layout (bars, 0.f, 100.f);
        speedBar.topLabel = "lento";
        speedBar.bottomLabel = "rápido"_u;
        breathBar.topLabel = "+12";
    }

protected:
    void drawGraph (juce::Graphics& g) override
    {
        const bool rOn = raw (id::riderOn) > 0.5f, bOn = raw (id::breathOn) > 0.5f;
        drawFrame (g, area);
        caption (g, "VOCAL RIDER (quanto ele mexe no volume)", area.reduced (12, 8).removeFromTop (14), juce::Justification::centredLeft, colours::text);
        for (float db = -24.f; db <= 24.f; db += 6.f)
        {
            gridLine (g, xr.toPx (db), yg.p1, xr.toPx (db), yg.p0, db == 0.f);
            caption (g, (db > 0 ? "+" : "") + juce::String ((int) db), { xr.toPx (db) - 16, yg.p0 + 4, 32, 12 }, juce::Justification::centred);
        }
        for (float db = -12.f; db <= 12.f; db += 6.f)
        {
            gridLine (g, xr.p0, yg.toPx (db), xr.p1, yg.toPx (db), db == 0.f);
            caption (g, (db > 0 ? "+" : "") + juce::String ((int) db) + " dB", { xr.p0 - 46, yg.toPx (db) - 6, 42, 12 }, juce::Justification::centredRight);
        }
        caption (g, proc.apvts.getRawParameterValue (id::source)->load() > 0.5f ? "trecho mais baixo  <  nível de referência do som  >  trecho mais alto"_u : "frase mais baixa  <  nível de referência da voz  >  frase mais alta"_u, { xr.p0, yg.p0 + 16, xr.p1 - xr.p0, 12 },
                 juce::Justification::centred);
        juce::Path c;
        for (int i = 0; i <= 120; ++i)
        {
            const float rel = -24.f + 48.f * (float) i / 120.f;
            const auto q = pt (rel, juce::jlimit (-range.get(), range.get(), amount.get() / 100.f * -rel));
            if (i == 0) c.startNewSubPath (q); else c.lineTo (q);
        }
        g.setColour (rOn ? colours::amber : colours::dim);
        g.strokePath (c, juce::PathStrokeType (2.2f));
        if (rOn)
        {
            const float now = proc.meters.riderDb.load();
            g.setColour (colours::ok);
            g.drawLine (xr.p0, yg.toPx (now), xr.p0 + 30, yg.toPx (now), 3.f);
            caption (g, "agora", { xr.p0 + 34, yg.toPx (now) - 6, 50, 12 }, juce::Justification::centredLeft, colours::ok);
        }
        else
            caption (g, "Vocal rider desligado", area.reduced (12, 8).removeFromTop (14), juce::Justification::centredRight);

        speedBar.draw (g, "velocidade", speed.get(), 15.f, rOn);
        breathBar.draw (g, "resp. dB", breathGain.get(), 0.f, bOn);
        sensBar.draw (g, "resp. sens.", breathSens.get(), 0.f, bOn);
    }

private:
    float raw (const char* pid) const { return proc.apvts.getRawParameterValue (pid)->load(); }
    juce::Point<float> pt (float rel, float gain) const { return { xr.toPx (rel), yg.toPx (juce::jlimit (-13.f, 13.f, gain)) }; }

    MilionProcessor& proc;
    ParamLink amount, range, speed, breathGain, breathSens;
    juce::Rectangle<float> area;
    Axis xr, yg;
    ValueBar speedBar, breathBar, sensBar;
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
    ModulePanel* getPanel() const { return panel.get(); }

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
