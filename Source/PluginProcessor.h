#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include "Parameters.h"
#include "dsp/Dynamics.h"
#include "dsp/Denoiser.h"
#include "dsp/Pitch.h"
#include "dsp/Effects.h"
#include "dsp/Assistant.h"
#include "dsp/CleanupLearn.h"
#include "dsp/Amp.h"
#include "dsp/Preview.h"
#include "dsp/Match.h"
#include "dsp/VisualEq.h"
#include "dsp/Spectrum.h"
#include "dsp/Harmony.h"
#include "dsp/Macros.h"
#include "dsp/Rider.h"
#include "MicLibrary.h"
#include "SeparationSession.h"

class MilionProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::ValueTree::Listener
{
public:
    MilionProcessor();
    ~MilionProcessor() override { apvts.state.removeListener (this); cancelPendingUpdate(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Milion"; }
    bool acceptsMidi() const override { return true; } // modo MIDI das harmonias
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 6.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    milion::dsp::NoteStore notes;
    milion::dsp::PitchCapture capture;
    milion::dsp::Assistant assistant;
    // Aprender da Limpeza por problema (pop, zumbido, graves ou tudo de uma vez).
    milion::dsp::CleanupLearner cleanupLearner;
    void startCleanupLearn (milion::dsp::CleanupProblem problem) { cleanupLearner.start (problem, choice (milion::id::source) == 1); }
    // Aplica o que foi aprendido (só nos controles do problema pedido; "Desfazer ajuste" volta).
    juce::String applyCleanupLearn (const milion::dsp::CleanupLearnResult& r);

    // Medidores (lidos pela interface).
    // Compressor do Punch (compressão paralela) para uma "Pressão" de 0 a 1.
    static milion::dsp::Compressor::Settings punchSettings (float drive01)
    {
        milion::dsp::Compressor::Settings pc;
        pc.threshDb = -18.f - 24.f * drive01; pc.ratio = 8.f; pc.attackMs = 1.f; pc.releaseMs = 60.f; pc.kneeDb = 3.f;
        pc.autoMakeup = true; pc.makeupDb = 6.f * drive01; pc.autoRelease = false; pc.style = milion::dsp::Compressor::Clean;
        return pc;
    }

    struct Meters
    {
        std::atomic<float> inDb { -100 }, outDb { -100 }, compGr { 0 }, dsGr { 0 }, popGr { 0 }, limGr { 0 },
                           autoGainDb { 0 }, noiseFloorDb { -90 }, gateFloorDb { -90 }, gateThreshDb { -60 },
                           compInDb { -100 }, gateLevelDb { -100 }, riderDb { 0 }, breathDb { 0 };
        std::atomic<bool> gateOpen { false };
        // Proteção contra estouro (ficam acesos até a interface zerar):
        // clipped = a saída passou de 0 dBFS (só acontece com a proteção desligada);
        // saved = algo teria estourado e a proteção segurou.
        std::atomic<bool> clipped { false }, saved { false };
    } meters;
    void resetClipIndicators() { meters.clipped.store (false); meters.saved.store (false); }

    std::atomic<double> hostTimeSeconds { 0 }, hostBpm { 100 };

    // Prévia interna: toca a voz gravada a partir de um tempo, com a DAW parada.
    std::atomic<bool> previewActive { false }; // (legado: prévia pela faixa; desativada)
    std::atomic<double> previewTime { 0 };
    std::atomic<int> blocksWhileStopped { 0 };
    // Prévia da afinação manual: toca direto na saída de som do computador (não depende da DAW).
    bool startPreview (double t);
    // Prévia na aba Harmonias: a mesma voz gravada, com as vozes extras e os trechos marcados.
    bool startHarmonyPreview (double t);
    bool hasRecordedVoice() const { return capture.hasAudio(); }
    void stopPreview() { preview.stop(); }
    bool isPreviewing() const { return preview.isPlaying(); }
    double previewPosition() const { return preview.position(); }
    juce::String previewError() const { return preview.error(); }
    // As notas editadas na aba Afinação só valem na DAW com o Modo em Manual (a prévia interna
    // sempre toca em Manual). Editar uma nota passa para Manual; trocar de preset mantém o Manual
    // enquanto houver notas, para a edição não sumir da reprodução sem aviso.
    bool hasManualNotes();
    bool manualTuningActive() const { return choice (milion::id::pitchMode) == 1; }
    void useManualTuning();
    milion::dsp::PitchCorrector::Settings pitchSettings() const; // Afinação como está nos controles (sem olhar o liga/desliga)
    bool loadUserPresetFile (const juce::File& f);
    // Aba Separar (voz e violão com IA). Fica no processador: a separação continua com a janela fechada.
    milion::SeparationSession separation;
    // Separação cuja voz está na Afinação agora (nullptr = a voz guardada veio da gravação na DAW).
    std::shared_ptr<const milion::Stems> stemsInPitch;
    // Violão separado tocando junto na prévia da Afinação (nullptr tira).
    void setPreviewBacking (std::shared_ptr<const juce::AudioBuffer<float>> b, double sr) { preview.setBacking (std::move (b), sr, 0.0); }
    bool hasPreviewBacking() const { return preview.hasBacking(); }
    void setPreviewBackingGain (float g) { preview.backingGain.store (g); }
    float getPreviewBackingGain() const { return preview.backingGain.load(); }
    // A voz guardada na Afinação com as correções das notas (mono, do começo ao fim do áudio guardado).
    bool renderTunedVoice (juce::AudioBuffer<float>& out);
    std::atomic<bool> hostPlaying { false };
    std::atomic<bool> musicSeen { false }; // chegou música pela entrada lateral (sidechain)
    // Posição da DAW em tempos (semínimas) e fórmula de compasso, para a linha do tempo das harmonias.
    std::atomic<double> hostPpq { 0 };
    std::atomic<bool> hostHasPpq { false };
    std::atomic<int> hostSigNum { 4 }, hostSigDen { 4 };
    // Trechos da música em que as harmonias tocam (aba Harmonias). Salvos com o projeto.
    milion::dsp::HarmonySections harmonySections;
    // Ganho atual dos trechos da voz k (0 = 2ª voz; 0 = sem harmonia, 1 = com), para a interface.
    float harmonySectionGain (int k) const { return harmGateNow[(size_t) k].load(); }

    juce::String currentPresetName { "Padrão"_u };
    // Tamanho da janela neste projeto (0 = ainda não guardado). Vai junto com o projeto, fora dos presets.
    std::atomic<int> editorWidth { 0 }, editorHeight { 0 };

    // Ajustes não salvos: compara os parâmetros com como estavam quando o preset foi carregado
    // ou salvo (Tom, Escala, microfone e volume de entrada não contam: não fazem parte do preset).
    bool isPresetModified() const;

    // Módulos que estão somando volume antes da Proteção (para a dica do botão Proteção).
    juce::StringArray levelBoosters() const;
    void markPresetClean();

    // Modo Voz/Violão/Voz e violão (0, 1, 2): cada modo guarda os próprios ajustes. Trocar salva o modo atual e
    // restaura o outro (ou carrega o ponto de partida do instrumento na primeira vez).
    void switchSource (int newSource);
    int getSource() const { return choice (milion::id::source); }
    void applyAnalysis (const milion::dsp::AnalysisResult& r);
    // No modo Voz e violão o Analisar não sobe o filtro de graves acima disto (o violão perderia o grave).
    static constexpr float kBothMaxHpfHz = 70.f;
    // Começa a ouvir para o Analisar (com a correção do microfone/violão atual, para não corrigir duas vezes).
    void startAnalysis();
    // Correção do microfone (e do violão, no modo Violão) em dB numa frequência.
    double inputCorrectionDb (double hz) const;
    // EQs que não têm ponto no gráfico do EQ (correção do microfone/violão, EQ de referência e o
    // que as macros Presença e Brilho somam), em dB numa frequência. O gráfico soma isto à curva total.
    double hiddenEqResponseDb (double hz) const;
    // Tons prováveis da última análise (a melhor primeiro) e a escolha de um deles pelo usuário.
    std::vector<milion::dsp::KeyCandidate> keyCandidates;
    void chooseKey (int key, int scaleIndex);
    // Desfazer a análise: volta só os controles que ela mudou.
    bool canUndoAnalysis() const { return ! analysisUndo.empty() || matchUndoPending; }
    void undoAnalysis();

    // Referência: carregar um áudio, ouvir a própria faixa e igualar a sonoridade.
    bool loadReference (const juce::File& f, juce::String& error);
    void startOwnCapture();
    float ownCaptureProgress() const { return matchCap.getNumSamples() > 0 ? (float) matchCapPos.load() / (float) matchCap.getNumSamples() : 0.f; }
    bool isCapturingOwn() const { return matchCapArmed.load(); }
    bool ownCaptureReady() const { return matchCapDone.load(); }
    juce::String applyMatch();             // devolve um resumo do que foi ajustado
    float matchGain (int band) const { return matchGains[(size_t) band].load(); }
    float matchResponseDb (float hz) const { return matchEq.responseDb (hz); }
    milion::dsp::SoundProfile refProfile, ownProfile;
    juce::String refName;
    float pitchDetectedMidi() const { return activePitch().detectedMidi.load(); }
    float pitchTargetMidi() const { return activePitch().targetMidi.load(); }
    float pitchShiftSemis() const { return activePitch().shiftSemis.load(); }
    float harmonyMidi (int voice) const { return activePitch().harmonyMidi[(size_t) voice].load(); }
    // Escuta das harmonias (dsp::HarmonyListen): só as vozes extras, ou uma delas, sem a voz principal.
    // Fica fora dos presets e do projeto: ao reabrir, volta ao som normal.
    void setHarmonyListen (milion::dsp::HarmonyListen m) { harmListen.store ((int) m); }
    milion::dsp::HarmonyListen getHarmonyListen() const { return (milion::dsp::HarmonyListen) harmListen.load(); }
    // O modo de escuta está mudando o som agora (harmonias ligadas, na voz)?
    bool isHarmonyListenActive() const { return harmListen.load() != 0 && on (milion::id::harmOn) && choice (milion::id::source) == 0; }

    // Modo de baixa latência (para gravar ouvindo o efeito): afinação com janela menor e sem a
    // redução de ruído espectral. Sem afinação (e sem harmonias), a latência vai a zero. Fica fora
    // dos presets e dos ajustes de cada modo (Voz/Violão), mas é salvo com o projeto.
    void setLowLatency (bool shouldBeOn) { lowLatency.store (shouldBeOn); }
    bool isLowLatency() const { return lowLatency.load(); }
    // Atraso (amostras) do que vem antes do afinador: o tempo da DAW que ele ouve é o do bloco menos isso.
    int preEngineLatency() const;
    // Latência (em amostras) que o plugin terá com estas opções, na taxa atual.
    // engineInPath: a afinação ou as harmonias estão ligadas (o motor de afinação entra no som).
    int latencyFor (bool lowLatencyMode, bool engineInPath) const;
    int currentLatencySamples() const { return activeLatency.load(); }
    double getSampleRateSafe() const { return currentSr; }

    // Meu microfone: curva própria do usuário (opção "Meu microfone" do parâmetro micProfile).
    // Fica dentro do estado do plugin, então vai junto com o projeto, os presets e cada modo.
    milion::CustomMic getCustomMic() const;
    void setCustomMic (const milion::CustomMic& m);  // só muda a curva guardada
    void useCustomMic (const milion::CustomMic& m);  // guarda a curva e escolhe "Meu microfone"
    bool isCustomMicSelected() const { return choice (milion::id::micProfile) == milion::kCustomMicIndex; }
    bool hasCustomMic() const { return apvts.state.getChildWithName (milion::CustomMic::kType).isValid(); }
    // Curva do microfone escolhido (pronto ou próprio), para os gráficos.
    milion::CustomMic activeMicCurve() const;
    float micNoiseHintDb() const;

    // EQ visual: o analisador só trabalha enquanto a aba EQ está aberta (a interface liga analyzerWanted).
    std::atomic<bool> analyzerWanted { false };
    milion::dsp::SpectrumTap tapBeforeEq, tapAfterEq;
    milion::dsp::VeqBandSettings veqBand (int band) const;

private:
    float p (const char* pid) const { return params.at (pid)->load(); }
    bool on (const char* pid) const { return p (pid) > 0.5f; }
    int choice (const char* pid) const { return (int) std::lround (p (pid)); }
    void updateModules();
    void handleAsyncUpdate() override { setLatencySamples (activeLatency.load()); }
    // Copia a curva do "Meu microfone" do estado para os valores lidos pelo áudio.
    void syncCustomMic();
    void valueTreePropertyChanged (juce::ValueTree& t, const juce::Identifier&) override { if (isCustomMicTree (t)) syncCustomMic(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& c) override { if (isCustomMicTree (c)) syncCustomMic(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& c, int) override { if (isCustomMicTree (c)) syncCustomMic(); }
    void valueTreeRedirected (juce::ValueTree&) override { syncCustomMic(); }
    static bool isCustomMicTree (const juce::ValueTree& t)
    {
        return t.hasType (milion::CustomMic::kType) || t.getParent().hasType (milion::CustomMic::kType);
    }
    // Bandas do "Meu microfone" para o áudio: tipo, frequência, ganho e Q de cada uma.
    struct CustomBandsAtomic { std::atomic<int> type { 1 }; std::atomic<float> freq { 1000.f }, gainDb { 0.f }, q { 1.f }; };
    std::array<CustomBandsAtomic, 5> customBands;
    bool engineFeedsOutput() const { return on (milion::id::pitchOn) || (on (milion::id::harmOn) && choice (milion::id::source) == 0); }
    const milion::dsp::PitchEngine& activePitch() const { return lastLowLatency ? pitchLow : pitch; }

    std::unordered_map<std::string, std::atomic<float>*> params;
    std::vector<std::pair<juce::String, float>> analysisUndo; // id e valor normalizado anterior
    // Ajustes que o Analisar/Referência somam a um valor: guarda (valor de partida, valor aplicado).
    // Rodar de novo parte do mesmo valor de partida em vez de somar outra vez; mexer à mão recomeça.
    std::map<juce::String, std::pair<float, float>> autoBase;
    float autoBaseFor (const char* pid, float current) const;
    void rememberAutoBase (const char* pid, float base);
    std::array<juce::ValueTree, 3> modeSnapshot;
    std::array<juce::String, 3> modePresetName;
    // Valores de quando o preset foi carregado/salvo (id -> valor 0..1), do modo atual e dos guardados.
    using PresetBase = std::map<juce::String, float>;
    PresetBase presetBase;
    std::array<PresetBase, 3> modePresetBase;
    static juce::String baseToString (const PresetBase&);
    static PresetBase baseFromString (const juce::String&);
    milion::dsp::PreviewPlayer preview { capture, notes };
    milion::dsp::MatchEq matchEq;
    std::array<std::atomic<float>, milion::dsp::kMatchBands> matchGains {};
    std::array<float, milion::dsp::kMatchBands> matchGainsBefore {};
    bool matchUndoPending = false;
    juce::AudioBuffer<float> matchCap;
    std::atomic<int> matchCapPos { 0 };
    std::atomic<bool> matchCapArmed { false }, matchCapDone { false };
    void setWithUndo (const char* pid, float value);
    int currentProgram = 0;
    double currentSr = 44100;
    int maxBlock = 512;

    milion::dsp::AutoLeveler leveler;
    milion::dsp::StereoBiquad hpf1, hpf2, mudEq, nasalEq, warmthEq, presEq, airEq, brightEq;
    milion::dsp::AntiPop antiPop;
    milion::dsp::HumRemover hum;
    milion::dsp::Denoiser denoiser;
public:
    // Aprender ruído: ouve 2 s só de ruído (sem cantar) e passa a usar esse perfil como base.
    void learnNoise() { denoiser.startLearning(); }
    bool isLearningNoise() const { return denoiser.isLearning(); }
    bool hasNoiseProfile() const { return denoiser.hasProfile(); }
    void forgetNoise() { denoiser.forgetProfile(); }
    std::vector<std::pair<float, float>> noiseProfile() const { return denoiser.getProfile(); }

    // Gabinete por arquivo (IR .wav/.aiff): o som do arquivo vai junto com o projeto.
    bool loadCabIr (const juce::File& f);
    void setCabIr (juce::AudioBuffer<float> ir, double irSampleRate, const juce::String& name);
    void forgetCabIr() { setCabIr ({}, 0, {}); }
    juce::String getCabIrName() const { const juce::SpinLock::ScopedLockType sl (cabIrLock); return cabIrName; }
    bool hasCabIr() const { return amp.hasFileIr(); }
    static juce::File cabIrFolder();
private:
    mutable juce::SpinLock cabIrLock;
    juce::AudioBuffer<float> cabIr;
    double cabIrSr = 0;
    juce::String cabIrName;
    milion::dsp::AdaptiveGate gate;
    milion::dsp::ProfileEq micEq, gtrEq;
    milion::dsp::PitchEngine pitch, pitchLow; // normal e baixa latência (as duas prontas, troca sem alocar)
    milion::dsp::HarmonyMixer harmMixer;
    milion::dsp::MainVoiceGate mainGate;
    std::atomic<int> harmListen { 0 };
    std::array<milion::dsp::DelayLine, 2> pitchBypassDelay;
    milion::dsp::Compressor comp, punchComp;
    milion::dsp::DeEsser deEsser;
    std::array<std::vector<float>, 2> dryAlign; // alinha o seco do Processado com a antecipação do de-esser
    int dryAlignPos = 0;
    milion::dsp::Grit grit;
    milion::dsp::Doubler doubler;
    milion::dsp::AmpSim amp;
    milion::dsp::Chorus chorus;
    milion::dsp::StereoDelay delay;
    milion::dsp::FdnReverb reverb;
    milion::dsp::Limiter limiter;
    milion::dsp::DeBreath deBreath;
    milion::dsp::VocalRider rider;
    milion::dsp::EnvelopeFollower duckEnv;
    milion::dsp::VisualEq<milion::kVeqBands> visualEq;

    juce::AudioBuffer<float> work, dry, punchBuf, fxWet, rvbWet, harmBuf;
    std::vector<float> mono, duckGainDly, duckGainRvb;
    juce::AudioBuffer<float> harmGate;
    std::array<std::atomic<float>, milion::dsp::HarmonyMixer::kVoices> harmGateNow { 1.f, 1.f, 1.f };
    std::array<float, milion::dsp::HarmonyMixer::kVoices> lastHarmGate { 1.f, 1.f, 1.f };
    std::unique_ptr<bool[]> breathMask;
    float inGainSm = 1, outGainSm = 1, mixSm = 1;
    bool lastEngineRan = false, lastLowLatency = false;
    // Estado efetivo depois das macros do modo "um botão" (calculado em updateModules).
    milion::dsp::Macros macros;
    bool compActive = false, gritActive = false, rvbActive = false;
    float rvbMix01 = 0, dlyMix01 = 0, rvbDuck01 = 0;
    int totalLatency = 0;
    std::atomic<bool> lowLatency { false };
    std::atomic<int> activeLatency { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MilionProcessor)
};
