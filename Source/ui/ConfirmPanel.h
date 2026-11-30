#pragma once
#include "Widgets.h"

namespace milion::ui
{
// Pergunta dentro da janela do plugin (sem abrir outra janela): escurece a tela e mostra uma
// caixa com o texto e até três botões. onChoice recebe o id do botão clicado.
class ConfirmPanel : public juce::Component
{
public:
    ConfirmPanel (juce::String titleText, juce::String messageText) : title (std::move (titleText)), message (std::move (messageText))
    {
        setInterceptsMouseClicks (true, true);
        setWantsKeyboardFocus (true);
    }

    void addButton (const juce::String& text, int id, bool isDefault = false)
    {
        auto b = std::make_unique<juce::TextButton> (text);
        b->onClick = [this, id] { if (onChoice) onChoice (id); };
        if (isDefault) { b->setColour (juce::TextButton::buttonColourId, colours::ember); defaultId = id; }
        addAndMakeVisible (*b);
        buttons.push_back ({ std::move (b), id });
    }

    std::function<void (int)> onChoice;
    int cancelId = 0;

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.55f));
        const auto box = boxBounds().toFloat();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (box, 8.f);
        g.setColour (colours::amber.withAlpha (0.8f));
        g.drawRoundedRectangle (box, 8.f, 1.2f);
        auto r = box.reduced (20.f, 16.f);
        g.setColour (colours::text);
        g.setFont (juce::FontOptions (16.f, juce::Font::bold));
        g.drawText (title, r.removeFromTop (24.f), juce::Justification::centredLeft);
        r.removeFromTop (6.f);
        g.setColour (colours::dim);
        g.setFont (juce::FontOptions (13.5f));
        g.drawFittedText (message, r.removeFromTop (56.f).toNearestInt(), juce::Justification::topLeft, 3);
    }

    void resized() override
    {
        auto r = boxBounds().reduced (20, 16).removeFromBottom (30);
        const int w = buttons.empty() ? 0 : (r.getWidth() - 8 * ((int) buttons.size() - 1)) / (int) buttons.size();
        for (auto& [b, id] : buttons) { b->setBounds (r.removeFromLeft (w)); r.removeFromLeft (8); }
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey && onChoice) { onChoice (cancelId); return true; }
        if (k == juce::KeyPress::returnKey && onChoice && defaultId >= 0) { onChoice (defaultId); return true; }
        return false;
    }

private:
    juce::Rectangle<int> boxBounds() const { return getLocalBounds().withSizeKeepingCentre (std::min (460, getWidth() - 20), 160); }

    juce::String title, message;
    std::vector<std::pair<std::unique_ptr<juce::TextButton>, int>> buttons;
    int defaultId = -1;
};
} // namespace milion::ui
