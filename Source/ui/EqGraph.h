#pragma once
#include "Widgets.h"
#include "../PluginProcessor.h"

namespace milion::ui
{
// Cor de cada banda livre do EQ visual (ponto no gráfico e bolinha no painel da banda).
inline juce::Colour eqBandColour (int band)
{
    static const juce::uint32 palette[] = { 0xffff6a2b, 0xffffb347, 0xff7bd88f, 0xff5cc8ff, 0xffb48cff, 0xffff7eb6 };
    return juce::Colour (palette[(size_t) juce::jlimit (0, 5, band)]);
}

// Gráfico do EQ: curva total arrastável e espectro ao vivo no fundo.
// Mostra as bandas livres do EQ visual (1 a 6) e também os EQs dos blocos da aba Mix
// (corte de graves, Abafado, Nasal, Calor, Presença e Brilho), que podem ser arrastados aqui.
class EqGraph : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    static constexpr float kLoHz = 20.f, kHiHz = 20000.f, kRangeDb = 18.f, kSpecTopDb = 0.f, kSpecBottomDb = -90.f;
    static constexpr int kSpecPoints = 240;

    // Modo do analisador, guardado no estado do plugin (não é parâmetro: preset não mexe nele).
    enum AnalyzerMode { AnalyzerOff = 0, AnalyzerAfter, AnalyzerBoth };
    static constexpr const char* kAnalyzerProp = "veqAnalyzer";

    explicit EqGraph (MilionProcessor& p) : proc (p)
    {
        using namespace id;
        auto builtIn = [&] (juce::String name, juce::String shortName, const char* power, const char* f, const char* g, const char* q, int type, float fixedQ = 0.7f)
        {
            Node n; n.name = std::move (name); n.shortName = std::move (shortName); n.powerPid = power;
            n.freqPid = f; n.gainPid = g; n.qPid = q; n.fixedType = type; n.fixedQ = fixedQ;
            n.colour = colours::dim.brighter (0.3f);
            nodes.push_back (n);
        };
        builtIn ("Corte de graves", "HP", hpfOn, hpfFreq, nullptr, nullptr, Eq::LowCut);
        builtIn ("Abafado", "A", eqcOn, mudFreq, mudGain, mudQ, Eq::Bell);
        builtIn ("Nasal", "N", eqcOn, nasalFreq, nasalGain, nasalQ, Eq::Bell);
        builtIn ("Calor", "C", toneOn, warmthFreq, warmthGain, nullptr, Eq::LowShelf);
        builtIn ("Presença"_u, "P", toneOn, presFreq, presGain, presQ, Eq::Bell);
        builtIn ("Brilho", "B", toneOn, airFreq, airGain, nullptr, Eq::HighShelf);
        firstFree = (int) nodes.size();
        for (int b = 0; b < kVeqBands; ++b)
        {
            Node n;
            n.name = "Banda " + juce::String (b + 1);
            n.shortName = juce::String (b + 1);
            n.free = true; n.band = b;
            n.powerPid = veqId (b, VeqField::On);
            n.freqPid = veqId (b, VeqField::Freq); n.gainPid = veqId (b, VeqField::Gain); n.qPid = veqId (b, VeqField::Q);
            n.typePid = veqId (b, VeqField::Type);
            n.colour = eqBandColour (b);
            nodes.push_back (n);
        }
        specAfter.assign (kSpecPoints, -120.f); specBefore.assign (kSpecPoints, -120.f);
        scratch.assign (kSpecPoints, -120.f);
        samples.assign ((size_t) dsp::SpectrumAnalyzer::kFft, 0.f);
        setTooltip ("Arraste os pontos para mudar frequência e ganho. Roda do mouse muda o Q (largura). "
                    "Duplo clique num ponto zera o ganho; duplo clique no vazio liga uma banda livre ali. "
                    "Botão direito: tipo da banda e liga/desliga."_u);
        startTimerHz (30);
    }

    ~EqGraph() override { proc.analyzerWanted.store (false); }

    int analyzerMode() const { return juce::jlimit (0, 2, (int) proc.apvts.state.getProperty (kAnalyzerProp, (int) AnalyzerBoth)); }
    void setAnalyzerMode (int m) { proc.apvts.state.setProperty (kAnalyzerProp, juce::jlimit (0, 2, m), nullptr); }

    // ------------------------------------------------------------------ desenho
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2);
        g.setColour (colours::panel); g.fillRoundedRectangle (r, 8);
        g.setColour (colours::panelEdge); g.drawRoundedRectangle (r, 8, 1);
        const auto plot = plotArea();

        // Grade
        g.setFont (juce::FontOptions (10.5f));
        for (float hz : { 30.f, 50.f, 100.f, 200.f, 300.f, 500.f, 1000.f, 2000.f, 3000.f, 5000.f, 10000.f, 20000.f })
        {
            const float x = xFor (hz);
            g.setColour (juce::Colour (0xff2c241f)); g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            g.setColour (colours::dim);
            g.drawText (hz >= 1000 ? juce::String ((int) (hz / 1000)) + "k" : juce::String ((int) hz), (int) x - 20, (int) plot.getBottom() + 4, 40, 14, juce::Justification::centred);
        }
        for (float db : { -18.f, -12.f, -6.f, 0.f, 6.f, 12.f, 18.f })
        {
            const float y = yForDb (db);
            g.setColour (db == 0 ? juce::Colour (0xff4a3c32) : juce::Colour (0xff2c241f)); g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
            g.setColour (colours::dim);
            g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db), (int) plot.getX() - 36, (int) y - 7, 30, 14, juce::Justification::centredRight);
        }

        // Espectro ao vivo
        const int mode = analyzerMode();
        if (mode != AnalyzerOff && hasSpectrum)
        {
            g.saveState();
            g.reduceClipRegion (plot.toNearestInt());
            auto specPath = [&] (const std::vector<float>& v, bool close)
            {
                juce::Path pth;
                for (int i = 0; i < kSpecPoints; ++i)
                {
                    const float hz = kLoHz * std::pow (kHiHz / kLoHz, (float) i / (float) (kSpecPoints - 1));
                    const float y = ySpec (v[(size_t) i]);
                    if (i == 0) pth.startNewSubPath (xFor (hz), y); else pth.lineTo (xFor (hz), y);
                }
                if (close) { pth.lineTo (plot.getRight(), plot.getBottom()); pth.lineTo (plot.getX(), plot.getBottom()); pth.closeSubPath(); }
                return pth;
            };
            if (mode == AnalyzerBoth)
            {
                g.setColour (colours::text.withAlpha (0.28f));
                g.strokePath (specPath (specBefore, false), juce::PathStrokeType (1.2f));
            }
            g.setGradientFill (juce::ColourGradient (colours::ember.withAlpha (0.32f), 0, plot.getY(), colours::ember.withAlpha (0.06f), 0, plot.getBottom(), false));
            g.fillPath (specPath (specAfter, true));
            g.setColour (colours::ember.withAlpha (0.55f));
            g.strokePath (specPath (specAfter, false), juce::PathStrokeType (1.f));
            g.restoreState();
        }

        // Curva da banda em foco
        const int focus = dragging >= 0 ? dragging : hovered;
        const double sr = proc.getSampleRateSafe();
        if (focus >= 0 && nodeActive (focus))
        {
            const auto s = settingsFor (focus);
            juce::Path pth;
            for (int i = 0; i <= 200; ++i)
            {
                const float hz = kLoHz * std::pow (kHiHz / kLoHz, (float) i / 200.f);
                const float y = yForDb ((float) juce::jlimit (-30.0, 30.0, responseOf (focus, s, sr, hz)));
                if (i == 0) pth.startNewSubPath (xFor (hz), y); else pth.lineTo (xFor (hz), y);
            }
            juce::Path fill (pth);
            fill.lineTo (plot.getRight(), yForDb (0)); fill.lineTo (plot.getX(), yForDb (0)); fill.closeSubPath();
            g.saveState(); g.reduceClipRegion (plot.toNearestInt());
            g.setColour (nodes[(size_t) focus].colour.withAlpha (0.18f)); g.fillPath (fill);
            g.setColour (nodes[(size_t) focus].colour.withAlpha (0.7f)); g.strokePath (pth, juce::PathStrokeType (1.2f));
            g.restoreState();
        }

        // Curva total
        {
            juce::Path pth;
            for (int i = 0; i <= 300; ++i)
            {
                const float hz = kLoHz * std::pow (kHiHz / kLoHz, (float) i / 300.f);
                const float y = yForDb ((float) juce::jlimit (-30.0, 30.0, totalResponseDb (hz)));
                if (i == 0) pth.startNewSubPath (xFor (hz), y); else pth.lineTo (xFor (hz), y);
            }
            g.saveState(); g.reduceClipRegion (plot.toNearestInt());
            g.setColour (colours::amber);
            g.strokePath (pth, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved));
            g.restoreState();
        }

        // Pontos
        for (int i = 0; i < (int) nodes.size(); ++i)
        {
            const auto& n = nodes[(size_t) i];
            const auto c = nodePos (i);
            const bool act = nodeActive (i), focusN = i == focus;
            const float rad = n.free ? 8.f : 7.f;
            auto box = juce::Rectangle<float> (rad * 2, rad * 2).withCentre (c);
            if (act)
            {
                g.setColour (n.colour.withAlpha (focusN ? 1.f : 0.85f));
                if (n.free) g.fillEllipse (box); else g.fillRoundedRectangle (box, 3);
                g.setColour (juce::Colours::black.withAlpha (0.8f));
            }
            else
            {
                g.setColour (colours::panel);
                if (n.free) g.fillEllipse (box); else g.fillRoundedRectangle (box, 3);
                g.setColour (n.colour.withAlpha (0.45f));
                if (n.free) g.drawEllipse (box, 1.2f); else g.drawRoundedRectangle (box, 3, 1.2f);
            }
            if (focusN) { g.setColour (colours::text); if (n.free) g.drawEllipse (box.expanded (2), 1.2f); else g.drawRoundedRectangle (box.expanded (2), 4, 1.2f); g.setColour (juce::Colours::black); }
            if (! act) g.setColour (n.colour.withAlpha (0.6f));
            g.setFont (juce::FontOptions (n.shortName.length() > 1 ? 9.f : 11.f, juce::Font::bold));
            g.drawText (n.shortName, box, juce::Justification::centred);
        }

        // Leitura do ponto em foco / legenda
        auto info = r.reduced (14, 8).removeFromTop (16);
        g.setFont (juce::FontOptions (12.5f));
        if (focus >= 0)
        {
            const auto& n = nodes[(size_t) focus];
            juce::String t = n.name;
            if (n.typePid != nullptr) t << "  ·  " << veqTypeNames()[choiceOf (n.typePid)];
            t << "  ·  " << textOf (n.freqPid);
            if (n.gainPid != nullptr && usesGain (focus)) t << "  ·  " << textOf (n.gainPid);
            if (n.qPid != nullptr) t << "  ·  Q " << textOf (n.qPid);
            if (! nodeActive (focus)) t << "  (desligada)";
            g.setColour (n.colour); g.drawText (t, info, juce::Justification::centredLeft);
        }
        else
        {
            g.setColour (colours::dim);
            g.drawText ("Arraste os pontos. Roda do mouse = Q. Botão direito = opções. Pontos quadrados são os EQs dos blocos da aba Mix."_u,
                        info, juce::Justification::centredLeft);
        }
        if (mode != AnalyzerOff)
        {
            auto leg = info.removeFromRight (230);
            auto item = [&] (juce::Colour c, const juce::String& t)
            {
                g.setColour (c); g.fillRoundedRectangle (leg.removeFromLeft (14).reduced (0, 6), 2);
                leg.removeFromLeft (5);
                g.setColour (colours::dim); g.drawText (t, leg.removeFromLeft (100), juce::Justification::centredLeft);
            };
            if (mode == AnalyzerBoth) item (colours::text.withAlpha (0.5f), "Antes do EQ");
            item (colours::ember, "Depois do EQ");
        }
    }

    // ------------------------------------------------------------------ mouse
    void mouseMove (const juce::MouseEvent& e) override { setHovered (hitTestNode (e.position)); }
    void mouseExit (const juce::MouseEvent&) override { setHovered (-1); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = hitTestNode (e.position);
        if (e.mods.isPopupMenu()) { if (i >= 0) showNodeMenu (i); return; }
        if (i < 0) return;
        dragging = i;
        const auto& n = nodes[(size_t) i];
        grabOffset = nodePos (i) - e.position;
        for (auto* pid : { n.freqPid, usesGain (i) ? n.gainPid : nullptr })
            if (auto* prm = param (pid)) prm->beginChangeGesture();
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging < 0) return;
        const auto pos = e.position + grabOffset;
        const auto plot = plotArea();
        const float x = juce::jlimit (plot.getX(), plot.getRight(), pos.x);
        // Shift: só frequência.
        moveNode (dragging, hzForX (x), e.mods.isShiftDown() ? std::nanf ("") : dbForY (juce::jlimit (plot.getY(), plot.getBottom(), pos.y)));
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging < 0) return;
        const auto& n = nodes[(size_t) dragging];
        for (auto* pid : { n.freqPid, usesGain (dragging) ? n.gainPid : nullptr })
            if (auto* prm = param (pid)) prm->endChangeGesture();
        dragging = -1;
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int i = hitTestNode (e.position);
        if (i >= 0)
        {
            if (usesGain (i)) setGesture (nodes[(size_t) i].gainPid, 0.f);
            return;
        }
        // Liga a primeira banda livre desligada no ponto clicado.
        const auto plot = plotArea();
        if (! plot.contains (e.position)) return;
        for (int k = firstFree; k < (int) nodes.size(); ++k)
            if (! isOn (nodes[(size_t) k].powerPid))
            {
                const auto& n = nodes[(size_t) k];
                if (! VeqEq::usesGain (choiceOf (n.typePid))) setGesture (n.typePid, (float) VeqBell);
                setGesture (n.freqPid, hzForX (e.position.x));
                setGesture (n.gainPid, dbForY (e.position.y));
                setGesture (n.powerPid, 1.f);
                setGesture (id::veqOn, 1.f);
                setHovered (k);
                return;
            }
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        int i = hitTestNode (e.position, 30.f);
        if (i < 0) i = hovered;
        if (i < 0 || nodes[(size_t) i].qPid == nullptr) return;
        auto* prm = param (nodes[(size_t) i].qPid);
        const float q = prm->convertFrom0to1 (prm->getValue());
        const float dy = w.deltaY * (w.isReversed ? -1.f : 1.f);
        setGesture (nodes[(size_t) i].qPid, q * std::pow (2.f, dy * 1.5f));
        setHovered (i);
    }

    // Move um ponto para (hz, dB), como ao arrastar. dB é ignorado nos cortes e no notch.
    void moveNode (int i, float hz, float db)
    {
        const auto& n = nodes[(size_t) i];
        setValue (n.freqPid, hz);
        if (usesGain (i) && ! std::isnan (db)) setValue (n.gainPid, db);
    }
    int nodeIndex (const juce::String& name) const
    {
        for (int i = 0; i < (int) nodes.size(); ++i) if (nodes[(size_t) i].name == name) return i;
        return -1;
    }
    int numNodes() const { return (int) nodes.size(); }

    // Soma de todos os EQs (os desenhados e os sem ponto): o que o áudio recebe.
    double totalResponseDb (double hz) const
    {
        const double sr = proc.getSampleRateSafe();
        double db = 0;
        for (int i = 0; i < (int) nodes.size(); ++i) db += responseOf (i, settingsFor (i), sr, hz);
        // Mais os EQs sem ponto aqui (microfone/violão, referência e macros): a curva é o que o áudio recebe.
        return db + proc.hiddenEqResponseDb (hz);
    }

private:
    using Eq = dsp::VisualEq<kVeqBands>;
    using VeqEq = Eq;

    struct Node
    {
        juce::String name, shortName;
        juce::Colour colour;
        bool free = false;
        int band = -1, fixedType = 0;
        float fixedQ = 0.7f;
        const char* powerPid = nullptr;
        const char* freqPid = nullptr;
        const char* gainPid = nullptr;
        const char* qPid = nullptr;
        const char* typePid = nullptr;
    };

    juce::Rectangle<float> plotArea() const { return getLocalBounds().toFloat().reduced (2).reduced (40, 28).withTrimmedBottom (8).withTrimmedTop (6); }
    float xFor (float hz) const { auto p = plotArea(); return p.getX() + p.getWidth() * std::log (hz / kLoHz) / std::log (kHiHz / kLoHz); }
    float hzForX (float x) const { auto p = plotArea(); return kLoHz * std::pow (kHiHz / kLoHz, (x - p.getX()) / p.getWidth()); }
    float yForDb (float db) const { auto p = plotArea(); return p.getCentreY() - p.getHeight() * 0.5f * db / kRangeDb; }
    float dbForY (float y) const { auto p = plotArea(); return (p.getCentreY() - y) / (p.getHeight() * 0.5f) * kRangeDb; }
    float ySpec (float db) const
    {
        auto p = plotArea();
        return p.getY() + p.getHeight() * juce::jlimit (0.f, 1.f, (kSpecTopDb - db) / (kSpecTopDb - kSpecBottomDb));
    }

    juce::RangedAudioParameter* param (const char* pid) const { return pid != nullptr ? proc.apvts.getParameter (pid) : nullptr; }
    float valueOf (const char* pid) const { return pid != nullptr ? proc.apvts.getRawParameterValue (pid)->load() : 0.f; }
    bool isOn (const char* pid) const { return valueOf (pid) > 0.5f; }
    int choiceOf (const char* pid) const { return (int) std::lround (valueOf (pid)); }
    juce::String textOf (const char* pid) const { auto* p = param (pid); return p != nullptr ? p->getCurrentValueAsText() : juce::String(); }

    void setValue (const char* pid, float v)
    {
        if (auto* prm = param (pid)) prm->setValueNotifyingHost (prm->convertTo0to1 (v));
    }
    void setGesture (const char* pid, float v)
    {
        if (auto* prm = param (pid)) { prm->beginChangeGesture(); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); prm->endChangeGesture(); }
    }

    int typeOf (int i) const { const auto& n = nodes[(size_t) i]; return n.typePid != nullptr ? choiceOf (n.typePid) : n.fixedType; }
    bool usesGain (int i) const { return nodes[(size_t) i].gainPid != nullptr && Eq::usesGain (typeOf (i)); }
    bool nodeActive (int i) const
    {
        const auto& n = nodes[(size_t) i];
        return isOn (n.powerPid) && (! n.free || isOn (id::veqOn));
    }

    dsp::VeqBandSettings settingsFor (int i) const
    {
        const auto& n = nodes[(size_t) i];
        dsp::VeqBandSettings s;
        s.on = nodeActive (i);
        s.type = typeOf (i);
        s.freq = valueOf (n.freqPid);
        s.gainDb = n.gainPid != nullptr ? valueOf (n.gainPid) : 0.f;
        s.q = n.qPid != nullptr ? valueOf (n.qPid) : n.fixedQ;
        return s;
    }

    // Igual ao que o processador faz (o corte de graves pode ser 12 ou 24 dB/oit).
    double responseOf (int i, const dsp::VeqBandSettings& s, double sr, double hz) const
    {
        if (! s.on) return 0.0;
        if (nodes[(size_t) i].freqPid == std::string_view (id::hpfFreq))
        {
            const bool steep = choiceOf (id::hpfSlope) == 1;
            double db = dsp::BiquadCoeffs::highPass (sr, s.freq, steep ? 0.541 : 0.707).magnitudeDb (sr, hz);
            if (steep) db += dsp::BiquadCoeffs::highPass (sr, s.freq, 1.307).magnitudeDb (sr, hz);
            return db;
        }
        return Eq::bandResponseDb (sr, s, hz);
    }

    juce::Point<float> nodePos (int i) const
    {
        const auto s = settingsFor (i);
        const float x = xFor (juce::jlimit (kLoHz, kHiHz, s.freq));
        float db;
        if (usesGain (i)) db = s.gainDb;
        else if (typeOf (i) == Eq::Notch) db = -kRangeDb * 0.6f;
        else db = -3.f; // cortes: ponto na frequência de corte (-3 dB)
        return { x, yForDb (juce::jlimit (-kRangeDb, kRangeDb, db)) };
    }

    int hitTestNode (juce::Point<float> p, float radius = 12.f) const
    {
        int best = -1; float bestD = radius;
        // As bandas livres ficam por cima: testa de trás para frente.
        for (int i = (int) nodes.size() - 1; i >= 0; --i)
        {
            const float d = nodePos (i).getDistanceFrom (p);
            if (d < bestD) { bestD = d; best = i; }
        }
        return best;
    }

    void setHovered (int i) { if (i != hovered) { hovered = i; repaint(); } }

    void showNodeMenu (int i)
    {
        const auto& n = nodes[(size_t) i];
        juce::PopupMenu m;
        m.addSectionHeader (n.name);
        const bool onNow = isOn (n.powerPid);
        m.addItem (1, n.free ? (onNow ? "Desligar banda" : "Ligar banda")
                             : (onNow ? "Desligar o bloco" : "Ligar o bloco"));
        if (usesGain (i)) m.addItem (2, "Zerar ganho");
        if (n.typePid != nullptr)
        {
            m.addSeparator();
            const auto types = veqTypeNames();
            for (int t = 0; t < types.size(); ++t) m.addItem (100 + t, types[t], true, choiceOf (n.typePid) == t);
        }
        if (! n.free)
        {
            m.addSeparator();
            m.addItem (-1, "Este ponto é do bloco da aba Mix; ligar/desligar afeta o bloco todo."_u, false);
        }
        juce::Component::SafePointer<EqGraph> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options(), [safe, i] (int r)
        {
            if (safe == nullptr || r <= 0) return;
            const auto& nd = safe->nodes[(size_t) i];
            if (r == 1) { safe->setGesture (nd.powerPid, safe->isOn (nd.powerPid) ? 0.f : 1.f); if (nd.free) safe->setGesture (id::veqOn, 1.f); }
            else if (r == 2) safe->setGesture (nd.gainPid, 0.f);
            else if (r >= 100) safe->setGesture (nd.typePid, (float) (r - 100));
            safe->repaint();
        });
    }

    void timerCallback() override
    {
        const int mode = analyzerMode();
        const bool want = mode != AnalyzerOff && isShowing();
        proc.analyzerWanted.store (want);
        if (want)
        {
            const unsigned w = proc.tapAfterEq.samplesWritten();
            if (w != lastWritten)
            {
                lastWritten = w;
                const double sr = proc.getSampleRateSafe();
                auto run = [&] (const dsp::SpectrumTap& tap, std::vector<float>& smooth)
                {
                    tap.copyLatest (samples.data(), dsp::SpectrumAnalyzer::kFft);
                    analyzer.analyse (samples.data(), sr, kLoHz, kHiHz, scratch);
                    for (size_t k = 0; k < smooth.size(); ++k)
                    {
                        const float v = scratch[k], o = smooth[k];
                        smooth[k] = v > o ? o + 0.6f * (v - o) : std::max (v, o - 1.2f); // sobe rápido, desce devagar
                    }
                };
                run (proc.tapAfterEq, specAfter);
                if (mode == AnalyzerBoth) run (proc.tapBeforeEq, specBefore);
                hasSpectrum = true;
            }
        }
        if (isShowing()) repaint();
    }

    MilionProcessor& proc;
    std::vector<Node> nodes;
    int firstFree = 0, hovered = -1, dragging = -1;
    juce::Point<float> grabOffset;
    dsp::SpectrumAnalyzer analyzer;
    std::vector<float> samples, scratch, specAfter, specBefore;
    unsigned lastWritten = 0;
    bool hasSpectrum = false;
};
} // namespace milion::ui
