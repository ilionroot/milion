#pragma once
#include <optional>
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
    inline const juce::Colour bg        { 0xff14110f };
    inline const juce::Colour panel     { 0xff201a16 };
    inline const juce::Colour panelEdge { 0xff352a22 };
    inline const juce::Colour text      { 0xfff2e6dc };
    inline const juce::Colour dim       { 0xff9c8b7e };
    inline const juce::Colour ember     { 0xffff6a2b };
    inline const juce::Colour amber     { 0xffffb347 };
    inline const juce::Colour track     { 0xff3a2f28 };
    inline const juce::Colour ok        { 0xff7bd88f };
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
        setColour (juce::ComboBox::backgroundColourId, track);
        setColour (juce::ComboBox::outlineColourId, panelEdge);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, amber);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff221b17));
        setColour (juce::PopupMenu::highlightedBackgroundColourId, ember.withAlpha (0.8f));
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::headerTextColourId, amber);
        setColour (juce::TextButton::buttonColourId, track);
        setColour (juce::TextButton::buttonOnColourId, ember);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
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
        const auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4);
        const float r = std::min (b.getWidth(), b.getHeight()) * 0.5f;
        const auto c = b.getCentre();
        const float ang = a0 + pos * (a1 - a0);
        const bool enabled = s.isEnabled();

        juce::Path track;
        track.addCentredArc (c.x, c.y, r - 3, r - 3, 0, a0, a1, true);
        g.setColour (colours::track);
        g.strokePath (track, juce::PathStrokeType (4.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Arco de valor (bipolar quando o parâmetro tem zero no meio).
        const double mn = s.getMinimum(), mx = s.getMaximum();
        float from = a0;
        if (mn < 0 && mx > 0) from = a0 + (float) s.valueToProportionOfLength (0.0) * (a1 - a0);
        juce::Path val;
        val.addCentredArc (c.x, c.y, r - 3, r - 3, 0, std::min (from, ang), std::max (from, ang), true);
        juce::ColourGradient grad (colours::ember, c.x - r, c.y + r, colours::amber, c.x + r, c.y - r, false);
        g.setGradientFill (grad);
        if (! enabled) g.setColour (colours::dim);
        g.strokePath (val, juce::PathStrokeType (4.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        g.setColour (juce::Colour (0xff2b231e));
        g.fillEllipse (c.x - r + 8, c.y - r + 8, (r - 8) * 2, (r - 8) * 2);
        juce::Path ptr;
        ptr.addRoundedRectangle (-1.5f, -(r - 9), 3.f, (r - 9) * 0.55f, 1.5f);
        g.setColour (enabled ? colours::text : colours::dim);
        g.fillPath (ptr, juce::AffineTransform::rotation (ang).translated (c.x, c.y));
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool) override
    {
        auto r = b.getLocalBounds().toFloat();
        const bool onState = b.getToggleState();
        auto box = r.removeFromLeft (r.getHeight()).reduced (3);
        g.setColour (onState ? colours::ember : colours::track);
        g.fillRoundedRectangle (box, 4);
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
        g.drawFittedText (b.getButtonText(), r.toNearestInt().withTrimmedLeft (4), juce::Justification::centredLeft, 1);
    }

    // Canto de redimensionar a janela: três riscos diagonais bem visíveis (laranja ao passar o mouse).
    void drawCornerResizer (juce::Graphics& g, int w, int h, bool over, bool dragging) override
    {
        const float s = (float) std::min (w, h);
        g.setColour (dragging ? colours::ember : over ? colours::amber : colours::dim);
        for (float k : { 0.25f, 0.5f, 0.75f })
            g.drawLine ((float) w - s * k, (float) h - 2.f, (float) w - 2.f, (float) h - s * k, 1.6f);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::FontOptions (12.5f); }
    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return juce::FontOptions (std::min (14.f, h * 0.55f)); }
    juce::Font getPopupMenuFont() override { return juce::FontOptions (14.f); }
};

// Botão de liga/desliga circular para o cabeçalho de cada módulo.
class PowerButton : public juce::ToggleButton
{
public:
    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        auto r = getLocalBounds().toFloat().reduced (2);
        const bool on = getToggleState();
        g.setColour (on ? colours::ember : colours::track);
        g.fillEllipse (r);
        if (highlighted) { g.setColour (colours::amber); g.drawEllipse (r, 1); }
        auto c = r.getCentre(); const float rad = r.getWidth() * 0.28f;
        juce::Path p;
        p.addCentredArc (c.x, c.y, rad, rad, 0, 0.7f, juce::MathConstants<float>::twoPi - 0.7f, true);
        g.setColour (on ? juce::Colours::white : colours::dim);
        g.strokePath (p, juce::PathStrokeType (1.6f));
        g.drawLine (c.x, c.y - rad - 1, c.x, c.y - 1, 1.6f);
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
        auto r = getLocalBounds().toFloat();
        const bool on = getToggleState();
        if (highlighted || down) { g.setColour (colours::text.withAlpha (0.06f)); g.fillRoundedRectangle (r.reduced (1), 4); }
        g.setColour (on ? colours::text : (highlighted ? colours::text.withAlpha (0.85f) : colours::dim));
        g.setFont (juce::FontOptions (14.f, on ? juce::Font::bold : juce::Font::plain));
        g.drawText (getButtonText(), r, juce::Justification::centred);
        if (on)
        {
            g.setColour (colours::ember);
            g.fillRoundedRectangle (r.removeFromBottom (3).reduced (8, 0), 1.5f);
        }
    }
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
        g.setFont (juce::FontOptions (10.5f));
        auto lab = r.removeFromLeft (label.isEmpty() ? 0.f : label.length() > 3 ? 36.f : 26.f);
        g.drawText (label, lab, juce::Justification::centredLeft);
        g.setColour (colours::track);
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
            if (auto* k = dynamic_cast<Knob*> (comp)) k->slider.setTooltip (tip);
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
            const int perRow = juce::jlimit (1, 4, std::min (n, (width - 20) / knobMinW));
            h += ((n + perRow - 1) / perRow) * 84;
        }
        return h;
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (3);
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r, 8);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (r, 8, 1);
        g.setColour (colours::text);
        g.setFont (juce::FontOptions (13.5f, juce::Font::bold));
        auto tr = r.reduced (12, 6).removeFromTop (16).withTrimmedLeft (power ? 22.f : 0.f);
        if (! accent.isTransparent())
        {
            g.setColour (accent);
            g.fillEllipse (tr.removeFromLeft (10).withSizeKeepingCentre (9, 9));
            tr.removeFromLeft (6);
            g.setColour (colours::text);
        }
        g.drawText (upperPt (title) + (collapsible ? (collapsed ? juce::String ("  ▸"_u) : juce::String ("  ▾"_u)) : juce::String()),
                    tr, juce::Justification::centredLeft);
    }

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
            const float titleW = juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (13.5f, juce::Font::bold)), upperPt (title));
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
        const int perRow = juce::jlimit (1, 4, std::min (n, r.getWidth() / knobMinW));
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
    int extraW = 0, knobMinW = 56;
    juce::Colour accent { juce::Colours::transparentBlack };
};
} // namespace milion::ui
