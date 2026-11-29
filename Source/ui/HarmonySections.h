#pragma once
#include "Widgets.h"
#include "../PluginProcessor.h"

namespace milion::ui
{
// Linha do tempo da aba Harmonias: o usuário marca em que trechos da música as harmonias entram,
// por exemplo (sem) - (com) - (sem). Segue a posição da DAW, com grade em compassos.
//   Clique ou arraste no vazio: marca um trecho (encaixa no compasso; com Shift, no tempo).
//   Arraste o meio de um trecho: move. Arraste a borda: estica ou encurta.
//   Duplo clique ou botão direito num trecho: apaga.
//   Roda do mouse: anda pela música. Ctrl/Cmd + roda: zoom.
class HarmonySectionsView : public juce::Component
{
public:
    using Section = milion::dsp::HarmonySection;

    explicit HarmonySectionsView (MilionProcessor& p) : proc (p)
    {
        title.setText ("Onde as harmonias entram", juce::dontSendNotification);
        title.setFont (juce::FontOptions (13.5f, juce::Font::bold));
        title.setColour (juce::Label::textColourId, colours::text);
        addAndMakeVisible (title);

        for (auto* b : { &wholeButton, &partsButton })
        {
            b->setClickingTogglesState (true);
            b->setRadioGroupId (0x4a52);
            addAndMakeVisible (*b);
        }
        wholeButton.setConnectedEdges (juce::Button::ConnectedOnRight);
        partsButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
        wholeButton.setTooltip ("As harmonias tocam na música inteira (como sempre foi)."_u);
        partsButton.setTooltip ("As harmonias só tocam nos trechos marcados na linha do tempo abaixo."_u);
        wholeButton.onClick = [this] { if (wholeButton.getToggleState()) proc.harmonySections.setEnabled (false); repaint(); };
        partsButton.onClick = [this] { if (partsButton.getToggleState()) proc.harmonySections.setEnabled (true); repaint(); };

        clearButton.setTooltip ("Apaga todos os trechos marcados."_u);
        clearButton.onClick = [this] { proc.harmonySections.clear(); edit.clear(); repaint(); };
        addAndMakeVisible (clearButton);

        status.setFont (juce::FontOptions (12.5f));
        status.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (status);
        poll();
    }

    // Chamado pelo timer do editor (24 vezes por segundo) com a aba aberta.
    void poll()
    {
        const bool on = proc.harmonySections.isEnabled();
        (on ? partsButton : wholeButton).setToggleState (true, juce::dontSendNotification);
        if (drag == Drag::None) edit = proc.harmonySections.get();

        const bool hasPos = proc.hostHasPpq.load(), playing = proc.hostPlaying.load();
        const double now = proc.hostPpq.load();
        // Tocando, a janela acompanha o cursor (vira a página quando ele sai da tela).
        if (hasPos && playing && drag == Drag::None && (now < viewStart || now >= viewStart + viewLen))
            viewStart = std::max (0.0, std::floor (now / barLen()) * barLen() - barLen());

        juce::String s;
        juce::Colour c = colours::dim;
        if (! proc.apvts.getRawParameterValue (milion::id::harmOn)->load()) s = "Harmonias desligadas";
        else if (! on) s = "Harmonia na faixa toda";
        else if (! hasPos) s = "Sem posição da DAW: harmonias sempre soam"_u;
        else if (! playing) s = "Parado: harmonias soam sempre (os trechos valem tocando)";
        else
        {
            const bool with = proc.harmonySectionGain() > 0.5f;
            s = with ? "Agora: com harmonia" : "Agora: sem harmonia";
            c = with ? colours::amber : colours::dim;
        }
        if (status.getText() != s) status.setText (s, juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, c);
        repaint();
    }

    // ---- Edição em tempos (semínimas). O mouse chama estas funções; os testes também.
    // tol: distância (em tempos) para pegar a borda de um trecho; fine: encaixa no tempo, não no compasso.
    void press (double ppq, double tol, bool fine)
    {
        edit = proc.harmonySections.get();
        unit = fine ? 1.0 : barLen();
        anchor = std::max (0.0, ppq);
        index = -1;
        for (int k = 0; k < (int) edit.size(); ++k)
        {
            const auto& s = edit[(size_t) k];
            if (std::abs (ppq - s.start) <= tol) { index = k; drag = Drag::Start; break; }
            if (std::abs (ppq - s.end) <= tol)   { index = k; drag = Drag::End; break; }
            if (ppq > s.start && ppq < s.end)    { index = k; drag = Drag::Move; break; }
        }
        if (index < 0)
        {
            edit.push_back ({});
            index = (int) edit.size() - 1;
            drag = Drag::Create;
        }
        original = edit[(size_t) index];
        dragTo (ppq);
    }

    void dragTo (double ppq)
    {
        if (drag == Drag::None || index < 0 || index >= (int) edit.size()) return;
        ppq = std::max (0.0, ppq);
        auto& s = edit[(size_t) index];
        switch (drag)
        {
            case Drag::Create:
            {
                const double a = std::floor (std::min (anchor, ppq) / unit) * unit;
                double b = std::ceil (std::max (anchor, ppq) / unit - 1e-9) * unit;
                if (b <= a) b = a + unit;
                s = { a, b };
                break;
            }
            case Drag::Move:
            {
                const double d = std::max (-original.start, std::round ((ppq - anchor) / unit) * unit);
                s = { original.start + d, original.end + d };
                break;
            }
            case Drag::Start: s.start = std::clamp (std::round (ppq / unit) * unit, 0.0, s.end - unit); break;
            case Drag::End:   s.end = std::max (std::round (ppq / unit) * unit, s.start + unit); break;
            case Drag::None: break;
        }
        repaint();
    }

    void release()
    {
        if (drag == Drag::None) return;
        const bool created = drag == Drag::Create;
        drag = Drag::None;
        proc.harmonySections.set (edit);
        // Marcar o primeiro trecho já liga "Só nos trechos".
        if (created) proc.harmonySections.setEnabled (true);
        edit = proc.harmonySections.get();
        poll();
    }

    // Apaga o trecho que contém ppq. Devolve true se apagou.
    bool eraseAt (double ppq)
    {
        auto v = proc.harmonySections.get();
        const auto before = v.size();
        v.erase (std::remove_if (v.begin(), v.end(), [ppq] (const Section& s) { return ppq >= s.start && ppq < s.end; }), v.end());
        if (v.size() == before) return false;
        proc.harmonySections.set (v);
        edit = proc.harmonySections.get();
        repaint();
        return true;
    }

    double barLen() const
    {
        const int num = std::max (1, proc.hostSigNum.load()), den = std::max (1, proc.hostSigDen.load());
        return (double) num * 4.0 / (double) den;
    }
    double getViewStart() const { return viewStart; }
    double getViewLength() const { return viewLen; }
    void setView (double start, double length)
    {
        viewLen = std::clamp (length, barLen(), barLen() * 256.0);
        viewStart = std::max (0.0, start);
        repaint();
    }
    juce::Rectangle<float> laneArea() const { return lane; }
    double ppqAtX (float x) const { return viewStart + (double) ((x - lane.getX()) / std::max (1.f, lane.getWidth())) * viewLen; }
    float xAtPpq (double q) const { return lane.getX() + (float) ((q - viewStart) / viewLen) * lane.getWidth(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 4);
        auto head = r.removeFromTop (26);
        title.setBounds (head.removeFromLeft (190));
        wholeButton.setBounds (head.removeFromLeft (96).reduced (0, 2));
        partsButton.setBounds (head.removeFromLeft (170).reduced (0, 2));
        head.removeFromLeft (10);
        clearButton.setBounds (head.removeFromRight (110).reduced (0, 2));
        status.setBounds (head.reduced (6, 0));
        r.removeFromTop (4);
        ruler = r.removeFromTop (16).toFloat();
        lane = r.toFloat();
    }

    void paint (juce::Graphics& g) override
    {
        auto bg = getLocalBounds().toFloat().reduced (3);
        g.setColour (colours::panel); g.fillRoundedRectangle (bg, 8);
        g.setColour (colours::panelEdge); g.drawRoundedRectangle (bg, 8, 1);

        const bool on = proc.harmonySections.isEnabled();
        const double bar = barLen();
        g.setColour (juce::Colour (0xff1a1512));
        g.fillRoundedRectangle (lane, 4);

        // Grade: compassos (e tempos, quando cabem).
        const float pxPerBeat = lane.getWidth() / (float) viewLen;
        const int firstBar = (int) std::floor (viewStart / bar);
        const int lastBar = (int) std::ceil ((viewStart + viewLen) / bar);
        int labelEvery = 1;
        while ((float) (bar * labelEvery) * pxPerBeat < 34.f) labelEvery *= 2;
        g.setFont (juce::FontOptions (10.5f));
        for (int b = firstBar; b <= lastBar; ++b)
        {
            const float x = xAtPpq (b * bar);
            if (x < lane.getX() - 1 || x > lane.getRight() + 1) continue;
            g.setColour (colours::panelEdge.brighter (b % 4 == 0 ? 0.35f : 0.1f));
            g.drawVerticalLine ((int) x, lane.getY(), lane.getBottom());
            if (b % labelEvery == 0 && x + 16 < lane.getRight())
            {
                g.setColour (colours::dim);
                g.drawText (juce::String (b + 1), juce::Rectangle<float> (x + 2, ruler.getY(), 40, ruler.getHeight()), juce::Justification::centredLeft);
            }
            if (pxPerBeat > 14.f)
                for (int k = 1; k < (int) std::round (bar); ++k)
                {
                    const float xb = xAtPpq (b * bar + k);
                    if (xb > lane.getX() && xb < lane.getRight())
                    {
                        g.setColour (colours::panelEdge.withAlpha (0.5f));
                        g.drawVerticalLine ((int) xb, lane.getY() + lane.getHeight() * 0.7f, lane.getBottom());
                    }
                }
        }

        // Trechos.
        const auto& list = edit;
        auto laneIn = lane.reduced (0, 6);
        if (! on)
        {
            g.setColour (colours::amber.withAlpha (0.10f));
            g.fillRoundedRectangle (laneIn, 4);
        }
        for (const auto& s : list)
        {
            const float x0 = std::max (lane.getX(), xAtPpq (s.start)), x1 = std::min (lane.getRight(), xAtPpq (s.end));
            if (x1 <= x0) continue;
            auto box = juce::Rectangle<float> (x0, laneIn.getY(), x1 - x0, laneIn.getHeight());
            g.setColour (colours::amber.withAlpha (on ? 0.75f : 0.25f));
            g.fillRoundedRectangle (box, 4);
            g.setColour (colours::amber.withAlpha (on ? 1.f : 0.4f));
            g.drawRoundedRectangle (box.reduced (0.5f), 4, 1.f);
            if (box.getWidth() > 34)
            {
                g.setColour (juce::Colour (0xff1a1512).withAlpha (on ? 1.f : 0.5f));
                g.setFont (juce::FontOptions (12.f, juce::Font::bold));
                g.drawText ("com", box, juce::Justification::centred);
            }
        }
        // Rótulos "sem" nos espaços entre os trechos (só com o modo ligado).
        if (on)
        {
            g.setFont (juce::FontOptions (12.f));
            g.setColour (colours::dim.withAlpha (0.7f));
            double from = 0;
            auto gap = [&] (double a, double b)
            {
                const float x0 = std::max (lane.getX(), xAtPpq (a)), x1 = std::min (lane.getRight(), xAtPpq (b));
                if (x1 - x0 > 34) g.drawText ("sem", juce::Rectangle<float> (x0, laneIn.getY(), x1 - x0, laneIn.getHeight()), juce::Justification::centred);
            };
            for (const auto& s : list) { gap (from, s.start); from = s.end; }
            gap (from, std::max (from, viewStart + viewLen) + 1);
        }

        if (list.empty())
        {
            g.setFont (juce::FontOptions (12.f));
            g.setColour (colours::dim);
            g.drawText (on ? "Nenhum trecho marcado: as harmonias ficam mudas. Clique ou arraste aqui para marcar onde elas entram."_u
                           : "Clique ou arraste aqui para marcar só alguns trechos (Shift: por tempo). Duplo clique apaga."_u,
                        laneIn.reduced (8, 0), juce::Justification::centred);
        }

        // Cursor da música.
        if (proc.hostHasPpq.load())
        {
            const float x = xAtPpq (proc.hostPpq.load());
            if (x >= lane.getX() && x <= lane.getRight())
            {
                g.setColour (colours::text);
                g.fillRect (x - 0.75f, ruler.getY(), 1.5f, lane.getBottom() - ruler.getY());
                juce::Path tri; tri.addTriangle (x - 5, ruler.getY(), x + 5, ruler.getY(), x, ruler.getY() + 6);
                g.fillPath (tri);
            }
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        if (! lane.contains (e.position)) { setMouseCursor (juce::MouseCursor::NormalCursor); return; }
        const double q = ppqAtX (e.position.x), tol = tolerance();
        auto cursor = juce::MouseCursor::CrosshairCursor;
        for (const auto& s : edit)
        {
            if (std::abs (q - s.start) <= tol || std::abs (q - s.end) <= tol) { cursor = juce::MouseCursor::LeftRightResizeCursor; break; }
            if (q > s.start && q < s.end) { cursor = juce::MouseCursor::DraggingHandCursor; break; }
        }
        setMouseCursor (cursor);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! lane.contains (e.position)) return;
        if (e.mods.isPopupMenu()) { eraseAt (ppqAtX (e.position.x)); return; }
        press (ppqAtX (e.position.x), tolerance(), e.mods.isShiftDown());
    }
    void mouseDrag (const juce::MouseEvent& e) override { dragTo (ppqAtX (e.position.x)); }
    void mouseUp (const juce::MouseEvent&) override { release(); }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (lane.contains (e.position)) eraseAt (ppqAtX (e.position.x));
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (e.mods.isCommandDown() || e.mods.isCtrlDown())
        {
            const double at = ppqAtX (e.position.x);
            const double len = std::clamp (viewLen * (w.deltaY > 0 ? 0.8 : 1.25), barLen(), barLen() * 256.0);
            setView (at - (at - viewStart) * len / viewLen, len);
            return;
        }
        const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
        setView (viewStart - (double) d * viewLen * 0.5, viewLen);
    }

    juce::TextButton& getWholeButton() { return wholeButton; }
    juce::TextButton& getPartsButton() { return partsButton; }
    juce::Label& getStatus() { return status; }

private:
    enum class Drag { None, Create, Move, Start, End };

    double tolerance() const { return 5.0 * viewLen / std::max (1.0, (double) lane.getWidth()); }

    MilionProcessor& proc;
    juce::Label title, status;
    juce::TextButton wholeButton { "Faixa toda" }, partsButton { "Só nos trechos marcados"_u }, clearButton { "Limpar trechos" };
    juce::Rectangle<float> ruler, lane;
    std::vector<Section> edit;
    Drag drag = Drag::None;
    int index = -1;
    double anchor = 0, unit = 4;
    Section original;
    double viewStart = 0, viewLen = 64; // 16 compassos de 4/4
};
} // namespace milion::ui
