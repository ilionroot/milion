#pragma once
#include "PluginProcessor.h"
#include "ui/Widgets.h"
#include "ui/ConfirmPanel.h"
#include "ui/PitchEditor.h"
#include "ui/MatchGraph.h"
#include "ui/ModuleGraphs.h"
#include "ui/EqGraph.h"
#include "ui/HarmonyView.h"
#include "ui/HarmonySections.h"
#include "ui/OneKnobPage.h"
#include "ui/Protection.h"
#include "ui/WindowSize.h"
#include "ui/Studio.h"
#include "ui/SeparatePage.h"

class MilionEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MilionEditor (MilionProcessor&);
    ~MilionEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void showPresetMenu();
    void stepPreset (int delta);
    void savePreset (std::function<void()> afterSave = {});
    void setSource (int s);
    void applyModeUi (int mode); // adapta a tela ao modo Voz (0) / Violão (1) / Voz e violão (2)
    void updateDependentControls(); // apaga controles sem efeito no momento
public:
    // Abre a edição manual (gráfico) de um módulo da página Mix. Público para os testes.
    enum class Manual { Input, Cleanup, Compressor, Gate, DeEsser, Delay, Reverb, Modulation, Amp, Texture, PunchDoubler, Output, Rider };
    void openManual (Manual which);
    milion::ui::ManualEditor& getManualEditor() { return manual; }
    juce::TextButton& getKeyButton() { return keyButton; }
    void timerCallbackForTests() { timerCallback(); }
    juce::PopupMenu keyMenu() const; // tons prováveis da última análise
    static constexpr int resetKeyItem = 1000;
    // Trocar de preset com ajustes não salvos pergunta antes (Salvar / Descartar / Cancelar).
    void requestPresetChange (std::function<void()> change);
    bool isAskingAboutUnsavedPreset() const { return presetConfirm != nullptr; }
    enum UnsavedChoice { KeepEditing = 0, SaveFirst = 1, Discard = 2 };
    void answerUnsavedPreset (int choice);
    void stepPresetForTests (int delta) { stepPreset (delta); }
    juce::TextButton& getPresetButton() { return presetButton; }
    // Aprender da Limpeza: o item escolhido no menu do botão (ver CleanupLearnItem).
    enum CleanupLearnItem { LearnAll = 1, LearnPop, LearnHum, LearnRumble, LearnNoise };
    void learnCleanup (int item);
    juce::TextButton& getCleanupLearnButton() { return cleanLearnButton; }
    const juce::String& getStatusMessage() const { return analysisSummary; }
private:
    std::unique_ptr<milion::ui::ConfirmPanel> presetConfirm;
    std::function<void()> pendingPresetChange;
    void showKeyMenu();
    juce::TextButton keyButton;
    juce::TextButton noiseLearnButton { "Aprender" };
    juce::TextButton cleanLearnButton;
    void showCleanupLearnMenu();
    void startNoiseLearn();
    juce::TextButton cabIrButton { "IR" };
    void chooseCabIr();
private:
    int shownMode = -1;

    MilionProcessor& proc;
    milion::ui::MilionLookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };

    // Cabeçalho
    juce::TextButton presetButton, prevButton { "◀"_u }, nextButton { "▶"_u }, saveButton { "Salvar" };
    juce::TextButton voiceButton { "Voz" }, guitarButton { "Violão/Guitarra"_u }, bothButton { "Voz e violão"_u }, analyseButton { "Analisar" }, undoAnalysisButton { "Desfazer ajuste" };
    milion::ui::TabButton simpleTab { "Simples" }, mixTab { "Mix" }, studioTab { "Estúdio"_u }, harmTab { "Harmonias" }, refTab { "Referência"_u }, sepTab { "Separar" };
    int tabSepX[2] { -1, -1 }; // separadores entre os grupos de abas (desenhados no paint)
public:
    // Páginas da janela. As do Estúdio (EQ, Afinação e as telas dos módulos) ficam embaixo da faixa Cadeia.
    enum Page { MixPage = 0, PitchPage = 1, RefPage = 2, SimplePage = 3, HarmPage = 4, EqPage = 5,
                CompPage = 6, DeEsserPage = 7, DelayPage = 8, ReverbPage = 9, SeparatePage = 10 };
    void showPage (int page);
    int getPage() const { return page; }
    static bool isStudioPage (int pg) { return pg == PitchPage || pg == EqPage || (pg >= CompPage && pg <= ReverbPage); }
    // Aba Separar: leva a voz separada para a Afinação e exporta a voz afinada (públicos para os testes).
    void tuneSeparatedVoice();
    void exportTunedVoice();
    milion::ui::SeparatePage& getSeparatePage() { return separatePage; }
    milion::ui::StudioStrip& getStudioStrip() { return studioStrip; }
    milion::ui::StudioScreen* getStudioScreen (int pg) const;
    juce::Button& getStudioTab() { return studioTab; }
private:
    milion::ui::StudioStrip studioStrip;
    static const std::vector<int>& studioOrder(); // páginas na ordem da faixa (ordem do áudio)
    int lastStudioPage = EqPage;
    std::unique_ptr<milion::ui::StudioScreen> compScreen, dsScreen, dlyScreen, rvbScreen;
    void buildStudioScreens();
    juce::Label statusInfo;    // números fixos à direita da barra de baixo
    juce::String lastSummary;  // para a mensagem sumir sozinha depois de um tempo
    juce::uint32 summaryTime = 0;
    void updateMacroGhosts();
    void updateEqBandTitles();
    milion::ui::Meter inMeter { "IN", false }, outMeter { "OUT", false };
    juce::Label status;
    juce::TextButton lowLatencyButton { "Baixa latência"_u };
public:
    milion::ui::ProtectionButton& getProtectionButton() { return protection; } // para os testes
    milion::ui::HarmonySectionsView& getHarmonySections() { return harmSections; } // para os testes
private:
    milion::ui::ProtectionButton protection;

    // Página Simples (modo "um botão")
    milion::ui::OneKnobPage simplePage;

    // Página Mix
    juce::Component mixPage;
    std::vector<std::unique_ptr<milion::ui::ModulePanel>> panels;
    juce::Label mixColumnLabels[5], metersTitle;
    milion::ui::Meter mixIn { "IN", false }, mixOut { "OUT", false }, mixComp { "COMP", true, 18.f }, mixLim { "LIM", true, 12.f };
    void layoutMix();
    milion::ui::ManualEditor manual;
    milion::ui::Meter compMeter { "GR", true, 18.f }, dsMeter { "GR", true, 12.f }, popMeter { "POP", true, 18.f },
                     limMeter { "GR", true, 12.f }, breathMeter { "RESP", true, 24.f };

    // Página Afinação
    juce::Component pitchPage;
    std::unique_ptr<milion::ui::ModulePanel> pitchPanel, autoPanel, adjPanel, manualPanel;
    milion::ui::PitchEditor pitchEditor;
    juce::TextButton recordButton { "Gravar melodia" }, snapButton { "Encaixar na escala" },
                     resetButton { "Voltar ao automático"_u }, clearButton { "Limpar tudo" },
                     undoEditButton { "Desfazer" }, redoEditButton { "Refazer" }, centerButton { "Corrigir centro" };
    juce::Slider centerSlider;
    // Ajustes por nota: Deriva, Vibrato, Volume e Formante (selecionadas ou todas).
    std::array<juce::Slider, 4> noteSliders;
    std::array<juce::Label, 4> noteSliderLabels;
    void updateEditHistoryButtons();
    void refreshNoteSliders();
    juce::Label flattenLabel, liveLabel;

    // Página Harmonias
    juce::Component harmPage;
    std::unique_ptr<milion::ui::ModulePanel> harmPanel;
    std::array<std::unique_ptr<milion::ui::ModulePanel>, 3> voicePanels;
    milion::ui::HarmonyView harmView;
    milion::ui::HarmonySectionsView harmSections;
    juce::Label harmLive, harmHelp;
    // Escuta: só as harmonias, ou uma voz só (Solo), sem a voz principal.
    juce::TextButton onlyHarmButton { "Ouvir só as harmonias"_u };
    std::array<juce::TextButton, 3> soloButtons;

    // Página Referência
    juce::Component refPage;
    std::unique_ptr<milion::ui::ModulePanel> refPanel;
    milion::ui::MatchGraph matchGraph;
    juce::TextButton loadRefButton { "Carregar referência..."_u }, matchButton { "Igualar minha faixa" };
    juce::Label refInfo, ownInfo, refHelp;
    juce::String refHelpVoice; // texto da voz; no violão algumas palavras mudam
    std::unique_ptr<juce::FileChooser> chooser;
    void chooseReference();

    // Página EQ visual
    juce::Component eqPage;
    milion::ui::EqGraph eqGraph;
    std::unique_ptr<milion::ui::ModulePanel> eqMainPanel;
    std::vector<std::unique_ptr<juce::Component>> eqDynToggles; // botões "Din" (antes dos painéis: eles apontam para estes)
    std::vector<std::unique_ptr<milion::ui::ModulePanel>> eqBandPanels;
    juce::ComboBox analyzerBox;
    juce::Label analyzerLabel;
    juce::TextButton eqResetButton { "Zerar bandas" };
    void resetVisualEq();

    // Página Separar
    milion::ui::SeparatePage separatePage;
    // Violão junto na prévia da Afinação (quando a voz veio da aba Separar).
    juce::ToggleButton backingToggle;
    juce::Slider backingVolume;

    juce::String analysisSummary;
    int page = 0;
};
