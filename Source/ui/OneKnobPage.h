#pragma once
#include "Widgets.h"
#include "../Parameters.h"

namespace milion::ui
{
// Modo "um botão": tela simples com cinco macros que agem por cima da cadeia completa.
// No zero, cada macro não muda nada; o resto do plugin continua valendo por baixo.
class OneKnobPage : public juce::Component
{
public:
    explicit OneKnobPage (juce::AudioProcessorValueTreeState& s) : state (s)
    {
        const char* ids[] = { id::macroPresence, id::macroRasp, id::macroSpace, id::macroBright, id::macroControl };
        for (size_t i = 0; i < macros.size(); ++i)
        {
            macros[i].knob = std::make_unique<Knob> (s, ids[i], juce::String());
            macros[i].pid = ids[i];
            addAndMakeVisible (*macros[i].knob);
            for (auto* l : { &macros[i].name, &macros[i].hint, &macros[i].targets })
            {
                l->setJustificationType (juce::Justification::centred);
                l->setInterceptsMouseClicks (false, false);
                addAndMakeVisible (*l);
            }
            macros[i].name.setFont (juce::FontOptions (17.f, juce::Font::bold));
            macros[i].name.setColour (juce::Label::textColourId, colours::text);
            macros[i].hint.setFont (juce::FontOptions (12.f));
            macros[i].hint.setColour (juce::Label::textColourId, colours::dim);
            macros[i].targets.setFont (juce::FontOptions (11.f));
            macros[i].targets.setColour (juce::Label::textColourId, colours::dim.withAlpha (0.75f));
        }
        intro.setFont (juce::FontOptions (13.f));
        intro.setColour (juce::Label::textColourId, colours::dim);
        intro.setJustificationType (juce::Justification::centred);
        intro.setText ("Escolha um preset e ajuste só estes cinco botões. Eles agem por cima de todos os blocos "
                       "da aba Mix. No zero, o som é exatamente o do preset."_u, juce::dontSendNotification);
        addAndMakeVisible (intro);
        resetButton.setTooltip ("Volta as cinco macros para o zero (o som do preset)."_u);
        resetButton.onClick = [this] { resetMacros(); };
        addAndMakeVisible (resetButton);
        setMode (0);
    }

    // Os textos mudam no modo Violão (0 = voz, 1 = violão).
    void setMode (int mode)
    {
        const bool g = mode == 1;
        const juce::String names[] = { "Presença"_u, g ? "Saturação"_u : "Rouquidão"_u, "Espaço"_u, "Brilho", "Controle" };
        const juce::String hints[] = {
            g ? "recuado  ·  à frente"_u : "recuada  ·  à frente"_u,
            g ? "limpo  ·  com pegada"_u : "limpa  ·  rouca"_u,
            "seco  ·  ambiente"_u,
            "escuro  ·  brilhante"_u,
            g ? "solto  ·  constante"_u : "solta  ·  constante"_u };
        // Onde cada macro mexe na aba Mix (lá, um arco verde mostra o valor que realmente toca).
        const juce::String targets[] = {
            "mexe em: Timbre (Presença), EQ corretivo"_u,
            g ? "mexe em: Saturação"_u : "mexe em: Rouquidão"_u,
            "mexe em: Reverb, Delay"_u,
            "mexe em: Timbre (Brilho), De-esser"_u,
            "mexe em: Compressor" };
        for (size_t i = 0; i < macros.size(); ++i)
        {
            macros[i].name.setText (upperPt (names[i]), juce::dontSendNotification);
            macros[i].hint.setText (hints[i], juce::dontSendNotification);
            macros[i].targets.setText (targets[i], juce::dontSendNotification);
            macros[i].knob->slider.setTooltip (help::param (macros[i].pid, g));
        }
    }

    void resetMacros()
    {
        for (auto& m : macros)
            if (auto* prm = state.getParameter (m.pid))
            {
                prm->beginChangeGesture();
                prm->setValueNotifyingHost (prm->getDefaultValue());
                prm->endChangeGesture();
            }
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (3);
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r, 8);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (r, 8, 1);
        g.setColour (colours::text);
        g.setFont (juce::FontOptions (15.f, juce::Font::bold));
        g.drawText (upperPt ("Modo simples"), r.reduced (16, 12).removeFromTop (20), juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 12);
        auto head = r.removeFromTop (20);
        resetButton.setBounds (head.removeFromRight (150));
        r.removeFromTop (8);
        intro.setBounds (r.removeFromTop (22));

        // Cinco botões grandes lado a lado, centralizados na vertical.
        const int n = (int) macros.size();
        const int cw = r.getWidth() / n;
        const int size = juce::jlimit (110, 220, std::min (cw - 30, r.getHeight() - 138));
        auto row = r.withSizeKeepingCentre (r.getWidth(), size + 88);
        for (int i = 0; i < n; ++i)
        {
            auto c = row.removeFromLeft (cw);
            auto& m = macros[(size_t) i];
            m.name.setBounds (c.removeFromTop (26));
            m.targets.setBounds (c.removeFromBottom (18));
            m.hint.setBounds (c.removeFromBottom (20));
            m.knob->setBounds (c.withSizeKeepingCentre (size, c.getHeight()));
        }
    }

private:
    struct Macro
    {
        std::unique_ptr<Knob> knob;
        juce::Label name, hint, targets;
        const char* pid = nullptr;
    };
    juce::AudioProcessorValueTreeState& state;
    std::array<Macro, 5> macros;
    juce::Label intro;
    juce::TextButton resetButton { "Zerar macros" };
};
} // namespace milion::ui
