#pragma once
#include <optional>
#include <array>
#include <set>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../Text.h"
#include "Help.h"

namespace milion::ui
{
namespace colours
{
    // Grafite e brasa: fundo quase preto, painéis um tom acima, borda fina e o laranja só como destaque.
    inline const juce::Colour bg        { 0xff0f0e0d };
    inline const juce::Colour panel     { 0xff171514 };
    inline const juce::Colour panelEdge { 0xff2a2522 };
    inline const juce::Colour hairline  { 0xff221f1d };
    inline const juce::Colour display   { 0xff0b0a09 }; // fundo dos gráficos
    inline const juce::Colour field     { 0xff0f0e0d }; // caixas de escolha
    inline const juce::Colour button    { 0xff1f1b19 };
    inline const juce::Colour text      { 0xfff2e6dc };
    inline const juce::Colour dim       { 0xffa89d94 };
    inline const juce::Colour ember     { 0xffff6a2b };
    inline const juce::Colour amber     { 0xffffb347 };
    inline const juce::Colour track     { 0xff2c2724 };
    inline const juce::Colour ok        { 0xff7bd88f };
}

// Fontes da interface. Títulos em caixa alta com letras um pouco afastadas (ver upperPt).
namespace fonts
{
    inline juce::Font title (float h = 11.5f) { return juce::Font (juce::FontOptions (h, juce::Font::bold).withKerningFactor (0.08f)); }
    inline juce::Font label (float h = 11.5f) { return juce::Font (juce::FontOptions (h)); }
    inline float width (const juce::Font& f, const juce::String& t) { return juce::GlyphArrangement::getStringWidth (f, t); }
}

// Maiúsculas que respeitam os acentos do português.
inline juce::String upperPt (const juce::String& t)
{
    auto u = t.toUpperCase();
    const juce::String lo = "áàâãéêíóôõúüç"_u, up = "ÁÀÂÃÉÊÍÓÔÕÚÜÇ"_u;
    for (int i = 0; i < lo.length(); ++i)
        u = u.replace (juce::String::charToString (lo[i]), juce::String::charToString (up[i]));
    return u;
}

class MilionLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MilionLookAndFeel()
    {
        using namespace colours;
        setColour (juce::ResizableWindow::backgroundColourId, bg);
        setColour (juce::Label::textColourId, text);
        setColour (juce::ComboBox::backgroundColourId, field);
        setColour (juce::ComboBox::outlineColourId, panelEdge);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, amber);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1b1816));
        setColour (juce::PopupMenu::highlightedBackgroundColourId, ember.withAlpha (0.8f));
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::headerTextColourId, amber);
        setColour (juce::TextButton::buttonColourId, button);
        setColour (juce::TextButton::buttonOnColourId, ember);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, juce::Colour (0xff1a0d06));
        setColour (juce::ToggleButton::textColourId, text);
        setColour (juce::ToggleButton::tickColourId, ember);
        setColour (juce::Slider::textBoxTextColourId, text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::trackColourId, ember);
        setColour (juce::Slider::backgroundColourId, track);
        setColour (juce::Slider::thumbColourId, amber);
        setColour (juce::TextEditor::backgroundColourId, track);
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::AlertWindow::backgroundColourId, panel);
        setColour (juce::AlertWindow::textColourId, text);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override
    {
        const auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3);
        const float r = std::min (b.getWidth(), b.getHeight()) * 0.5f;
        const auto c = b.getCentre();
        const float ang = a0 + pos * (a1 - a0);
        const bool enabled = s.isEnabled();
        const float arcR = r - 2.f, stroke = juce::jlimit (2.5f, 4.f, r * 0.1f);

        // Trilho e arco de valor (bipolar quando o parâmetro tem zero no meio).
        juce::Path track;
        track.addCentredArc (c.x, c.y, arcR, arcR, 0, a0, a1, true);
        g.setColour (colours::track);
        g.strokePath (track, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const double mn = s.getMinimum(), mx = s.getMaximum();
        float from = a0;
        if (mn < 0 && mx > 0) from = a0 + (float) s.valueToProportionOfLength (0.0) * (a1 - a0);
        juce::Path val;
        val.addCentredArc (c.x, c.y, arcR, arcR, 0, std::min (from, ang), std::max (from, ang), true);
        g.setColour (enabled ? colours::ember : colours::dim.withAlpha (0.6f));
        g.strokePath (val, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Corpo usinado: sombra, metal escuro em degradê e borda clara fina.
        const float br = r - stroke - 4.f;
        if (br < 4.f) return;
        g.setColour (juce::Colour (0xff070606));
        g.fillEllipse (c.x - br - 1.5f, c.y - br, (br + 1.5f) * 2, (br + 2.f) * 2);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3431), c.x, c.y - br, juce::Colour (0xff1b1817), c.x, c.y + br, false));
        g.fillEllipse (c.x - br, c.y - br, br * 2, br * 2);
        g.setColour (juce::Colour (0xff4a423d));
        g.drawEllipse (c.x - br, c.y - br, br * 2, br * 2, 1.f);
        juce::Path ptr;
        ptr.addRoundedRectangle (-1.4f, -(br - 2.5f), 2.8f, br * 0.55f, 1.4f);
        g.setColour (enabled ? juce::Colour (0xfff4ebe3) : colours::dim);
        g.fillPath (ptr, juce::AffineTransform::rotation (ang).translated (c.x, c.y));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bgColour, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        auto fill = bgColour;
        if (! on && fill == findColour (juce::TextButton::buttonColourId)) fill = colours::button;
        if (down) fill = fill.brighter (0.12f);
        else if (over) fill = fill.brighter (0.06f);
        g.setColour (fill);
        g.fillRoundedRectangle (r, 7.f);
        g.setColour (on ? fill.brighter (0.2f) : colours::panelEdge.brighter (over ? 0.25f : 0.f));
        g.drawRoundedRectangle (r, 7.f, 1.f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        const auto font = getTextButtonFont (b, b.getHeight());
        g.setFont (font);
        g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                      .withMultipliedAlpha (b.isEnabled() ? 1.f : 0.45f));
        // Uma linha só; se não couber, diminui um pouco e, no limite, corta com reticências (nunca quebra a linha).
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 0), juce::Justification::centred, 1, 0.85f);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (colours::field);
        g.fillRoundedRectangle (r, 6.f);
        g.setColour (box.hasKeyboardFocus (true) ? colours::ember.withAlpha (0.6f) : colours::panelEdge);
        g.drawRoundedRectangle (r, 6.f, 1.f);
        const float cx = (float) w - 12.f, cy = (float) h * 0.5f;
        juce::Path chev;
        chev.startNewSubPath (cx - 4.f, cy - 2.f);
        chev.lineTo (cx, cy + 2.f);
        chev.lineTo (cx + 4.f, cy - 2.f);
        g.setColour (box.isEnabled() ? colours::amber : colours::dim);
        g.strokePath (chev, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    void positionComboBoxText (juce::ComboBox& box, juce::Label& l) override
    {
        l.setBounds (4, 1, box.getWidth() - 26, box.getHeight() - 2);
        l.setFont (getComboBoxFont (box));
        l.setMinimumHorizontalScale (0.85f);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool) override
    {
        auto r = b.getLocalBounds().toFloat();
        const bool onState = b.getToggleState();
        auto box = r.removeFromLeft (r.getHeight()).reduced (3);
        g.setColour (onState ? colours::ember : colours::field);
        g.fillRoundedRectangle (box, 4);
        if (! onState) { g.setColour (colours::panelEdge.brighter (0.2f)); g.drawRoundedRectangle (box.reduced (0.5f), 4, 1); }
        if (highlighted) { g.setColour (colours::amber.withAlpha (0.5f)); g.drawRoundedRectangle (box, 4, 1); }
        if (onState)
        {
            juce::Path tick;
            tick.startNewSubPath (box.getX() + box.getWidth() * 0.22f, box.getCentreY());
            tick.lineTo (box.getX() + box.getWidth() * 0.42f, box.getBottom() - box.getHeight() * 0.25f);
            tick.lineTo (box.getRight() - box.getWidth() * 0.2f, box.getY() + box.getHeight() * 0.25f);
            g.setColour (juce::Colours::white);
            g.strokePath (tick, juce::PathStrokeType (1.8f));
        }
        g.setColour (b.isEnabled() ? colours::text : colours::dim);
        g.setFont (juce::FontOptions (12.5f));
        g.drawFittedText (b.getButtonText(), r.toNearestInt().withTrimmedLeft (4), juce::Justification::centredLeft, 1, 0.85f);
    }

    // Canto de redimensionar a janela: três riscos diagonais bem visíveis (laranja ao passar o mouse).
    void drawCornerResizer (juce::Graphics& g, int w, int h, bool over, bool dragging) override
    {
        const float s = (float) std::min (w, h);
        g.setColour (dragging ? colours::ember : over ? colours::amber : colours::dim);
        for (float k : { 0.25f, 0.5f, 0.75f })
            g.drawLine ((float) w - s * k, (float) h - 2.f, (float) w - 2.f, (float) h - s * k, 1.6f);
    }

    // Valor embaixo dos botões giratórios: sem margem lateral, para caber em blocos estreitos.
    juce::Label* createSliderTextBox (juce::Slider& s) override
    {
        auto* l = juce::LookAndFeel_V4::createSliderTextBox (s);
        l->setBorderSize ({ 1, 0, 1, 0 });
        l->setMinimumHorizontalScale (0.85f);
        return l;
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::FontOptions (12.5f); }
    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return juce::FontOptions (std::min (13.f, h * 0.52f)); }
    juce::Font getPopupMenuFont() override { return juce::FontOptions (14.f); }
};

// Botão de liga/desliga circular para o cabeçalho de cada módulo.
class PowerButton : public juce::ToggleButton
{
public:
    // LED: anel escuro com a luz laranja acesa quando o bloco está ligado.
    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.5f);
        const float d = std::min (r.getWidth(), r.getHeight());
        r = r.withSizeKeepingCentre (d, d);
        const bool on = getToggleState();
        g.setColour (colours::field);
        g.fillEllipse (r);
        g.setColour (on ? juce::Colour (0xff5a2e1a) : (highlighted ? colours::dim : colours::panelEdge.brighter (0.2f)));
        g.drawEllipse (r, 1.f);
        auto led = r.withSizeKeepingCentre (d * 0.46f, d * 0.46f);
        if (on)
        {
            g.setColour (colours::ember.withAlpha (0.35f));
            g.fillEllipse (led.expanded (2.f));
        }
        g.setColour (on ? colours::ember : colours::track.brighter (0.1f));
        g.fillEllipse (led);
    }
};

// Conteúdo do balão de ajuda.
class HelpView : public juce::Component
{
public:
    explicit HelpView (const juce::String& t)
    {
        juce::AttributedString a;
        a.append (t, juce::FontOptions (14.f), colours::text);
        a.setLineSpacing (3.f);
        layout.createLayout (a, (float) width - 28.f);
        setSize (width, (int) std::ceil (layout.getHeight()) + 28);
    }
    void paint (juce::Graphics& g) override { layout.draw (g, getLocalBounds().reduced (14).toFloat()); }
private:
    static constexpr int width = 420;
    juce::TextLayout layout;
};

// Botão com ícone de gráfico (curva com pontos) que abre a edição manual do bloco.
class GraphButton : public juce::Button
{
public:
    GraphButton() : juce::Button ("grafico")
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (down ? colours::ember.withAlpha (0.35f) : over ? colours::track.brighter (0.15f) : colours::track);
        g.fillRoundedRectangle (r, 4.f);
        const auto c = (over || down) ? colours::amber : colours::text.withAlpha (0.9f);
        auto a = r.reduced (r.getWidth() * 0.2f, r.getHeight() * 0.2f);
        // Eixos em "L" e uma curva com dois pontos arrastáveis, como nos gráficos de edição.
        g.setColour (c.withAlpha (0.45f));
        g.drawLine (a.getX(), a.getY(), a.getX(), a.getBottom(), 1.f);
        g.drawLine (a.getX(), a.getBottom(), a.getRight(), a.getBottom(), 1.f);
        const juce::Point<float> p0 (a.getX() + 1.f, a.getBottom() - 1.f),
                                 p1 (a.getX() + a.getWidth() * 0.45f, a.getY() + a.getHeight() * 0.35f),
                                 p2 (a.getRight(), a.getY() + a.getHeight() * 0.1f);
        juce::Path curve;
        curve.startNewSubPath (p0);
        curve.quadraticTo ({ a.getX() + a.getWidth() * 0.25f, p1.y }, p1);
        curve.lineTo (p2);
        g.setColour (c);
        g.strokePath (curve, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float d = 4.f;
        g.setColour ((over || down) ? colours::amber : colours::ember);
        for (auto p : { p1, p2 }) g.fillEllipse (juce::Rectangle<float> (d, d).withCentre (p));
    }
};

// Botão "i" que abre a explicação do bloco.
class InfoButton : public juce::Button
{
public:
    void setText (const juce::String& t) { text = t; }
    const juce::String& getText() const { return text; }
    explicit InfoButton (juce::String t) : juce::Button ("info"), text (std::move (t))
    {
        setTooltip ("O que é isto?"_u);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.5f);
        g.setColour ((over || down) ? colours::amber : colours::dim);
        g.drawEllipse (r, 1.3f);
        g.setFont (juce::FontOptions (r.getHeight() * 0.72f, juce::Font::bold));
        g.drawText ("i", r, juce::Justification::centred);
    }
    void clicked() override
    {
        auto* top = getTopLevelComponent();
        auto& box = juce::CallOutBox::launchAsynchronously (std::make_unique<HelpView> (text),
                                                            top->getLocalArea (this, getLocalBounds()), top);
        box.setArrowSize (10.f);
    }
private:
    juce::String text;
};

// Botão giratório com nome em cima e valor embaixo, ligado a um parâmetro.
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& s, const juce::String& pid, const juce::String& label)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 16);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider.setColour (juce::Slider::textBoxTextColourId, colours::amber);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (slider);
        name.setText (label, juce::dontSendNotification);
        name.setJustificationType (juce::Justification::centred);
        name.setFont (juce::FontOptions (11.5f));
        name.setColour (juce::Label::textColourId, colours::dim);
        name.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (name);
        att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (s, pid, slider);
        const auto tip = help::param (pid);
        if (tip.isNotEmpty()) slider.setTooltip (tip);
        else if (auto* prm = s.getParameter (pid)) slider.setTooltip (prm->getName (64));
    }
    void resized() override
    {
        auto r = getLocalBounds();
        name.setBounds (r.removeFromTop (14));
        slider.setBounds (r);
    }
    // Dica do botão (vale também para a caixa do valor embaixo dele).
    void setTip (const juce::String& t)
    {
        slider.setTooltip (t);
        for (auto* c : slider.getChildren())
            if (auto* l = dynamic_cast<juce::Label*> (c)) l->setTooltip (t);
    }
    // O botão costuma ser criado antes de entrar na janela: quando ganha o visual da janela,
    // a caixa do valor é refeita com ele (senão ficaria com a margem do visual padrão do JUCE).
    void parentHierarchyChanged() override
    {
        if (&getLookAndFeel() != lastLnf) { lastLnf = &getLookAndFeel(); slider.sendLookAndFeelChange(); }
    }
    // Valor que realmente toca quando uma macro da aba Simples age por cima do botão.
    // Aparece como um arco fino, do valor do botão até o valor efetivo.
    void setGhost (std::optional<double> v)
    {
        if (v.has_value() && std::abs (*v - slider.getValue()) < 1.0e-3 * (slider.getMaximum() - slider.getMinimum())) v.reset();
        if (v == ghost) return;
        ghost = v;
        repaint();
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        if (! ghost.has_value()) return;
        const auto rp = slider.getRotaryParameters();
        auto b = slider.getBounds().toFloat();
        b.removeFromBottom ((float) slider.getTextBoxHeight());
        b = b.reduced (4);
        const float r = std::min (b.getWidth(), b.getHeight()) * 0.5f + 1.f;
        const auto c = b.getCentre();
        auto angleOf = [&] (double v) { return rp.startAngleRadians + (float) slider.valueToProportionOfLength (v) * (rp.endAngleRadians - rp.startAngleRadians); };
        const float a = angleOf (slider.getValue()), e = angleOf (juce::jlimit (slider.getMinimum(), slider.getMaximum(), *ghost));
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, r, r, 0, std::min (a, e), std::max (a, e), true);
        g.setColour (colours::ok);
        g.strokePath (arc, juce::PathStrokeType (2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    juce::Slider slider;

private:
    std::optional<double> ghost;
    juce::LookAndFeel* lastLnf = nullptr;
    juce::Label name;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

class ParamToggle : public juce::ToggleButton
{
public:
    ParamToggle (juce::AudioProcessorValueTreeState& s, const juce::String& pid, const juce::String& label)
    {
        setButtonText (label);
        setTooltip (help::param (pid));
        att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (s, pid, *this);
    }
    // Modos de escuta ("Ouvir 's'", "Ouvir respiração") silenciam o resto da mixagem: ligados, ficam destacados.
    void setListenStyle (bool b)
    {
        listen = b;
        normalText = findColour (juce::ToggleButton::textColourId);
        onStateChange = [this]
        {
            const auto c = listen && getToggleState() ? colours::amber : normalText;
            if (findColour (juce::ToggleButton::textColourId) != c) setColour (juce::ToggleButton::textColourId, c);
        };
        onStateChange();
    }
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const bool alert = listen && getToggleState();
        juce::ToggleButton::paintButton (g, highlighted, down);
        if (alert)
        {
            g.setColour (colours::amber.withAlpha (0.8f));
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.f, 1.2f);
        }
    }
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
    bool listen = false;
    juce::Colour normalText;
};

// Aba do cabeçalho: texto com sublinhado na aba aberta (não parece um botão de ação).
class TabButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.f, 3.f);
        const bool on = getToggleState();
        if (on) { g.setColour (juce::Colour (0xff221e1b)); g.fillRoundedRectangle (r, 7.f); }
        else if (highlighted || down) { g.setColour (colours::text.withAlpha (0.05f)); g.fillRoundedRectangle (r, 7.f); }
        g.setColour (on ? juce::Colour (0xfffff6ef) : (highlighted ? colours::text.withAlpha (0.9f) : colours::dim));
        g.setFont (font (on));
        g.drawFittedText (getButtonText(), r.toNearestInt(), juce::Justification::centred, 1, 0.85f);
        if (on)
        {
            g.setColour (colours::ember);
            g.fillRoundedRectangle (r.removeFromBottom (2.f).reduced (10.f, 0.f), 1.f);
        }
    }
    static juce::Font font (bool on = true) { return juce::FontOptions (13.f, on ? juce::Font::bold : juce::Font::plain); }
    // Largura que a aba precisa para o texto caber inteiro (em negrito, como fica quando aberta).
    int idealWidth() const { return (int) std::ceil (fonts::width (font (true), getButtonText())) + 22; }
};

class ParamCombo : public juce::ComboBox
{
public:
    ParamCombo (juce::AudioProcessorValueTreeState& s, const juce::String& pid)
    {
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (s.getParameter (pid)))
        {
            choices = c->choices;
            addItemList (choices, 1);
        }
        setTooltip (help::param (pid));
        att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (s, pid, *this);
    }
    // No modo Violão/Guitarra as opções não falam de voz (ex.: "Limitador de voz" vira "Limitador").
    void setGuitarMode (bool g)
    {
        for (int i = 0; i < choices.size(); ++i)
        {
            const auto t = g ? choices[i].replace (" de voz", "") : choices[i];
            if (getItemText (i) != t) changeItemText (i + 1, t);
        }
        setText (getItemText (getSelectedItemIndex()), juce::dontSendNotification);
    }
private:
    juce::StringArray choices;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

// Medidor horizontal simples (nível ou redução de ganho).
class Meter : public juce::Component
{
public:
    Meter (juce::String l, bool reduction, float range = 24.f) : label (std::move (l)), isGr (reduction), rangeDb (range) {}
    void setValue (float db)
    {
        // Pico com queda suave.
        value = isGr ? std::max (db, value * 0.85f) : std::max (db, value - 1.5f);
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::dim);
        g.setFont (fonts::title (9.5f));
        auto lab = r.removeFromLeft (label.isEmpty() ? 0.f : label.length() > 3 ? 36.f : 26.f);
        g.drawText (label, lab, juce::Justification::centredLeft);
        r = r.withSizeKeepingCentre (r.getWidth(), std::min (r.getHeight(), 6.f));
        g.setColour (juce::Colour (0xff1f1c1a));
        g.fillRoundedRectangle (r, 3);
        float frac;
        if (isGr) frac = juce::jlimit (0.f, 1.f, value / rangeDb);
        else frac = juce::jlimit (0.f, 1.f, (value + 60.f) / 60.f);
        auto fill = isGr ? r.withLeft (r.getRight() - r.getWidth() * frac) : r.withWidth (r.getWidth() * frac);
        g.setColour (isGr ? colours::amber : (value > -3 ? juce::Colours::red : value > -12 ? colours::amber : colours::ok));
        g.fillRoundedRectangle (fill, 3);
    }
private:
    juce::String label;
    bool isGr;
    float rangeDb, value = -100;
};

// Painel de módulo: título, botão de liga/desliga, escolhas e botões giratórios em grade.
class ModulePanel : public juce::Component
{
public:
    ModulePanel (juce::AudioProcessorValueTreeState& s, juce::String t, const juce::String& powerParam = {})
        : state (s), title (std::move (t))
    {
        const auto helpText = help::module (title);
        if (helpText.isNotEmpty())
        {
            info = std::make_unique<InfoButton> (helpText);
            addAndMakeVisible (*info);
        }
        if (powerParam.isNotEmpty())
        {
            power = std::make_unique<PowerButton>();
            power->setTooltip ("Liga ou desliga este bloco."_u);
            powerAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (s, powerParam, *power);
            addAndMakeVisible (*power);
            power->onStateChange = [this] { repaint(); };
        }
    }

    ModulePanel& knob (const juce::String& pid, const juce::String& label)
    {
        knobs.push_back (std::make_unique<Knob> (state, pid, label));
        addAndMakeVisible (*knobs.back());
        byId[pid] = knobs.back().get();
        return *this;
    }
    ModulePanel& toggle (const juce::String& pid, const juce::String& label, bool fullRow = false)
    {
        smalls.push_back (std::make_unique<ParamToggle> (state, pid, label));
        smallFull.push_back (fullRow);
        addAndMakeVisible (*smalls.back());
        byId[pid] = smalls.back().get();
        return *this;
    }
    ModulePanel& combo (const juce::String& pid, bool fullRow = false)
    {
        smalls.push_back (std::make_unique<ParamCombo> (state, pid));
        smallFull.push_back (fullRow);
        addAndMakeVisible (*smalls.back());
        byId[pid] = smalls.back().get();
        return *this;
    }
    // Controle próprio no lugar de uma escolha comum (ex.: menu de microfones).
    ModulePanel& custom (const juce::String& pid, std::unique_ptr<juce::Component> c, bool fullRow = false)
    {
        smalls.push_back (std::move (c));
        smallFull.push_back (fullRow);
        addAndMakeVisible (*smalls.back());
        byId[pid] = smalls.back().get();
        return *this;
    }
    ModulePanel& meter (Meter* m) { headerMeter = m; addAndMakeVisible (*m); return *this; }
    // Ícone de gráfico no cabeçalho: abre o gráfico de edição manual do módulo.
    ModulePanel& editable (std::function<void()> onEdit)
    {
        edit = std::make_unique<GraphButton>();
        edit->setTooltip ("Abrir o gráfico: ajuste este bloco à mão, arrastando os pontos da curva."_u);
        edit->onClick = std::move (onEdit);
        addAndMakeVisible (*edit);
        return *this;
    }
    juce::Button* getEditButton() const { return edit.get(); }
    // Controle extra no cabeçalho, à direita do título (ex.: o "Solo" das vozes). Não passa a ser dono dele.
    ModulePanel& headerExtra (juce::Component& c, int width)
    {
        extra = &c; extraW = width;
        addAndMakeVisible (c);
        return *this;
    }

    // Muda o título (e a explicação do ⓘ, que é procurada pelo título).
    const juce::String& getModuleTitle() const { return title; }
    void setTitle (const juce::String& t)
    {
        if (t == title) return;
        title = t;
        if (info) info->setText (help::module (t, guitar));
        resized();
        repaint();
    }
    // Modo Violão/Guitarra: a explicação do ⓘ e as dicas dos controles falam do instrumento, não da voz.
    void setGuitarMode (bool g)
    {
        guitar = g;
        if (info) info->setText (help::module (title, guitar));
        for (auto& [pid, comp] : byId)
        {
            if (auto* pc = dynamic_cast<ParamCombo*> (comp)) pc->setGuitarMode (guitar);
            const auto tip = help::param (pid, guitar);
            if (tip.isEmpty()) continue;
            if (auto* k = dynamic_cast<Knob*> (comp)) k->setTip (tip);
            else if (auto* tc = dynamic_cast<juce::SettableTooltipClient*> (comp)) tc->setTooltip (tip);
        }
    }
    bool isGuitarMode() const { return guitar; }
    // Texto atual do ⓘ (para os testes).
    juce::String getHelpText() const { return info ? info->getText() : juce::String(); }
    // Dica atual de um controle (para os testes).
    juce::String getControlTooltip (const juce::String& pid) const
    {
        auto it = byId.find (pid);
        if (it == byId.end()) return {};
        if (auto* k = dynamic_cast<Knob*> (it->second)) return k->slider.getTooltip();
        if (auto* tc = dynamic_cast<juce::TooltipClient*> (it->second)) return tc->getTooltip();
        return {};
    }
    // Apaga um controle que, no momento, não tem efeito (por exemplo, o limiar do gate com o gate desligado).
    void setControlEnabled (const juce::String& pid, bool enabled)
    {
        if (auto it = byId.find (pid); it != byId.end() && it->second->isEnabled() != enabled)
        {
            it->second->setEnabled (enabled);
            it->second->setAlpha (enabled ? 1.f : 0.35f);
        }
    }
    // Destaca um alternador de escuta quando ligado.
    void setListenToggle (const juce::String& pid)
    {
        if (auto it = byId.find (pid); it != byId.end())
            if (auto* t = dynamic_cast<ParamToggle*> (it->second)) t->setListenStyle (true);
    }
    // Mostra no botão o valor efetivo (macros). Vazio = sem macro agindo.
    void setGhost (const juce::String& pid, std::optional<double> v)
    {
        if (auto it = byId.find (pid); it != byId.end())
            if (auto* k = dynamic_cast<Knob*> (it->second)) k->setGhost (v);
    }
    // Bolinha colorida antes do título (bandas do EQ visual: mesma cor do ponto no gráfico).
    void setAccent (juce::Colour c) { accent = c; repaint(); }
    bool isPoweredOff() const { return power != nullptr && ! power->getToggleState(); }

    // Bloco desligado: os controles ficam acinzentados (continuam editáveis).
    void paintOverChildren (juce::Graphics& g) override
    {
        if (! isPoweredOff() || collapsed) return;
        auto r = getLocalBounds().toFloat().reduced (4);
        r.removeFromTop (28);
        g.setColour (colours::panel.withAlpha (0.6f));
        g.fillRoundedRectangle (r, 6);
    }

    // Largura mínima de cada botão giratório (padrão 56): blocos estreitos usam menos para caber 4 por linha.
    void setKnobMinWidth (int w) { knobMinW = std::max (30, w); resized(); }
    // Esconde/mostra um controle; o painel se reorganiza.
    void setControlVisible (const juce::String& pid, bool visible)
    {
        if (byId.count (pid) == 0) return;
        wanted[pid] = visible;
        applyVisibility();
    }
    // Controles secundários: ficam só na edição manual (ícone de gráfico); no painel aparecem os principais.
    void setSecondary (std::initializer_list<const char*> pids)
    {
        for (auto* pid : pids) secondary.insert (juce::String (pid));
        applyVisibility();
    }
    // Recolhido: só o cabeçalho. Um clique no título abre ou fecha (quando o bloco permite).
    void setCollapsed (bool c)
    {
        if (c == collapsed) return;
        collapsed = c;
        applyVisibility();
        if (onCollapseChanged) onCollapseChanged();
    }
    bool isCollapsed() const { return collapsed; }
    void setCollapsible (bool b) { collapsible = b; setMouseCursor (b ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }
    std::function<void()> onCollapseChanged;
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (collapsible && e.y < 30 && ! e.mouseWasDraggedSinceMouseDown()) { userToggled = true; setCollapsed (! collapsed); }
    }
    bool wasToggledByUser() const { return userToggled; }

    // Altura que o painel precisa para mostrar o que está visível nesta largura.
    int preferredHeight (int width) const
    {
        if (collapsed) return 36;
        int h = 8 + 18 + 4 + 8;
        int nSmall = 0; bool pending = false;
        for (size_t i = 0; i < smalls.size(); ++i)
        {
            if (! smalls[i]->isVisible()) continue;
            if (smallFull[i]) { if (pending) { ++nSmall; pending = false; } ++nSmall; }
            else if (pending) { ++nSmall; pending = false; }
            else pending = true;
        }
        if (pending) ++nSmall;
        if (nSmall > 0) h += nSmall * 24 + 4;
        int n = 0;
        for (auto& k : knobs) if (k->isVisible()) ++n;
        if (n > 0)
        {
            const int perRow = juce::jlimit (1, maxPerRow, std::min (n, (width - 20) / knobMinW));
            h += ((n + perRow - 1) / perRow) * 84;
        }
        return h;
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (3);
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r, 10);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (r.reduced (0.5f), 10, 1);
        // Brilho fino na borda de cima (o painel parece uma peça, não um retângulo chapado).
        g.setColour (juce::Colours::white.withAlpha (0.035f));
        g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 10, r.getRight() - 10);
        auto tr = titleArea().toFloat();
        if (! accent.isTransparent())
        {
            g.setColour (accent);
            g.fillEllipse (tr.removeFromLeft (10).withSizeKeepingCentre (9, 9));
            tr.removeFromLeft (6);
        }
        g.setColour (colours::text);
        g.setFont (fonts::title (titleSize));
        g.drawFittedText (shownTitle(), tr.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
    }
    // Título como aparece (caixa alta) e se ele cabe inteiro no espaço (para os testes).
    juce::String shownTitle() const
    {
        return upperPt (title) + (collapsible ? (collapsed ? juce::String ("  ▸"_u) : juce::String ("  ▾"_u)) : juce::String());
    }
    bool titleFits() const
    {
        auto tr = titleArea();
        if (! accent.isTransparent()) tr.removeFromLeft (16);
        return fonts::width (fonts::title (titleSize), shownTitle()) <= (float) tr.getWidth() + 0.5f;
    }
    // Título maior (telas do Estúdio).
    void setTitleSize (float h) { titleSize = h; repaint(); }
    // Quantos botões giratórios cabem por linha (padrão 4; as telas do Estúdio usam mais).
    void setMaxKnobsPerRow (int n) { maxPerRow = std::max (1, n); resized(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 8);
        auto head = r.removeFromTop (18);
        if (power) power->setBounds (head.removeFromLeft (18));
        if (info) { info->setBounds (head.removeFromRight (18)); head.removeFromRight (8); }
        if (edit) { edit->setBounds (head.removeFromRight (28).withSizeKeepingCentre (28, 20)); head.removeFromRight (6); }
        if (extra) { extra->setBounds (head.removeFromRight (extraW).withSizeKeepingCentre (extraW, 18)); head.removeFromRight (6); }
        if (headerMeter)
        {
            // O medidor fica à direita do título, sem passar por cima dele (títulos longos ficam com um medidor menor).
            const float titleW = fonts::width (fonts::title (titleSize), shownTitle());
            const int free = head.getWidth() - (power ? 22 : 0) - (accent.isTransparent() ? 0 : 16) - (int) std::ceil (titleW) - 10;
            const int mw = std::min (head.getWidth() / 2, free);
            headerMeter->setVisible (mw >= 24);
            if (mw >= 24) headerMeter->setBounds (head.removeFromRight (mw).reduced (0, 3));
        }
        r.removeFromTop (4);

        // Escolhas e alternadores: duas colunas, ou linha inteira quando pedido.
        const int rowH = 22;
        std::vector<size_t> vis;
        for (size_t i = 0; i < smalls.size(); ++i) if (smalls[i]->isVisible()) vis.push_back (i);
        for (size_t v = 0; v < vis.size();)
        {
            const size_t i = vis[v];
            auto row = r.removeFromTop (rowH);
            r.removeFromTop (2);
            if (smallFull[i]) { smalls[i]->setBounds (row.reduced (2, 1)); ++v; continue; }
            const int half = row.getWidth() / 2;
            smalls[i]->setBounds (row.removeFromLeft (half).reduced (2, 1));
            if (v + 1 < vis.size() && ! smallFull[vis[v + 1]]) { smalls[vis[v + 1]]->setBounds (row.reduced (2, 1)); v += 2; }
            else ++v;
        }
        if (! vis.empty()) r.removeFromTop (4);

        // Botões giratórios visíveis: até 4 por linha.
        std::vector<Knob*> shown;
        for (auto& k : knobs) if (k->isVisible()) shown.push_back (k.get());
        const int n = (int) shown.size();
        if (n == 0) return;
        const int perRow = juce::jlimit (1, maxPerRow, std::min (n, r.getWidth() / knobMinW));
        const int rows = (n + perRow - 1) / perRow;
        const int kh = std::min (100, r.getHeight() / rows), kw = r.getWidth() / perRow;
        for (int i = 0; i < n; ++i)
            shown[(size_t) i]->setBounds (r.getX() + (i % perRow) * kw, r.getY() + (i / perRow) * kh, kw, kh);
    }

private:
    void applyVisibility()
    {
        bool changed = false;
        for (auto& [pid, comp] : byId)
        {
            const auto w = wanted.find (pid);
            const bool v = ! collapsed && (w == wanted.end() || w->second) && secondary.count (pid) == 0;
            if (comp->isVisible() != v) { comp->setVisible (v); changed = true; }
        }
        if (headerMeter) headerMeter->setAlpha (collapsed ? 0.f : 1.f);
        if (changed) resized();
        repaint();
    }

    juce::AudioProcessorValueTreeState& state;
    juce::String title;
    std::map<juce::String, bool> wanted;
    std::set<juce::String> secondary;
    bool collapsed = false, collapsible = false, userToggled = false, guitar = false;
    std::unique_ptr<PowerButton> power;
    std::unique_ptr<InfoButton> info;
    std::unique_ptr<GraphButton> edit;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAtt;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<juce::Component>> smalls;
    std::vector<bool> smallFull;
    std::map<juce::String, juce::Component*> byId;
    Meter* headerMeter = nullptr;
    juce::Component::SafePointer<juce::Component> extra;
    int extraW = 0, knobMinW = 56, maxPerRow = 4;
    float titleSize = 11.5f;
    // Espaço do título: entre o LED e os botões do cabeçalho (ⓘ, gráfico, extra e medidor).
    juce::Rectangle<int> titleArea() const
    {
        auto head = getLocalBounds().reduced (10, 8).removeFromTop (18);
        int left = head.getX() + (power ? 26 : 2), right = head.getRight();
        for (juce::Component* c : { (juce::Component*) info.get(), (juce::Component*) edit.get(), extra.getComponent(), (juce::Component*) headerMeter })
            if (c != nullptr && c->isVisible() && c->getParentComponent() == this && c->getY() < head.getBottom() && c->getWidth() > 0)
                right = std::min (right, c->getX() - 6);
        return { left, head.getY(), std::max (0, right - left), head.getHeight() };
    }
    juce::Colour accent { juce::Colours::transparentBlack };
};
} // namespace milion::ui
