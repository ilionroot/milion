#pragma once
#include "Widgets.h"
#include "../PluginProcessor.h"

namespace milion::ui
{
// Piano-roll de afinação: mostra a melodia captada, as notas e permite editá-las.
class PitchEditor : public juce::Component, private juce::Timer
{
public:
    explicit PitchEditor (MilionProcessor& p);
    ~PitchEditor() override { stopTimer(); }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    // Ações dos botões laterais.
    void setRecording (bool shouldRecord);
    bool isRecording() const { return proc.capture.armed.load(); }
    void clearAll();
    void snapToScale();
    void resetTargets();
    void setFlattenForSelection (float v);
    float selectionFlatten() const;
    int numSelected() const { return (int) selected.size(); }

    std::function<void()> onSelectionChanged;

    // Divide a gravação em notas (estática para poder testar fora da interface).
    static std::vector<dsp::PitchNote> segment (const std::vector<dsp::CaptureFrame>& frames);

private:
    void timerCallback() override;
    void rebuildTrace();
    juce::Rectangle<float> noteRect (const dsp::PitchNote& n) const;
    float yForMidi (float m) const;
    float midiForY (float y) const;
    float xForTime (double t) const;
    double timeForX (float x) const;
    int noteAt (juce::Point<float> pt) const;
    std::vector<dsp::PitchNote> notesCopy() const;
    int keyIndex() const;
    int scaleMask() const;

    MilionProcessor& proc;
    std::vector<dsp::CaptureFrame> trace;      // melodia captada, ordenada no tempo
    std::vector<std::pair<double, float>> live; // histórico ao vivo (tempo, midi detectado)
    std::vector<int> selected;
    int lastCaptureSize = 0;

    double viewStart = 0, pxPerSec = 120;
    float midiTop = 76, semitonePx = 12;
    const int keyW = 44, rulerH = 20;

    // Arraste
    bool dragging = false;
    float dragStartMidi = 0;
    std::vector<float> dragOrigTargets;
    bool followPlayhead = true;
    // Prévia interna
    double lastPreviewTime = -1, resumeTime = -1;
    int previewStallTicks = 0;
    bool previewBlocked = false;
};
} // namespace milion::ui
