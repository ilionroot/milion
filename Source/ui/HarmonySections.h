#pragma once
#include "Widgets.h"
#include "../PluginProcessor.h"

namespace milion::ui
{
// Linha do tempo da aba Harmonias: o usuário marca em que trechos da música cada voz extra entra,
// por exemplo (sem) - (com) - (sem). Uma faixa por voz (2ª, 3ª, 4ª). Segue a posição da DAW,
// com grade em compassos.
//   Clique ou arraste no vazio: marca um trecho (encaixa no compasso; com Shift, no tempo;
//   com Alt/Option, livre, sem grade).
//   Arraste o meio de um trecho: move. Arraste a borda: estica ou encurta (mesmos atalhos).
//   Ctrl/Cmd+Z desfaz; Ctrl+Y ou Ctrl/Cmd+Shift+Z refaz.
//   Clique na régua (DAW parada): ouve dali a voz gravada com as harmonias; Espaço pausa.
//   Duplo clique ou botão direito num trecho: apaga.
//   Clique no nome da voz: copiar os trechos dela para as outras, ou limpar só ela.
//   Roda do mouse: anda pela música. Ctrl/Cmd + roda: zoom.
class HarmonySectionsView : public juce::Component
{
public:
    using Section = milion::dsp::HarmonySection;
    static constexpr int kVoices = milion::dsp::HarmonySections::kVoices;
    // Encaixe ao marcar e arrastar: compasso (padrão), tempo (Shift) ou livre (Alt/Option).
    enum class Snap { Bar, Beat, Free };
    static Snap snapFor (const juce::ModifierKeys& m) { return m.isAltDown() ? Snap::Free : m.isShiftDown() ? Snap::Beat : Snap::Bar; }
    static constexpr double kMinFree = 1.0 / 16.0; // menor trecho no modo livre (1/16 de tempo)

    // Gravar a voz (para a prévia) usa a mesma gravação da aba Afinação; o editor liga isto.
    std::function<void (bool)> onRecord;
    std::function<bool()> isRecording;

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
        partsButton.setTooltip ("Cada voz só toca nos trechos marcados na faixa dela, na linha do tempo abaixo."_u);
        wholeButton.onClick = [this] { if (wholeButton.getToggleState()) setMode (false); };
        partsButton.onClick = [this] { if (partsButton.getToggleState()) setMode (true); };

        clearButton.setTooltip ("Apaga os trechos marcados de todas as vozes (Ctrl/Cmd+Z desfaz)."_u);
        clearButton.onClick = [this] { clearAll(); };
        addAndMakeVisible (clearButton);

        recordButton.setTooltip ("Grava a sua voz com a DAW tocando, para depois ouvir as harmonias clicando na régua com a DAW parada. "
                                 "É a mesma gravação do Gravar melodia da Afinação (aba Estúdio)."_u);
        recordButton.onClick = [this] { if (onRecord) onRecord (! (isRecording && isRecording())); poll(); };
        addAndMakeVisible (recordButton);
        setWantsKeyboardFocus (true);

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
        if (drag == Drag::None)
            for (int k = 0; k < kVoices; ++k) edit[(size_t) k] = proc.harmonySections.get (k);

        const bool hasPos = proc.hostHasPpq.load(), playing = proc.hostPlaying.load();
        if (playing && proc.isPreviewing()) proc.stopPreview(); // a DAW tocando manda
        const bool previewing = proc.isPreviewing();
        const double now = previewing ? previewPpq() : proc.hostPpq.load();
        // Tocando, a janela acompanha o cursor (vira a página quando ele sai da tela).
        if (((hasPos && playing) || previewing) && drag == Drag::None && (now < viewStart || now >= viewStart + viewLen))
            viewStart = std::max (0.0, std::floor (now / barLen()) * barLen() - barLen());

        const bool rec = isRecording && isRecording();
        recordButton.setButtonText (rec ? "Parar gravação"_u : "Gravar voz");
        recordButton.setToggleState (rec, juce::dontSendNotification);
        if (hintTicks > 0) --hintTicks;

        juce::String s;
        juce::Colour c = colours::dim;
        if (hintTicks > 0) { s = hint; c = colours::amber; }
        else if (rec) { s = playing ? "Gravando a voz..." : "Toque a música na DAW para gravar a voz"_u; c = colours::amber; }
        else if (previewing)
        {
            juce::StringArray with;
            for (int k = 0; k < kVoices; ++k)
                if (voiceOn (k) && (! on || milion::dsp::HarmonySections::contains (edit[(size_t) k], now))) with.add (juce::String (k + 2) + "ª"_u);
            s = "Ouvindo (Espaço pausa): "_u + (with.isEmpty() ? juce::String ("sem harmonia") : with.joinIntoString (", ") + (with.size() == 1 ? " voz" : " vozes"));
            c = colours::amber;
        }
        else if (! proc.apvts.getRawParameterValue (milion::id::harmOn)->load()) s = "Harmonias desligadas";
        else if (! on) s = "Harmonia na faixa toda";
        else if (! hasPos) s = "Sem posição da DAW: harmonias sempre soam"_u;
        else if (! playing) s = "Parado: harmonias soam sempre (os trechos valem tocando)";
        else
        {
            juce::StringArray with;
            for (int k = 0; k < kVoices; ++k)
                if (voiceOn (k) && proc.harmonySectionGain (k) > 0.5f) with.add (juce::String (k + 2) + "ª"_u);
            if (with.isEmpty()) s = "Agora: sem harmonia";
            else
            {
                juce::String list = with[0];
                for (int i = 1; i < with.size(); ++i) list << (i == with.size() - 1 ? " e " : ", ") << with[i];
                s = "Agora com harmonia: " + list + (with.size() == 1 ? " voz" : " vozes");
                c = colours::amber;
            }
        }
        if (status.getText() != s) status.setText (s, juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, c);
        repaint();
    }

    // ---- Edição em tempos (semínimas). O mouse chama estas funções; os testes também.
    // voice: 0 = 2ª voz, 1 = 3ª, 2 = 4ª. tol: distância (em tempos) para pegar a borda de um
    // trecho; snap: encaixe (compasso, tempo ou livre).
    void press (int voice, double ppq, double tol, Snap snap = Snap::Bar)
    {
        if (voice < 0 || voice >= kVoices) return;
        dragVoice = voice;
        before = snapshot();
        auto& list = edit[(size_t) voice];
        list = proc.harmonySections.get (voice);
        setSnap (snap);
        anchor = std::max (0.0, ppq);
        index = -1;
        for (int k = 0; k < (int) list.size(); ++k)
        {
            const auto& s = list[(size_t) k];
            if (std::abs (ppq - s.start) <= tol) { index = k; drag = Drag::Start; break; }
            if (std::abs (ppq - s.end) <= tol)   { index = k; drag = Drag::End; break; }
            if (ppq > s.start && ppq < s.end)    { index = k; drag = Drag::Move; break; }
        }
        if (index < 0)
        {
            list.push_back ({});
            index = (int) list.size() - 1;
            drag = Drag::Create;
        }
        original = list[(size_t) index];
        dragTo (ppq);
    }

    // Muda o encaixe no meio do arraste (o atalho pode ser apertado ou solto durante ele).
    void setSnap (Snap snap) { unit = snap == Snap::Free ? 0.0 : snap == Snap::Beat ? 1.0 : barLen(); }

    void dragTo (double ppq)
    {
        if (drag == Drag::None) return;
        auto& list = edit[(size_t) dragVoice];
        if (index < 0 || index >= (int) list.size()) return;
        ppq = std::max (0.0, ppq);
        auto& s = list[(size_t) index];
        switch (drag)
        {
            case Drag::Create:
            {
                if (unit <= 0) // livre: exatamente onde o mouse foi (um clique sem arrastar marca 1 tempo)
                {
                    const double a = std::min (anchor, ppq), b = std::max (anchor, ppq);
                    s = b - a < kMinFree ? Section { a, a + 1.0 } : Section { a, b };
                    break;
                }
                const double a = std::floor (std::min (anchor, ppq) / unit) * unit;
                double b = std::ceil (std::max (anchor, ppq) / unit - 1e-9) * unit;
                if (b <= a) b = a + unit;
                s = { a, b };
                break;
            }
            case Drag::Move:
            {
                const double d = std::max (-original.start, snapTo (ppq - anchor));
                s = { original.start + d, original.end + d };
                break;
            }
            case Drag::Start: s.start = std::clamp (snapTo (ppq), 0.0, s.end - minLen()); break;
            case Drag::End:   s.end = std::max (snapTo (ppq), s.start + minLen()); break;
            case Drag::None: break;
        }
        repaint();
    }

    void release()
    {
        if (drag == Drag::None) return;
        const bool created = drag == Drag::Create;
        drag = Drag::None;
        proc.harmonySections.set (dragVoice, edit[(size_t) dragVoice]);
        // Marcar o primeiro trecho já liga "Só nos trechos".
        if (created) proc.harmonySections.setEnabled (true);
        remember (before);
        poll();
    }

    // Apaga o trecho da voz que contém ppq. Devolve true se apagou.
    bool eraseAt (int voice, double ppq)
    {
        const auto b = snapshot();
        auto v = proc.harmonySections.get (voice);
        const auto before = v.size();
        v.erase (std::remove_if (v.begin(), v.end(), [ppq] (const Section& s) { return ppq >= s.start && ppq < s.end; }), v.end());
        if (v.size() == before) return false;
        proc.harmonySections.set (voice, v);
        edit[(size_t) voice] = proc.harmonySections.get (voice);
        remember (b);
        repaint();
        return true;
    }

    // Copia os trechos de uma voz para as outras duas.
    void copyToOthers (int voice)
    {
        const auto b = snapshot();
        const auto v = proc.harmonySections.get (voice);
        for (int k = 0; k < kVoices; ++k) if (k != voice) proc.harmonySections.set (k, v);
        remember (b);
        poll();
    }
    void clearVoice (int voice) { const auto b = snapshot(); proc.harmonySections.set (voice, {}); remember (b); poll(); }
    void clearAll() { const auto b = snapshot(); proc.harmonySections.clear(); remember (b); poll(); }
    void setMode (bool onlyMarked) { const auto b = snapshot(); proc.harmonySections.setEnabled (onlyMarked); remember (b); poll(); }

    // ---- Desfazer / refazer (Ctrl/Cmd+Z, Ctrl+Y ou Ctrl/Cmd+Shift+Z)
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    bool undo()
    {
        if (undoStack.empty() || drag != Drag::None) return false;
        redoStack.push_back (snapshot());
        restore (undoStack.back()); undoStack.pop_back();
        return true;
    }
    bool redo()
    {
        if (redoStack.empty() || drag != Drag::None) return false;
        undoStack.push_back (snapshot());
        restore (redoStack.back()); redoStack.pop_back();
        return true;
    }

    // ---- Prévia: ouvir a voz gravada com as harmonias a partir de um tempo (DAW parada).
    // Devolve false (e mostra o motivo) se não der.
    bool listenFrom (double ppq)
    {
        if (proc.hostPlaying.load()) { showHint ("Pare a DAW para ouvir por aqui"); return false; }
        if (! proc.hasRecordedVoice()) { showHint ("Para ouvir aqui, grave a voz primeiro (Gravar voz, com a DAW tocando)"); return false; }
        const double t = std::max (proc.capture.audioStartTime(), ppq * 60.0 / bpm());
        if (t >= proc.capture.audioEndTime() - 0.05) { showHint ("A voz gravada acaba antes deste ponto"); return false; }
        listenPpq = ppq;
        const bool ok = proc.startHarmonyPreview (t);
        if (! ok) showHint ("Não consegui abrir a saída de som: "_u + proc.previewError());
        poll();
        return ok;
    }
    void stopListening() { if (proc.isPreviewing()) { listenPpq = previewPpq(); proc.stopPreview(); } poll(); }

    bool keyPressed (const juce::KeyPress& k) override
    {
        const auto m = k.getModifiers();
        const int code = k.getKeyCode();
        const bool cmd = m.isCommandDown() || m.isCtrlDown();
        if (cmd && (code == 'z' || code == 'Z')) { if (m.isShiftDown()) redo(); else undo(); return true; }
        if (cmd && (code == 'y' || code == 'Y')) { redo(); return true; }
        if (k == juce::KeyPress::spaceKey)
        {
            if (proc.isPreviewing()) stopListening(); else listenFrom (listenPpq);
            return true;
        }
        return false;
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
    double ppqAtX (float x) const { return viewStart + (double) ((x - lane.getX()) / std::max (1.f, lane.getWidth())) * viewLen; }
    float xAtPpq (double q) const { return lane.getX() + (float) ((q - viewStart) / viewLen) * lane.getWidth(); }
    juce::Rectangle<float> rowArea (int voice) const
    {
        const float h = lane.getHeight() / (float) kVoices;
        return { lane.getX(), lane.getY() + h * (float) voice, lane.getWidth(), h };
    }
    int voiceAtY (float y) const
    {
        return juce::jlimit (0, kVoices - 1, (int) std::floor ((y - lane.getY()) / std::max (1.f, lane.getHeight() / (float) kVoices)));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 4);
        auto head = r.removeFromTop (26);
        title.setBounds (head.removeFromLeft (190));
        wholeButton.setBounds (head.removeFromLeft (96).reduced (0, 2));
        partsButton.setBounds (head.removeFromLeft (170).reduced (0, 2));
        head.removeFromLeft (10);
        clearButton.setBounds (head.removeFromRight (110).reduced (0, 2));
        head.removeFromRight (6);
        recordButton.setBounds (head.removeFromRight (110).reduced (0, 2));
        head.removeFromRight (6);
        status.setBounds (head.reduced (6, 0));
        r.removeFromTop (4);
        auto rulerRow = r.removeFromTop (16);
        labels = r.removeFromLeft (kLabelW).toFloat();
        rulerRow.removeFromLeft (kLabelW);
        ruler = rulerRow.toFloat();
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
                        for (int v = 0; v < kVoices; ++v)
                        {
                            const auto row = rowArea (v);
                            g.drawVerticalLine ((int) xb, row.getY() + row.getHeight() * 0.7f, row.getBottom());
                        }
                    }
                }
        }

        // Uma faixa por voz.
        for (int v = 0; v < kVoices; ++v)
        {
            const auto row = rowArea (v);
            const auto col = voiceColour (v);
            const bool active = voiceOn (v);
            const float alpha = active ? 1.f : 0.35f;
            if (v > 0) { g.setColour (colours::panelEdge); g.drawHorizontalLine ((int) row.getY(), lane.getX(), lane.getRight()); }

            // Nome da voz (clique abre o menu dela).
            auto lab = juce::Rectangle<float> (labels.getX(), row.getY(), labels.getWidth(), row.getHeight());
            g.setColour (col.withAlpha (alpha));
            g.fillRoundedRectangle (lab.removeFromLeft (4).reduced (0, 5), 2);
            g.setColour ((active ? colours::text : colours::dim));
            g.setFont (juce::FontOptions (12.f, juce::Font::bold));
            g.drawText (juce::String (v + 2) + "ª voz"_u, lab.withTrimmedLeft (6), juce::Justification::centredLeft);

            const auto& list = edit[(size_t) v];
            auto rowIn = row.reduced (0, 4);
            if (! on)
            {
                g.setColour (col.withAlpha (0.10f * alpha));
                g.fillRect (rowIn);
            }
            for (const auto& s : list)
            {
                const float x0 = std::max (lane.getX(), xAtPpq (s.start)), x1 = std::min (lane.getRight(), xAtPpq (s.end));
                if (x1 <= x0) continue;
                auto box = juce::Rectangle<float> (x0, rowIn.getY(), x1 - x0, rowIn.getHeight());
                g.setColour (col.withAlpha ((on ? 0.75f : 0.25f) * alpha));
                g.fillRoundedRectangle (box, 4);
                g.setColour (col.withAlpha ((on ? 1.f : 0.4f) * alpha));
                g.drawRoundedRectangle (box.reduced (0.5f), 4, 1.f);
                if (box.getWidth() > 34)
                {
                    g.setColour (juce::Colour (0xff1a1512).withAlpha (on ? 1.f : 0.5f));
                    g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
                    g.drawText ("com", box, juce::Justification::centred);
                }
            }
            // "sem" nos espaços entre os trechos (só com o modo ligado).
            if (on && ! list.empty())
            {
                g.setFont (juce::FontOptions (11.5f));
                g.setColour (colours::dim.withAlpha (0.6f * alpha));
                double from = 0;
                auto gap = [&] (double a, double b)
                {
                    const float x0 = std::max (lane.getX(), xAtPpq (a)), x1 = std::min (lane.getRight(), xAtPpq (b));
                    if (x1 - x0 > 34) g.drawText ("sem", juce::Rectangle<float> (x0, rowIn.getY(), x1 - x0, rowIn.getHeight()), juce::Justification::centred);
                };
                for (const auto& s : list) { gap (from, s.start); from = s.end; }
                gap (from, std::max (from, viewStart + viewLen) + 1);
            }
            else if (on && list.empty())
            {
                g.setFont (juce::FontOptions (11.5f));
                g.setColour (colours::dim.withAlpha (0.8f * alpha));
                g.drawText ("sem trechos: esta voz fica muda", rowIn.reduced (8, 0), juce::Justification::centredLeft);
            }
        }

        bool anyMarked = false;
        for (const auto& l : edit) anyMarked = anyMarked || ! l.empty();
        if (! on && ! anyMarked)
        {
            g.setFont (juce::FontOptions (12.f));
            g.setColour (colours::dim);
            g.drawText ("Clique ou arraste na faixa de uma voz para marcar onde ela entra (Shift: por tempo). Duplo clique apaga."_u,
                        lane.reduced (8, 0), juce::Justification::centred);
        }

        // Régua: dica de clique para ouvir.
        if (ruler.contains (getMouseXYRelative().toFloat()) && ! proc.hostPlaying.load())
        {
            g.setColour (colours::text.withAlpha (0.05f));
            g.fillRect (ruler);
        }

        // Cursor da música (ou da prévia, em laranja).
        const bool previewing = proc.isPreviewing();
        if (previewing || proc.hostHasPpq.load())
        {
            const float x = xAtPpq (previewing ? previewPpq() : proc.hostPpq.load());
            if (x >= lane.getX() && x <= lane.getRight())
            {
                g.setColour (previewing ? colours::amber : colours::text);
                g.fillRect (x - 0.75f, ruler.getY(), 1.5f, lane.getBottom() - ruler.getY());
                juce::Path tri; tri.addTriangle (x - 5, ruler.getY(), x + 5, ruler.getY(), x, ruler.getY() + 6);
                g.fillPath (tri);
            }
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        repaint (ruler.toNearestInt().expanded (2));
        if (ruler.contains (e.position)) { setMouseCursor (juce::MouseCursor::PointingHandCursor); return; }
        if (labels.contains (e.position)) { setMouseCursor (juce::MouseCursor::PointingHandCursor); return; }
        if (! lane.contains (e.position)) { setMouseCursor (juce::MouseCursor::NormalCursor); return; }
        const double q = ppqAtX (e.position.x), tol = tolerance();
        auto cursor = juce::MouseCursor::CrosshairCursor;
        for (const auto& s : edit[(size_t) voiceAtY (e.position.y)])
        {
            if (std::abs (q - s.start) <= tol || std::abs (q - s.end) <= tol) { cursor = juce::MouseCursor::LeftRightResizeCursor; break; }
            if (q > s.start && q < s.end) { cursor = juce::MouseCursor::DraggingHandCursor; break; }
        }
        setMouseCursor (cursor);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        if (ruler.contains (e.position)) { listenFrom (std::max (0.0, ppqAtX (e.position.x))); return; }
        if (labels.contains (e.position)) { showVoiceMenu (voiceAtY (e.position.y)); return; }
        if (! lane.contains (e.position)) return;
        const int v = voiceAtY (e.position.y);
        if (e.mods.isPopupMenu()) { eraseAt (v, ppqAtX (e.position.x)); return; }
        press (v, ppqAtX (e.position.x), tolerance(), snapFor (e.mods));
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (drag != Drag::None) setSnap (snapFor (e.mods)); dragTo (ppqAtX (e.position.x)); }
    void mouseUp (const juce::MouseEvent&) override { release(); }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (lane.contains (e.position)) eraseAt (voiceAtY (e.position.y), ppqAtX (e.position.x));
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
    juce::TextButton& getRecordButton() { return recordButton; }

private:
    enum class Drag { None, Create, Move, Start, End };
    static constexpr int kLabelW = 64;

    static juce::Colour voiceColour (int v)
    {
        const juce::Colour cols[] = { colours::ember, colours::amber, colours::ok }; // as mesmas do quadro de notas
        return cols[juce::jlimit (0, 2, v)];
    }
    bool voiceOn (int v) const
    {
        return proc.apvts.getRawParameterValue (milion::id::harmonyVoices()[(size_t) v].on)->load() > 0.5f;
    }
    void showVoiceMenu (int v)
    {
        juce::PopupMenu m;
        const juce::String name = juce::String (v + 2) + "ª voz"_u;
        m.addSectionHeader (name);
        m.addItem (1, "Copiar os trechos da " + name + " para as outras vozes");
        m.addItem (2, "Limpar os trechos da " + name);
        juce::Component::SafePointer<HarmonySectionsView> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe, v] (int r)
        {
            if (safe == nullptr) return;
            if (r == 1) safe->copyToOthers (v);
            else if (r == 2) safe->clearVoice (v);
        });
    }
    double tolerance() const { return 5.0 * viewLen / std::max (1.0, (double) lane.getWidth()); }
    double snapTo (double x) const { return unit > 0 ? std::round (x / unit) * unit : x; }
    double minLen() const { return unit > 0 ? unit : kMinFree; }
    double bpm() const { return std::max (20.0, proc.hostBpm.load()); }
    double previewPpq() const { return proc.previewPosition() * bpm() / 60.0; }
    void showHint (const juce::String& h) { hint = h; hintTicks = 24 * 4; poll(); }

    struct Snapshot
    {
        std::array<std::vector<Section>, kVoices> lanes;
        bool on = false;
        bool operator== (const Snapshot& o) const { return on == o.on && lanes == o.lanes; }
    };
    Snapshot snapshot() const
    {
        Snapshot s;
        for (int k = 0; k < kVoices; ++k) s.lanes[(size_t) k] = proc.harmonySections.get (k);
        s.on = proc.harmonySections.isEnabled();
        return s;
    }
    void restore (const Snapshot& s)
    {
        for (int k = 0; k < kVoices; ++k) proc.harmonySections.set (k, s.lanes[(size_t) k]);
        proc.harmonySections.setEnabled (s.on);
        poll();
    }
    // Guarda o estado de antes de uma mudança (se algo mudou de fato).
    void remember (const Snapshot& b)
    {
        if (b == snapshot()) return;
        undoStack.push_back (b);
        if (undoStack.size() > 200) undoStack.erase (undoStack.begin());
        redoStack.clear();
    }

    MilionProcessor& proc;
    juce::Label title, status;
    juce::TextButton wholeButton { "Faixa toda" }, partsButton { "Só nos trechos marcados"_u }, clearButton { "Limpar trechos" }, recordButton { "Gravar voz" };
    std::vector<Snapshot> undoStack, redoStack;
    Snapshot before;
    juce::String hint;
    int hintTicks = 0;
    double listenPpq = 0;
    juce::Rectangle<float> ruler, lane, labels;
    std::array<std::vector<Section>, kVoices> edit;
    Drag drag = Drag::None;
    int dragVoice = 0, index = -1;
    double anchor = 0, unit = 4;
    Section original;
    double viewStart = 0, viewLen = 64; // 16 compassos de 4/4
};
} // namespace milion::ui
