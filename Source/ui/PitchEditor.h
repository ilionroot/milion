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
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    // Ações dos botões laterais.
    void setRecording (bool shouldRecord);
    // Põe um áudio inteiro (ex.: a voz separada) como a gravação da melodia, começando no tempo 0,
    // e troca todas as notas pelas detectadas nele (dá para desfazer).
    void loadVoice (const float* mono, int numSamples, double sampleRate);
    bool isRecording() const { return proc.capture.armed.load(); }
    void clearAll();
    void snapToScale();
    void resetTargets();
    // Ajustes por nota (selecionadas ou todas): deriva 0..1, vibrato 0..2, volume dB, formante semitons.
    enum class NoteField { Drift = 0, Vibrato, Gain, Formant };
    void setFieldForSelection (NoteField f, float v);
    float selectionField (NoteField f) const;
    static float& field (dsp::PitchNote& n, NoteField f);
    void setFlattenForSelection (float v) { setFieldForSelection (NoteField::Drift, v); }
    float selectionFlatten() const { return selectionField (NoteField::Drift); }
    int numSelected() const { return (int) selected.size(); }

    // Desfazer/Refazer das edições de notas (Cmd+Z / Cmd+Shift+Z ou botões).
    bool undo();
    bool redo();
    bool canUndo() const { return history.canUndo(); }
    bool canRedo() const { return history.canRedo(); }

    // Macro "Corrigir centro": aproxima o centro das notas (selecionadas ou todas) da nota
    // da escala mais próxima, na porcentagem pedida (0 = como cantou, 1 = no centro).
    void correctCenter (float amount);

    // Forçar nota: cria uma nota onde o detector não gerou nenhuma (duplo clique no vazio).
    // Devolve o índice da nota nova, ou -1 se não couber ali.
    int addForcedNote (double time, float midi);

    std::function<void()> onHistoryChanged;

    std::function<void()> onSelectionChanged;

    // Divide a gravação em notas (estática para poder testar fora da interface).
    static std::vector<dsp::PitchNote> segment (const std::vector<dsp::CaptureFrame>& frames);

    // Nota forçada no tempo `t` e altura `midi` (estática para os testes): ocupa o trecho com voz em
    // volta do clique, sem invadir as notas vizinhas. Vazio se já houver nota ali ou não couber.
    static std::optional<dsp::PitchNote> makeForcedNote (const std::vector<dsp::PitchNote>& notes,
                                                         const std::vector<dsp::CaptureFrame>& trace,
                                                         double t, float midi);

    // Arrasta a borda (esquerda ou direita) da nota `i` até o tempo `t`, sem passar das vizinhas.
    static void resizeNote (std::vector<dsp::PitchNote>& notes, int i, bool leftEdge, double t);

    // Nome da nota para o piano-roll: "Sol4"; nas teclas pretas mostra os dois nomes, "Fá#4 / Sol♭4"
    // (com `withFlat` falso, só "Fá#4"). Aceita alturas fracionárias (arredonda para o semitom).
    static juce::String noteLabel (float midi, bool withFlat = true);
    // Diferença em cents para o semitom mais próximo ("+12c", "-30c"); vazio se for menos de 1 cent.
    static juce::String centsLabel (float midi);

    // Lógica da macro (estática para os testes). `selection` vazia = todas as notas.
    static void applyCenterCorrection (std::vector<dsp::PitchNote>& notes, const std::vector<int>& selection,
                                       float amount, int key, int scaleMask);

private:
    void timerCallback() override;
    void loadAutoFrames();                       // detecção do afinador sobre o áudio gravado
    void refreshAutoTargets (bool settingsChanged = false); // refaz a altura mostrada nas notas que seguem a automática
    void followAuto (dsp::PitchNote& n) const;   // volta a nota para a automática
    float autoTargetFor (const dsp::PitchNote& n, const std::vector<float>& targets) const;
    void rebuildTrace();
    juce::Rectangle<float> noteRect (const dsp::PitchNote& n) const;
    float yForMidi (float m) const;
    float midiForY (float y) const;
    float xForTime (double t) const;
    double timeForX (float x) const;
    int noteAt (juce::Point<float> pt) const;
    int edgeAt (juce::Point<float> pt, bool& leftEdge) const; // nota cuja borda está sob o mouse
    std::vector<dsp::PitchNote> notesCopy() const;
    int keyIndex() const;
    int scaleMask() const;
    void pushUndo (int tag = 0);  // guarda o estado atual das notas antes de uma edição
    void historyChanged();

    enum UndoTag { tagNone = 0, tagFlatten, tagCenter, tagVibrato, tagGain, tagFormant };

    MilionProcessor& proc;
    std::vector<dsp::CaptureFrame> trace;      // melodia captada, ordenada no tempo
    std::vector<dsp::CaptureFrame> autoFrames; // o que a automática ouve na gravação
    std::array<float, 3> autoSignature {};     // tom, escala e vibrato usados nas notas automáticas
    std::vector<std::pair<double, float>> live; // histórico ao vivo (tempo, midi detectado)
    std::vector<int> selected;
    int lastCaptureSize = 0;

    double viewStart = 0, pxPerSec = 120;
    float midiTop = 76, semitonePx = 12;
    const int keyW = 64, rulerH = 20;

    // Arraste
    bool dragging = false;
    float dragStartMidi = 0;
    float hoverMidi = -1;     // linha do piano-roll sob o mouse (-1 = fora)
    juce::Point<float> mousePos { -1000.f, -1000.f };
    std::vector<float> dragOrigTargets;
    std::vector<dsp::PitchNote> dragBefore; // estado antes do arraste (vai para o histórico no 1º movimento)
    bool dragPushed = false;
    int resizeIndex = -1;  // nota com a borda sendo arrastada
    bool resizeLeft = false;
    bool wasPlaying = false;
    dsp::NoteHistory history;
    bool followPlayhead = true;
    // Prévia interna
    double lastPreviewTime = -1, resumeTime = -1;
    int previewStallTicks = 0;
    bool previewBlocked = false;
};
} // namespace milion::ui
