#pragma once
#include "Widgets.h"
#include "../Parameters.h"

namespace milion::ui
{
// Botão "Proteção" da barra de baixo (aparece em todas as abas, inclusive no Simples).
// Uma luz mostra o estado: verde = protegido; laranja = segurando um pico agora; vermelho =
// o som estourou (só acontece com a proteção desligada). Um clique liga/desliga; se estourou,
// o clique já liga a proteção e apaga a luz vermelha.
class ProtectionButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    struct Source
    {
        std::function<float()> grDb;          // quanto está segurando agora (dB)
        std::function<bool()> clipped, saved; // indicadores que ficam acesos
        std::function<void()> resetIndicators;
        std::function<juce::StringArray()> boosters; // o que mais está somando volume agora
    };

    ProtectionButton (juce::AudioProcessorValueTreeState& s, Source src) : state (s), source (std::move (src))
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        refresh();
    }

    bool isOn() const { return state.getRawParameterValue (id::limOn)->load() > 0.5f; }
    bool showsClip() const { return showClip; }

    // Chamado pelo timer da janela.
    void refresh()
    {
        const bool on = isOn(), clip = source.clipped && source.clipped(), saved = source.saved && source.saved();
        const float gr = source.grDb ? source.grDb() : 0.f;
        const auto now = juce::Time::getMillisecondCounter();
        if (on && gr > 0.3f) { lastActive = now; peakGr = std::max (peakGr, gr); }
        const bool active = on && now - lastActive < 600; // a luz laranja fica um instante para dar para ver
        if (! active) peakGr = 0;
        const float ceil = state.getRawParameterValue (id::limCeiling)->load();

        juce::String t, tip;
        if (on)
        {
            t = peakGr > 3.f ? "Proteção: muito alto"_u : "Proteção ligada"_u;
            tip = "Proteção contra estouro ligada: nenhum pico passa de "_u + juce::String (ceil, 1) + " dB (medido entre as amostras, "
                  "como nos serviços de streaming). Luz laranja = segurando um pico agora. "_u
                  + (saved ? "Já segurou picos que teriam estourado. "_u : juce::String())
                  + (peakGr > 3.f ? "Está segurando muito: "_u + boosterHint() : juce::String())
                  + "Clique para desligar. O teto fica no bloco Saída."_u;
        }
        else
        {
            t = clip ? "Estourou! Ligar proteção"_u : "Proteção desligada"_u;
            tip = clip ? "O som passou do máximo e distorceu. Clique para ligar a proteção (e apagar o aviso)."_u
                       : "Sem proteção: se algo somar volume demais o som pode estourar (distorcer). Clique para ligar."_u;
        }
        const auto led = on ? (active ? colours::amber : colours::ok) : (clip ? juce::Colour (0xffff3b30) : colours::track);
        if (t != text || led != ledColour || on != wasOn || clip != showClip)
        {
            text = t; ledColour = led; wasOn = on; showClip = clip;
            repaint();
        }
        if (tip != getTooltip()) setTooltip (tip);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        const bool alert = ! wasOn;
        g.setColour (hover ? colours::panelEdge.brighter (0.15f) : colours::panel);
        g.fillRoundedRectangle (r, 4.f);
        g.setColour (showClip ? juce::Colour (0xffff3b30) : alert ? colours::amber.withAlpha (0.7f) : colours::panelEdge);
        g.drawRoundedRectangle (r, 4.f, 1.f);
        const float d = r.getHeight() * 0.42f;
        auto ledR = juce::Rectangle<float> (r.getX() + 8, r.getCentreY() - d * 0.5f, d, d);
        if (wasOn || showClip)
        {
            g.setColour (ledColour.withAlpha (0.35f));
            g.fillEllipse (ledR.expanded (2.5f));
        }
        g.setColour (ledColour);
        g.fillEllipse (ledR);
        g.setColour (wasOn ? colours::text : showClip ? juce::Colour (0xffff6b60) : colours::amber);
        g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
        g.drawText (text, r.withTrimmedLeft (d + 14).withTrimmedRight (4), juce::Justification::centredLeft, true);
    }

    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! getLocalBounds().contains (e.getPosition())) return;
        click();
    }

    // Mesmo efeito de um clique (público para os testes).
    void click()
    {
        const bool turnOn = ! isOn();
        if (auto* prm = state.getParameter (id::limOn))
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (turnOn ? 1.f : 0.f);
            prm->endChangeGesture();
        }
        if (turnOn && source.resetIndicators) source.resetIndicators();
        refresh();
    }

    const juce::String& getText() const { return text; }

    // Dica de onde vem o volume a mais (público para os testes).
    juce::String boosterHint() const
    {
        const auto list = source.boosters ? source.boosters() : juce::StringArray();
        if (list.isEmpty()) return "abaixe a Saída para soar mais natural. "_u;
        return "o que mais soma volume agora: "_u + list.joinIntoString (", ") + ". Abaixe um deles ou a Saída. "_u;
    }

private:
    juce::AudioProcessorValueTreeState& state;
    Source source;
    juce::String text;
    juce::Colour ledColour;
    juce::uint32 lastActive = 0;
    float peakGr = 0;
    bool wasOn = true, showClip = false, hover = false;
};
} // namespace milion::ui
