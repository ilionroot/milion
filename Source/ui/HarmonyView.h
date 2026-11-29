#pragma once
#include "Widgets.h"
#include "../PluginProcessor.h"

namespace milion::ui
{
// Quadro das harmonias: as últimas ~10 s da voz principal e das vozes extras, nota por nota.
class HarmonyView : public juce::Component
{
public:
    explicit HarmonyView (MilionProcessor& p) : proc (p) { for (auto& f : frames) f.fill (-1.f); }

    // Chamado pelo timer do editor (24 vezes por segundo).
    void poll()
    {
        const float det = proc.pitchDetectedMidi();
        auto& f = frames[(size_t) head];
        f[0] = det > 0 ? det + proc.pitchShiftSemis() : -1.f;
        for (int k = 0; k < 3; ++k) f[(size_t) k + 1] = f[0] > 0 ? proc.harmonyMidi (k) : -1.f;
        head = (head + 1) % kFrames;
        // Centro da janela de notas acompanha a voz (devagar, para o quadro não pular).
        if (f[0] > 0) centre += (f[0] + 2.f - centre) * 0.03f;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (3);
        g.setColour (colours::panel); g.fillRoundedRectangle (r, 8);
        g.setColour (colours::panelEdge); g.drawRoundedRectangle (r, 8, 1);
        auto plot = r.reduced (12, 10);
        auto legend = plot.removeFromTop (18);
        plot.removeFromLeft (40);

        const int lo = (int) std::floor (centre - kSpan / 2), hi = lo + kSpan;
        const float rowH = plot.getHeight() / (float) kSpan;
        auto yFor = [&] (float m) { return plot.getBottom() - (m - (float) lo) * rowH - rowH * 0.5f; };

        // Linhas das notas: as da escala ficam mais claras.
        const int key = (int) std::lround (proc.apvts.getRawParameterValue (milion::id::pitchKey)->load());
        const int sc = (int) std::lround (proc.apvts.getRawParameterValue (milion::id::pitchScale)->load());
        const int mask = milion::dsp::harmonyMask (milion::scales()[(size_t) juce::jlimit (0, (int) milion::scales().size() - 1, sc)].mask);
        const auto names = milion::noteNames();
        g.setFont (juce::FontOptions (10.5f));
        for (int m = lo; m < hi; ++m)
        {
            const int pc = ((m - key) % 12 + 12) % 12;
            const bool inScale = ((mask >> pc) & 1) != 0;
            const float y = yFor ((float) m);
            if (inScale)
            {
                g.setColour (pc == 0 ? juce::Colour (0xff3a2e26) : juce::Colour (0xff28211c));
                g.fillRect (plot.getX(), y - rowH * 0.5f, plot.getWidth(), rowH - 1.f);
                g.setColour (pc == 0 ? colours::text : colours::dim);
                g.drawText (names[((m % 12) + 12) % 12] + juce::String (m / 12 - 1), (int) plot.getX() - 42, (int) (y - 7), 38, 14,
                            juce::Justification::centredRight);
            }
        }

        // Linhas das vozes (da mais antiga à mais nova, da esquerda para a direita).
        const juce::Colour cols[] = { colours::text, colours::ember, colours::amber, colours::ok };
        const juce::String labels[] = { "Sua voz", "2ª voz"_u, "3ª voz"_u, "4ª voz"_u };
        for (int v = 3; v >= 0; --v)
        {
            juce::Path p;
            bool open = false;
            for (int i = 0; i < kFrames; ++i)
            {
                const float m = frames[(size_t) ((head + i) % kFrames)][(size_t) v];
                const float x = plot.getX() + plot.getWidth() * (float) i / (float) (kFrames - 1);
                if (m > 0 && m >= (float) lo - 1 && m <= (float) hi + 1)
                {
                    if (! open) p.startNewSubPath (x, yFor (m)); else p.lineTo (x, yFor (m));
                    open = true;
                }
                else open = false;
            }
            g.setColour (cols[v].withAlpha (v == 0 ? 0.95f : 0.85f));
            g.strokePath (p, juce::PathStrokeType (v == 0 ? 2.4f : 3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Legenda
        auto lg = legend.withTrimmedLeft (40);
        g.setFont (juce::FontOptions (11.5f));
        for (int v = 0; v < 4; ++v)
        {
            auto cell = lg.removeFromLeft (90);
            g.setColour (cols[v]); g.fillRoundedRectangle (cell.removeFromLeft (14).reduced (0, 6), 2);
            cell.removeFromLeft (6);
            g.setColour (colours::dim); g.drawText (labels[v], cell, juce::Justification::centredLeft);
        }
    }

private:
    static constexpr int kFrames = 240, kSpan = 30;
    MilionProcessor& proc;
    std::array<std::array<float, 4>, kFrames> frames {};
    int head = 0;
    float centre = 60.f;
};
} // namespace milion::ui
