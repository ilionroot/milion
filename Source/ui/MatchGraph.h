#pragma once
#include "Widgets.h"
#include "../PluginProcessor.h"

namespace milion::ui
{
// Gráfico da referência: espectro da referência, da sua faixa e o EQ de correspondência resultante.
class MatchGraph : public juce::Component, private juce::Timer
{
public:
    explicit MatchGraph (MilionProcessor& p) : proc (p) { startTimerHz (10); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2);
        g.setColour (colours::panel); g.fillRoundedRectangle (r, 8);
        g.setColour (colours::panelEdge); g.drawRoundedRectangle (r, 8, 1);
        auto plot = r.reduced (44, 26).withTrimmedBottom (10);

        auto xFor = [&] (float hz) { return plot.getX() + plot.getWidth() * std::log (hz / 30.f) / std::log (18000.f / 30.f); };
        auto yFor = [&] (float db) { return plot.getCentreY() - plot.getHeight() * 0.5f * db / 18.f; };

        // Grade
        g.setFont (juce::FontOptions (10.5f));
        for (float hz : { 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f })
        {
            const float x = xFor (hz);
            g.setColour (juce::Colour (0xff2c241f)); g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            g.setColour (colours::dim);
            g.drawText (hz >= 1000 ? juce::String ((int) (hz / 1000)) + "k" : juce::String ((int) hz), (int) x - 20, (int) plot.getBottom() + 4, 40, 14, juce::Justification::centred);
        }
        for (float db : { -12.f, -6.f, 0.f, 6.f, 12.f })
        {
            const float y = yFor (db);
            g.setColour (db == 0 ? juce::Colour (0xff4a3c32) : juce::Colour (0xff2c241f)); g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
            g.setColour (colours::dim);
            g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db) + " dB", (int) plot.getX() - 44, (int) y - 7, 40, 14, juce::Justification::centredRight);
        }

        auto curve = [&] (const std::array<float, milion::dsp::kMatchBands>& v, juce::Colour c, float thick, bool dashed)
        {
            juce::Path p;
            for (int k = 0; k < milion::dsp::kMatchBands; ++k)
            {
                const float x = xFor (milion::dsp::matchBandHz (k)), y = yFor (juce::jlimit (-18.f, 18.f, v[(size_t) k]));
                if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (c);
            if (dashed)
            {
                juce::Path d; const float dash[] = { 5.f, 4.f };
                juce::PathStrokeType (thick).createDashedStroke (d, p, dash, 2);
                g.fillPath (d);
            }
            else g.strokePath (p, juce::PathStrokeType (thick, juce::PathStrokeType::curved));
        };
        if (proc.refProfile.valid) curve (proc.refProfile.bandDb, colours::amber, 2.f, false);
        if (proc.ownProfile.valid) curve (proc.ownProfile.bandDb, colours::ok.withAlpha (0.85f), 1.6f, true);

        // Resposta do EQ de correspondência (contínua).
        juce::Path eq;
        for (int i = 0; i <= 200; ++i)
        {
            const float hz = 30.f * std::pow (18000.f / 30.f, i / 200.f);
            const float y = yFor (juce::jlimit (-18.f, 18.f, proc.matchResponseDb (hz)));
            if (i == 0) eq.startNewSubPath (xFor (hz), y); else eq.lineTo (xFor (hz), y);
        }
        g.setColour (colours::ember);
        g.strokePath (eq, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved));

        // Legenda
        auto leg = r.reduced (16, 8).removeFromTop (16);
        auto item = [&] (juce::Colour c, const juce::String& t)
        {
            g.setColour (c); g.fillRoundedRectangle (leg.removeFromLeft (14).toFloat().reduced (0, 6), 2);
            leg.removeFromLeft (6);
            g.setColour (colours::text); g.setFont (juce::FontOptions (12.f));
            const int w = (int) juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (12.f)), t) + 18;
            g.drawText (t, leg.removeFromLeft (w), juce::Justification::centredLeft);
        };
        item (colours::amber, "Referência"_u);
        item (colours::ok, "Sua faixa");
        item (colours::ember, "EQ aplicado");

        if (! proc.refProfile.valid)
        {
            g.setColour (colours::dim); g.setFont (juce::FontOptions (14.f));
            g.drawFittedText ("Carregue um áudio de referência para ver a comparação."_u,
                              plot.toNearestInt().withTrimmedBottom ((int) (plot.getHeight() * 0.55f)), juce::Justification::centred, 2);
        }
    }

private:
    void timerCallback() override { repaint(); }
    MilionProcessor& proc;
};
} // namespace milion::ui
