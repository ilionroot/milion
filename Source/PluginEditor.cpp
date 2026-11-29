#include "PluginEditor.h"
#include "Presets.h"

using namespace milion;
using namespace milion::ui;

// Controles de cada módulo editável: usados no painel da página Mix e de novo na tela de edição manual.
static void buildCompressorPanel (ModulePanel& m)
{
    m.combo (id::compStyle).toggle (id::compAutoRelease, "Relax. auto")
     .toggle (id::compAutoMakeup, "Compens. auto")
     .knob (id::compThresh, "Limiar").knob (id::compRatio, "Razão"_u).knob (id::compAttack, "Ataque").knob (id::compRelease, "Relax.")
     .knob (id::compKnee, "Joelho").knob (id::compMakeup, "Ganho");
}

static void buildNoisePanel (ModulePanel& m)
{
    m.toggle (id::gateOn, "Gate").toggle (id::gateAuto, "Gate adaptativo")
     .knob (id::dnReduction, "Redução"_u).knob (id::dnSensitivity, "Sensib.").knob (id::dnHiss, "Chiado")
     .knob (id::gateThresh, "Gate limiar").knob (id::gateRange, "Gate atenua");
}

static void buildDeEsserPanel (ModulePanel& m)
{
    m.toggle (id::dsListen, "Ouvir 's'")
     .knob (id::dsFreq, "Frequência"_u).knob (id::dsThresh, "Limiar").knob (id::dsRange, "Redução"_u);
}

static void buildDelayPanel (ModulePanel& m)
{
    m.combo (id::dlyMode).toggle (id::dlySync, "Sincronizar").combo (id::dlyDiv)
     .toggle (id::dlyPingPong, "Ping-pong")
     .knob (id::dlyMix, "Mistura").knob (id::dlyFeedback, "Repetições"_u).knob (id::dlyTime, "Tempo ms").knob (id::dlyDuck, "Ducking")
     .knob (id::dlyHP, "Corta grave").knob (id::dlyLP, "Corta agudo");
}

static void buildReverbPanel (ModulePanel& m)
{
    m.combo (id::rvbType)
     .knob (id::rvbMix, "Mistura").knob (id::rvbDecay, "Decaimento").knob (id::rvbPredelay, "Pré-atraso"_u).knob (id::rvbSize, "Tamanho")
     .knob (id::rvbDamp, "Corta agudo").knob (id::rvbLowCut, "Corta grave").knob (id::rvbMod, "Modulação"_u).knob (id::rvbDuck, "Ducking");
}

static void buildTexturePanel (ModulePanel& m)
{
    m.knob (id::gritDrive, "Rouquidão"_u).knob (id::gritBlend, "Mistura").knob (id::gritFreq, "Faixa Hz").knob (id::gritWidth, "Largura")
     .knob (id::gritCharacter, "Caráter"_u).knob (id::gritDynamic, "Dinâmica"_u);
}

static void buildAmpPanel (ModulePanel& m)
{
    m.combo (id::ampType).combo (id::ampCab)
     .knob (id::ampDrive, "Drive").knob (id::ampTone, "Tom").knob (id::ampMid, "Médios"_u).knob (id::ampLevel, "Volume")
     .knob (id::ampMix, "Mistura");
}

static void buildModulationPanel (ModulePanel& m)
{
    m.combo (id::chMode, true)
     .knob (id::chRate, "Velocidade").knob (id::chDepth, "Profund.").knob (id::chMix, "Mistura").knob (id::chWidth, "Abertura");
}

static void buildInputPanel (ModulePanel& m)
{
    m.combo (id::micProfile).toggle (id::autoLevel, "Nível auto"_u)
     .combo (id::gtrString).combo (id::gtrPickup)
     .knob (id::inGain, "Ganho").knob (id::autoLevelTarget, "Alvo")
     .knob (id::micAmount, "Corr. mic").knob (id::gtrAmount, "Corr. violão"_u);
}

static void buildCleanupPanel (ModulePanel& m)
{
    m.combo (id::hpfSlope).toggle (id::popOn, "Anti-pop")
     .toggle (id::humOn, "Anti-zumbido").combo (id::humFreq)
     .knob (id::hpfFreq, "Corte graves").knob (id::popAmount, "Pop sens.").knob (id::popFreq, "Pop freq");
}

static void buildPunchPanel (ModulePanel& m)
{
    m.toggle (id::punchOn, "Punch").toggle (id::dblOn, "Doubler")
     .knob (id::punchAmount, "Punch").knob (id::punchDrive, "Pressão"_u).knob (id::dblAmount, "Dobra").knob (id::dblWidth, "Abertura")
     .knob (id::dblDetune, "Desafinar").knob (id::dblDelay, "Atraso");
}

static void buildOutputPanel (ModulePanel& m)
{
    m.toggle (id::limOn, "Limitador")
     .knob (id::outGain, "Saída"_u).knob (id::mix, "Mix geral").knob (id::width, "Estéreo"_u).knob (id::limCeiling, "Teto");
}

void MilionEditor::openManual (Manual which)
{
    auto& s = proc.apvts;
    const bool guitar = (int) s.getRawParameterValue (id::source)->load() == 1;
    switch (which)
    {
        case Manual::Input:
        {
            const auto title = guitar ? "Entrada e captação"_u : juce::String ("Entrada e microfone");
            auto pnl = std::make_unique<ModulePanel> (s, title);
            buildInputPanel (*pnl);
            for (auto pid : { id::gtrString, id::gtrPickup, id::gtrAmount }) pnl->setControlVisible (pid, guitar);
            manual.open (title, std::make_unique<InputGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::Cleanup:
        {
            auto pnl = std::make_unique<ModulePanel> (s, "Limpeza", id::hpfOn);
            buildCleanupPanel (*pnl);
            for (auto pid : { id::popOn, id::popAmount, id::popFreq }) pnl->setControlVisible (pid, ! guitar);
            manual.open ("Limpeza", std::make_unique<CleanupGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::PunchDoubler:
        {
            auto pnl = std::make_unique<ModulePanel> (s, "Punch e doubler");
            buildPunchPanel (*pnl);
            manual.open ("Punch e doubler", std::make_unique<PunchDoublerGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::Output:
        {
            auto pnl = std::make_unique<ModulePanel> (s, "Saída"_u);
            buildOutputPanel (*pnl);
            manual.open ("Saída"_u, std::make_unique<OutputGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::Compressor:
        {
            auto pnl = std::make_unique<ModulePanel> (s, "Compressor", id::compOn);
            buildCompressorPanel (*pnl);
            manual.open ("Compressor", std::make_unique<CompressorGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::Gate:
        {
            auto pnl = std::make_unique<ModulePanel> (s, "Ruído e chiado"_u, id::dnOn);
            buildNoisePanel (*pnl);
            manual.open ("Gate", std::make_unique<GateGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::DeEsser:
        {
            // No violão o bloco se chama "Ruído de cordas".
            const auto title = (int) s.getRawParameterValue (id::source)->load() == 1 ? "Ruído de cordas"_u : juce::String ("De-esser");
            auto pnl = std::make_unique<ModulePanel> (s, title, id::dsOn);
            buildDeEsserPanel (*pnl);
            manual.open (title, std::make_unique<DeEsserGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::Delay:
        {
            auto pnl = std::make_unique<ModulePanel> (s, "Delay", id::dlyOn);
            buildDelayPanel (*pnl);
            manual.open ("Delay", std::make_unique<DelayGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::Reverb:
        {
            auto pnl = std::make_unique<ModulePanel> (s, "Reverb", id::rvbOn);
            buildReverbPanel (*pnl);
            manual.open ("Reverb", std::make_unique<ReverbGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::Modulation:
        {
            auto pnl = std::make_unique<ModulePanel> (s, "Modulação"_u, id::chOn);
            buildModulationPanel (*pnl);
            manual.open ("Modulação"_u, std::make_unique<ModulationGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::Amp:
        {
            auto pnl = std::make_unique<ModulePanel> (s, "Amp / guitarra", id::ampOn);
            buildAmpPanel (*pnl);
            manual.open ("Amp / guitarra", std::make_unique<AmpGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::Texture:
        {
            const auto title = (int) s.getRawParameterValue (id::source)->load() == 1 ? "Textura / saturação"_u : "Textura / rouquidão"_u;
            auto pnl = std::make_unique<ModulePanel> (s, title, id::gritOn);
            buildTexturePanel (*pnl);
            manual.open (title, std::make_unique<TextureGraph> (proc), std::move (pnl));
            break;
        }
    }
}

MilionEditor::MilionEditor (MilionProcessor& p)
    : AudioProcessorEditor (&p), proc (p), pitchEditor (p), matchGraph (p)
{
    setLookAndFeel (&lnf);
    auto& s = proc.apvts;

    // ---------------- Cabeçalho
    for (auto* b : { &presetButton, &prevButton, &nextButton, &saveButton, &voiceButton, &guitarButton, &analyseButton, &mixTab, &pitchTab })
        addAndMakeVisible (*b);
    presetButton.onClick = [this] { showPresetMenu(); };
    prevButton.onClick = [this] { stepPreset (-1); };
    nextButton.onClick = [this] { stepPreset (1); };
    saveButton.onClick = [this] { savePreset(); };
    voiceButton.onClick = [this] { setSource (0); };
    guitarButton.onClick = [this] { setSource (1); };
    for (auto* b : { &voiceButton, &guitarButton, &mixTab, &pitchTab }) b->setClickingTogglesState (false);
    analyseButton.setTooltip ("Ouve 10 segundos de canto/toque e ajusta filtro, ressonâncias, de-esser, compressor, ruído e tom da afinação."_u);
    analyseButton.onClick = [this]
    {
        if (proc.assistant.isCapturing() || proc.assistant.isAnalysing()) return;
        proc.assistant.start ((int) proc.apvts.getRawParameterValue (id::source)->load() == 1);
        analysisSummary = "Ouvindo... toque ou cante normalmente (com a DAW tocando).";
    };
    addAndMakeVisible (undoAnalysisButton);
    undoAnalysisButton.setTooltip ("Volta os controles que o Analisar mudou para como estavam antes."_u);
    undoAnalysisButton.onClick = [this]
    {
        if (! proc.canUndoAnalysis()) return;
        proc.undoAnalysis();
        analysisSummary = "Análise desfeita: os controles voltaram para como estavam antes."_u;
    };
    addAndMakeVisible (refTab);
    refTab.onClick = [this] { showPage (2); };
    mixTab.onClick = [this] { showPage (0); };
    pitchTab.onClick = [this] { showPage (1); };
    addAndMakeVisible (inMeter); addAndMakeVisible (outMeter);
    status.setColour (juce::Label::textColourId, colours::dim);
    status.setFont (juce::FontOptions (12.5f));
    addAndMakeVisible (status);

    // ---------------- Página Mix
    auto panel = [&] (const juce::String& title, const juce::String& power = {}) -> ModulePanel&
    {
        panels.push_back (std::make_unique<ModulePanel> (s, title, power));
        mixPage.addAndMakeVisible (*panels.back());
        return *panels.back();
    };
    panel ("Entrada e microfone").editable ([this] { openManual (Manual::Input); });
    buildInputPanel (*panels.back());
    panel ("Limpeza", id::hpfOn).editable ([this] { openManual (Manual::Cleanup); });
    buildCleanupPanel (*panels.back());
    panels.back()->meter (&popMeter);
    panel ("Ruído e chiado"_u, id::dnOn).editable ([this] { openManual (Manual::Gate); });
    buildNoisePanel (*panels.back());
    panel ("EQ corretivo", id::eqcOn)
        .knob (id::mudFreq, "Abafado Hz").knob (id::mudGain, "Abafado dB").knob (id::mudQ, "Abafado Q")
        .knob (id::nasalFreq, "Nasal Hz").knob (id::nasalGain, "Nasal dB").knob (id::nasalQ, "Nasal Q");

    panel ("Compressor", id::compOn).editable ([this] { openManual (Manual::Compressor); });
    buildCompressorPanel (*panels.back());
    panels.back()->meter (&compMeter);
    panel ("De-esser", id::dsOn).editable ([this] { openManual (Manual::DeEsser); });
    buildDeEsserPanel (*panels.back());
    panels.back()->meter (&dsMeter);
    panel ("Tom", id::toneOn)
        .knob (id::warmthGain, "Calor").knob (id::presGain, "Presença"_u).knob (id::airGain, "Ar").knob (id::presQ, "Pres. Q")
        .knob (id::warmthFreq, "Calor Hz").knob (id::presFreq, "Pres. Hz").knob (id::airFreq, "Ar Hz");
    panel ("Textura / rouquidão"_u, id::gritOn).editable ([this] { openManual (Manual::Texture); });
    buildTexturePanel (*panels.back());

    panel ("Amp / guitarra", id::ampOn).editable ([this] { openManual (Manual::Amp); });
    buildAmpPanel (*panels.back());
    panel ("Modulação"_u, id::chOn).editable ([this] { openManual (Manual::Modulation); });
    buildModulationPanel (*panels.back());
    panel ("Punch e doubler").editable ([this] { openManual (Manual::PunchDoubler); });
    buildPunchPanel (*panels.back());
    panel ("Delay", id::dlyOn).editable ([this] { openManual (Manual::Delay); });
    buildDelayPanel (*panels.back());
    panel ("Reverb", id::rvbOn).editable ([this] { openManual (Manual::Reverb); });
    buildReverbPanel (*panels.back());
    panel ("Saída"_u).editable ([this] { openManual (Manual::Output); });
    buildOutputPanel (*panels.back());
    panels.back()->meter (&limMeter);
    addAndMakeVisible (mixPage);
    addChildComponent (manual);

    // ---------------- Página Afinação
    pitchPanel = std::make_unique<ModulePanel> (s, "Afinação"_u, id::pitchOn);
    pitchPanel->combo (id::pitchMode, true).combo (id::pitchKey).combo (id::pitchScale);
    autoPanel = std::make_unique<ModulePanel> (s, "Correção automática"_u);
    autoPanel->knob (id::pitchSpeed, "Velocidade").knob (id::pitchHumanize, "Humanizar")
        .knob (id::pitchTolerance, "Tolerância"_u).knob (id::pitchVibrato, "Vibrato");
    adjPanel = std::make_unique<ModulePanel> (s, "Ajustes");
    adjPanel->knob (id::pitchAmount, "Intensidade").knob (id::pitchTranspose, "Transpor").knob (id::pitchFormant, "Formante");
    manualPanel = std::make_unique<ModulePanel> (s, "Edição manual"_u);
    for (auto* pnl : { pitchPanel.get(), autoPanel.get(), adjPanel.get(), manualPanel.get() }) pitchPage.addAndMakeVisible (*pnl);
    pitchPage.addAndMakeVisible (pitchEditor);
    recordButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff5a2620));
    recordButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffd23c2f));
    clearButton.setColour (juce::TextButton::buttonColourId, colours::panel);
    clearButton.setColour (juce::TextButton::textColourOffId, colours::dim);
    for (auto* b : { &recordButton, &snapButton, &resetButton, &clearButton }) pitchPage.addAndMakeVisible (*b);
    recordButton.setTooltip ("Grava a melodia enquanto a DAW toca. Clique de novo para parar e gerar as notas.");
    recordButton.onClick = [this]
    {
        pitchEditor.setRecording (! pitchEditor.isRecording());
        if (pitchEditor.isRecording())
            if (auto* prm = proc.apvts.getParameter (id::pitchMode)) prm->setValueNotifyingHost (1.0f); // passa para manual
    };
    snapButton.onClick = [this] { pitchEditor.snapToScale(); };
    resetButton.onClick = [this] { pitchEditor.resetTargets(); };
    clearButton.onClick = [this] { pitchEditor.clearAll(); };
    flattenSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    flattenSlider.setRange (0, 100, 1);
    flattenSlider.setTextValueSuffix (" %");
    flattenSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 18);
    flattenSlider.setValue (30, juce::dontSendNotification);
    flattenSlider.onValueChange = [this] { pitchEditor.setFlattenForSelection ((float) flattenSlider.getValue() / 100.f); };
    flattenSlider.setTooltip ("0% só move a nota inteira (mantém deslizes e vibrato). 100% afina reto no alvo."_u);
    pitchEditor.onSelectionChanged = [this] { flattenSlider.setValue (pitchEditor.selectionFlatten() * 100.0, juce::dontSendNotification); };
    flattenLabel.setText ("Firmeza das notas (selecionadas ou todas)"_u, juce::dontSendNotification);
    flattenHintL.setText ("natural: mantém deslizes"_u, juce::dontSendNotification);
    flattenHintR.setText ("reta: cravada na nota", juce::dontSendNotification);
    flattenHintR.setJustificationType (juce::Justification::centredRight);
    for (auto* l : { &flattenHintL, &flattenHintR })
    {
        l->setFont (juce::FontOptions (10.5f));
        l->setColour (juce::Label::textColourId, colours::dim);
        pitchPage.addAndMakeVisible (*l);
    }
    flattenLabel.setFont (juce::FontOptions (12.f));
    liveLabel.setFont (juce::FontOptions (16.f, juce::Font::bold));
    liveLabel.setColour (juce::Label::textColourId, colours::amber);
    liveLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff1a1512));
    liveLabel.setColour (juce::Label::outlineColourId, colours::panelEdge);
    liveLabel.setJustificationType (juce::Justification::centred);
    for (auto* c : std::initializer_list<juce::Component*> { &flattenSlider, &flattenLabel, &liveLabel }) pitchPage.addAndMakeVisible (*c);
    addChildComponent (pitchPage);

    // ---------------- Página Referência
    refPanel = std::make_unique<ModulePanel> (s, "Referência"_u, id::matchOn);
    refPanel->knob (id::matchAmount, "Intensidade");
    refPage.addAndMakeVisible (*refPanel);
    refPage.addAndMakeVisible (matchGraph);
    for (auto* b : { &loadRefButton, &matchButton }) refPage.addAndMakeVisible (*b);
    for (auto* l : { &refInfo, &ownInfo, &refHelp })
    {
        l->setFont (juce::FontOptions (12.5f));
        l->setColour (juce::Label::textColourId, colours::text);
        l->setJustificationType (juce::Justification::topLeft);
        refPage.addAndMakeVisible (*l);
    }
    refHelp.setColour (juce::Label::textColourId, colours::dim);
    refHelp.setText ("1. Carregue um áudio de voz ou violão com o som que você quer (WAV, AIFF, MP3, M4A).\n"
                     "2. Clique em \"Igualar minha faixa\" e dê play num trecho com som: o Milion ouve 20 s.\n"
                     "3. Ele ajusta o EQ de referência, a compressão, o ambiente, a largura e o 'S'.\n"
                     "Use a Intensidade para dosar. \"Desfazer\" (no topo) volta tudo.\n\n"
                     "A referência aproxima a sonoridade (brilho, corpo, compressão, espaço). "
                     "O timbre e o jeito de cantar continuam sendo os seus."_u, juce::dontSendNotification);
    loadRefButton.onClick = [this] { chooseReference(); };
    matchButton.onClick = [this]
    {
        if (! proc.refProfile.valid) { analysisSummary = "Carregue uma referência primeiro."_u; return; }
        proc.startOwnCapture();
        analysisSummary = "Ouvindo a sua faixa: dê play num trecho com som (20 s)."_u;
    };
    addChildComponent (refPage);

    setResizable (true, true);
    setResizeLimits (1300, 760, 2400, 1500);
    setSize (1420, 820);
    showPage (0);
    startTimerHz (24);
}

MilionEditor::~MilionEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void MilionEditor::showPage (int pg)
{
    page = pg;
    if (manual.isVisible()) manual.close();
    mixPage.setVisible (pg == 0);
    pitchPage.setVisible (pg == 1);
    refPage.setVisible (pg == 2);
    mixTab.setToggleState (pg == 0, juce::dontSendNotification);
    pitchTab.setToggleState (pg == 1, juce::dontSendNotification);
    refTab.setToggleState (pg == 2, juce::dontSendNotification);
    if (pg == 1) pitchEditor.grabKeyboardFocus();
}

void MilionEditor::applyModeUi (int mode)
{
    if (mode == shownMode) return;
    shownMode = mode;
    const bool guitar = mode == 1;
    // Índices na ordem em que os painéis foram criados.
    enum { Entrada = 0, Limpeza, Ruido, EqCorretivo, Compressor, DeEsser, Tom, Textura, Amp, Modulacao, Punch, Delay, Reverb, Saida };
    auto& pe = *panels[Entrada];
    for (auto pid : { id::gtrString, id::gtrPickup, id::gtrAmount }) pe.setControlVisible (pid, guitar);
    for (auto pid : { id::popOn, id::popAmount, id::popFreq }) panels[Limpeza]->setControlVisible (pid, ! guitar);
    panels[DeEsser]->setTitle (guitar ? "Ruído de cordas"_u : "De-esser");
    panels[Textura]->setTitle (guitar ? "Textura / saturação"_u : "Textura / rouquidão"_u);
    panels[Entrada]->setTitle (guitar ? "Entrada e captação"_u : "Entrada e microfone");

    // A afinação é da voz: no violão a aba some.
    pitchTab.setVisible (! guitar);
    if (guitar && page == 1) showPage (0);
    resized();
}

void MilionEditor::setSource (int sIdx)
{
    proc.switchSource (sIdx);
}

void MilionEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);
    auto head = getLocalBounds().removeFromTop (60).toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff241b15), 0, 0, colours::bg, 0, head.getBottom(), false));
    g.fillRect (head);
    // Logotipo
    g.setGradientFill (juce::ColourGradient (colours::ember, 16, 0, colours::amber, 140, 0, false));
    g.setFont (juce::FontOptions (30.f, juce::Font::bold));
    g.drawText ("MILION", 18, 10, 140, 40, juce::Justification::centredLeft);
    g.setColour (colours::dim);
    g.setFont (juce::FontOptions (11.f));
    g.drawText ("voz & violão"_u, 20, 42, 140, 14, juce::Justification::centredLeft);
}

void MilionEditor::resized()
{
    auto r = getLocalBounds();
    auto head = r.removeFromTop (60).reduced (12, 14);
    head.removeFromLeft (140);
    prevButton.setBounds (head.removeFromLeft (28)); head.removeFromLeft (4);
    presetButton.setBounds (head.removeFromLeft (300)); head.removeFromLeft (4);
    nextButton.setBounds (head.removeFromLeft (28)); head.removeFromLeft (6);
    saveButton.setBounds (head.removeFromLeft (70)); head.removeFromLeft (18);
    voiceButton.setBounds (head.removeFromLeft (64));
    guitarButton.setBounds (head.removeFromLeft (70)); head.removeFromLeft (14);
    analyseButton.setBounds (head.removeFromLeft (124)); head.removeFromLeft (4);
    undoAnalysisButton.setBounds (head.removeFromLeft (84)); head.removeFromLeft (14);
    mixTab.setBounds (head.removeFromLeft (62));
    if (pitchTab.isVisible()) pitchTab.setBounds (head.removeFromLeft (86));
    refTab.setBounds (head.removeFromLeft (96));
    if (! pitchTab.isVisible()) head.removeFromLeft (86); // mantém os medidores no mesmo lugar
    head.removeFromLeft (14);
    auto meters = head;
    inMeter.setBounds (meters.removeFromTop (meters.getHeight() / 2).reduced (0, 2));
    outMeter.setBounds (meters.reduced (0, 2));

    status.setBounds (r.removeFromBottom (26).reduced (14, 2));

    auto body = r.reduced (8, 2);
    mixPage.setBounds (body);
    manual.setBounds (body);
    pitchPage.setBounds (body);
    refPage.setBounds (body);
    {
        auto rb = refPage.getLocalBounds();
        auto side = rb.removeFromLeft (360);
        refPanel->setBounds (side.removeFromTop (140));
        side.reduce (12, 6);
        loadRefButton.setBounds (side.removeFromTop (32)); side.removeFromTop (6);
        refInfo.setBounds (side.removeFromTop (78)); side.removeFromTop (8);
        matchButton.setBounds (side.removeFromTop (32)); side.removeFromTop (6);
        ownInfo.setBounds (side.removeFromTop (78)); side.removeFromTop (10);
        refHelp.setBounds (side);
        matchGraph.setBounds (rb.reduced (6));
    }

    // Grade de 5 colunas x 3 linhas; o Reverb ocupa duas colunas na última linha.
    auto mb = mixPage.getLocalBounds();
    const int cw = mb.getWidth() / 5, rh = mb.getHeight() / 3;
    struct Cell { int col, row, span; };
    static const Cell cells[] = { { 0, 0, 1 }, { 1, 0, 1 }, { 2, 0, 1 }, { 3, 0, 1 }, { 4, 0, 1 },   // Entrada, Limpeza, Ruído, EQ, Compressor
                                  { 0, 1, 1 }, { 1, 1, 1 }, { 2, 1, 1 }, { 3, 1, 1 }, { 4, 1, 1 },   // De-esser, Tom, Textura, Amp, Chorus
                                  { 0, 2, 1 }, { 1, 2, 1 }, { 2, 2, 2 }, { 4, 2, 1 } };              // Punch/doubler, Delay, Reverb, Saída
    for (size_t i = 0; i < panels.size() && i < std::size (cells); ++i)
        panels[i]->setBounds (cells[i].col * cw, cells[i].row * rh, cw * cells[i].span, rh);

    auto pb = pitchPage.getLocalBounds();
    auto side = pb.removeFromLeft (340);
    pitchPanel->setBounds (side.removeFromTop (92));
    autoPanel->setBounds (side.removeFromTop (124));
    adjPanel->setBounds (side.removeFromTop (124));
    liveLabel.setBounds (side.removeFromTop (46).reduced (6, 4));
    manualPanel->setBounds (side);
    auto m = side.reduced (16, 10);
    m.removeFromTop (26); // título do painel
    recordButton.setBounds (m.removeFromTop (34)); m.removeFromTop (8);
    auto row = m.removeFromTop (28);
    snapButton.setBounds (row.removeFromLeft (row.getWidth() / 2).withTrimmedRight (4));
    resetButton.setBounds (row.withTrimmedLeft (4)); m.removeFromTop (8);
    clearButton.setBounds (m.removeFromTop (24)); m.removeFromTop (14);
    flattenLabel.setBounds (m.removeFromTop (18));
    flattenSlider.setBounds (m.removeFromTop (26));
    auto hints = m.removeFromTop (16).withTrimmedRight (60);
    flattenHintL.setBounds (hints.removeFromLeft (hints.getWidth() / 2));
    flattenHintR.setBounds (hints);
    pitchEditor.setBounds (pb.reduced (4));
}

void MilionEditor::timerCallback()
{
    auto& m = proc.meters;
    inMeter.setValue (m.inDb.load());
    outMeter.setValue (m.outDb.load());
    compMeter.setValue (m.compGr.load());
    dsMeter.setValue (m.dsGr.load());
    popMeter.setValue (m.popGr.load());
    limMeter.setValue (m.limGr.load());

    const int src = (int) proc.apvts.getRawParameterValue (id::source)->load();
    applyModeUi (src);
    voiceButton.setToggleState (src == 0, juce::dontSendNotification);
    guitarButton.setToggleState (src == 1, juce::dontSendNotification);
    presetButton.setButtonText (proc.currentPresetName + "   v");

    // Referência
    if (proc.isCapturingOwn())
        matchButton.setButtonText ("Ouvindo " + juce::String (juce::roundToInt (proc.ownCaptureProgress() * 100)) + "%");
    else
        matchButton.setButtonText ("Igualar minha faixa");
    if (proc.ownCaptureReady()) analysisSummary = proc.applyMatch();
    matchButton.setEnabled (proc.refProfile.valid);
    refInfo.setText (proc.refProfile.valid ? "Referência: "_u + proc.refName + "\n" + proc.refProfile.describe().replace ("  |  ", "\n")
                                           : "Nenhuma referência carregada."_u, juce::dontSendNotification);
    ownInfo.setText (proc.ownProfile.valid ? "Sua faixa:\n"_u + proc.ownProfile.describe().replace ("  |  ", "\n") : juce::String(),
                     juce::dontSendNotification);

    // Assistente
    undoAnalysisButton.setEnabled (proc.canUndoAnalysis());
    proc.assistant.poll();
    if (proc.assistant.isCapturing())
        analyseButton.setButtonText ("Ouvindo " + juce::String (juce::roundToInt (proc.assistant.progress() * 100)) + "%");
    else if (proc.assistant.isAnalysing())
        analyseButton.setButtonText ("Analisando...");
    else
        analyseButton.setButtonText ("Analisar");
    dsp::AnalysisResult res;
    if (proc.assistant.takeResult (res))
    {
        proc.applyAnalysis (res);
        analysisSummary = res.valid ? "Ajustado pela análise. "_u + res.summary : res.summary;
    }

    // Afinação ao vivo
    const float det = proc.pitchDetectedMidi(), tgt = proc.pitchTargetMidi();
    const auto names = noteNames();
    auto noteText = [&] (float mm)
    {
        const int n = (int) std::lround (mm);
        const int c = (int) std::lround ((mm - (float) n) * 100.f);
        return names[(n % 12 + 12) % 12] + juce::String (n / 12 - 1) + (c == 0 ? juce::String() : (c > 0 ? " +" : " ") + juce::String (c) + "c");
    };
    liveLabel.setText (det > 0 ? "Cantando: " + noteText (det) + (tgt > 0 ? "   >   " + noteText (tgt) : juce::String()) : "Aguardando voz...",
                       juce::dontSendNotification);
    recordButton.setButtonText (pitchEditor.isRecording() ? "Parar e gerar notas" : "Gravar melodia");
    bool hasNotes = false;
    {
        const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
        hasNotes = ! proc.notes.notes.empty();
    }
    for (auto* c : std::initializer_list<juce::Component*> { &snapButton, &resetButton, &clearButton, &flattenSlider, &flattenLabel, &flattenHintL, &flattenHintR })
        c->setEnabled (hasNotes);
    recordButton.setToggleState (pitchEditor.isRecording(), juce::dontSendNotification);

    const double latMs = 1000.0 * proc.getLatencySamples() / std::max (1.0, proc.getSampleRateSafe());
    juce::String st = analysisSummary.isNotEmpty() ? analysisSummary
                                                  : juce::String ("Dica: escolha um preset e clique em Analisar com a música tocando."_u);
    st << "     |     Nível auto "_u << juce::String (m.autoGainDb.load(), 1) << " dB"
       << "   Ruído "_u << juce::roundToInt (m.noiseFloorDb.load()) << " dB"
       << "   Latência "_u << juce::roundToInt (latMs) << " ms";
    status.setText (st, juce::dontSendNotification);
}

// Presets do modo atual (Voz ou Violão).
static bool isGuitarPreset (const Preset& p) { return p.category == "Violão"_u; }

static int userPresetSource (const juce::File& f)
{
    if (auto xml = juce::XmlDocument::parse (f))
        for (auto* e : xml->getChildIterator())
            if (e->getStringAttribute ("id") == "source") return e->getIntAttribute ("value", 0);
    return 0;
}

void MilionEditor::showPresetMenu()
{
    const bool guitar = (int) proc.apvts.getRawParameterValue (id::source)->load() == 1;
    juce::PopupMenu menu;
    const auto& list = factoryPresets();
    auto item = [&] (size_t i)
    {
        juce::PopupMenu::Item it (list[i].name);
        it.itemID = (int) i + 1;
        it.isTicked = list[i].name == proc.currentPresetName;
        return it;
    };

    if (guitar)
    {
        // Violão: tudo no primeiro nível, separado por tipo.
        const std::pair<juce::String, std::function<bool (const juce::String&)>> groups[] = {
            { "Aço"_u,   [] (const juce::String& n) { return n.startsWith ("Aço"_u); } },
            { "Nylon",   [] (const juce::String& n) { return n.startsWith ("Nylon"); } },
            { "Som de guitarra", [] (const juce::String& n) { return n.startsWith ("Guitarra"); } },
            { "Estilos", [] (const juce::String& n) { return ! n.startsWith ("Aço"_u) && ! n.startsWith ("Nylon") && ! n.startsWith ("Guitarra"); } } };
        for (auto& [title, match] : groups)
        {
            menu.addSectionHeader (title);
            for (size_t i = 0; i < list.size(); ++i)
                if (isGuitarPreset (list[i]) && match (list[i].name)) menu.addItem (item (i));
        }
    }
    else
    {
        std::map<juce::String, juce::PopupMenu> cats;
        juce::StringArray order;
        for (size_t i = 0; i < list.size(); ++i)
        {
            if (isGuitarPreset (list[i])) continue;
            if (! order.contains (list[i].category)) order.add (list[i].category);
            cats[list[i].category].addItem (item (i));
        }
        for (auto& c : order) menu.addSubMenu (c, cats[c]);
    }

    // Presets do usuário, filtrados pelo modo em que foram salvos.
    juce::Array<juce::File> user;
    for (auto& f : userPresets())
        if ((userPresetSource (f) == 1) == guitar) user.add (f);
    juce::PopupMenu mine;
    for (int i = 0; i < user.size(); ++i) mine.addItem (10000 + i, user[i].getFileNameWithoutExtension());
    if (user.isEmpty()) mine.addItem (-1, "(nenhum ainda)", false);
    menu.addSeparator();
    menu.addSubMenu ("Meus presets", mine);
    menu.addItem (9999, "Salvar preset atual...");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetButton),
                        [this, user] (int r)
                        {
                            if (r <= 0) return;
                            if (r == 9999) { savePreset(); return; }
                            if (r >= 10000)
                            {
                                const auto f = user[r - 10000];
                                if (loadUserPreset (proc.apvts, f)) proc.currentPresetName = f.getFileNameWithoutExtension();
                                return;
                            }
                            proc.setCurrentProgram (r - 1);
                            proc.updateHostDisplay (juce::AudioProcessor::ChangeDetails().withProgramChanged (true));
                        });
}

void MilionEditor::stepPreset (int delta)
{
    // Anda só entre os presets do modo atual.
    const bool guitar = (int) proc.apvts.getRawParameterValue (id::source)->load() == 1;
    const auto& list = factoryPresets();
    std::vector<int> idx;
    for (size_t i = 0; i < list.size(); ++i)
        if (isGuitarPreset (list[i]) == guitar) idx.push_back ((int) i);
    if (idx.empty()) return;
    int pos = -1;
    for (size_t k = 0; k < idx.size(); ++k) if (idx[k] == proc.getCurrentProgram()) pos = (int) k;
    const int n = (int) idx.size();
    pos = pos < 0 ? (delta > 0 ? 0 : n - 1) : (pos + delta + n) % n;
    proc.setCurrentProgram (idx[(size_t) pos]);
    proc.updateHostDisplay (juce::AudioProcessor::ChangeDetails().withProgramChanged (true));
}

void MilionEditor::savePreset()
{
    auto* w = new juce::AlertWindow ("Salvar preset", "Nome do preset:", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", proc.currentPresetName);
    w->addButton ("Salvar", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MilionEditor> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int result)
    {
        if (result != 1 || safe == nullptr) return;
        const auto name = w->getTextEditorContents ("name").trim();
        if (name.isEmpty()) return;
        if (saveUserPreset (safe->proc.apvts, name))
        {
            safe->proc.currentPresetName = name;
            safe->analysisSummary = "Preset salvo em " + userPresetFolder().getFullPathName();
        }
    }), true);
}

void MilionEditor::chooseReference()
{
    chooser = std::make_unique<juce::FileChooser> ("Escolha o áudio de referência"_u, juce::File(), "*.wav;*.aif;*.aiff;*.mp3;*.m4a;*.flac;*.caf");
    juce::Component::SafePointer<MilionEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr) return;
                              const auto f = fc.getResult();
                              if (! f.existsAsFile()) return;
                              juce::String err;
                              if (safe->proc.loadReference (f, err))
                                  safe->analysisSummary = "Referência carregada: "_u + f.getFileName() + ". Agora clique em \"Igualar minha faixa\".";
                              else
                                  safe->analysisSummary = err;
                          });
}
