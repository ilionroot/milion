#pragma once
// Aba Estúdio: telas dedicadas aos módulos principais (EQ, Afinação, Compressor, De-esser, Delay, Reverb).
// Cada tela mexe nos mesmos parâmetros dos blocos da aba Mix: não existe estado duplicado.
#include "Widgets.h"
#include "ModuleGraphs.h"

namespace milion::ui
{
// ---------------------------------------------------------------------------------------------
// Grade de escolhas: cada opção de um parâmetro de escolha vira um ladrilho (nome + frase curta).
class ChoiceGrid : public juce::Component
{
public:
    struct Item { juce::String name, desc; };

    ChoiceGrid (juce::AudioProcessorValueTreeState& s, const juce::String& pid, std::vector<Item> items, int columns)
        : cols (std::max (1, columns))
    {
        auto* prm = dynamic_cast<juce::AudioParameterChoice*> (s.getParameter (pid));
        jassert (prm != nullptr);
        const int n = prm != nullptr ? prm->choices.size() : (int) items.size();
        for (int i = 0; i < n; ++i)
        {
            Item it = i < (int) items.size() ? items[(size_t) i] : Item { prm->choices[i], {} };
            if (it.name.isEmpty() && prm != nullptr) it.name = prm->choices[i];
            auto b = std::make_unique<Tile> (it);
            b->onClick = [this, i] { if (attachment) attachment->setValueAsCompleteGesture ((float) i); };
            b->setTooltip (it.desc.isNotEmpty() ? it.name + ": " + it.desc : it.name);
            addAndMakeVisible (*b);
            tiles.push_back (std::move (b));
        }
        if (prm != nullptr)
        {
            attachment = std::make_unique<juce::ParameterAttachment> (*prm, [this] (float v) { select (juce::roundToInt (v)); });
            attachment->sendInitialUpdate();
        }
    }
    // No modo Violão/Guitarra os nomes não falam de voz.
    void setGuitarMode (bool g)
    {
        for (auto& t : tiles) t->guitar = g;
        repaint();
    }
    int getSelected() const { return selected; }
    int numTiles() const { return (int) tiles.size(); }
    juce::Button* tile (int i) const { return i >= 0 && i < (int) tiles.size() ? tiles[(size_t) i].get() : nullptr; }

    int preferredHeight (int) const
    {
        const int rows = ((int) tiles.size() + cols - 1) / cols;
        return rows * rowH() + (rows - 1) * gap;
    }
    void resized() override
    {
        const int w = getWidth(), cw = (w - (cols - 1) * gap) / cols;
        for (size_t i = 0; i < tiles.size(); ++i)
        {
            const int c = (int) i % cols, r = (int) i / cols;
            tiles[i]->setBounds (c * (cw + gap), r * (rowH() + gap), cw, rowH());
        }
    }

private:
    struct Tile : public juce::Button
    {
        explicit Tile (Item i) : juce::Button (i.name), item (std::move (i)) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            const bool on = getToggleState();
            g.setColour (on ? colours::ember : (down ? colours::button.brighter (0.1f) : over ? colours::button.brighter (0.05f) : colours::field));
            g.fillRoundedRectangle (r, 8.f);
            g.setColour (on ? colours::ember : colours::panelEdge);
            g.drawRoundedRectangle (r, 8.f, 1.f);
            auto t = getLocalBounds().reduced (9, 5);
            const auto name = guitar ? item.name.replace (" de voz", "") : item.name;
            g.setColour (on ? juce::Colour (0xff1a0d06) : colours::text);
            g.setFont (juce::FontOptions (12.f, juce::Font::bold));
            if (item.desc.isEmpty()) { g.drawFittedText (name, t, juce::Justification::centredLeft, 1, 0.85f); return; }
            g.drawFittedText (name, t.removeFromTop (t.getHeight() / 2), juce::Justification::bottomLeft, 1, 0.85f);
            g.setColour (on ? juce::Colour (0xff4a2010) : colours::dim);
            g.setFont (juce::FontOptions (10.5f));
            g.drawFittedText (item.desc, t, juce::Justification::topLeft, 1, 0.85f);
        }
        Item item;
        bool guitar = false;
    };
    void select (int i)
    {
        selected = i;
        for (size_t k = 0; k < tiles.size(); ++k) tiles[k]->setToggleState ((int) k == i, juce::dontSendNotification);
    }
    int rowH() const { return hasDesc() ? 42 : 30; }
    bool hasDesc() const { for (auto& t : tiles) if (t->item.desc.isNotEmpty()) return true; return false; }

    std::vector<std::unique_ptr<Tile>> tiles;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    int cols, selected = -1;
    static constexpr int gap = 6;
};

// ---------------------------------------------------------------------------------------------
// Histórico dos últimos segundos: nível que entra (cinza), que sai (âmbar) e a redução (linha laranja, de cima para baixo).
class LiveHistory : public juce::Component
{
public:
    explicit LiveHistory (juce::String reductionName = "Redução"_u) : grName (std::move (reductionName)) {}
    void push (float inDb, float outDb, float grDb)
    {
        ins[(size_t) pos] = inDb; outs[(size_t) pos] = outDb; grs[(size_t) pos] = std::max (0.f, grDb);
        pos = (pos + 1) % size;
        filled = std::min (filled + 1, size);
        repaint();
    }
    void setLevelLine (std::function<float()> f) { levelLine = std::move (f); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::display);
        g.fillRoundedRectangle (r, 10.f);
        g.setColour (colours::hairline);
        g.drawRoundedRectangle (r.reduced (0.5f), 10.f, 1.f);
        auto head = r.reduced (12, 8).removeFromTop (14);
        g.setFont (fonts::title (9.5f));
        g.setColour (colours::dim);
        g.drawText (upperPt ("Últimos 6 s"_u), head, juce::Justification::centredLeft);
        // Legenda à direita.
        auto leg = head;
        auto legend = [&] (juce::Colour c, const juce::String& t, bool line)
        {
            const float tw = fonts::width (fonts::label (10.f), t);
            auto cell = leg.removeFromRight (tw + 18.f);
            auto sw = cell.removeFromLeft (12.f).withSizeKeepingCentre (10.f, line ? 2.f : 7.f);
            g.setColour (c); g.fillRect (sw);
            g.setColour (colours::dim); g.setFont (fonts::label (10.f));
            g.drawText (t, cell.withTrimmedLeft (3.f), juce::Justification::centredLeft);
            leg.removeFromRight (6.f);
        };
        if (head.getWidth() > 260.f)
        {
            legend (colours::ember, grName, true);
            legend (colours::amber.withAlpha (0.6f), "Sai", false);
            legend (juce::Colour (0xff3a3330), "Entra", false);
        }

        auto plot = r.reduced (10, 8).withTrimmedTop (20);
        auto yOf = [&] (float db) { return plot.getY() + juce::jlimit (0.f, 1.f, -db / 48.f) * plot.getHeight(); };
        g.setFont (fonts::label (9.5f));
        for (float db : { 0.f, -12.f, -24.f, -36.f })
        {
            const float y = yOf (db);
            g.setColour (colours::hairline);
            g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
            g.setColour (colours::dim.withAlpha (0.7f));
            g.drawText (juce::String ((int) db), juce::Rectangle<float> (plot.getRight() - 30.f, y + 1.f, 28.f, 11.f), juce::Justification::centredRight);
        }
        if (levelLine)
        {
            const float y = yOf (levelLine());
            juce::Path dash; dash.startNewSubPath (plot.getX(), y); dash.lineTo (plot.getRight(), y);
            juce::Path dashed; const float pat[] = { 5.f, 4.f };
            juce::PathStrokeType (1.f).createDashedStroke (dashed, dash, pat, 2);
            g.setColour (colours::ember.withAlpha (0.55f));
            g.fillPath (dashed);
        }
        if (filled < 2) return;
        auto xOf = [&] (int k) { return plot.getRight() - (float) (filled - 1 - k) / (float) (size - 1) * plot.getWidth(); };
        auto at = [&] (const std::array<float, size>& a, int k) { return a[(size_t) ((pos - filled + k + size * 2) % size)]; };
        auto area = [&] (const std::array<float, size>& a)
        {
            juce::Path p;
            p.startNewSubPath (xOf (0), plot.getBottom());
            for (int k = 0; k < filled; ++k) p.lineTo (xOf (k), yOf (at (a, k)));
            p.lineTo (xOf (filled - 1), plot.getBottom());
            p.closeSubPath();
            return p;
        };
        g.setColour (juce::Colour (0xff3a3330));
        g.fillPath (area (ins));
        g.setColour (colours::amber.withAlpha (0.55f));
        g.fillPath (area (outs));
        juce::Path gr;
        for (int k = 0; k < filled; ++k)
        {
            const float y = plot.getY() + juce::jlimit (0.f, 1.f, at (grs, k) / 24.f) * plot.getHeight() * 0.5f;
            if (k == 0) gr.startNewSubPath (xOf (k), y); else gr.lineTo (xOf (k), y);
        }
        g.setColour (colours::ember);
        g.strokePath (gr, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

private:
    static constexpr int size = 144; // 6 s a 24 quadros por segundo
    std::array<float, size> ins {}, outs {}, grs {};
    int pos = 0, filled = 0;
    juce::String grName;
    std::function<float()> levelLine;
};

// ---------------------------------------------------------------------------------------------
// Medidores verticais grandes (IN / GR / OUT) com o número embaixo.
class BarMeters : public juce::Component
{
public:
    struct Bar { juce::String name; bool reduction; float rangeDb; juce::Colour colour; float value = -100.f, shown = -100.f; };
    explicit BarMeters (std::vector<Bar> b) : bars (std::move (b)) {}
    void set (int i, float db)
    {
        if (i < 0 || i >= (int) bars.size()) return;
        auto& b = bars[(size_t) i];
        b.value = b.reduction ? std::max (db, b.value * 0.85f) : std::max (db, b.value - 1.5f);
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r, 10.f);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (r.reduced (0.5f), 10.f, 1.f);
        r = r.reduced (8, 10);
        const float cw = r.getWidth() / (float) bars.size();
        for (size_t i = 0; i < bars.size(); ++i)
        {
            auto& b = bars[i];
            auto col = r.withX (r.getX() + cw * (float) i).withWidth (cw);
            g.setColour (colours::dim);
            g.setFont (fonts::title (9.5f));
            g.drawText (b.name, col.removeFromTop (14), juce::Justification::centred);
            auto num = col.removeFromBottom (16);
            const float v = b.value;
            g.setColour (colours::text);
            g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
            const auto txt = b.reduction ? (v > 0.05f ? "-" + juce::String (v, 1) : juce::String ("0.0"))
                                         : (v <= -99.f ? juce::String ("-inf") : juce::String (juce::roundToInt (v)));
            g.drawFittedText (txt, num.toNearestInt(), juce::Justification::centred, 1, 0.8f);
            auto bar = col.reduced (0, 4).withSizeKeepingCentre (std::min (16.f, cw - 8.f), col.getHeight() - 8.f);
            g.setColour (juce::Colour (0xff0c0b0a));
            g.fillRoundedRectangle (bar, 4.f);
            g.setColour (colours::hairline);
            g.drawRoundedRectangle (bar, 4.f, 1.f);
            const float frac = b.reduction ? juce::jlimit (0.f, 1.f, v / b.rangeDb) : juce::jlimit (0.f, 1.f, (v + 60.f) / 60.f);
            auto fill = b.reduction ? bar.withHeight (bar.getHeight() * frac) : bar.withTop (bar.getBottom() - bar.getHeight() * frac);
            g.setColour (b.colour);
            g.fillRoundedRectangle (fill.reduced (1.f), 3.f);
        }
    }
private:
    std::vector<Bar> bars;
};

// ---------------------------------------------------------------------------------------------
// Faixa "Cadeia" embaixo do cabeçalho: os módulos com tela própria, na ordem do áudio, com o LED de ligado.
class StudioStrip : public juce::Component
{
public:
    struct Entry { juce::String name, powerParam; };

    StudioStrip (juce::AudioProcessorValueTreeState& s, std::vector<Entry> entries) : state (s)
    {
        for (size_t i = 0; i < entries.size(); ++i)
        {
            auto b = std::make_unique<Chip> (entries[i]);
            const int idx = (int) i;
            b->onClick = [this, idx] { if (onSelect) onSelect (idx); };
            addAndMakeVisible (*b);
            chips.push_back (std::move (b));
        }
        note.setText ("Mesmos ajustes da aba Mix", juce::dontSendNotification);
        note.setFont (fonts::label (11.f));
        note.setColour (juce::Label::textColourId, colours::dim);
        note.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (note);
    }
    std::function<void (int)> onSelect;
    void setSelected (int i) { for (size_t k = 0; k < chips.size(); ++k) chips[k]->setToggleState ((int) k == i, juce::dontSendNotification); }
    void setEntryVisible (int i, bool v) { if (i >= 0 && i < (int) chips.size() && chips[(size_t) i]->isVisible() != v) { chips[(size_t) i]->setVisible (v); resized(); } }
    void setEntryName (int i, const juce::String& n)
    {
        if (i < 0 || i >= (int) chips.size() || chips[(size_t) i]->entry.name == n) return;
        chips[(size_t) i]->entry.name = n;
        chips[(size_t) i]->setButtonText (n);
        resized(); repaint();
    }
    juce::Button* chip (int i) const { return i >= 0 && i < (int) chips.size() ? chips[(size_t) i].get() : nullptr; }
    // Acende ou apaga os LEDs conforme os blocos (chamado pelo timer da janela).
    void refresh()
    {
        for (auto& c : chips)
        {
            const bool on = c->entry.powerParam.isEmpty() || state.getRawParameterValue (c->entry.powerParam)->load() > 0.5f;
            if (on != c->on) { c->on = on; c->repaint(); }
        }
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff121110));
        g.setColour (colours::hairline);
        g.drawHorizontalLine (getHeight() - 1, 0.f, (float) getWidth());
        g.setColour (colours::dim);
        g.setFont (fonts::title (9.5f));
        g.drawText ("CADEIA", getLocalBounds().withTrimmedLeft (14).withWidth (60), juce::Justification::centredLeft);
        // Setinhas entre os módulos (o som passa de um para o outro).
        g.setColour (colours::panelEdge.brighter (0.3f));
        for (size_t k = 0; k + 1 < chips.size(); ++k)
            if (chips[k]->isVisible())
            {
                const auto b = chips[k]->getBounds();
                const float x = (float) b.getRight() + 5.f, y = (float) b.getCentreY();
                juce::Path a; a.startNewSubPath (x - 2.f, y - 3.f); a.lineTo (x + 1.f, y); a.lineTo (x - 2.f, y + 3.f);
                g.strokePath (a, juce::PathStrokeType (1.2f));
            }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 7);
        r.removeFromLeft (80);
        note.setBounds (r.removeFromRight (std::min (200, r.getWidth() / 4)).withTrimmedRight (12));
        for (auto& c : chips)
        {
            if (! c->isVisible()) continue;
            c->setBounds (r.removeFromLeft (c->idealWidth()));
            r.removeFromLeft (12);
        }
    }

private:
    struct Chip : public juce::Button
    {
        explicit Chip (Entry e) : juce::Button (e.name), entry (std::move (e)) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
        static juce::Font font() { return juce::FontOptions (12.f, juce::Font::bold); }
        int idealWidth() const { return (int) std::ceil (fonts::width (font(), entry.name)) + 34; }
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            const bool sel = getToggleState();
            if (sel || over)
            {
                g.setColour (sel ? juce::Colour (0xff2a1a12) : colours::text.withAlpha (0.05f));
                g.fillRoundedRectangle (r, 6.f);
                if (sel) { g.setColour (juce::Colour (0xff5a2e1a)); g.drawRoundedRectangle (r, 6.f, 1.f); }
            }
            auto t = getLocalBounds().reduced (10, 0);
            auto led = t.removeFromLeft (7).toFloat().withSizeKeepingCentre (6.f, 6.f);
            g.setColour (on ? colours::ember : colours::track.brighter (0.2f));
            g.fillEllipse (led);
            t.removeFromLeft (7);
            g.setColour (sel ? juce::Colour (0xffffd2bd) : colours::text.withAlpha (on ? 0.85f : 0.55f));
            g.setFont (font());
            g.drawFittedText (entry.name, t, juce::Justification::centredLeft, 1, 0.85f);
        }
        Entry entry;
        bool on = true;
    };
    juce::AudioProcessorValueTreeState& state;
    std::vector<std::unique_ptr<Chip>> chips;
    juce::Label note;
};

// ---------------------------------------------------------------------------------------------
// Tela de um módulo no Estúdio: gráfico grande, coluna à direita (escolhas e medição ao vivo)
// e todos os controles do módulo embaixo, numa linha larga.
class StudioScreen : public juce::Component
{
public:
    StudioScreen (std::unique_ptr<GraphView> g, std::unique_ptr<ModulePanel> p) : graph (std::move (g)), panel (std::move (p))
    {
        addAndMakeVisible (*graph);
        addAndMakeVisible (*panel);
        panel->setMaxKnobsPerRow (10);
        panel->setKnobMinWidth (84);
        panel->setTitleSize (12.5f);
        sideTitle.setFont (fonts::title (10.f));
        sideTitle.setColour (juce::Label::textColourId, colours::dim);
        addChildComponent (sideTitle);
        hint.setFont (fonts::label (11.5f));
        hint.setColour (juce::Label::textColourId, colours::dim);
        hint.setJustificationType (juce::Justification::topLeft);
        hint.setMinimumHorizontalScale (1.f);
        addChildComponent (hint);
    }
    void setChoices (std::unique_ptr<ChoiceGrid> c, const juce::String& title)
    {
        choices = std::move (c);
        addAndMakeVisible (*choices);
        sideTitle.setText (upperPt (title), juce::dontSendNotification);
        sideTitle.setVisible (true);
    }
    void setHistory (std::unique_ptr<LiveHistory> h, std::unique_ptr<BarMeters> m)
    {
        history = std::move (h); meters = std::move (m);
        if (history) addAndMakeVisible (*history);
        if (meters) addAndMakeVisible (*meters);
    }
    void setHint (const juce::String& t) { hint.setText (t, juce::dontSendNotification); hint.setVisible (t.isNotEmpty()); }
    void setGuitarMode (bool g) { panel->setGuitarMode (g); if (choices) choices->setGuitarMode (g); }

    GraphView& getGraph() { return *graph; }
    ModulePanel& getPanel() { return *panel; }
    ChoiceGrid* getChoices() const { return choices.get(); }
    LiveHistory* getHistory() const { return history.get(); }
    BarMeters* getMeters() const { return meters.get(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (4);
        const int ph = juce::jlimit (130, 240, panel->preferredHeight (r.getWidth()));
        panel->setBounds (r.removeFromBottom (ph));
        r.removeFromBottom (8);
        const bool side = choices != nullptr || history != nullptr;
        if (side)
        {
            auto col = r.removeFromRight (juce::jlimit (300, 380, r.getWidth() / 4));
            r.removeFromRight (10);
            if (choices)
            {
                sideTitle.setBounds (col.removeFromTop (18).withTrimmedLeft (4));
                col.removeFromTop (4);
                choices->setBounds (col.removeFromTop (choices->preferredHeight (col.getWidth())));
                col.removeFromTop (10);
            }
            if (history)
            {
                if (meters) { meters->setBounds (col.removeFromRight (std::min (130, col.getWidth() / 3))); col.removeFromRight (8); }
                history->setBounds (col.withHeight (std::max (120, col.getHeight())));
            }
            else if (hint.isVisible()) hint.setBounds (col.reduced (4, 0));
        }
        graph->setBounds (r);
    }

private:
    std::unique_ptr<GraphView> graph;
    std::unique_ptr<ModulePanel> panel;
    std::unique_ptr<ChoiceGrid> choices;
    std::unique_ptr<LiveHistory> history;
    std::unique_ptr<BarMeters> meters;
    juce::Label sideTitle, hint;
};
} // namespace milion::ui
