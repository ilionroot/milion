#include "PluginEditor.h"
#include "Presets.h"
#include "ui/MicMenu.h"

using namespace milion;
using namespace milion::ui;

// Controles de cada módulo editável: usados no painel da página Mix e de novo na tela de edição manual.
// "Fá# menor", "Lá maior", "Ré dórica"...
static juce::String keyLabel (int key, int scale)
{
    const auto names = noteNames();
    const juce::String n = names[(key % 12 + 12) % 12];
    if (scale == 1) return n + " maior";
    if (scale == 2) return n + " menor";
    return n + " " + scales()[(size_t) juce::jlimit (0, (int) scales().size() - 1, scale)].name.toLowerCase();
}

static void buildCompressorPanel (ModulePanel& m)
{
    m.combo (id::compStyle).toggle (id::compAutoRelease, "Relaxamento auto")
     .toggle (id::compAutoMakeup, "Ganho auto")
     .knob (id::compThresh, "Limiar").knob (id::compRatio, "Razão"_u).knob (id::compAttack, "Ataque").knob (id::compRelease, "Relaxamento")
     .knob (id::compKnee, "Joelho").knob (id::compMakeup, "Ganho").knob (id::compScHpf, "Filtro detector");
}

static void buildNoisePanel (ModulePanel& m)
{
    // Sem botão de liga/desliga no bloco: o redutor e o gate têm cada um o seu.
    m.toggle (id::dnOn, "Redutor de ruído"_u, true)
     .toggle (id::gateOn, "Gate").toggle (id::gateAuto, "Gate adaptativo")
     .knob (id::dnReduction, "Ruído"_u).knob (id::dnSensitivity, "Sensibilidade").knob (id::dnHiss, "Chiado")
     .knob (id::gateThresh, "Gate limiar").knob (id::gateRange, "Gate atenuação"_u);
}

static void buildDeEsserPanel (ModulePanel& m)
{
    m.toggle (id::dsListen, "Ouvir 's'").combo (id::dsMode)
     .knob (id::dsFreq, "Frequência"_u).knob (id::dsThresh, "Limiar").knob (id::dsRange, "Redução máx."_u);
}

static void buildDelayPanel (ModulePanel& m)
{
    m.combo (id::dlyMode).toggle (id::dlySync, "Sincronizar").combo (id::dlyDiv)
     .toggle (id::dlyPingPong, "Ping-pong")
     .knob (id::dlyMix, "Mistura").knob (id::dlyFeedback, "Repetições"_u).knob (id::dlyTime, "Tempo ms").knob (id::dlyDuck, "Ducking")
     .knob (id::dlyHP, "Corta graves").knob (id::dlyLP, "Corta agudos");
}

static void buildReverbPanel (ModulePanel& m)
{
    m.combo (id::rvbType)
     .knob (id::rvbMix, "Mistura").knob (id::rvbDecay, "Decaimento").knob (id::rvbPredelay, "Pré-atraso"_u).knob (id::rvbSize, "Tamanho")
     .knob (id::rvbDamp, "Corta agudos").knob (id::rvbLowCut, "Corta graves")
     .knob (id::rvbBassMult, "Cauda grave").knob (id::rvbHighMult, "Cauda aguda").knob (id::rvbMod, "Modulação"_u).knob (id::rvbDuck, "Ducking");
}

static void buildTexturePanel (ModulePanel& m)
{
    m.knob (id::gritDrive, "Intensidade").knob (id::gritBlend, "Mistura").knob (id::gritFreq, "Frequência"_u).knob (id::gritWidth, "Q")
     .knob (id::gritCharacter, "Caráter"_u).knob (id::gritDynamic, "Dinâmica"_u);
}

static void buildAmpPanel (ModulePanel& m)
{
    m.combo (id::ampType).combo (id::ampCab)
     .knob (id::ampDrive, "Drive").knob (id::ampTone, "Agudos").knob (id::ampMid, "Médios"_u).knob (id::ampLevel, "Volume")
     .knob (id::ampMix, "Mistura");
}

static void buildModulationPanel (ModulePanel& m)
{
    m.combo (id::chMode, true)
     .knob (id::chRate, "Velocidade").knob (id::chDepth, "Profundidade").knob (id::chMix, "Mistura").knob (id::chWidth, "Estéreo"_u);
}

static void buildInputPanel (ModulePanel& m, MilionProcessor& proc, std::function<void()> editMicCurve)
{
    m.custom (id::micProfile, std::make_unique<MicCombo> (proc, std::move (editMicCurve))).toggle (id::autoLevel, "Ganho auto")
     .combo (id::gtrString).combo (id::gtrPickup)
     .knob (id::inGain, "Ganho").knob (id::autoLevelTarget, "Alvo")
     .knob (id::micAmount, "Correção mic"_u).knob (id::gtrAmount, "Correção violão"_u);
}

static void buildCleanupPanel (ModulePanel& m)
{
    // Sem botão de liga/desliga no bloco: cada parte (graves, pop, zumbido) tem o seu.
    m.toggle (id::hpfOn, "Corta graves").combo (id::hpfSlope).toggle (id::popOn, "Anti-pop")
     .toggle (id::humOn, "Anti-zumbido").combo (id::humFreq)
     .knob (id::hpfFreq, "Corta graves").knob (id::popAmount, "Pop sensib.").knob (id::popFreq, "Pop freq");
}

static void buildPunchPanel (ModulePanel& m)
{
    m.toggle (id::punchOn, "Punch").toggle (id::dblOn, "Dobra")
     .knob (id::punchAmount, "Punch").knob (id::punchDrive, "Pressão"_u).knob (id::dblAmount, "Dobra").knob (id::dblWidth, "Estéreo"_u)
     .knob (id::dblDetune, "Desafinar").knob (id::dblDelay, "Atraso");
}

static void buildOutputPanel (ModulePanel& m)
{
    m.toggle (id::limOn, "Proteção"_u)
     .knob (id::outGain, "Saída"_u).knob (id::mix, "Processado").knob (id::width, "Estéreo"_u).knob (id::limCeiling, "Teto");
}

static void buildRiderPanel (ModulePanel& m)
{
    m.toggle (id::riderOn, "Nivelador").toggle (id::breathOn, "Abaixar respiração"_u)
     .toggle (id::breathListen, "Ouvir respiração"_u, true)
     .knob (id::riderAmount, "Intensidade").knob (id::riderRange, "Alcance").knob (id::riderSpeed, "Velocidade").knob (id::riderMusic, "Seguir música"_u)
     .knob (id::breathSens, "Sensibilidade").knob (id::breathGain, "Respiração dB"_u);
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
            buildInputPanel (*pnl, proc, [safe = juce::Component::SafePointer<MilionEditor> (this)] { if (safe != nullptr) safe->openManual (Manual::Input); });
            for (auto pid : { id::gtrString, id::gtrPickup, id::gtrAmount }) pnl->setControlVisible (pid, guitar);
            manual.open (title, std::make_unique<InputGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::Cleanup:
        {
            auto pnl = std::make_unique<ModulePanel> (s, "Limpeza");
            buildCleanupPanel (*pnl);
            for (auto pid : { id::popOn, id::popAmount, id::popFreq }) pnl->setControlVisible (pid, ! guitar);
            manual.open ("Limpeza", std::make_unique<CleanupGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::PunchDoubler:
        {
            auto pnl = std::make_unique<ModulePanel> (s, "Punch e dobra");
            buildPunchPanel (*pnl);
            manual.open ("Punch e dobra", std::make_unique<PunchDoublerGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::Rider:
        {
            const bool gtr = (int) s.getRawParameterValue (id::source)->load() != 0; // respiração só na voz sozinha
            const auto title = gtr ? juce::String ("Nivelador") : "Nivelador e respiração"_u;
            auto pnl = std::make_unique<ModulePanel> (s, title);
            buildRiderPanel (*pnl);
            if (gtr) for (auto pid : { id::breathOn, id::breathListen, id::breathSens, id::breathGain }) pnl->setControlVisible (pid, false);
            pnl->setListenToggle (id::breathListen);
            manual.open (title, std::make_unique<RiderGraph> (proc), std::move (pnl));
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
            auto pnl = std::make_unique<ModulePanel> (s, "Ruído e gate"_u);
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
            pnl->setListenToggle (id::dsListen);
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
            auto pnl = std::make_unique<ModulePanel> (s, "Amp", id::ampOn);
            buildAmpPanel (*pnl);
            manual.open ("Amp", std::make_unique<AmpGraph> (proc), std::move (pnl));
            break;
        }
        case Manual::Texture:
        {
            const auto title = (int) s.getRawParameterValue (id::source)->load() == 1 ? "Saturação"_u : "Rouquidão"_u;
            auto pnl = std::make_unique<ModulePanel> (s, title, id::gritOn);
            buildTexturePanel (*pnl);
            manual.open (title, std::make_unique<TextureGraph> (proc), std::move (pnl));
            break;
        }
    }
    if (auto* mp = manual.getPanel()) mp->setGuitarMode (guitar);
}

MilionEditor::MilionEditor (MilionProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      protection (p.apvts, { [&p] { return p.meters.limGr.load(); }, [&p] { return p.meters.clipped.load(); },
                             [&p] { return p.meters.saved.load(); }, [&p] { p.resetClipIndicators(); },
                             [&p] { return p.levelBoosters(); } }),
      studioStrip (p.apvts, { { "Afinação"_u, id::pitchOn }, { "Compressor", id::compOn }, { "EQ", id::veqOn },
                              { "De-esser", id::dsOn }, { "Delay", id::dlyOn }, { "Reverb", id::rvbOn } }),
      simplePage (p.apvts), pitchEditor (p), harmView (p), harmSections (p), matchGraph (p), eqGraph (p),
      separatePage (p.separation)
{
    setLookAndFeel (&lnf);
    auto& s = proc.apvts;

    // ---------------- Cabeçalho
    for (juce::TextButton* b : std::initializer_list<juce::TextButton*> { &presetButton, &prevButton, &nextButton, &saveButton, &voiceButton, &guitarButton, &bothButton, &analyseButton, &simpleTab, &mixTab, &studioTab })
        addAndMakeVisible (*b);
    presetButton.onClick = [this] { showPresetMenu(); };
    presetButton.setTooltip ("Escolha um preset. Um * no nome indica ajustes ainda não salvos: trocar de preset pergunta antes de perdê-los."_u);
    prevButton.onClick = [this] { stepPreset (-1); };
    nextButton.onClick = [this] { stepPreset (1); };
    saveButton.onClick = [this] { savePreset(); };
    voiceButton.onClick = [this] { setSource (0); };
    guitarButton.onClick = [this] { setSource (1); };
    bothButton.onClick = [this] { setSource (2); };
    voiceButton.setTooltip ("Voz sozinha (canto ou fala).");
    guitarButton.setTooltip ("Violão ou guitarra sozinho.");
    bothButton.setTooltip ("Voz e violão gravados juntos no mesmo microfone (por exemplo, um vídeo no celular). Sem afinação nem harmonias, que puxariam as notas do violão."_u);
    for (juce::TextButton* b : std::initializer_list<juce::TextButton*> { &voiceButton, &guitarButton, &bothButton, &simpleTab, &mixTab, &studioTab }) b->setClickingTogglesState (false);
    analyseButton.setTooltip ("Ouve 10 segundos de canto/toque e ajusta filtro, ressonâncias, de-esser, compressor, ruído e tom da afinação."_u);
    analyseButton.onClick = [this]
    {
        if (proc.assistant.isCapturing() || proc.assistant.isAnalysing()) return;
        proc.startAnalysis();
        analysisSummary = "Ouvindo... toque ou cante normalmente (com a DAW tocando).";
    };
    addAndMakeVisible (undoAnalysisButton);
    undoAnalysisButton.setTooltip ("Desfaz o último ajuste automático (Analisar, Aprender da Limpeza ou Referência): os controles voltam para como estavam antes."_u);
    undoAnalysisButton.onClick = [this]
    {
        if (! proc.canUndoAnalysis()) return;
        proc.undoAnalysis();
        analysisSummary = "Análise desfeita: os controles voltaram para como estavam antes."_u;
    };
    addAndMakeVisible (refTab);
    addAndMakeVisible (sepTab);
    sepTab.setClickingTogglesState (false);
    sepTab.onClick = [this] { showPage (SeparatePage); };
    sepTab.setTooltip ("Separar: divide uma gravação de voz e violão em duas faixas (com IA) para afinar a voz."_u);
    addAndMakeVisible (harmTab);
    harmTab.setClickingTogglesState (false);
    refTab.onClick = [this] { showPage (2); };
    harmTab.onClick = [this] { showPage (4); };
    mixTab.onClick = [this] { showPage (0); };
    simpleTab.onClick = [this] { showPage (3); };
    simpleTab.setTooltip ("Modo simples: cinco botões que ajustam tudo por cima do preset."_u);
    studioTab.onClick = [this] { showPage (lastStudioPage); };
    studioTab.setTooltip ("Estúdio: telas grandes do EQ, da afinação, do compressor, do de-esser, do delay e do reverb."_u);
    studioStrip.onSelect = [this] (int i) { showPage (studioOrder()[(size_t) i]); };
    addChildComponent (studioStrip);
    addAndMakeVisible (inMeter); addAndMakeVisible (outMeter);
    status.setColour (juce::Label::textColourId, colours::dim);
    status.setFont (juce::FontOptions (12.5f));
    addAndMakeVisible (status);
    addChildComponent (keyButton);
    keyButton.setTooltip ("Tons prováveis da última análise. Escolha um para a afinação e as harmonias."_u);
    keyButton.onClick = [this] { showKeyMenu(); };
    statusInfo.setColour (juce::Label::textColourId, colours::dim);
    statusInfo.setFont (juce::FontOptions (12.5f));
    statusInfo.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (statusInfo);
    lowLatencyButton.setClickingTogglesState (true);
    lowLatencyButton.setTooltip ("Para gravar ouvindo o efeito. A afinação usa uma janela menor (vozes a partir de ~100 Hz) "
                                 "e a redução de ruído fica pausada. Sem afinação, a latência vai a zero. "
                                 "Desligue de novo para mixar com a qualidade máxima."_u);
    lowLatencyButton.setToggleState (proc.isLowLatency(), juce::dontSendNotification);
    lowLatencyButton.onClick = [this] { proc.setLowLatency (lowLatencyButton.getToggleState()); };
    addAndMakeVisible (lowLatencyButton);
    addAndMakeVisible (protection);

    // ---------------- Página Mix
    auto panel = [&] (const juce::String& title, const juce::String& power = {}) -> ModulePanel&
    {
        panels.push_back (std::make_unique<ModulePanel> (s, title, power));
        mixPage.addAndMakeVisible (*panels.back());
        return *panels.back();
    };
    panel ("Entrada e microfone").editable ([this] { openManual (Manual::Input); });
    buildInputPanel (*panels.back(), proc, [safe = juce::Component::SafePointer<MilionEditor> (this)] { if (safe != nullptr) safe->openManual (Manual::Input); });
    panel ("Limpeza").editable ([this] { openManual (Manual::Cleanup); });
    buildCleanupPanel (*panels.back());
    panels.back()->meter (&popMeter);
    // Aprender por problema: escolhe o que aprender e ouve o trecho que está tocando.
    cleanLearnButton.setButtonText ("Aprender ▾"_u);
    cleanLearnButton.onClick = [this]
    {
        if (proc.cleanupLearner.isCapturing()) { proc.cleanupLearner.stop(); return; }
        if (! proc.cleanupLearner.isBusy()) showCleanupLearnMenu();
    };
    panels.back()->headerExtra (cleanLearnButton, 86);
    panel ("Ruído e gate"_u).editable ([this] { openManual (Manual::Gate); });
    buildNoisePanel (*panels.back());
    // Aprender ruído: 2 s de um trecho sem voz viram o perfil fixo do redutor (vai com o projeto).
    noiseLearnButton.onClick = [this]
    {
        if (proc.hasNoiseProfile()) proc.forgetNoise();
        else startNoiseLearn();
    };
    panels.back()->headerExtra (noiseLearnButton, 74);
    // EQ corretivo e Tom são editados arrastando na aba EQ.
    panel ("EQ corretivo", id::eqcOn).editable ([this] { showPage (5); })
        .knob (id::mudFreq, "Abafado Hz").knob (id::mudGain, "Abafado dB").knob (id::mudQ, "Abafado Q")
        .knob (id::nasalFreq, "Nasal Hz").knob (id::nasalGain, "Nasal dB").knob (id::nasalQ, "Nasal Q");

    panel ("Compressor", id::compOn).editable ([this] { showPage (CompPage); });
    buildCompressorPanel (*panels.back());
    panels.back()->meter (&compMeter);
    panel ("De-esser", id::dsOn).editable ([this] { showPage (DeEsserPage); });
    buildDeEsserPanel (*panels.back());
    panels.back()->meter (&dsMeter);
    panel ("Timbre", id::toneOn).editable ([this] { showPage (5); })
        .knob (id::warmthGain, "Calor").knob (id::presGain, "Presença"_u).knob (id::airGain, "Brilho").knob (id::presQ, "Presença Q"_u)
        .knob (id::warmthFreq, "Calor Hz").knob (id::presFreq, "Presença Hz"_u).knob (id::airFreq, "Brilho Hz");
    panel ("Rouquidão"_u, id::gritOn).editable ([this] { openManual (Manual::Texture); });
    buildTexturePanel (*panels.back());

    panel ("Amp", id::ampOn).editable ([this] { openManual (Manual::Amp); });
    buildAmpPanel (*panels.back());
    // Gabinete por arquivo (IR): escolher um .wav/.aiff liga o gabinete "Arquivo (IR)".
    cabIrButton.onClick = [this]
    {
        if (! proc.hasCabIr()) { chooseCabIr(); return; }
        juce::PopupMenu menu;
        menu.addSectionHeader ("Gabinete: "_u + proc.getCabIrName());
        menu.addItem (1, "Trocar arquivo IR..."_u);
        menu.addItem (2, "Esquecer IR"_u);
        juce::Component::SafePointer<MilionEditor> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (cabIrButton), [safe] (int r)
        {
            if (safe == nullptr) return;
            if (r == 1) safe->chooseCabIr();
            if (r == 2) safe->proc.forgetCabIr();
        });
    };
    panels.back()->headerExtra (cabIrButton, 40);
    panel ("Modulação"_u, id::chOn).editable ([this] { openManual (Manual::Modulation); });
    buildModulationPanel (*panels.back());
    // Punch e dobra ficam em blocos separados na Mix (a dobra é espaço; o punch, corpo).
    // Os dois abrem a mesma tela de edição.
    panel ("Punch", id::punchOn).editable ([this] { openManual (Manual::PunchDoubler); })
        .knob (id::punchAmount, "Punch").knob (id::punchDrive, "Pressão"_u);
    panel ("Delay", id::dlyOn).editable ([this] { showPage (DelayPage); });
    buildDelayPanel (*panels.back());
    panel ("Reverb", id::rvbOn).editable ([this] { showPage (ReverbPage); });
    buildReverbPanel (*panels.back());
    panel ("Saída"_u).editable ([this] { openManual (Manual::Output); });
    buildOutputPanel (*panels.back());
    panels.back()->meter (&limMeter);
    // Entra no fim da lista para não mudar os índices dos outros painéis.
    panel ("Nivelador e respiração"_u).editable ([this] { openManual (Manual::Rider); });
    buildRiderPanel (*panels.back());
    panels.back()->meter (&breathMeter);
    panel ("Dobra", id::dblOn).editable ([this] { openManual (Manual::PunchDoubler); })
        .knob (id::dblAmount, "Dobra").knob (id::dblWidth, "Estéreo"_u).knob (id::dblDetune, "Desafinar").knob (id::dblDelay, "Atraso");
    panels[5]->setListenToggle (id::dsListen);
    panels[14]->setListenToggle (id::breathListen);

    // Na Mix cada bloco mostra só os ajustes principais; o resto fica no gráfico do bloco (e na aba EQ).
    enum { Entrada = 0, Limpeza, Ruido, EqCorretivo, Compressor, DeEsser, Tom, Textura, Amp, Modulacao, Punch, Delay, Reverb, Saida, Rider, Dobra };
    panels[Entrada]->setSecondary ({ id::micAmount, id::gtrAmount });
    panels[Limpeza]->setSecondary ({ id::hpfSlope, id::popAmount, id::popFreq, id::humFreq });
    panels[Ruido]->setSecondary ({ id::dnSensitivity, id::gateAuto, id::gateThresh, id::gateRange });
    panels[EqCorretivo]->setSecondary ({ id::mudFreq, id::mudQ, id::nasalFreq, id::nasalQ });
    panels[Compressor]->setSecondary ({ id::compAttack, id::compRelease, id::compKnee, id::compAutoRelease, id::compAutoMakeup, id::compScHpf });
    panels[DeEsser]->setSecondary ({ id::dsListen, id::dsMode });
    panels[Tom]->setSecondary ({ id::presQ, id::warmthFreq, id::presFreq, id::airFreq });
    panels[Textura]->setSecondary ({ id::gritFreq, id::gritWidth, id::gritCharacter, id::gritDynamic });
    panels[Amp]->setSecondary ({ id::ampMid, id::ampLevel, id::ampCab });
    panels[Modulacao]->setSecondary ({ id::chDepth, id::chWidth });
    panels[Dobra]->setSecondary ({ id::dblDetune, id::dblDelay });
    panels[Delay]->setSecondary ({ id::dlyPingPong, id::dlyDuck, id::dlyHP, id::dlyLP });
    panels[Reverb]->setSecondary ({ id::rvbPredelay, id::rvbSize, id::rvbDamp, id::rvbLowCut, id::rvbBassMult, id::rvbHighMult, id::rvbMod, id::rvbDuck });
    panels[Rider]->setSecondary ({ id::riderRange, id::riderSpeed, id::riderMusic, id::breathSens, id::breathListen });
    // A modulação é pouco usada na voz: fica recolhida até ser ligada ou aberta.
    panels[Modulacao]->setCollapsible (true);
    panels[Modulacao]->onCollapseChanged = [this] { resized(); };

    // Maiúsculas escritas à mão: o toUpperCase do JUCE não converte o "ç".
    static const char* const columnNames[] = { "1 · LIMPAR", "2 · CONTROLAR", "3 · TIMBRE", "4 · ESPAÇO", "5 · SAÍDA" };
    for (int c = 0; c < 5; ++c)
    {
        auto& l = mixColumnLabels[c];
        l.setText (juce::String::fromUTF8 (columnNames[c]), juce::dontSendNotification);
        l.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        l.setColour (juce::Label::textColourId, colours::dim);
        mixPage.addAndMakeVisible (l);
    }
    metersTitle.setText ("MEDIDORES", juce::dontSendNotification);
    metersTitle.setFont (juce::FontOptions (11.5f, juce::Font::bold));
    metersTitle.setColour (juce::Label::textColourId, colours::dim);
    mixPage.addAndMakeVisible (metersTitle);
    for (auto* mt : { &mixIn, &mixOut, &mixComp, &mixLim }) mixPage.addAndMakeVisible (*mt);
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
            proc.useManualTuning();
    };
    snapButton.onClick = [this] { pitchEditor.snapToScale(); };
    resetButton.onClick = [this] { pitchEditor.resetTargets(); };
    clearButton.onClick = [this] { pitchEditor.clearAll(); };

    // Desfazer/Refazer das edições de notas e macro "Corrigir centro".
    for (auto* b : { &undoEditButton, &redoEditButton, &centerButton }) pitchPage.addAndMakeVisible (*b);
    undoEditButton.setTooltip ("Desfaz a última edição das notas (Cmd+Z)."_u);
    redoEditButton.setTooltip ("Refaz a edição desfeita (Cmd+Shift+Z)."_u);
    undoEditButton.onClick = [this] { pitchEditor.undo(); };
    redoEditButton.onClick = [this] { pitchEditor.redo(); };
    pitchEditor.onHistoryChanged = [this] { updateEditHistoryButtons(); };
    updateEditHistoryButtons();
    centerSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    centerSlider.setRange (0, 100, 1);
    centerSlider.setTextValueSuffix (" %");
    centerSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 18);
    centerSlider.setValue (100, juce::dontSendNotification);
    centerSlider.setTooltip ("Quanto aproximar o centro das notas da nota da escala: 100% = no centro, 50% = metade do caminho."_u);
    pitchPage.addAndMakeVisible (centerSlider);
    centerButton.setTooltip ("Aproxima o centro de cada nota (selecionadas ou todas) da nota da escala mais próxima, na porcentagem ao lado."_u);
    centerButton.onClick = [this] { pitchEditor.correctCenter ((float) centerSlider.getValue() / 100.f); };
    {
        using F = milion::ui::PitchEditor::NoteField;
        struct Def { const char* name; double lo, hi, step, def; const char* suffix; juce::String tip; };
        const Def defs[] = {
            { "Deriva", 0, 100, 1, 30, " %", "Deriva: os deslizes lentos da altura dentro da nota. 0% mantém como cantou, 100% centra tudo na nota (o vibrato tem o controle dele)."_u },
            { "Vibrato", 0, 200, 1, 100, " %", "Vibrato: a oscilação rápida da altura. 100% = como cantou, 0% = reto, 200% = o dobro."_u },
            { "Volume", -12, 12, 0.1, 0, " dB", "Volume da nota (selecionadas ou todas)."_u },
            { "Formante", -6, 6, 0.1, 0, " st", "Formante da nota: timbre mais escuro (negativo) ou mais claro (positivo), sem mudar a altura. Soma com o Formante geral."_u } };
        for (int k = 0; k < 4; ++k)
        {
            auto& sl = noteSliders[(size_t) k];
            const auto& d = defs[k];
            sl.setSliderStyle (juce::Slider::LinearHorizontal);
            sl.setRange (d.lo, d.hi, d.step);
            sl.setTextValueSuffix (d.suffix);
            sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 18);
            sl.setValue (d.def, juce::dontSendNotification);
            sl.setDoubleClickReturnValue (true, d.def);
            sl.setTooltip (d.tip);
            const auto f = (F) k;
            const double scale = (k <= 1) ? 0.01 : 1.0;
            sl.onValueChange = [this, f, scale, k]
            {
                const double v = noteSliders[(size_t) k].getValue() * scale;
                pitchEditor.setFieldForSelection (f, (float) v);
            };
            auto& lb = noteSliderLabels[(size_t) k];
            lb.setText (juce::String::fromUTF8 (d.name), juce::dontSendNotification);
            lb.setFont (juce::FontOptions (11.5f));
            lb.setColour (juce::Label::textColourId, colours::dim);
            lb.setTooltip (d.tip);
            pitchPage.addAndMakeVisible (sl);
            pitchPage.addAndMakeVisible (lb);
        }
        pitchEditor.onSelectionChanged = [this] { refreshNoteSliders(); };
    }
    flattenLabel.setText ("Notas (selecionadas ou todas)"_u, juce::dontSendNotification);
    flattenLabel.setFont (juce::FontOptions (12.f));
    liveLabel.setFont (juce::FontOptions (16.f, juce::Font::bold));
    liveLabel.setColour (juce::Label::textColourId, colours::amber);
    liveLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff1a1512));
    liveLabel.setColour (juce::Label::outlineColourId, colours::panelEdge);
    liveLabel.setJustificationType (juce::Justification::centred);
    for (auto* c : std::initializer_list<juce::Component*> { &flattenLabel, &liveLabel }) pitchPage.addAndMakeVisible (*c);
    addChildComponent (pitchPage);

    // ---------------- Página Harmonias
    harmPanel = std::make_unique<ModulePanel> (s, "Harmonias", id::harmOn);
    harmPanel->combo (id::harmMode, true).combo (id::pitchKey).combo (id::pitchScale);
    harmPage.addAndMakeVisible (*harmPanel);
    for (size_t k = 0; k < voicePanels.size(); ++k)
    {
        const auto& ids = id::harmonyVoices()[k];
        auto& vp = voicePanels[k];
        vp = std::make_unique<ModulePanel> (s, juce::String (k + 2) + "ª voz"_u, ids.on);
        vp->combo (ids.interval, true)
            .knob (ids.level, "Volume").knob (ids.pan, "Pan").knob (ids.formant, "Formante").knob (ids.humanize, "Humanizar");
        auto& solo = soloButtons[k];
        solo.setButtonText ("Solo");
        solo.setTooltip ("Toca só esta voz, sem a voz principal e sem as outras. Clique de novo para voltar."_u);
        const auto mode = (milion::dsp::HarmonyListen) ((int) milion::dsp::HarmonyListen::Solo2 + (int) k);
        solo.onClick = [this, mode] { proc.setHarmonyListen (proc.getHarmonyListen() == mode ? milion::dsp::HarmonyListen::Normal : mode); };
        vp->headerExtra (solo, 42);
        harmPage.addAndMakeVisible (*vp);
    }
    onlyHarmButton.setTooltip ("Tira a voz principal e deixa só as vozes extras, para conferir as harmonias. "
                               "Não fica salvo no preset nem no projeto. Clique de novo para voltar."_u);
    onlyHarmButton.onClick = [this]
    {
        using milion::dsp::HarmonyListen;
        proc.setHarmonyListen (proc.getHarmonyListen() == HarmonyListen::OnlyHarmonies ? HarmonyListen::Normal : HarmonyListen::OnlyHarmonies);
    };
    for (auto* b : std::initializer_list<juce::TextButton*> { &onlyHarmButton, &soloButtons[0], &soloButtons[1], &soloButtons[2] })
    {
        b->setClickingTogglesState (false);
        b->setColour (juce::TextButton::buttonOnColourId, colours::amber);
        b->setColour (juce::TextButton::textColourOnId, juce::Colour (0xff1a1512));
    }
    harmPage.addAndMakeVisible (onlyHarmButton);
    harmLive.setFont (juce::FontOptions (15.f, juce::Font::bold));
    harmLive.setColour (juce::Label::textColourId, colours::amber);
    harmLive.setColour (juce::Label::backgroundColourId, juce::Colour (0xff1a1512));
    harmLive.setColour (juce::Label::outlineColourId, colours::panelEdge);
    harmLive.setJustificationType (juce::Justification::centred);
    harmHelp.setFont (juce::FontOptions (12.5f));
    harmHelp.setColour (juce::Label::textColourId, colours::dim);
    harmHelp.setJustificationType (juce::Justification::topLeft);
    harmHelp.setText ("Como usar:\n"
                      "1. Ligue as Harmonias e confira o Tom e a Escala da música (são os mesmos da Afinação, na aba Estúdio; o Analisar também acerta).\n"
                      "2. Em cada voz, escolha o intervalo: 3ª acima e 5ª acima formam o coro clássico; 3ª abaixo ou oitava abaixo dão corpo.\n"
                      "3. Abra as vozes no estéreo com o Pan e deixe-as um pouco mais baixas que a voz principal.\n"
                      "4. Formante e Humanizar fazem cada voz soar como outra pessoa (timbre, leve atraso e desafinação próprios).\n\n"
                      "Modo MIDI: as notas seguradas no teclado viram as vozes (da mais grave para a mais aguda). "
                      "Precisa de uma DAW que mande MIDI para efeitos (VST3 ou o app independente); no GarageBand use o modo Escala.\n\n"
                      "Onde entram: na linha do tempo embaixo, escolha Faixa toda ou marque os trechos de cada voz na faixa dela (clique ou arraste; Alt/Option livre; duplo clique apaga; Ctrl/Cmd+Z desfaz). "
                      "Clique na régua para ouvir (grave a voz antes com Gravar voz).\n\n"
                      "As vozes passam pelo EQ, compressor e reverb junto com a voz principal. Funciona melhor com uma nota por vez.\n\n"
                      "Para conferir: \"Ouvir só as harmonias\" tira a sua voz, e o Solo de cada bloco toca só aquela voz."_u,
                      juce::dontSendNotification);
    harmPage.addAndMakeVisible (harmView);
    harmPage.addAndMakeVisible (harmSections);
    harmSections.onRecord = [this] (bool b) { pitchEditor.setRecording (b); };
    harmSections.isRecording = [this] { return pitchEditor.isRecording(); };
    harmPage.addAndMakeVisible (harmLive);
    harmPage.addAndMakeVisible (harmHelp);
    addChildComponent (harmPage);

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
    refHelpVoice = juce::String ("1. Carregue um áudio de voz ou violão com o som que você quer (WAV, AIFF, MP3, M4A).\n"
                     "2. Clique em \"Igualar minha faixa\" e dê play num trecho com som: o Milion ouve 20 s.\n"
                     "3. Ele ajusta o EQ de referência, a compressão, o ambiente, a largura e o 'S'.\n"
                     "Use a Intensidade para dosar. \"Desfazer\" (no topo) volta tudo.\n\n"
                     "A referência aproxima a sonoridade (brilho, corpo, compressão, espaço). "
                     "O timbre e o jeito de cantar continuam sendo os seus."_u);
    refHelp.setText (refHelpVoice, juce::dontSendNotification);
    loadRefButton.onClick = [this] { chooseReference(); };
    matchButton.onClick = [this]
    {
        if (! proc.refProfile.valid) { analysisSummary = "Carregue uma referência primeiro."_u; return; }
        proc.startOwnCapture();
        analysisSummary = "Ouvindo a sua faixa: dê play num trecho com som (20 s)."_u;
    };
    addChildComponent (refPage);

    // ---------------- Página Separar
    addChildComponent (separatePage);
    separatePage.onTuneVoice = [this] { tuneSeparatedVoice(); };
    separatePage.onExportTuned = [this] { exportTunedVoice(); };
    backingToggle.setButtonText ("Violão junto na prévia"_u);
    backingToggle.setToggleState (true, juce::dontSendNotification);
    backingToggle.setTooltip ("Toca o violão separado junto com a voz quando você ouve a prévia (clicando na régua)."_u);
    backingVolume.setSliderStyle (juce::Slider::LinearHorizontal);
    backingVolume.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    backingVolume.setRange (0.0, 1.5, 0.01);
    backingVolume.setValue (1.0, juce::dontSendNotification);
    backingVolume.setTooltip ("Volume do violão na prévia."_u);
    auto pushBacking = [this] { proc.setPreviewBackingGain (backingToggle.getToggleState() ? (float) backingVolume.getValue() : 0.0f); };
    backingToggle.onClick = pushBacking;
    backingVolume.onValueChange = pushBacking;
    pitchPage.addChildComponent (backingToggle);
    pitchPage.addChildComponent (backingVolume);
    addChildComponent (simplePage);

    // ---------------- Página EQ visual
    eqPage.addAndMakeVisible (eqGraph);
    eqMainPanel = std::make_unique<ModulePanel> (s, "EQ visual", id::veqOn);
    eqPage.addAndMakeVisible (*eqMainPanel);
    for (int b = 0; b < kVeqBands; ++b)
    {
        auto pnl = std::make_unique<ModulePanel> (s, "Banda " + juce::String (b + 1), veqId (b, VeqField::On));
        pnl->combo (veqId (b, VeqField::Type), true)
            .knob (veqId (b, VeqField::Freq), "Freq").knob (veqId (b, VeqField::Gain), "Ganho").knob (veqId (b, VeqField::Q), "Q")
            .knob (veqId (b, VeqField::Thresh), "Limiar");
        // Banda dinâmica: o botão "Din" no cabeçalho; o Limiar só aparece com ela ligada.
        auto dyn = std::make_unique<ParamToggle> (s, veqId (b, VeqField::Dyn), "Din");
        pnl->headerExtra (*dyn, 46);
        pnl->setKnobMinWidth (42);
        eqDynToggles.push_back (std::move (dyn));
        eqPage.addAndMakeVisible (*pnl);
        eqBandPanels.push_back (std::move (pnl));
    }
    analyzerLabel.setText ("Analisador", juce::dontSendNotification);
    analyzerLabel.setFont (juce::FontOptions (12.f));
    analyzerLabel.setJustificationType (juce::Justification::centredRight);
    analyzerLabel.setColour (juce::Label::textColourId, colours::dim);
    analyzerBox.addItemList ({ "Desligado", "Depois do EQ", "Antes e depois" }, 1);
    analyzerBox.setSelectedItemIndex (eqGraph.analyzerMode(), juce::dontSendNotification);
    analyzerBox.setTooltip ("O que o espectro do fundo mostra: o som que sai do EQ visual e, se quiser, também o que entra nele."_u);
    analyzerBox.onChange = [this] { eqGraph.setAnalyzerMode (analyzerBox.getSelectedItemIndex()); };
    eqResetButton.setTooltip ("Volta as 6 bandas livres para o ponto de partida (ganho 0). Não mexe nos blocos da aba Mix."_u);
    eqResetButton.onClick = [this] { resetVisualEq(); };
    for (auto* c : std::initializer_list<juce::Component*> { &analyzerLabel, &analyzerBox, &eqResetButton }) eqPage.addAndMakeVisible (*c);
    addChildComponent (eqPage);
    buildStudioScreens();

    // Janela redimensionável pelo canto de baixo à direita; abre no tamanho do projeto ou no último usado.
    // (O tamanho é lido antes de ligar os limites: o resized() já grava o tamanho no projeto.)
    {
        const auto sz = milion::ui::window::initial (proc.editorWidth.load(), proc.editorHeight.load());
        setSize (sz.x, sz.y);
    }
    setResizable (true, true);
    setResizeLimits (milion::ui::window::minW, milion::ui::window::minH, milion::ui::window::maxW, milion::ui::window::maxH);
    showPage (0);
    // Já abre no modo certo, sem esperar o primeiro tique do timer.
    applyModeUi ((int) proc.apvts.getRawParameterValue (id::source)->load());
    updateDependentControls();
    startTimerHz (24);
}

MilionEditor::~MilionEditor()
{
    stopTimer();
    milion::ui::window::saveLast (getWidth(), getHeight());
    setLookAndFeel (nullptr);
}

const std::vector<int>& MilionEditor::studioOrder()
{
    static const std::vector<int> order { PitchPage, CompPage, EqPage, DeEsserPage, DelayPage, ReverbPage };
    return order;
}

StudioScreen* MilionEditor::getStudioScreen (int pg) const
{
    switch (pg)
    {
        case CompPage:    return compScreen.get();
        case DeEsserPage: return dsScreen.get();
        case DelayPage:   return dlyScreen.get();
        case ReverbPage:  return rvbScreen.get();
        default:          return nullptr;
    }
}

void MilionEditor::buildStudioScreens()
{
    auto& s = proc.apvts;
    {
        auto pnl = std::make_unique<ModulePanel> (s, "Compressor", id::compOn);
        buildCompressorPanel (*pnl);
        pnl->setControlVisible (id::compStyle, false); // o estilo fica nos ladrilhos ao lado
        compScreen = std::make_unique<StudioScreen> (std::make_unique<CompressorGraph> (proc), std::move (pnl));
        compScreen->setChoices (std::make_unique<ChoiceGrid> (s, id::compStyle, std::vector<ChoiceGrid::Item> {
            { "Limpo", "transparente" }, { "Óptico"_u, "solta macio" }, { "Vintage", "com cor" },
            { "FET", "rápido, firme"_u }, { "Bus / Glue", "cola o som" }, { "Limitador de voz", "segura picos" } }, 3), "Estilo");
        compScreen->setHistory (std::make_unique<LiveHistory>(),
                                std::make_unique<BarMeters> (std::vector<BarMeters::Bar> { { "IN", false, 60.f, colours::ok },
                                                                                          { "GR", true, 18.f, colours::ember },
                                                                                          { "OUT", false, 60.f, colours::amber } }));
        compScreen->getHistory()->setLevelLine ([this] { return proc.apvts.getRawParameterValue (id::compThresh)->load(); });
    }
    {
        auto pnl = std::make_unique<ModulePanel> (s, "De-esser", id::dsOn);
        buildDeEsserPanel (*pnl);
        pnl->setListenToggle (id::dsListen);
        pnl->setControlVisible (id::dsMode, false);
        dsScreen = std::make_unique<StudioScreen> (std::make_unique<DeEsserGraph> (proc), std::move (pnl));
        dsScreen->setChoices (std::make_unique<ChoiceGrid> (s, id::dsMode, std::vector<ChoiceGrid::Item> {
            { "Só agudos"_u, "baixa só o chiado"_u }, { "Banda inteira", "baixa tudo junto" } }, 2), "Modo");
        dsScreen->setHistory (std::make_unique<LiveHistory>(),
                              std::make_unique<BarMeters> (std::vector<BarMeters::Bar> { { "IN", false, 60.f, colours::ok },
                                                                                        { "GR", true, 12.f, colours::ember } }));
        dsScreen->getHistory()->setLevelLine ([this] { return proc.apvts.getRawParameterValue (id::dsThresh)->load(); });
    }
    {
        auto pnl = std::make_unique<ModulePanel> (s, "Delay", id::dlyOn);
        buildDelayPanel (*pnl);
        pnl->setControlVisible (id::dlyMode, false);
        dlyScreen = std::make_unique<StudioScreen> (std::make_unique<DelayGraph> (proc), std::move (pnl));
        dlyScreen->setChoices (std::make_unique<ChoiceGrid> (s, id::dlyMode, std::vector<ChoiceGrid::Item> {
            { "Digital", "limpo, exato" }, { "Fita", "quente, oscila" }, { "Analógico"_u, "escuro, macio" }, { "Reverso", "ao contrário"_u } }, 2), "Tipo");
        dlyScreen->setHint ("As repetições seguem o andamento da DAW com Sincronizar ligado. "
                            "Ducking abaixa o eco enquanto o som principal toca e solta nas pausas."_u);
    }
    {
        auto pnl = std::make_unique<ModulePanel> (s, "Reverb", id::rvbOn);
        buildReverbPanel (*pnl);
        pnl->setControlVisible (id::rvbType, false);
        rvbScreen = std::make_unique<StudioScreen> (std::make_unique<ReverbGraph> (proc), std::move (pnl));
        rvbScreen->setChoices (std::make_unique<ChoiceGrid> (s, id::rvbType, std::vector<ChoiceGrid::Item> {
            { "Plate", "denso e liso" }, { "Sala", "pequena, perto" }, { "Hall", "grande, aberto" },
            { "Câmara"_u, "escura, quente" }, { "Ambiente", "só o ar"_u }, { "Catedral", "enorme" },
            { "Mola", "vintage" }, { "Shimmer", "brilho no ar" }, { "Gated", "anos 80" } }, 3), "Tipo de espaço"_u);
        rvbScreen->setHint ("Cauda grave e Cauda aguda mudam quanto cada faixa demora para sumir em relação ao Decaimento. "
                            "No GarageBand, deixe os envios Master Echo e Reverb desligados: o reverb vem daqui."_u);
    }
    for (auto* sc : { compScreen.get(), dsScreen.get(), dlyScreen.get(), rvbScreen.get() }) addChildComponent (*sc);
}

void MilionEditor::showPage (int pg)
{
    page = pg;
    if (manual.isVisible()) manual.close();
    mixPage.setVisible (pg == MixPage);
    pitchPage.setVisible (pg == PitchPage);
    refPage.setVisible (pg == RefPage);
    eqPage.setVisible (pg == EqPage);
    simplePage.setVisible (pg == SimplePage);
    harmPage.setVisible (pg == HarmPage);
    separatePage.setVisible (pg == SeparatePage);
    if (pg != SeparatePage) separatePage.stopPlayback();
    for (int sp : { CompPage, DeEsserPage, DelayPage, ReverbPage })
        if (auto* sc = getStudioScreen (sp)) sc->setVisible (pg == sp);
    const bool studio = isStudioPage (pg);
    if (studio) lastStudioPage = pg;
    const auto& order = studioOrder();
    studioStrip.setSelected ((int) (std::find (order.begin(), order.end(), pg) - order.begin()));
    const bool stripChanged = studioStrip.isVisible() != studio;
    studioStrip.setVisible (studio);
    studioTab.setToggleState (studio, juce::dontSendNotification);
    harmTab.setToggleState (pg == HarmPage, juce::dontSendNotification);
    mixTab.setToggleState (pg == MixPage, juce::dontSendNotification);
    refTab.setToggleState (pg == RefPage, juce::dontSendNotification);
    sepTab.setToggleState (pg == SeparatePage, juce::dontSendNotification);
    simpleTab.setToggleState (pg == SimplePage, juce::dontSendNotification);
    if (stripChanged) resized();
    if (pg == PitchPage) pitchEditor.grabKeyboardFocus();
}

void MilionEditor::applyModeUi (int mode)
{
    if (mode == shownMode) return;
    shownMode = mode;
    const bool guitar = mode == 1;
    const bool voiceOnly = mode == 0; // afinação, harmonias e de-breath são da voz sozinha
    // Índices na ordem em que os painéis foram criados.
    enum { Entrada = 0, Limpeza, Ruido, EqCorretivo, Compressor, DeEsser, Tom, Textura, Amp, Modulacao, Punch, Delay, Reverb, Saida, Rider };
    auto& pe = *panels[Entrada];
    for (auto pid : { id::gtrString, id::gtrPickup, id::gtrAmount }) pe.setControlVisible (pid, guitar);
    for (auto pid : { id::popOn, id::popAmount, id::popFreq }) panels[Limpeza]->setControlVisible (pid, ! guitar);
    panels[DeEsser]->setTitle (guitar ? "Ruído de cordas"_u : "De-esser");
    panels[Textura]->setTitle (guitar ? "Saturação"_u : "Rouquidão"_u);
    panels[Entrada]->setTitle (guitar ? "Entrada e captação"_u : "Entrada e microfone");
    // De-breath é só para voz; no violão o rider nivela as dinâmicas do toque.
    // Com voz e violão juntos ele também some (abaixaria o violão junto com a respiração).
    for (auto pid : { id::breathOn, id::breathListen, id::breathSens, id::breathGain }) panels[Rider]->setControlVisible (pid, voiceOnly);
    panels[Rider]->setTitle (voiceOnly ? "Nivelador e respiração"_u : "Nivelador");
    // O amp de guitarra não faz sentido na voz: some da tela (e o áudio também o ignora).
    panels[Amp]->setVisible (guitar);
    simplePage.setMode (mode);
    // Explicações (ⓘ) e dicas do mouse falam do instrumento no modo Violão/Guitarra.
    for (auto& pnl : panels) pnl->setGuitarMode (guitar);
    for (auto* pnl : { eqMainPanel.get(), refPanel.get() }) if (pnl != nullptr) pnl->setGuitarMode (guitar);
    for (auto& pnl : eqBandPanels) pnl->setGuitarMode (guitar);
    if (auto* mp = manual.getPanel()) mp->setGuitarMode (guitar);
    for (auto* sc : { compScreen.get(), dsScreen.get(), dlyScreen.get(), rvbScreen.get() }) if (sc != nullptr) sc->setGuitarMode (guitar);
    if (dsScreen != nullptr) dsScreen->getPanel().setTitle (guitar ? "Ruído de cordas"_u : "De-esser");
    studioStrip.setEntryVisible (0, voiceOnly); // a afinação é da voz sozinha
    studioStrip.setEntryName (3, guitar ? "Ruído de cordas"_u : juce::String ("De-esser"));
    refHelp.setText (guitar ? refHelpVoice.replace ("jeito de cantar", "jeito de tocar").replace ("a largura e o 'S'", "a largura e o chiado das cordas")
                            : refHelpVoice, juce::dontSendNotification);

    // A afinação e as harmonias são da voz sozinha: no violão e na voz com violão elas somem
    // (com o violão junto, puxariam as notas dele também).
    harmTab.setVisible (voiceOnly);
    if (! voiceOnly && page == PitchPage) showPage (EqPage);
    if (! voiceOnly && page == HarmPage) showPage (MixPage);
    if (! voiceOnly && lastStudioPage == PitchPage) lastStudioPage = EqPage;
    resized();
}

// Controles que não têm efeito no momento ficam apagados (continuam editáveis).
void MilionEditor::updateDependentControls()
{
    auto on = [this] (const char* pid) { return proc.apvts.getRawParameterValue (pid)->load() > 0.5f; };
    auto en = [] (ModulePanel& pnl, std::initializer_list<const char*> pids, bool b) { for (auto* pid : pids) pnl.setControlEnabled (pid, b); };
    enum { Entrada = 0, Limpeza, Ruido, EqCorretivo, Compressor, DeEsser, Tom, Textura, Amp, Modulacao, Punch, Delay, Reverb, Saida, Rider };
    en (*panels[Entrada], { id::micAmount }, (int) proc.apvts.getRawParameterValue (id::micProfile)->load() != 0);
    en (*panels[Entrada], { id::autoLevelTarget }, on (id::autoLevel));
    en (*panels[Entrada], { id::inGain }, ! on (id::autoLevel)); // o Ganho auto já acerta o volume
    en (*panels[Limpeza], { id::hpfFreq, id::hpfSlope }, on (id::hpfOn));
    en (*panels[Limpeza], { id::popAmount, id::popFreq }, on (id::popOn));
    en (*panels[Limpeza], { id::humFreq }, on (id::humOn));
    en (*panels[Ruido], { id::dnReduction, id::dnSensitivity, id::dnHiss }, on (id::dnOn));
    en (*panels[Ruido], { id::gateAuto, id::gateThresh, id::gateRange }, on (id::gateOn));
    // Modulação recolhida na voz enquanto estiver desligada, a não ser que a pessoa a abra.
    if (! panels[Modulacao]->wasToggledByUser())
        panels[Modulacao]->setCollapsed (shownMode == 0 && ! on (id::chOn));
    en (*panels[Delay], { id::dlyTime }, ! on (id::dlySync)); // sincronizado, vale a divisão
    en (*panels[Delay], { id::dlyDiv }, on (id::dlySync));
    en (*panels[Saida], { id::limCeiling }, on (id::limOn));
    en (*panels[Rider], { id::riderAmount, id::riderRange, id::riderSpeed, id::riderMusic }, on (id::riderOn));
    en (*panels[Rider], { id::breathSens, id::breathGain, id::breathListen }, on (id::breathOn));
}

// As macros da aba Simples agem por cima dos botões sem mexer neles: na aba Mix, um arco verde
// mostra o valor que realmente toca. Mesma conta do processador (dsp::Macros).
void MilionEditor::updateMacroGhosts()
{
    auto p = [this] (const char* pid) { return proc.apvts.getRawParameterValue (pid)->load(); };
    auto on = [&] (const char* pid) { return p (pid) > 0.5f; };
    const auto mc = milion::dsp::Macros::fromPercent (p (id::macroPresence), p (id::macroRasp), p (id::macroSpace),
                                                      p (id::macroBright), p (id::macroControl));
    using Opt = std::optional<double>;
    auto when = [] (bool active, double v) { return active ? Opt (v) : Opt(); };
    enum { Entrada = 0, Limpeza, Ruido, EqCorretivo, Compressor, DeEsser, Tom, Textura, Amp, Modulacao, Punch, Delay, Reverb, Saida, Rider };
    panels[EqCorretivo]->setGhost (id::mudGain, when (mc.presence > 0.f, mc.mudGainDb (p (id::mudGain))));
    panels[Tom]->setGhost (id::presGain, when (mc.presence != 0.f, mc.presGainDb (on (id::toneOn) ? p (id::presGain) : 0.f)));
    panels[Tom]->setGhost (id::airGain, when (mc.bright != 0.f, mc.airGainDb (on (id::toneOn) ? p (id::airGain) : 0.f)));
    panels[DeEsser]->setGhost (id::dsThresh, when (mc.bright > 0.f, mc.dsThreshDb (p (id::dsThresh))));
    const auto g = mc.grit (on (id::gritOn), p (id::gritDrive) / 100.f, p (id::gritBlend) / 100.f);
    panels[Textura]->setGhost (id::gritDrive, when (mc.rasp > 0.f, 100.0 * g.drive01));
    panels[Textura]->setGhost (id::gritBlend, when (mc.rasp > 0.f, 100.0 * g.blend01));
    const auto c = mc.comp (on (id::compOn), p (id::compThresh), p (id::compRatio));
    panels[Compressor]->setGhost (id::compThresh, when (mc.control > 0.f, c.threshDb));
    panels[Compressor]->setGhost (id::compRatio, when (mc.control > 0.f, c.ratio));
    const auto rv = mc.reverb (on (id::rvbOn), p (id::rvbMix) / 100.f, p (id::rvbDecay));
    panels[Reverb]->setGhost (id::rvbMix, when (mc.space > 0.f, 100.0 * rv.mix01));
    panels[Reverb]->setGhost (id::rvbDecay, when (mc.space > 0.f, rv.decayS));
    panels[Reverb]->setGhost (id::rvbDuck, when (mc.space > 0.f, 100.0 * mc.reverbDuck01 (p (id::rvbDuck) / 100.f)));
    panels[Delay]->setGhost (id::dlyMix, when (mc.space > 0.f && on (id::dlyOn), 100.0 * mc.delayMix01 (p (id::dlyMix) / 100.f)));
}

// Bandas do EQ visual: título curto e a cor do ponto no gráfico.
void MilionEditor::updateEqBandTitles()
{
    for (int b = 0; b < kVeqBands && b < (int) eqBandPanels.size(); ++b)
    {
        const int t = (int) proc.apvts.getRawParameterValue (veqId (b, VeqField::Type))->load();
        auto& pnl = *eqBandPanels[(size_t) b];
        // Título curto (o tipo aparece na caixa de escolha e a frequência no botão Freq): sempre cabe.
        pnl.setTitle ("Banda " + juce::String (b + 1));
        pnl.setAccent (eqBandColour (b));
        // Dinâmica só vale para sino e prateleiras; o Limiar aparece com ela ligada.
        const bool gainType = milion::dsp::VisualEq<kVeqBands>::usesGain (t);
        const bool dyn = proc.apvts.getRawParameterValue (veqId (b, VeqField::Dyn))->load() > 0.5f;
        pnl.setControlVisible (veqId (b, VeqField::Thresh), dyn && gainType);
        if (b < (int) eqDynToggles.size()) eqDynToggles[(size_t) b]->setEnabled (gainType);
    }
}

void MilionEditor::tuneSeparatedVoice()
{
    auto st = proc.separation.getStems();
    if (st == nullptr) return;
    if (proc.getSource() != milion::VoiceMode) setSource (milion::VoiceMode); // a afinação é do modo Voz
    // O violão toca junto na prévia; a pasta da separação segura o áudio (aliasing do shared_ptr).
    proc.setPreviewBacking (std::shared_ptr<const juce::AudioBuffer<float>> (st, &st->guitar), st->sampleRate);
    const float g = separatePage.guitarGain();
    backingToggle.setToggleState (g > 0.0f, juce::dontSendNotification);
    if (g > 0.0f) backingVolume.setValue (juce::jlimit (0.0, 1.5, (double) g), juce::dontSendNotification);
    proc.setPreviewBackingGain (g);
    if (proc.stemsInPitch != st || ! proc.hasRecordedVoice())
    {
        // Primeira vez com esta separação: põe a voz como "gravação" e detecta as notas.
        const auto mono = st->voiceMono();
        pitchEditor.loadVoice (mono.data(), (int) mono.size(), st->sampleRate);
        proc.stemsInPitch = st;
        analysisSummary = "Voz separada na Afinação: arraste as notas e clique na régua para ouvir (com o violão)."_u;
    }
    else analysisSummary = "A voz separada continua na Afinação com as suas edições."_u;
    proc.useManualTuning();
    backingToggle.setVisible (true);
    backingVolume.setVisible (true);
    showPage (PitchPage);
    resized();
}

void MilionEditor::exportTunedVoice()
{
    auto st = proc.separation.getStems();
    if (st == nullptr) return;
    if (proc.stemsInPitch != st || ! proc.hasRecordedVoice())
    {
        separatePage.setMessage ("Clique em \"Afinar a voz\" e ajuste as notas antes de exportar."_u);
        return;
    }
    proc.stopPreview();
    juce::AudioBuffer<float> tuned;
    juce::String err;
    if (! proc.renderTunedVoice (tuned)) err = "Não consegui gerar a voz afinada."_u;
    else if (proc.separation.saveTuned (tuned, separatePage.voiceGain(), separatePage.guitarGain(), err))
    {
        separatePage.setMessage ("Gravados \"Voz afinada.wav\" e \"Mix com a voz afinada.wav\" em "_u + st->folder.getFullPathName());
        return;
    }
    separatePage.setMessage (err);
}

void MilionEditor::setSource (int sIdx)
{
    proc.switchSource (sIdx);
}

void MilionEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);
    // Cabeçalho chapado com uma linha fina embaixo; barra de baixo um tom mais escura.
    g.setColour (colours::hairline);
    g.drawHorizontalLine (59, 0.f, (float) getWidth());
    g.setColour (juce::Colour (0xff0c0b0a));
    g.fillRect (getLocalBounds().removeFromBottom (26));
    g.setColour (colours::hairline);
    g.drawHorizontalLine (getHeight() - 27, 0.f, (float) getWidth());
    // Logotipo
    g.setColour (juce::Colour (0xffff7a3d));
    g.setFont (juce::FontOptions (23.f, juce::Font::bold).withKerningFactor (0.14f));
    g.drawText ("MILION", 18, 12, 140, 26, juce::Justification::centredLeft);
    g.setColour (colours::dim);
    g.setFont (fonts::title (8.f));
    g.drawFittedText (upperPt ("voz · violão · guitarra"_u), 19, 38, 118, 12, juce::Justification::centredLeft, 1, 0.8f);
    // Separadores entre os grupos de abas.
    g.setColour (colours::panelEdge);
    for (int x : tabSepX)
        if (x >= 0) g.fillRect (x, 20, 1, 20);
}

void MilionEditor::resized()
{
    // Guarda o tamanho no projeto (o arquivo do usuário é gravado ao fechar a janela).
    if (getWidth() > 0 && getHeight() > 0) { proc.editorWidth.store (getWidth()); proc.editorHeight.store (getHeight()); }
    auto r = getLocalBounds();
    if (presetConfirm != nullptr) presetConfirm->setBounds (r);
    auto head = r.removeFromTop (60).reduced (12, 14);
    // Esquerda: o que define o som (modo e preset). Centro: as abas. Direita: os assistentes e os medidores.
    head.removeFromLeft (130);
    voiceButton.setBounds (head.removeFromLeft (46));
    guitarButton.setBounds (head.removeFromLeft (108));
    bothButton.setBounds (head.removeFromLeft (96)); head.removeFromLeft (12);
    prevButton.setBounds (head.removeFromLeft (26)); head.removeFromLeft (2);
    presetButton.setBounds (head.removeFromLeft (140)); head.removeFromLeft (2);
    nextButton.setBounds (head.removeFromLeft (26)); head.removeFromLeft (4);
    saveButton.setBounds (head.removeFromLeft (62)); head.removeFromLeft (16);
    for (auto* t : { &simpleTab, &mixTab, &studioTab }) t->setBounds (head.removeFromLeft (t->idealWidth()));
    tabSepX[0] = head.getX() + 6; head.removeFromLeft (12);
    tabSepX[1] = -1;
    if (harmTab.isVisible()) { harmTab.setBounds (head.removeFromLeft (harmTab.idealWidth())); tabSepX[1] = head.getX() + 6; head.removeFromLeft (12); }
    refTab.setBounds (head.removeFromLeft (refTab.idealWidth()));
    sepTab.setBounds (head.removeFromLeft (sepTab.idealWidth())); head.removeFromLeft (6);
    analyseButton.setBounds (head.removeFromLeft (84)); head.removeFromLeft (4);
    undoAnalysisButton.setBounds (head.removeFromLeft (112)); head.removeFromLeft (10);
    // Medidores no que sobra à direita (numa janela larga eles não esticam além do razoável).
    auto meters = head.removeFromRight (std::min (head.getWidth(), 420));
    inMeter.setBounds (meters.removeFromTop (meters.getHeight() / 2).reduced (0, 2));
    outMeter.setBounds (meters.reduced (0, 2));

    {
        auto bar = r.removeFromBottom (26).reduced (14, 2);
        bar.removeFromRight (8); // espaço do canto de redimensionar
        lowLatencyButton.setBounds (bar.removeFromRight (130).reduced (0, 1));
        bar.removeFromRight (6);
        protection.setBounds (bar.removeFromRight (190).reduced (0, 1));
        statusInfo.setBounds (bar.removeFromRight (480).withTrimmedRight (8));
        keyButton.setBounds (bar.removeFromRight (150).reduced (0, 1)); bar.removeFromRight (8);
        status.setBounds (bar.withTrimmedRight (8));
    }

    if (studioStrip.isVisible()) studioStrip.setBounds (r.removeFromTop (40));
    auto body = r.reduced (8, 2);
    if (studioStrip.isVisible()) body.removeFromTop (6);
    for (auto* sc : { compScreen.get(), dsScreen.get(), dlyScreen.get(), rvbScreen.get() }) if (sc != nullptr) sc->setBounds (body);
    mixPage.setBounds (body);
    manual.setBounds (body);
    pitchPage.setBounds (body);
    refPage.setBounds (body);
    separatePage.setBounds (body);
    eqPage.setBounds (body);
    {
        // Em cima, a barra do EQ visual (liga/desliga, analisador e zerar); no meio, o gráfico; embaixo, as 6 bandas.
        auto eb = eqPage.getLocalBounds();
        auto bar = eb.removeFromTop (40);
        eqMainPanel->setBounds (bar);
        auto tools = bar.reduced (12, 0).withTrimmedRight (30).withY (bar.getY() + 6).withHeight (24); // na altura do título
        eqResetButton.setBounds (tools.removeFromRight (120)); tools.removeFromRight (10);
        analyzerBox.setBounds (tools.removeFromRight (160)); tools.removeFromRight (6);
        analyzerLabel.setBounds (tools.removeFromRight (76));
        auto bottom = eb.removeFromBottom (170);
        eqGraph.setBounds (eb.reduced (4));
        const int pw = bottom.getWidth() / kVeqBands;
        for (auto& pnl : eqBandPanels) pnl->setBounds (bottom.removeFromLeft (pw));
    }
    simplePage.setBounds (body);
    harmPage.setBounds (body);
    {
        auto hb = harmPage.getLocalBounds();
        auto side = hb.removeFromLeft (340);
        harmPanel->setBounds (side.removeFromTop (92));
        onlyHarmButton.setBounds (side.removeFromTop (34).reduced (8, 4));
        harmLive.setBounds (side.removeFromTop (70).reduced (6, 4));
        harmHelp.setBounds (side.reduced (12, 8));
        auto top = hb.removeFromTop (165);
        const int vw = top.getWidth() / (int) voicePanels.size();
        for (auto& vp : voicePanels) vp->setBounds (top.removeFromLeft (vw));
        harmSections.setBounds (hb.removeFromBottom (150));
        harmView.setBounds (hb.reduced (0, 2));
    }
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

    layoutMix();

    auto pb = pitchPage.getLocalBounds();
    auto side = pb.removeFromLeft (340);
    // Janela baixa (ou com a faixa Cadeia do Estúdio): tudo um pouco mais compacto, sem nada se espremer.
    const bool tight = side.getHeight() < 650;
    const int gap = tight ? 6 : 8, rowH = tight ? 21 : 24;
    const int manualNeed = tight ? 292 : 316; // botões e réguas da edição manual
    pitchPanel->setBounds (side.removeFromTop (tight ? 84 : 92));
    const int liveH = tight ? 36 : 46;
    const int knobsH = juce::jlimit (104, 124, (side.getHeight() - liveH - manualNeed) / 2);
    autoPanel->setBounds (side.removeFromTop (knobsH));
    adjPanel->setBounds (side.removeFromTop (knobsH));
    liveLabel.setBounds (side.removeFromTop (liveH).reduced (6, 4));
    manualPanel->setBounds (side);
    auto m = side.reduced (16, 10);
    m.removeFromTop (tight ? 24 : 26); // título do painel
    recordButton.setBounds (m.removeFromTop (tight ? 32 : 34)); m.removeFromTop (gap);
    auto row = m.removeFromTop (tight ? 26 : 28);
    snapButton.setBounds (row.removeFromLeft (row.getWidth() / 2).withTrimmedRight (4));
    resetButton.setBounds (row.withTrimmedLeft (4)); m.removeFromTop (gap);
    {
        auto r3 = m.removeFromTop (24);
        const int w3 = r3.getWidth() / 3;
        undoEditButton.setBounds (r3.removeFromLeft (w3).withTrimmedRight (4));
        redoEditButton.setBounds (r3.removeFromLeft (w3).withTrimmedLeft (2).withTrimmedRight (2));
        clearButton.setBounds (r3.withTrimmedLeft (4));
    }
    m.removeFromTop (gap);
    {
        auto rc = m.removeFromTop (26);
        centerButton.setBounds (rc.removeFromLeft (rc.getWidth() / 2).withTrimmedRight (4));
        centerSlider.setBounds (rc.withTrimmedLeft (4));
    }
    m.removeFromTop (tight ? 8 : 14);
    flattenLabel.setBounds (m.removeFromTop (18));
    for (size_t k = 0; k < noteSliders.size(); ++k)
    {
        auto r = m.removeFromTop (rowH);
        noteSliderLabels[k].setBounds (r.removeFromLeft (64));
        noteSliders[k].setBounds (r);
    }
    if (backingToggle.isVisible())
    {
        auto strip = pb.removeFromTop (30).reduced (8, 3);
        backingToggle.setBounds (strip.removeFromLeft (260));
        backingVolume.setBounds (strip.removeFromLeft (220));
    }
    pitchEditor.setBounds (pb.reduced (4));
}

void MilionEditor::refreshNoteSliders()
{
    using F = milion::ui::PitchEditor::NoteField;
    for (int k = 0; k < 4; ++k)
    {
        const double scale = k <= 1 ? 100.0 : 1.0;
        noteSliders[(size_t) k].setValue (pitchEditor.selectionField ((F) k) * scale, juce::dontSendNotification);
    }
}

void MilionEditor::updateEditHistoryButtons()
{
    undoEditButton.setEnabled (pitchEditor.canUndo());
    redoEditButton.setEnabled (pitchEditor.canRedo());
}

// Mix em 5 colunas na ordem do sinal: limpar, controlar, timbre, espaço e saída.
// Em cada coluna os blocos empilham pela altura que pedem; sobra ou falta é dividida entre eles.
void MilionEditor::layoutMix()
{
    enum { Entrada = 0, Limpeza, Ruido, EqCorretivo, Compressor, DeEsser, Tom, Textura, Amp, Modulacao, Punch, Delay, Reverb, Saida, Rider, Dobra };
    static const std::vector<int> columns[5] = { { Entrada, Limpeza, Ruido, EqCorretivo },
                                                 { Rider, Compressor, DeEsser },
                                                 { Amp, Tom, Textura, Punch },
                                                 { Dobra, Modulacao, Delay, Reverb },
                                                 { Saida } };
        auto mb = mixPage.getLocalBounds();
        int x = mb.getX();
    for (int c = 0; c < 5; ++c)
    {
        const int w = c == 4 ? mb.getRight() - x : mb.getWidth() / 5;
        auto col = juce::Rectangle<int> (x, mb.getY(), w, mb.getHeight());
        x += w;
        mixColumnLabels[c].setBounds (col.removeFromTop (20).withTrimmedLeft (10));

        std::vector<ModulePanel*> shown;
        for (int i : columns[c]) if (i < (int) panels.size() && panels[(size_t) i]->isVisible()) shown.push_back (panels[(size_t) i].get());
        if (c == 4)
        {
            // Saída no topo e os medidores logo abaixo.
            auto* out = shown.empty() ? nullptr : shown.front();
            if (out != nullptr) out->setBounds (col.removeFromTop (std::min (col.getHeight() / 2, out->preferredHeight (w) + 40)));
            col.removeFromTop (10);
            metersTitle.setBounds (col.removeFromTop (20).withTrimmedLeft (10));
            auto mr = col.reduced (14, 4);
            for (auto* mt : { &mixIn, &mixOut, &mixComp, &mixLim })
            {
                mt->setBounds (mr.removeFromTop (16));
                mr.removeFromTop (10);
            }
            continue;
        }
        std::vector<int> hs;
        int sum = 0, flexible = 0;
        for (auto* pnl : shown) { hs.push_back (pnl->preferredHeight (w)); sum += hs.back(); if (! pnl->isCollapsed()) flexible += hs.back(); }
        const int extra = col.getHeight() - sum;
        int y = col.getY();
        for (size_t i = 0; i < shown.size(); ++i)
        {
            int h = hs[i];
            if (! shown[i]->isCollapsed() && flexible > 0) h += extra * hs[i] / flexible;
            if (i + 1 == shown.size()) h = col.getBottom() - y;
            shown[i]->setBounds (col.getX(), y, w, std::max (36, h));
            y += h;
        }
    }
}

void MilionEditor::startNoiseLearn()
{
    if (proc.apvts.getRawParameterValue (id::dnOn)->load() < 0.5f)
        if (auto* prm = proc.apvts.getParameter (id::dnOn)) prm->setValueNotifyingHost (1.f);
    proc.learnNoise();
}

void MilionEditor::showCleanupLearnMenu()
{
    const bool guitar = proc.getSource() == 1;
    juce::PopupMenu menu;
    menu.addSectionHeader ("Toque o trecho com o problema e escolha:"_u);
    menu.addItem (LearnAll, guitar ? "Tudo de uma vez (zumbido e graves)"_u : "Tudo de uma vez (pop, zumbido e graves)"_u);
    menu.addSeparator();
    if (! guitar) menu.addItem (LearnPop, "Só o pop (trecho com \"p\" e \"b\" estourando)"_u);
    menu.addItem (LearnHum, "Só o zumbido (trecho com o zumbido da rede)"_u);
    menu.addItem (LearnRumble, "Só os graves (trecho com ronco ou a nota mais grave)"_u);
    menu.addItem (LearnNoise, "Só o ruído de fundo (2 s de um trecho sem voz)"_u, ! proc.isLowLatency());
    juce::Component::SafePointer<MilionEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (cleanLearnButton), [safe] (int r)
    {
        if (safe != nullptr && r > 0) safe->learnCleanup (r);
    });
}

void MilionEditor::learnCleanup (int item)
{
    using P = dsp::CleanupProblem;
    if (proc.cleanupLearner.isBusy()) return;
    if (item == LearnNoise)
    {
        if (proc.isLowLatency()) return;
        startNoiseLearn();
        analysisSummary = "Ouvindo o ruído de fundo: deixe tocar 2 s de um trecho SEM voz."_u;
        return;
    }
    const P problem = item == LearnPop ? P::Pop : item == LearnHum ? P::Hum : item == LearnRumble ? P::Rumble : P::All;
    proc.startCleanupLearn (problem);
    const juce::String what = problem == P::Pop ? "o pop"
                            : problem == P::Hum ? "o zumbido"
                            : problem == P::Rumble ? "os graves"
                            : "a limpeza";
    analysisSummary = "Ouvindo "_u + what + ": deixe tocar o trecho com o problema (até 10 s; clique em Parar para aprender antes)."_u;
}

void MilionEditor::timerCallback()
{
    if (backingToggle.isVisible() != proc.hasPreviewBacking())
    {
        backingToggle.setVisible (proc.hasPreviewBacking());
        backingVolume.setVisible (proc.hasPreviewBacking());
        resized();
    }
    auto& m = proc.meters;
    mixIn.setValue (m.inDb.load());
    mixOut.setValue (m.outDb.load());
    mixComp.setValue (m.compGr.load());
    mixLim.setValue (m.limGr.load());
    inMeter.setValue (m.inDb.load());
    outMeter.setValue (m.outDb.load());
    compMeter.setValue (m.compGr.load());
    dsMeter.setValue (m.dsGr.load());
    popMeter.setValue (m.popGr.load());
    limMeter.setValue (m.limGr.load());
    breathMeter.setValue (-m.breathDb.load());
    // Estúdio: LEDs da faixa Cadeia e a medição ao vivo das telas abertas.
    if (studioStrip.isVisible()) studioStrip.refresh();
    if (page == CompPage && compScreen != nullptr)
    {
        const float in = m.compInDb.load(), gr = m.compGr.load();
        compScreen->getHistory()->push (in, in - gr, gr);
        if (auto* bm = compScreen->getMeters()) { bm->set (0, in); bm->set (1, gr); bm->set (2, in - gr); }
    }
    if (page == DeEsserPage && dsScreen != nullptr)
    {
        const float in = m.inDb.load(), gr = m.dsGr.load();
        dsScreen->getHistory()->push (in, in - gr, gr);
        if (auto* bm = dsScreen->getMeters()) { bm->set (0, in); bm->set (1, gr); }
    }

    const int src = (int) proc.apvts.getRawParameterValue (id::source)->load();
    applyModeUi (src);
    updateDependentControls();
    if (page == MixPage) updateMacroGhosts();
    if (page == EqPage) updateEqBandTitles();
    {
        // Botão Aprender ruído: mostra o estado (ouvindo / com perfil / sem perfil).
        const bool learning = proc.isLearningNoise(), has = proc.hasNoiseProfile();
        const juce::String txt = learning ? "Ouvindo..."_u : has ? "Esquecer" : "Aprender";
        if (noiseLearnButton.getButtonText() != txt) noiseLearnButton.setButtonText (txt);
        noiseLearnButton.setEnabled (! learning && ! proc.isLowLatency());
        // Aprender da Limpeza: ouvindo (clique para parar), aprendendo, ou pronto para escolher.
        auto& cl = proc.cleanupLearner;
        cl.poll();
        const juce::String ctxt = cl.isCapturing() ? "Parar " + juce::String (juce::roundToInt (cl.progress() * 100)) + "%"
                                : cl.isAnalysing() ? juce::String ("Aprendendo") : juce::String ("Aprender ▾"_u);
        if (cleanLearnButton.getButtonText() != ctxt) cleanLearnButton.setButtonText (ctxt);
        cleanLearnButton.setEnabled (! cl.isAnalysing());
        cleanLearnButton.setTooltip (cl.isCapturing() ? "Ouvindo o trecho. Clique para parar e aprender com o que já ouviu."_u
                                                      : "Aprende a limpeza com o trecho que está tocando: tudo de uma vez ou só um problema (pop, zumbido, graves, ruído de fundo). "
                                                        "Vá até um trecho que tem o problema, dê play e escolha. \"Desfazer ajuste\" volta os controles."_u);
        dsp::CleanupLearnResult learned;
        if (cl.takeResult (learned)) analysisSummary = proc.applyCleanupLearn (learned);
        cabIrButton.setToggleState (proc.hasCabIr(), juce::dontSendNotification);
        cabIrButton.setTooltip (proc.hasCabIr() ? "Gabinete do arquivo: "_u + proc.getCabIrName() + ". Vale com o Gabinete em \"Arquivo (IR)\"."
                                                : "Carregar um gabinete de arquivo (IR .wav/.aiff, como os de caixas de guitarra)."_u);
        noiseLearnButton.setTooltip (has ? "O redutor usa o ruído aprendido como base. Clique para esquecer e voltar a medir sozinho."_u
                                         : "Toque 2 s de um trecho SEM voz (só o ruído de fundo) e clique: o redutor aprende esse ruído e o usa como base. Bom quando a gravação quase não tem pausas."_u);
    }
    voiceButton.setToggleState (src == 0, juce::dontSendNotification);
    guitarButton.setToggleState (src == 1, juce::dontSendNotification);
    bothButton.setToggleState (src == 2, juce::dontSendNotification);
    presetButton.setButtonText (proc.currentPresetName + (proc.isPresetModified() ? " *" : "") + "  ▾"_u);
    if (analyzerBox.getSelectedItemIndex() != eqGraph.analyzerMode())
        analyzerBox.setSelectedItemIndex (eqGraph.analyzerMode(), juce::dontSendNotification);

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
    keyButton.setVisible (! proc.keyCandidates.empty() && src == 0);
    if (keyButton.isVisible())
    {
        const int k = (int) proc.apvts.getRawParameterValue (id::pitchKey)->load();
        const int sc = (int) proc.apvts.getRawParameterValue (id::pitchScale)->load();
        keyButton.setButtonText ("Tom: " + keyLabel (k, sc) + juce::String (" ▾"_u));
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
    // Harmonias ao vivo
    if (page == 4)
    {
        harmView.poll();
        harmSections.poll();
        juce::String hl = det > 0 ? "Cantando: " + noteText (det) : juce::String ("Aguardando voz...");
        juce::String vs;
        for (int k = 0; k < 3; ++k)
        {
            const float hm = proc.harmonyMidi (k);
            if (hm > 0) vs << (vs.isEmpty() ? "" : "   ") << juce::String (k + 2) << "ª: "_u << noteText (std::round (hm));
        }
        if (det > 0) hl << "\n" << (vs.isNotEmpty() ? vs : juce::String ("(nenhuma voz soando)"));
        harmLive.setText (hl, juce::dontSendNotification);
    }
    {
        using milion::dsp::HarmonyListen;
        const auto hl = proc.getHarmonyListen();
        onlyHarmButton.setToggleState (hl == HarmonyListen::OnlyHarmonies, juce::dontSendNotification);
        for (size_t k = 0; k < soloButtons.size(); ++k)
        {
            soloButtons[k].setToggleState ((int) hl == (int) HarmonyListen::Solo2 + (int) k, juce::dontSendNotification);
            const bool voiceOn = proc.apvts.getRawParameterValue (id::harmonyVoices()[k].on)->load() > 0.5f;
            soloButtons[k].setAlpha (voiceOn ? 1.f : 0.45f);
        }
    }
    recordButton.setButtonText (pitchEditor.isRecording() ? "Parar e gerar notas" : "Gravar melodia");
    bool hasNotes = false;
    {
        const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
        hasNotes = ! proc.notes.notes.empty();
    }
    for (auto* c : std::initializer_list<juce::Component*> { &snapButton, &resetButton, &clearButton, &flattenLabel, &noteSliders[0], &noteSliders[1], &noteSliders[2], &noteSliders[3], &noteSliderLabels[0], &noteSliderLabels[1], &noteSliderLabels[2], &noteSliderLabels[3] })
        c->setEnabled (hasNotes);
    recordButton.setToggleState (pitchEditor.isRecording(), juce::dontSendNotification);

    const bool low = proc.isLowLatency();
    lowLatencyButton.setToggleState (low, juce::dontSendNotification);
    protection.refresh();
    const double latMs = 1000.0 * proc.currentLatencySamples() / std::max (1.0, proc.getSampleRateSafe());
    const bool listenS = proc.apvts.getRawParameterValue (id::dsListen)->load() > 0.5f && proc.apvts.getRawParameterValue (id::dsOn)->load() > 0.5f;
    const bool listenB = proc.apvts.getRawParameterValue (id::breathListen)->load() > 0.5f && proc.apvts.getRawParameterValue (id::breathOn)->load() > 0.5f && src == 0;
    const bool listenH = proc.isHarmonyListenActive();
    // Esquerda: a mensagem do momento (some depois de ~12 s). Direita: números fixos.
    const auto now = juce::Time::getMillisecondCounter();
    if (analysisSummary != lastSummary) { lastSummary = analysisSummary; summaryTime = now; }
    const bool busy = proc.assistant.isCapturing() || proc.assistant.isAnalysing() || proc.isCapturingOwn() || proc.cleanupLearner.isBusy();
    const bool fresh = analysisSummary.isNotEmpty() && (busy || now - summaryTime < 12000);
    juce::String st = listenS ? juce::String (src == 1 ? "Ouvindo só o ruído das cordas: desligue \"Ouvir 's'\" para voltar ao som normal."_u
                                                       : "Ouvindo só o 's': desligue \"Ouvir 's'\" para voltar ao som normal."_u)
                    : listenB ? juce::String ("Ouvindo só as respirações: desligue \"Ouvir respiração\" para voltar ao som normal."_u)
                    : listenH ? juce::String (proc.getHarmonyListen() == milion::dsp::HarmonyListen::OnlyHarmonies
                                                  ? "Ouvindo só as harmonias, sem a sua voz: clique em \"Ouvir só as harmonias\" para voltar."_u
                                                  : "Ouvindo só a "_u + juce::String ((int) proc.getHarmonyListen()) + "ª voz (Solo): clique no Solo de novo para voltar."_u)
                    : fresh ? analysisSummary
                    : analysisSummary.isEmpty() ? juce::String ("Dica: escolha um preset e clique em Analisar com a música tocando."_u)
                                                : juce::String();
    status.setColour (juce::Label::textColourId, listenS || listenB || listenH ? colours::amber : colours::dim);
    status.setText (st, juce::dontSendNotification);
    status.setTooltip (analysisSummary);

    juce::String info;
    if (proc.apvts.getRawParameterValue (id::riderOn)->load() > 0.5f)
        info << "Nivelador " << (m.riderDb.load() >= 0 ? "+" : "") << juce::String (m.riderDb.load(), 1) << " dB     ";
    info << "Ganho auto " << juce::String (m.autoGainDb.load(), 1) << " dB     "
         << "Ruído "_u << juce::roundToInt (m.noiseFloorDb.load()) << " dB     "
         << "Latência "_u << juce::roundToInt (latMs) << " ms";
    if (low && proc.apvts.getRawParameterValue (id::dnOn)->load() > 0.5f)
        info << " (redução de ruído pausada)"_u;
    statusInfo.setText (info, juce::dontSendNotification);
}

juce::PopupMenu MilionEditor::keyMenu() const
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Tons prováveis (da última análise)"_u);
    const int k = (int) proc.apvts.getRawParameterValue (id::pitchKey)->load();
    const int sc = (int) proc.apvts.getRawParameterValue (id::pitchScale)->load();
    int itemId = 1;
    for (const auto& c : proc.keyCandidates)
    {
        // A relativa tem as mesmas notas: mostrar as duas ajuda quem pensa no outro nome.
        const int relKey = c.scaleIndex == 1 ? (c.key + 9) % 12 : (c.key + 3) % 12;
        const int relScale = c.scaleIndex == 1 ? 2 : 1;
        const juce::String pct = juce::String (juce::roundToInt (c.coverage * 100)) + "% das notas";
        menu.addItem (itemId++, keyLabel (c.key, c.scaleIndex) + "   (" + pct + ")", true, k == c.key && sc == c.scaleIndex);
        menu.addItem (itemId++, "    ou " + keyLabel (relKey, relScale) + juce::String (", mesmas notas"), true, k == relKey && sc == relScale);
    }
    const int n = proc.assistant.keyHistoryCount();
    if (n > 1)
    {
        menu.addSeparator();
        menu.addItem (resetKeyItem, "Recomeçar a contagem do tom (soma "_u + juce::String (n) + juce::String (" análises)"_u));
    }
    return menu;
}

void MilionEditor::showKeyMenu()
{
    std::vector<std::pair<int, int>> choices;
    for (const auto& c : proc.keyCandidates)
    {
        choices.push_back ({ c.key, c.scaleIndex });
        choices.push_back (c.scaleIndex == 1 ? std::pair<int, int> { (c.key + 9) % 12, 2 } : std::pair<int, int> { (c.key + 3) % 12, 1 });
    }
    keyMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (keyButton),
        [this, choices] (int r)
        {
            if (r == resetKeyItem)
            {
                proc.assistant.resetKeyHistory();
                proc.keyCandidates.clear();
                analysisSummary = "Contagem do tom zerada: a próxima análise começa do zero."_u;
                return;
            }
            if (r < 1 || r > (int) choices.size()) return;
            const auto [key, scale] = choices[(size_t) (r - 1)];
            proc.chooseKey (key, scale);
            analysisSummary = "Tom escolhido: "_u + keyLabel (key, scale) + ".";
        });
}

// Presets do modo atual (Voz, Violão ou Voz e violão).
static bool isGuitarPreset (const Preset& p) { return presetMode (p) == GuitarMode; }

static int userPresetSource (const juce::File& f)
{
    if (auto xml = juce::XmlDocument::parse (f))
        for (auto* e : xml->getChildIterator())
            if (e->getStringAttribute ("id") == "source") return e->getIntAttribute ("value", 0);
    return 0;
}

void MilionEditor::showPresetMenu()
{
    const int mode = (int) proc.apvts.getRawParameterValue (id::source)->load();
    const bool guitar = mode == GuitarMode;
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
    else if (mode == BothMode)
    {
        // Voz e violão: poucos presets, todos no primeiro nível.
        menu.addSectionHeader ("Voz e violão"_u);
        for (size_t i = 0; i < list.size(); ++i)
            if (presetMode (list[i]) == BothMode) menu.addItem (item (i));
    }
    else
    {
        std::map<juce::String, juce::PopupMenu> cats;
        juce::StringArray order;
        for (size_t i = 0; i < list.size(); ++i)
        {
            if (presetMode (list[i]) != VoiceMode) continue;
            if (! order.contains (list[i].category)) order.add (list[i].category);
            cats[list[i].category].addItem (item (i));
        }
        for (auto& c : order) menu.addSubMenu (c, cats[c]);
    }

    // Presets do usuário, filtrados pelo modo em que foram salvos.
    juce::Array<juce::File> user;
    for (auto& f : userPresets())
        if (userPresetSource (f) == mode) user.add (f);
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
                                requestPresetChange ([this, f]
                                {
                                    if (proc.loadUserPresetFile (f)) proc.markPresetClean();
                                });
                                return;
                            }
                            requestPresetChange ([this, r]
                            {
                                proc.setCurrentProgram (r - 1);
                                proc.updateHostDisplay (juce::AudioProcessor::ChangeDetails().withProgramChanged (true));
                            });
                        });
}

void MilionEditor::stepPreset (int delta)
{
    // Anda só entre os presets do modo atual.
    const int mode = (int) proc.apvts.getRawParameterValue (id::source)->load();
    const auto& list = factoryPresets();
    std::vector<int> idx;
    for (size_t i = 0; i < list.size(); ++i)
        if (presetMode (list[i]) == mode) idx.push_back ((int) i);
    if (idx.empty()) return;
    int pos = -1;
    for (size_t k = 0; k < idx.size(); ++k) if (idx[k] == proc.getCurrentProgram()) pos = (int) k;
    const int n = (int) idx.size();
    pos = pos < 0 ? (delta > 0 ? 0 : n - 1) : (pos + delta + n) % n;
    const int target = idx[(size_t) pos];
    requestPresetChange ([this, target]
    {
        proc.setCurrentProgram (target);
        proc.updateHostDisplay (juce::AudioProcessor::ChangeDetails().withProgramChanged (true));
    });
}

void MilionEditor::requestPresetChange (std::function<void()> change)
{
    if (! proc.isPresetModified()) { change(); return; }
    pendingPresetChange = std::move (change);
    presetConfirm = std::make_unique<milion::ui::ConfirmPanel> ("Ajustes não salvos"_u,
        "Você mexeu no preset \""_u + proc.currentPresetName + "\" e ainda não salvou. "
        "Se trocar agora, esses ajustes se perdem."_u);
    presetConfirm->addButton ("Salvar antes", SaveFirst, true);
    presetConfirm->addButton ("Descartar e trocar", Discard);
    presetConfirm->addButton ("Cancelar", KeepEditing);
    presetConfirm->cancelId = KeepEditing;
    // Dentro da janela do plugin (não uma janela solta), cobrindo a tela até responder.
    presetConfirm->onChoice = [this] (int c) { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MilionEditor> (this), c]
                                                { if (safe != nullptr) safe->answerUnsavedPreset (c); }); };
    addAndMakeVisible (*presetConfirm);
    presetConfirm->setBounds (getLocalBounds());
    presetConfirm->grabKeyboardFocus();
}

void MilionEditor::answerUnsavedPreset (int choice)
{
    presetConfirm.reset();
    auto change = std::move (pendingPresetChange);
    pendingPresetChange = nullptr;
    if (change == nullptr) return;
    if (choice == Discard) change();
    else if (choice == SaveFirst) savePreset (std::move (change)); // troca só depois de salvar
}

void MilionEditor::savePreset (std::function<void()> afterSave)
{
    auto* w = new juce::AlertWindow ("Salvar preset", "Nome do preset:", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", proc.currentPresetName);
    w->addButton ("Salvar", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MilionEditor> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, afterSave] (int result)
    {
        if (result != 1 || safe == nullptr) return;
        const auto name = w->getTextEditorContents ("name").trim();
        if (name.isEmpty()) return;
        if (saveUserPreset (safe->proc.apvts, name))
        {
            safe->proc.currentPresetName = name;
            safe->proc.markPresetClean();
            safe->analysisSummary = "Preset salvo em " + userPresetFolder().getFullPathName();
            if (afterSave) afterSave();
        }
    }), true);
}

void MilionEditor::resetVisualEq()
{
    for (int b = 0; b < kVeqBands; ++b)
    {
        const auto& d = veqDefaults()[(size_t) b];
        const std::pair<VeqField, float> vals[] = { { VeqField::On, d.on ? 1.f : 0.f }, { VeqField::Type, (float) d.type },
                                                    { VeqField::Freq, d.freq }, { VeqField::Gain, 0.f }, { VeqField::Q, d.q } };
        for (auto& [f, v] : vals)
            if (auto* prm = proc.apvts.getParameter (veqId (b, f)))
            {
                prm->beginChangeGesture(); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); prm->endChangeGesture();
            }
    }
    analysisSummary = "Bandas do EQ visual zeradas."_u;
}

void MilionEditor::chooseCabIr()
{
    auto dir = MilionProcessor::cabIrFolder();
    dir.createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Escolha o gabinete (arquivo IR)"_u, dir, "*.wav;*.aif;*.aiff");
    juce::Component::SafePointer<MilionEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr) return;
                              const auto f = fc.getResult();
                              if (! f.existsAsFile()) return;
                              if (! safe->proc.loadCabIr (f))
                                  safe->analysisSummary = "Não deu para ler o IR "_u + f.getFileName() + " (use .wav ou .aiff).";
                          });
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
