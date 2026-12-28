#include "PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#if ! MILION_HEADLESS
 #include "PluginEditor.h"
#endif
#include "Presets.h"

using namespace milion;
using namespace milion::dsp;

MilionProcessor::MilionProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Entrada", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Saída"_u, juce::AudioChannelSet::stereo(), true)
                          // Entrada lateral opcional: a música, para o Nivelador acompanhar a base.
                          .withInput ("Música"_u, juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "MILION", createParameterLayout())
{
    for (auto* prm : getParameters())
        if (auto* wp = dynamic_cast<juce::RangedAudioParameter*> (prm))
            params[wp->getParameterID().toStdString()] = apvts.getRawParameterValue (wp->getParameterID());

    for (auto* e : { &pitch, &pitchLow }) { e->notes = &notes; e->capture = &capture; }
    syncCustomMic();
    apvts.state.addListener (this);
    markPresetClean();
}

CustomMic MilionProcessor::getCustomMic() const
{
    if (auto m = CustomMic::fromTree (apvts.state.getChildWithName (CustomMic::kType))) return *m;
    return CustomMic::flat();
}

void MilionProcessor::setCustomMic (const CustomMic& m)
{
    auto t = apvts.state.getChildWithName (CustomMic::kType);
    if (t.isValid()) m.writeTo (t);
    else apvts.state.appendChild (m.toTree(), nullptr);
    syncCustomMic(); // garante, mesmo se o estado foi trocado por outro objeto
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void MilionProcessor::useCustomMic (const CustomMic& m)
{
    setCustomMic (m);
    if (auto* prm = apvts.getParameter (id::micProfile))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 ((float) kCustomMicIndex));
        prm->endChangeGesture();
    }
}

CustomMic MilionProcessor::activeMicCurve() const
{
    const int i = choice (id::micProfile);
    if (i == kCustomMicIndex) return getCustomMic();
    const auto& p = micProfiles()[(size_t) juce::jlimit (0, kCustomMicIndex - 1, i)];
    return { p.name, p.bands };
}

float MilionProcessor::micNoiseHintDb() const
{
    const int i = choice (id::micProfile);
    return i >= 0 && i < kCustomMicIndex ? micProfiles()[(size_t) i].noiseHintDb : 0.f;
}

void MilionProcessor::syncCustomMic()
{
    const auto m = getCustomMic();
    for (size_t i = 0; i < customBands.size(); ++i)
    {
        customBands[i].type.store ((int) m.bands[i].type);
        customBands[i].freq.store (m.bands[i].freq);
        customBands[i].gainDb.store (m.bands[i].gainDb);
        customBands[i].q.store (m.bands[i].q);
    }
}

int MilionProcessor::preEngineLatency() const
{
    return lastLowLatency ? 0 : Denoiser::latencySamples(); // na baixa latência o redutor fica de fora
}

int MilionProcessor::latencyFor (bool lowLatencyMode, bool engineInPath) const
{
    if (! lowLatencyMode) return Denoiser::latencySamples() + pitch.getLatency() + deEsser.lookaheadLatency() + limiter.lookaheadLatency();
    return engineInPath ? pitchLow.getLatency() : 0;
}

bool MilionProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    if (in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo()) return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false;
    }
    return ! (in == juce::AudioChannelSet::stereo() && out == juce::AudioChannelSet::mono());
}

void MilionProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSr = sampleRate;
    maxBlock = std::max (32, samplesPerBlock);

    work.setSize (2, maxBlock); dry.setSize (2, maxBlock); punchBuf.setSize (2, maxBlock);
    fxWet.setSize (2, maxBlock); rvbWet.setSize (2, maxBlock); harmBuf.setSize (HarmonyMixer::kVoices, maxBlock);
    mono.assign ((size_t) maxBlock, 0.f); duckGainDly.assign ((size_t) maxBlock, 1.f); duckGainRvb.assign ((size_t) maxBlock, 1.f);
    breathMask = std::make_unique<bool[]> ((size_t) maxBlock);

    leveler.prepare (sampleRate);
    for (auto* f : { &hpf1, &hpf2, &mudEq, &nasalEq, &warmthEq, &presEq, &airEq, &brightEq }) f->reset();
    antiPop.prepare (sampleRate);
    hum.prepare (sampleRate);
    denoiser.prepare (sampleRate);
    gate.prepare (sampleRate);
    micEq.prepare (sampleRate); gtrEq.prepare (sampleRate);
    pitch.prepare (sampleRate); pitchLow.prepare (sampleRate, true);
    harmMixer.prepare (sampleRate, maxBlock);
    harmGate.setSize (HarmonyMixer::kVoices, maxBlock);
    lastEngineRan = false;
    comp.prepare (sampleRate); punchComp.prepare (sampleRate);
    deEsser.prepare (sampleRate);
    grit.prepare (sampleRate);
    doubler.prepare (sampleRate);
    amp.prepare (sampleRate, maxBlock);
    {
        const juce::SpinLock::ScopedLockType sl (cabIrLock);
        if (cabIr.getNumSamples() > 1) amp.loadIr (juce::AudioBuffer<float> (cabIr), cabIrSr);
    }
    matchEq.prepare (sampleRate);
    matchCap.setSize (2, (int) (20.0 * sampleRate));
    chorus.prepare (sampleRate);
    delay.prepare (sampleRate);
    reverb.prepare (sampleRate);
    limiter.prepare (sampleRate);
    deBreath.prepare (sampleRate);
    rider.prepare (sampleRate);
    duckEnv.setTimes (sampleRate, 5.0, 250.0);
    assistant.prepare (sampleRate);
    cleanupLearner.prepare (sampleRate);

    // As linhas de atraso cobrem a maior latência (modo normal); no modo de baixa latência só leem mais perto.
    for (auto& d : pitchBypassDelay) d.prepare (pitch.getLatency() + 8);
    lastLowLatency = lowLatency.load();
    limiter.setLookahead (! lastLowLatency);
    limiter.reset();
    deEsser.setLookahead (! lastLowLatency);
    for (auto& r : dryAlign) r.assign ((size_t) 1024, 0.f);
    dryAlignPos = 0;
    totalLatency = latencyFor (lastLowLatency, engineFeedsOutput());
    activeLatency.store (totalLatency);
    cancelPendingUpdate();
    setLatencySamples (totalLatency);

    inGainSm = dbToGain (p (id::inGain));
    outGainSm = dbToGain (p (id::outGain));
    mixSm = p (id::mix) / 100.f;
    updateModules();
    visualEq.prepare (sampleRate); // começa já nos valores atuais, sem transição
}

void MilionProcessor::updateModules()
{
    const double sr = currentSr;
    const bool guitar = choice (id::source) == 1;
    macros = Macros::fromPercent (p (id::macroPresence), p (id::macroRasp), p (id::macroSpace),
                                  p (id::macroBright), p (id::macroControl));

    // Limpeza
    const float hf = p (id::hpfFreq);
    hpf1.active = on (id::hpfOn);
    hpf2.active = on (id::hpfOn) && choice (id::hpfSlope) == 1;
    const auto hpStages = highPassStages (sr, hf, true);
    hpf1.set (hpf2.active ? hpStages[0] : highPassStages (sr, hf, false)[0]);
    hpf2.set (hpStages[1]);
    antiPop.set (p (id::popFreq), p (id::popAmount) / 100.f);
    hum.set (choice (id::humFreq) == 0 ? 60.f : 50.f);
    denoiser.set (on (id::dnOn), p (id::dnReduction), p (id::dnSensitivity) / 100.f, p (id::dnHiss) / 100.f);
    gate.set (p (id::gateThresh), p (id::gateRange), on (id::gateAuto));

    // Microfone e violão
    if (const int mi = choice (id::micProfile); mi == kCustomMicIndex)
    {
        struct { std::array<MicBand, 5> bands; } custom;
        for (size_t i = 0; i < custom.bands.size(); ++i)
            custom.bands[i] = { (BandType) customBands[i].type.load(), customBands[i].freq.load(), customBands[i].gainDb.load(), customBands[i].q.load() };
        micEq.set (custom, p (id::micAmount) / 100.f);
    }
    else
        micEq.set (micProfiles()[(size_t) juce::jlimit (0, kCustomMicIndex - 1, mi)], p (id::micAmount) / 100.f);
    const int gi = juce::jlimit (0, 1, choice (id::gtrString)) * 2 + juce::jlimit (0, 1, choice (id::gtrPickup));
    gtrEq.set (guitarProfiles()[(size_t) gi], guitar ? p (id::gtrAmount) / 100.f : 0.f);

    // Afinação
    auto ps = pitchSettings();
    if (! on (id::pitchOn)) { ps.amount = 0; ps.transpose = 0; } // afinação desligada: as harmonias seguem a voz como ela é
    for (auto* e : { &pitch, &pitchLow }) { e->settings = ps; e->formantSemis = p (id::pitchFormant); }

    // Harmonias (só no modo Voz). Usam o mesmo tom e escala da afinação.
    HarmonySettings hs;
    hs.enabled = on (id::harmOn) && choice (id::source) == milion::VoiceMode; // harmonias seguem a voz sozinha
    hs.midi = choice (id::harmMode) == 1;
    hs.key = ps.key; hs.scaleMask = ps.scaleMask;
    for (size_t k = 0; k < (size_t) HarmonySettings::kVoices; ++k)
    {
        const auto& ids = id::harmonyVoices()[k];
        auto& v = hs.voices[k];
        v.on = on (ids.on);
        v.interval = choice (ids.interval);
        v.formantSemis = p (ids.formant);
        v.humanize = p (ids.humanize) / 100.f;
        const bool heard = harmonyListenKeepsVoice (harmListen.load(), (int) k);
        harmMixer.setVoice ((int) k, hs.enabled && v.on && heard, p (ids.level), p (ids.pan) / 100.f, v.humanize);
    }
    pitch.harmony = hs; pitchLow.harmony = hs;

    // EQs
    mudEq.active = nasalEq.active = on (id::eqcOn);
    mudEq.set (BiquadCoeffs::peak (sr, p (id::mudFreq), p (id::mudQ), macros.mudGainDb (p (id::mudGain))));
    nasalEq.set (BiquadCoeffs::peak (sr, p (id::nasalFreq), p (id::nasalQ), p (id::nasalGain)));
    // As macros Presença e Brilho precisam do EQ de tom mesmo que o bloco esteja desligado.
    warmthEq.active = on (id::toneOn);
    presEq.active = on (id::toneOn) || macros.presence != 0.f;
    airEq.active = on (id::toneOn) || macros.bright != 0.f;
    warmthEq.set (BiquadCoeffs::lowShelf (sr, p (id::warmthFreq), 0.7, p (id::warmthGain)));
    presEq.set (BiquadCoeffs::peak (sr, p (id::presFreq), p (id::presQ), macros.presGainDb (on (id::toneOn) ? p (id::presGain) : 0.f)));
    airEq.set (BiquadCoeffs::highShelf (sr, p (id::airFreq), 0.7, macros.airGainDb (on (id::toneOn) ? p (id::airGain) : 0.f)));
    if (macros.bright != 0.f && ! brightEq.active) brightEq.reset(); // sem estado velho ao religar
    brightEq.active = macros.bright != 0.f;
    brightEq.set (BiquadCoeffs::highShelf (sr, Macros::brightHz, 0.7, macros.brightShelfDb()));

    // Compressores
    Compressor::Settings cs;
    const auto mc = macros.comp (on (id::compOn), p (id::compThresh), p (id::compRatio), on (id::riderOn));
    compActive = mc.on;
    cs.threshDb = mc.threshDb; cs.ratio = mc.ratio; cs.attackMs = p (id::compAttack);
    cs.releaseMs = p (id::compRelease); cs.kneeDb = p (id::compKnee); cs.makeupDb = p (id::compMakeup);
    cs.autoRelease = on (id::compAutoRelease); cs.autoMakeup = on (id::compAutoMakeup); cs.style = choice (id::compStyle);
    cs.detectorHpHz = p (id::compScHpf) > 20.5f ? p (id::compScHpf) : 0.f; // no mínimo = desligado
    comp.set (cs);

    punchComp.set (punchSettings (p (id::punchDrive) / 100.f));

    deBreath.set (p (id::breathSens) / 100.f, p (id::breathGain), on (id::breathListen));
    rider.set (macros.riderAmount01 (p (id::riderAmount) / 100.f), p (id::riderRange), p (id::riderSpeed));
    rider.setMusicFollow (p (id::riderMusic) / 100.f);
    deEsser.set (p (id::dsFreq), macros.dsThreshDb (p (id::dsThresh)), p (id::dsRange), on (id::dsListen), choice (id::dsMode));
    const auto mg = macros.grit (on (id::gritOn), p (id::gritDrive) / 100.f, p (id::gritBlend) / 100.f);
    gritActive = mg.on;
    grit.set (p (id::gritFreq), p (id::gritWidth), mg.drive01, p (id::gritCharacter) / 100.f,
              p (id::gritDynamic) / 100.f, mg.blend01);
    AmpSim::Settings as;
    as.type = choice (id::ampType); as.drive01 = p (id::ampDrive) / 100.f; as.tone01 = p (id::ampTone) / 100.f;
    as.midDb = p (id::ampMid); as.levelDb = p (id::ampLevel); as.mix01 = p (id::ampMix) / 100.f; as.cab = choice (id::ampCab);
    amp.set (as);
    {
        std::array<float, milion::dsp::kMatchBands> g {};
        for (size_t k = 0; k < g.size(); ++k) g[k] = matchGains[k].load();
        matchEq.set (g, on (id::matchOn) ? p (id::matchAmount) / 100.f : 0.f);
    }
    chorus.set (p (id::chRate), p (id::chDepth) / 100.f, p (id::chMix) / 100.f, p (id::chWidth) / 100.f, choice (id::chMode));
    doubler.set (on (id::dblOn) ? p (id::dblAmount) / 100.f : 0.f, p (id::dblWidth) / 100.f, p (id::dblDetune), p (id::dblDelay));

    // Delay
    const float dlyMs = effectiveDelayMs (on (id::dlySync), choice (id::dlyDiv), hostBpm.load(), p (id::dlyTime));
    delay.set (dlyMs, p (id::dlyFeedback) / 100.f, on (id::dlyPingPong), p (id::dlyHP), p (id::dlyLP), choice (id::dlyMode));

    FdnReverb::Settings rs;
    const auto mr = macros.reverb (on (id::rvbOn), p (id::rvbMix) / 100.f, p (id::rvbDecay));
    rvbActive = mr.on; rvbMix01 = mr.mix01;
    rvbDuck01 = macros.reverbDuck01 (p (id::rvbDuck) / 100.f);
    dlyMix01 = macros.delayMix01 (p (id::dlyMix) / 100.f);
    rs.type = choice (id::rvbType); rs.predelayMs = p (id::rvbPredelay); rs.decayS = mr.decayS;
    rs.size01 = p (id::rvbSize) / 100.f; rs.dampHz = p (id::rvbDamp); rs.lowCutHz = p (id::rvbLowCut); rs.mod01 = p (id::rvbMod) / 100.f;
    rs.bassMult = p (id::rvbBassMult); rs.highMult = p (id::rvbHighMult);
    reverb.set (rs);

    std::array<VeqBandSettings, kVeqBands> vb;
    for (int b = 0; b < kVeqBands; ++b) vb[(size_t) b] = veqBand (b);
    visualEq.set (vb, on (id::veqOn));
}

VeqBandSettings MilionProcessor::veqBand (int b) const
{
    VeqBandSettings s;
    s.on = on (veqId (b, VeqField::On));
    s.type = choice (veqId (b, VeqField::Type));
    s.freq = p (veqId (b, VeqField::Freq));
    s.gainDb = p (veqId (b, VeqField::Gain));
    s.q = p (veqId (b, VeqField::Q));
    s.dynamic = on (veqId (b, VeqField::Dyn));
    s.threshDb = p (veqId (b, VeqField::Thresh));
    return s;
}

static float peakDb (const juce::AudioBuffer<float>& b, int numCh, int n)
{
    float m = 0;
    for (int c = 0; c < numCh; ++c) m = std::max (m, b.getMagnitude (c, 0, n));
    return gainToDb (m);
}

void MilionProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int totalIn = getTotalNumInputChannels(), totalOut = getTotalNumOutputChannels();
    // Entrada principal (a voz) e, se a DAW mandar, a lateral com a música (canais depois da principal).
    const int mainIn = std::min (totalIn, getMainBusNumInputChannels());
    const int scCh = getBusCount (true) > 1 && getBus (true, 1)->isEnabled () ? std::min (2, getBus (true, 1)->getNumberOfChannels()) : 0;
    const int scFirst = mainIn;
    juce::ignoreUnused (totalIn);
    const int numSamples = buffer.getNumSamples();

    // Informações da DAW.
    std::optional<double> hostTime, hostPpqNow;
    bool playing = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) hostBpm.store (*b);
            playing = pos->getIsPlaying();
            if (auto t = pos->getTimeInSeconds()) { hostTime = *t; hostTimeSeconds.store (*t); }
            if (auto q = pos->getPpqPosition()) hostPpqNow = *q;
            else if (hostTime) hostPpqNow = *hostTime * hostBpm.load() / 60.0; // DAW sem tempos: deduz pelo andamento
            if (auto sig = pos->getTimeSignature()) { hostSigNum.store (std::max (1, sig->numerator)); hostSigDen.store (std::max (1, sig->denominator)); }
        }
    hostPlaying.store (playing);
    if (hostPpqNow) hostPpq.store (*hostPpqNow);
    hostHasPpq.store (hostPpqNow.has_value());
    if (! playing) blocksWhileStopped.fetch_add (1);
    const bool previewing = false; // a prévia agora toca direto na saída do computador (PreviewPlayer)

    updateModules();

    // Teclado MIDI: no modo MIDI das harmonias, as notas seguradas definem as vozes.
    for (const auto meta : midi)
    {
        const auto msg = meta.getMessage();
        for (auto* e : { &pitch, &pitchLow })
        {
            if (msg.isNoteOn()) e->noteOn (msg.getNoteNumber());
            else if (msg.isNoteOff()) e->noteOff (msg.getNoteNumber());
            else if (msg.isAllNotesOff() || msg.isAllSoundOff()) e->allNotesOff();
        }
    }

    // Baixa latência: troca de motor e de latência entre blocos (sem alocar). A DAW é avisada
    // pela thread de mensagens; o alinhamento interno muda na hora.
    {
        const bool low = lowLatency.load();
        const int want = latencyFor (low, engineFeedsOutput());
        if (low != lastLowLatency)
        {
            (low ? pitchLow : pitch).reset();
            harmMixer.reset();
            if (! low) denoiser.reset();
            for (auto& d : pitchBypassDelay) d.reset();
            limiter.setLookahead (! low);
            deEsser.setLookahead (! low);
            lastLowLatency = low;
        }
        if (want != totalLatency)
        {
            totalLatency = want;
            activeLatency.store (want);
            triggerAsyncUpdate();
        }
    }
    auto& pitchEngine = lastLowLatency ? pitchLow : pitch;

    for (int start = 0; start < numSamples; start += maxBlock)
    {
        const int n = std::min (maxBlock, numSamples - start);

        // Entrada -> buffer de trabalho estéreo.
        for (int c = 0; c < 2; ++c)
        {
            const int src = std::min (c, std::max (0, mainIn - 1));
            if (mainIn > 0) work.copyFrom (c, 0, buffer, src, start, n);
            else work.clear (c, 0, n);
        }
        // Gravação da melodia: guarda o áudio cru para a prévia.
        if (capture.armed.load() && playing && hostTime)
        {
            for (int i = 0; i < n; ++i) mono[(size_t) i] = 0.5f * (work.getSample (0, i) + work.getSample (1, i));
            capture.pushAudio (*hostTime + (double) start / currentSr, mono.data(), n);
        }

        // Prévia: troca a entrada pelo áudio guardado e finge que a DAW está tocando naquele ponto.
        std::optional<double> blockTime = hostTime ? std::optional<double> (*hostTime + (double) start / currentSr) : std::nullopt;
        bool blockPlaying = playing;
        if (previewing)
        {
            const double t = previewTime.load();
            if (! capture.readAudio (t, mono.data(), n)) previewActive.store (false);
            work.copyFrom (0, 0, mono.data(), n);
            work.copyFrom (1, 0, mono.data(), n);
            blockTime = t; blockPlaying = true;
            previewTime.store (t + (double) n / currentSr);
        }

        meters.inDb.store (peakDb (work, 2, n));

        float* const* w = work.getArrayOfWritePointers();
        const bool guitar = choice (id::source) == 1;

        // Ganho de entrada (rampa).
        const float inTarget = dbToGain (p (id::inGain));
        work.applyGainRamp (0, 0, n, inGainSm, inTarget); work.applyGainRamp (1, 0, n, inGainSm, inTarget);
        inGainSm = inTarget;


        // Assistente ouve o sinal cru (após o ganho de entrada).
        for (int i = 0; i < n; ++i) mono[(size_t) i] = 0.5f * (w[0][i] + w[1][i]);
        assistant.push (mono.data(), n);
        cleanupLearner.push (mono.data(), n);

        gate.analyse (w, 2, n);
        leveler.process (w, 2, n, p (id::autoLevelTarget), gate.getNoiseFloorDb() + 12.0f, on (id::autoLevel));
        meters.autoGainDb.store (leveler.getGainDb());

        hpf1.process (w, 2, n); hpf2.process (w, 2, n);
        if (on (id::popOn)) antiPop.process (w, 2, n);
        meters.popGr.store (on (id::popOn) ? antiPop.getGainReductionDb() : 0.f);
        if (on (id::humOn)) hum.process (w, 2, n);
        if (! lastLowLatency) denoiser.process (w, 2, n); // espectral: fica de fora na baixa latência
        if (on (id::gateOn)) gate.process (w, 2, n);
        meters.noiseFloorDb.store (gate.getNoiseFloorDb());
        // Piso no ponto do gate (com ele desligado, estima pelo piso da entrada mais o Ganho auto).
        meters.gateFloorDb.store (on (id::gateOn) ? gate.getGateFloorDb() : gate.getNoiseFloorDb() + leveler.getGainDb());
        meters.gateThreshDb.store (gate.getThresholdDb());
        meters.gateOpen.store (gate.isOpen());
        meters.gateLevelDb.store (gate.getLevelDb());

        micEq.process (w, 2, n);
        if (guitar) gtrEq.process (w, 2, n);

        // Afinação (mono) ou atraso equivalente. O mesmo motor gera as harmonias.
        const bool pitchOn = on (id::pitchOn);
        const bool harmOn = pitchEngine.harmony.enabled;
        const bool engineRuns = pitchOn || harmOn || capture.armed.load(); // grava a melodia mesmo com a afinação desligada
        float* const* hv = harmBuf.getArrayOfWritePointers();
        // Sem afinação a voz principal espera o motor só quando ele entra no som (harmonias) ou no modo normal.
        const int bypassLatency = lastLowLatency ? (totalLatency > 0 ? pitchLow.getLatency() : 0) : pitch.getLatency();
        if (engineRuns)
        {
            if (! lastEngineRan) { pitchEngine.reset(); harmMixer.reset(); }
            // O redutor de ruído (antes do afinador) atrasa a voz: o motor recebe agora o que a DAW
            // tocou há preEngineLatency() amostras. Sem descontar isso as notas editadas (no tempo
            // da gravação) entravam ~23 ms antes na DAW, afinando o fim da nota anterior.
            const auto engineTime = blockTime ? std::optional<double> (*blockTime - (double) preEngineLatency() / currentSr) : std::nullopt;
            pitchEngine.setHostTime (engineTime, blockPlaying);
            for (int i = 0; i < n; ++i) mono[(size_t) i] = 0.5f * (w[0][i] + w[1][i]);
            pitchEngine.process (mono.data(), n, harmOn ? hv : nullptr);
        }
        lastEngineRan = engineRuns;
        if (pitchOn)
        {
            for (int i = 0; i < n; ++i)
            {
                pitchBypassDelay[0].push (w[0][i]); pitchBypassDelay[1].push (w[1][i]); // mantém histórico
                w[0][i] = w[1][i] = mono[(size_t) i];
            }
        }
        else
        {
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                {
                    pitchBypassDelay[(size_t) c].push (w[c][i]);
                    w[c][i] = pitchBypassDelay[(size_t) c].readInt (bypassLatency);
                }
        }
        // Vozes extras entram aqui, antes do EQ, compressor e efeitos: soam como um coro na mesma sala.
        // Modo de escuta: só as harmonias (ou uma voz só), sem a voz principal. Vale só com as harmonias soando.
        mainGate.process (w, 2, n, ! harmOn || harmonyListenKeepsMain (harmListen.load()));
        // Cópia "seca" para o Processado: a voz já limpa, nivelada e afinada, antes das harmonias,
        // do compressor, do EQ de tom e dos efeitos. Assim o Processado abaixo de 100% nunca traz de
        // volta a voz desafinada (que soaria como um chorus), o ruído ou um volume diferente, e no
        // modo "só harmonias" a voz principal continua calada. Daqui até o mix nada tem latência.
        for (int c = 0; c < 2; ++c) dry.copyFrom (c, 0, w[c], n);
        // A antecipação do de-esser atrasa o caminho processado: o seco atrasa igual, para o
        // Processado abaixo de 100% não virar um eco curto.
        if (const int da = deEsser.latencySamples(); da > 0)
        {
            const int m = (int) dryAlign[0].size() - 1;
            for (int i = 0; i < n; ++i)
            {
                for (int c = 0; c < 2; ++c)
                {
                    auto& r = dryAlign[(size_t) c];
                    float* d = dry.getWritePointer (c);
                    r[(size_t) dryAlignPos] = d[i];
                    d[i] = r[(size_t) ((dryAlignPos - da) & m)];
                }
                dryAlignPos = (dryAlignPos + 1) & m;
            }
        }
        if (harmOn)
        {
            // Trechos com/sem harmonia: a voz que sai do motor agora entrou há "latência do motor"
            // amostras, então o tempo da música dela é o do bloco menos essa latência.
            // Cada voz extra segue a própria linha.
            std::array<const float*, HarmonyMixer::kVoices> gates {};
            const bool useSections = hostPpqNow && blockPlaying && ! previewing;
            const double ppqPerSample = hostBpm.load() / 60.0 / currentSr;
            const double ppq0 = useSections ? *hostPpqNow + ppqPerSample * (double) (start - preEngineLatency() - pitchEngine.getLatency()) : 0.0;
            for (int k = 0; k < HarmonyMixer::kVoices; ++k)
            {
                float* g = harmGate.getWritePointer (k);
                const float* use = nullptr;
                if (useSections)
                {
                    if (harmonySections.fill (k, ppq0, ppqPerSample, g, n)) use = g;
                    else if (harmonySections.isEnabled()) { std::fill (g, g + n, lastHarmGate[(size_t) k]); use = g; } // lista em edição: mantém
                }
                lastHarmGate[(size_t) k] = use != nullptr ? use[n - 1] : 1.f;
                gates[(size_t) k] = use;
            }
            harmMixer.process (hv, w[0], w[1], n, gates.data());
            for (int k = 0; k < HarmonyMixer::kVoices; ++k) harmGateNow[(size_t) k].store (harmMixer.sectionGain (k));
        }

        mudEq.process (w, 2, n); nasalEq.process (w, 2, n);

        // De-breath e vocal rider: antes do compressor, como um engenheiro no fader.
        // O piso de ruído vem de antes do nível automático; aqui ele já foi aplicado.
        const float floorHere = gate.getNoiseFloorDb() + leveler.getGainDb();
        // De-breath só na voz sozinha: com o violão junto, abaixar as "respirações" abaixaria o violão.
        const bool breathOn = on (id::breathOn) && choice (id::source) == milion::VoiceMode;
        if (breathOn) deBreath.process (w, 2, n, floorHere, breathMask.get());
        meters.breathDb.store (breathOn ? deBreath.getGainDb() : 0.f);
        if (on (id::riderOn))
        {
            // Música na entrada lateral (sidechain): o alvo do Nivelador acompanha a base.
            if (scCh > 0 && p (id::riderMusic) > 0.5f && scFirst + scCh <= buffer.getNumChannels())
            {
                const float* sc[2] = { buffer.getReadPointer (scFirst, start), buffer.getReadPointer (scFirst + scCh - 1, start) };
                rider.music (sc, scCh, n);
                musicSeen.store (true);
            }
            rider.process (w, 2, n, floorHere, breathOn ? breathMask.get() : nullptr);
        }
        meters.riderDb.store (on (id::riderOn) ? rider.getGainDb() : 0.f);

        if (compActive) comp.process (w, 2, n);
        meters.compGr.store (compActive ? comp.getGainReductionDb() : 0.f);
        meters.compInDb.store (compActive ? comp.getDetectorDb() : -100.f);
        // Amp de guitarra só no modo Violão/Guitarra: na voz ele fica escondido e não age.
        if (guitar && on (id::ampOn)) amp.process (w, n);
        warmthEq.process (w, 2, n); presEq.process (w, 2, n); airEq.process (w, 2, n); brightEq.process (w, 2, n);

        // EQ visual, com o analisador ouvindo antes e depois dele.
        const bool analyse = analyzerWanted.load (std::memory_order_relaxed);
        if (analyse) tapBeforeEq.push (w, 2, n);
        visualEq.process (w, 2, n);
        if (analyse) tapAfterEq.push (w, 2, n);
        if (gritActive) grit.process (w, 2, n);

        // De-esser depois de tudo que realça agudo (Brilho, macro Brilho, EQ visual, Textura):
        // assim esses realces não devolvem o "s" que ele tirou.
        deEsser.process (w, 2, n, on (id::dsOn)); // desligado mantém o atraso da antecipação
        meters.dsGr.store (on (id::dsOn) ? deEsser.getGainReductionDb() : 0.f);

        if (on (id::punchOn))
        {
            for (int c = 0; c < 2; ++c) punchBuf.copyFrom (c, 0, work, c, 0, n);
            punchComp.process (punchBuf.getArrayOfWritePointers(), 2, n);
            // Mistura paralela que mantém o volume: a cópia comprimida soma por cima e o total é
            // compensado (ela soa ~metade do volume da voz), senão ligar o Punch só deixaria tudo mais
            // alto (e a Proteção segurando).
            const float amt = p (id::punchAmount) / 100.f, norm = 1.0f / (1.0f + 0.5f * amt);
            for (int c = 0; c < 2; ++c) { work.applyGain (c, 0, n, norm); work.addFrom (c, 0, punchBuf, c, 0, n, amt * norm); }
        }

        // Referência: ouve a própria faixa aqui (antes de modulação, delay e reverb) e aplica o EQ de correspondência.
        if (matchCapArmed.load())
        {
            int pos = matchCapPos.load();
            const int len = matchCap.getNumSamples();
            float pk = 0;
            for (int i = 0; i < n; ++i) pk = std::max (pk, std::abs (w[0][i]) + std::abs (w[1][i]));
            if (pk > 1.0e-4f) // só conta enquanto há som
            {
                const int k = std::min (n, len - pos);
                for (int c = 0; c < 2; ++c) matchCap.copyFrom (c, pos, w[c], k);
                pos += k;
                matchCapPos.store (pos);
                if (pos >= len) { matchCapArmed.store (false); matchCapDone.store (true); }
            }
        }
        matchEq.process (w, 2, n);

        if (on (id::chOn)) chorus.process (w, n);
        if (on (id::dblOn)) doubler.process (w, n);

        // Envelope do sinal seco para o ducking de delay e reverb.
        const float dDly = p (id::dlyDuck) / 100.f, dRvb = rvbDuck01;
        for (int i = 0; i < n; ++i)
        {
            const float e = duckEnv.process (std::max (std::abs (w[0][i]), std::abs (w[1][i])));
            const float lvl = std::clamp ((gainToDb (e) + 40.0f) / 30.0f, 0.0f, 1.0f);
            duckGainDly[(size_t) i] = 1.0f - 0.85f * dDly * lvl;
            duckGainRvb[(size_t) i] = 1.0f - 0.85f * dRvb * lvl;
        }

        const bool dlyOn = on (id::dlyOn), rvbOn = rvbActive;
        if (dlyOn) delay.process (work.getArrayOfReadPointers(), fxWet.getArrayOfWritePointers(), duckGainDly.data(), n);
        if (rvbOn) reverb.process (work.getArrayOfReadPointers(), rvbWet.getArrayOfWritePointers(), duckGainRvb.data(), n);
        if (dlyOn) { const float m = dlyMix01; for (int c = 0; c < 2; ++c) work.addFrom (c, 0, fxWet, c, 0, n, m); }
        if (rvbOn) { const float m = rvbMix01; for (int c = 0; c < 2; ++c) work.addFrom (c, 0, rvbWet, c, 0, n, m); }

        // Abertura estéreo (M/S).
        const float wd = p (id::width) / 100.f;
        if (std::abs (wd - 1.0f) > 0.001f)
            for (int i = 0; i < n; ++i)
            {
                const float m = 0.5f * (w[0][i] + w[1][i]), s = 0.5f * (w[0][i] - w[1][i]) * wd;
                w[0][i] = m + s; w[1][i] = m - s;
            }

        // Mix geral.
        const float mixT = p (id::mix) / 100.f;
        for (int c = 0; c < 2; ++c)
        {
            const float* d = dry.getReadPointer (c);
            for (int i = 0; i < n; ++i)
            {
                const float m = mixSm + (mixT - mixSm) * (float) i / (float) n;
                w[c][i] = d[i] + (w[c][i] - d[i]) * m;
            }
        }
        mixSm = mixT;

        // Saída depois do mix: vale para o som todo, inclusive a parte seca do Processado.
        const float outTarget = dbToGain (p (id::outGain));
        work.applyGainRamp (0, 0, n, outGainSm, outTarget); work.applyGainRamp (1, 0, n, outGainSm, outTarget);
        outGainSm = outTarget;

        // Proteção contra estouro: o último estágio, depois de tudo que soma volume (efeitos,
        // estéreo, saída e o mix com o som seco). Mesmo desligada mantém o atraso (latência fixa).
        const bool protect = on (id::limOn);
        limiter.process (w, 2, n, p (id::limCeiling), protect);
        meters.limGr.store (protect ? limiter.getGainReductionDb() : 0.f);
        if (limiter.takeInputPeak() > 1.0f && protect) meters.saved.store (true);
        if (limiter.takeOutputPeak() > 1.0f) meters.clipped.store (true);

        meters.outDb.store (peakDb (work, 2, n));

        if (totalOut == 1)
        {
            float* o = buffer.getWritePointer (0, start);
            for (int i = 0; i < n; ++i) o[i] = 0.5f * (w[0][i] + w[1][i]);
        }
        else
            for (int c = 0; c < std::min (2, totalOut); ++c) buffer.copyFrom (c, start, work, c, 0, n);
    }

    for (int c = 2; c < totalOut; ++c) buffer.clear (c, 0, numSamples);
}

// ----------------------------------------------------------------------------------------------
void MilionProcessor::applyAnalysis (const AnalysisResult& r)
{
    if (! r.valid) return;
    keyCandidates = r.guitar ? std::vector<milion::dsp::KeyCandidate>() : r.keyCandidates;
    analysisUndo.clear();
    matchUndoPending = false;
    auto set = [this] (const char* pid, float v)
    {
        if (auto* prm = apvts.getParameter (pid))
        {
            const float before = prm->getValue(), after = prm->convertTo0to1 (v);
            if (std::abs (before - after) < 1.0e-6f) return;
            const juce::String key (pid);
            const bool seen = std::any_of (analysisUndo.begin(), analysisUndo.end(), [&] (auto& e) { return e.first == key; });
            if (! seen) analysisUndo.push_back ({ key, before });
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (after);
            prm->endChangeGesture();
        }
    };
    auto cur = [this] (const char* pid) { return p (pid); };

    // Voz e violão: a análise mede a voz, mas o filtro não pode subir a ponto de afinar o violão
    // (Mi grave em 82 Hz).
    const bool both = choice (id::source) == BothMode;
    set (id::hpfOn, 1); set (id::hpfFreq, both ? std::min (r.hpfHz, kBothMaxHpfHz) : r.hpfHz);
    set (id::eqcOn, 1);
    set (id::mudFreq, r.mudHz); set (id::mudGain, r.mudGainDb);
    set (id::nasalFreq, r.nasalHz); set (id::nasalGain, r.nasalGainDb);
    set (id::dsFreq, juce::jlimit (2500.f, 12000.f, r.sibilanceHz));
    if (! r.guitar) set (id::dsThresh, r.dsThreshDb);

    // Tom: a análise corrige em cima do que o preset escolheu (mantém o estilo). Ela ouve o som
    // antes do EQ, então rodar de novo mede a mesma coisa: parte do valor de antes da análise
    // anterior (se ninguém mexeu) para não somar a correção duas vezes.
    for (auto [pid, delta] : { std::pair<const char*, float> { id::presGain, r.presDeltaDb },
                               { id::airGain, r.airDeltaDb }, { id::warmthGain, r.warmthDeltaDb } })
    {
        const float base = autoBaseFor (pid, cur (pid));
        set (pid, juce::jlimit (-12.f, 12.f, base + delta));
        rememberAutoBase (pid, base);
    }

    // Nível que chega ao compressor: alvo do nivelador (se ligado) ou nível medido.
    const float lvl = on (id::autoLevel) ? cur (id::autoLevelTarget) : r.activeRmsDb;
    set (id::compThresh, juce::jlimit (-60.f, 0.f, lvl + 1.0f));

    // Ruído: liga limpeza quando o piso é alto (lapela e celular costumam precisar).
    const float noiseHint = micNoiseHintDb();
    const float gainAfter = on (id::autoLevel) ? cur (id::autoLevelTarget) - r.activeRmsDb : 0.f;
    const bool denoise = r.noiseFloorDb + noiseHint > -58.f;
    if (denoise)
    {
        set (id::dnOn, 1);
        set (id::dnReduction, juce::jlimit (6.f, 14.f, (r.noiseFloorDb + noiseHint + 75.f) * 0.4f));
    }
    set (id::gateThresh, juce::jlimit (-90.f, -20.f, r.noiseFloorDb + gainAfter + 10.f));
    // Com o redutor de ruído ligado, o gate só entra se o ruído for muito alto: os dois juntos
    // (mais o Abaixar respiração) deixavam as pausas "mortas" e o gate cortando respirações.
    // Com o violão junto o gate cortaria a cauda das notas: fica só o redutor de ruído.
    set (id::gateOn, ! both && r.noiseFloorDb > -65.f && (! denoise || r.noiseFloorDb > -50.f) ? 1.f : 0.f);

    if (! r.guitar && r.key >= 0 && r.keyConfident)
    {
        set (id::pitchKey, (float) r.key);
        set (id::pitchScale, (float) r.scaleIndex);
    }
}

juce::String MilionProcessor::applyCleanupLearn (const milion::dsp::CleanupLearnResult& r)
{
    if (r.tooShort) return r.summary;
    const bool any = r.popFound || r.humFound || r.rumbleFound;
    if (! any) return r.summary;
    analysisUndo.clear();
    matchUndoPending = false;
    if (r.popFound)
    {
        setWithUndo (id::popOn, 1);
        setWithUndo (id::popFreq, r.popFreq);
        setWithUndo (id::popAmount, r.popSensitivity);
    }
    if (r.humFound)
    {
        setWithUndo (id::humOn, 1);
        setWithUndo (id::humFreq, r.humMainsHz == 50 ? 1.f : 0.f);
    }
    if (r.rumbleFound)
    {
        setWithUndo (id::hpfOn, 1);
        setWithUndo (id::hpfFreq, r.hpfHz);
        if (r.steep) setWithUndo (id::hpfSlope, 1);
    }
    return r.summary;
}

void MilionProcessor::chooseKey (int key, int scaleIndex)
{
    auto set = [this] (const char* pid, float v)
    {
        if (auto* prm = apvts.getParameter (pid))
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->convertTo0to1 (v));
            prm->endChangeGesture();
        }
    };
    set (milion::id::pitchKey, (float) juce::jlimit (0, 11, key));
    set (milion::id::pitchScale, (float) scaleIndex);
}

void MilionProcessor::switchSource (int newSource)
{
    newSource = juce::jlimit (0, 2, newSource);
    const int cur = choice (milion::id::source);
    if (cur == newSource) return;
    analysisUndo.clear(); matchUndoPending = false;
    keyCandidates.clear();

    modeSnapshot[(size_t) cur] = apvts.copyState();
    modePresetName[(size_t) cur] = currentPresetName;
    modePresetBase[(size_t) cur] = presetBase;

    if (modeSnapshot[(size_t) newSource].isValid())
    {
        apvts.replaceState (modeSnapshot[(size_t) newSource].createCopy());
        currentPresetName = modePresetName[(size_t) newSource];
        presetBase = modePresetBase[(size_t) newSource];
    }
    else
    {
        // Primeira vez neste modo: começa pelo primeiro preset dele.
        setCurrentProgram (milion::firstPresetOfMode (newSource));
    }
    if (auto* prm = apvts.getParameter (milion::id::source)) // garante o modo certo mesmo se o snapshot for antigo
        prm->setValueNotifyingHost (prm->convertTo0to1 ((float) newSource));
}

milion::dsp::PitchCorrector::Settings MilionProcessor::pitchSettings() const
{
    using namespace milion;
    dsp::PitchCorrector::Settings ps;
    ps.manual = choice (id::pitchMode) == 1;
    ps.key = choice (id::pitchKey);
    ps.scaleMask = scales()[(size_t) juce::jlimit (0, (int) scales().size() - 1, choice (id::pitchScale))].mask;
    ps.speedMs = p (id::pitchSpeed);
    ps.humanize = p (id::pitchHumanize) / 100.f;
    ps.toleranceCents = p (id::pitchTolerance);
    ps.amount = p (id::pitchAmount) / 100.f;
    ps.vibrato = p (id::pitchVibrato) / 100.f;
    ps.transpose = p (id::pitchTranspose);
    return ps;
}

bool MilionProcessor::startPreview (double t)
{
    return preview.start (t, pitch.settings, p (milion::id::pitchFormant));
}

bool MilionProcessor::renderTunedVoice (juce::AudioBuffer<float>& out)
{
    if (! capture.hasAudio()) return false;
    const double sr = capture.audioSampleRate(), t0 = capture.audioStartTime();
    const int len = (int) std::llround ((capture.audioEndTime() - t0) * sr);
    if (len <= 0) return false;
    constexpr int block = 512;
    milion::dsp::PreviewPlayer offline (capture, notes);
    offline.prepareOffline (sr, block);
    if (! offline.startOffline (t0, pitch.settings, p (milion::id::pitchFormant))) return false;
    out.setSize (1, len);
    out.clear();
    std::vector<float> buf ((size_t) block);
    float* outs[1] = { buf.data() };
    // A prévia começa um pouco antes (latência do afinador): cada bloco diz em que tempo da
    // gravação ele está, e a amostra vai para a mesma posição na saída.
    for (int guard = 0; guard < len / block + 64; ++guard)
    {
        offline.renderBlock (outs, 1, block);
        const double first = offline.position() - (double) block / sr;
        const auto k0 = (juce::int64) std::llround ((first - t0) * sr);
        for (int i = 0; i < block; ++i)
        {
            const auto k = k0 + i;
            if (k >= 0 && k < len) out.setSample (0, (int) k, buf[(size_t) i]);
        }
        if (k0 + block >= len) break;
    }
    return true;
}

bool MilionProcessor::startHarmonyPreview (double t)
{
    using namespace milion;
    dsp::PreviewPlayer::HarmonyPreview hp;
    auto& hs = hp.settings;
    hs.enabled = on (id::harmOn) && choice (id::source) == milion::VoiceMode;
    hs.midi = false; // na prévia não chega teclado: usa a escala
    hs.key = choice (id::pitchKey);
    hs.scaleMask = scales()[(size_t) juce::jlimit (0, (int) scales().size() - 1, choice (id::pitchScale))].mask;
    const int listen = harmListen.load();
    for (size_t k = 0; k < (size_t) dsp::HarmonySettings::kVoices; ++k)
    {
        const auto& ids = id::harmonyVoices()[k];
        auto& v = hs.voices[k];
        v.on = on (ids.on) && dsp::harmonyListenKeepsVoice (listen, (int) k);
        v.interval = choice (ids.interval);
        v.formantSemis = p (ids.formant);
        v.humanize = p (ids.humanize) / 100.f;
        hp.levelDb[k] = p (ids.level); hp.pan[k] = p (ids.pan) / 100.f; hp.humanize[k] = v.humanize;
    }
    hp.keepMain = dsp::harmonyListenKeepsMain (listen);
    hp.sections = &harmonySections;
    hp.bpm = std::max (20.0, hostBpm.load());
    return preview.start (t, pitch.settings, p (id::pitchFormant), &hp);
}

void MilionProcessor::setWithUndo (const char* pid, float v)
{
    if (auto* prm = apvts.getParameter (pid))
    {
        const float before = prm->getValue(), after = prm->convertTo0to1 (v);
        if (std::abs (before - after) < 1.0e-6f) return;
        const juce::String key (pid);
        if (std::none_of (analysisUndo.begin(), analysisUndo.end(), [&] (auto& e) { return e.first == key; }))
            analysisUndo.push_back ({ key, before });
        prm->beginChangeGesture(); prm->setValueNotifyingHost (after); prm->endChangeGesture();
    }
}

bool MilionProcessor::loadReference (const juce::File& f, juce::String& error)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr) { error = "Não consegui abrir esse arquivo de áudio."_u; return false; }
    const int len = (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * 180.0));
    juce::AudioBuffer<float> b ((int) std::min (2u, r->numChannels), len);
    r->read (&b, 0, len, 0, true, b.getNumChannels() > 1);
    auto prof = milion::dsp::SoundProfile::analyse (b, r->sampleRate);
    if (! prof.valid) { error = "O áudio é curto ou baixo demais para analisar (use pelo menos 5 s com som)."_u; return false; }
    refProfile = prof;
    refName = f.getFileName();
    return true;
}

void MilionProcessor::startOwnCapture()
{
    matchCapDone.store (false);
    matchCapPos.store (0);
    matchCap.clear();
    matchCapArmed.store (true);
}

juce::String MilionProcessor::applyMatch()
{
    using namespace milion::dsp;
    if (! refProfile.valid) return "Carregue uma referência primeiro."_u;
    ownProfile = SoundProfile::analyse (matchCap, currentSr);
    matchCapDone.store (false);
    if (! ownProfile.valid) return "Não deu para ouvir sua faixa direito: toque um trecho com som por 20 s."_u;

    analysisUndo.clear();
    for (size_t k = 0; k < matchGains.size(); ++k) matchGainsBefore[k] = matchGains[k].load();
    matchUndoPending = true;

    const auto curve = matchCurve (refProfile, ownProfile);
    for (size_t k = 0; k < curve.size(); ++k) matchGains[k].store (curve[k]);
    setWithUndo (id::matchOn, 1.f);

    juce::StringArray done { "EQ de referência (27 faixas)"_u };
    const float dyn = ownProfile.dynRangeDb - refProfile.dynRangeDb;
    if (std::abs (dyn) > 1.5f)
    {
        setWithUndo (id::compOn, 1.f);
        setWithUndo (id::compThresh, juce::jlimit (-50.f, -6.f, p (id::compThresh) - dyn * 1.5f));
        setWithUndo (id::compRatio, juce::jlimit (1.5f, 8.f, p (id::compRatio) + dyn * 0.3f));
        done.add (dyn > 0 ? "mais compressão"_u : "menos compressão"_u);
    }
    const float wet = refProfile.wetness - ownProfile.wetness;
    if (std::abs (wet) > 0.06f)
    {
        // A faixa é ouvida antes do reverb do plugin: igualar de novo mediria o mesmo e somaria
        // outra vez. Parte do volume de reverb de antes do último ajuste (se ninguém mexeu).
        const float mixNow = autoBaseFor (id::rvbMix, on (id::rvbOn) ? p (id::rvbMix) : 0.f);
        const float mixNew = juce::jlimit (0.f, 40.f, mixNow + wet * 45.f);
        setWithUndo (id::rvbOn, mixNew > 2.f ? 1.f : 0.f);
        setWithUndo (id::rvbMix, mixNew);
        rememberAutoBase (id::rvbMix, mixNow);
        done.add (wet > 0 ? "mais ambiente" : "menos ambiente");
    }
    const float corr = ownProfile.correlation - refProfile.correlation;
    if (corr > 0.12f)
    {
        const float widthNow = autoBaseFor (id::width, p (id::width)); // ouvida antes do Estéreo: idem
        setWithUndo (id::width, juce::jlimit (60.f, 180.f, widthNow + corr * 100.f));
        rememberAutoBase (id::width, widthNow);
        if (refProfile.correlation < 0.7f) { setWithUndo (id::dblOn, 1.f); setWithUndo (id::dblAmount, 20.f); }
        done.add ("mais aberto no estéreo"_u);
    }
    const float sib = ownProfile.sibilanceDb - refProfile.sibilanceDb;
    if (sib > 2.f)
    {
        setWithUndo (id::dsOn, 1.f);
        setWithUndo (id::dsRange, juce::jlimit (0.f, 14.f, p (id::dsRange) + std::min (4.f, sib)));
        done.add ("'S' mais controlado");
    }
    return "Igualado a "_u + refName + ": " + done.joinIntoString (", ") + ".";
}

void MilionProcessor::undoAnalysis()
{
    if (matchUndoPending)
    {
        for (size_t k = 0; k < matchGains.size(); ++k) matchGains[k].store (matchGainsBefore[k]);
        matchUndoPending = false;
    }
    for (auto& [pid, value] : analysisUndo)
        if (auto* prm = apvts.getParameter (pid))
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (value);
            prm->endChangeGesture();
        }
    analysisUndo.clear();
}

// ----------------------------------------------------------------------------------------------
int MilionProcessor::getNumPrograms() { return (int) factoryPresets().size(); }

void MilionProcessor::setCurrentProgram (int index)
{
    const auto& list = factoryPresets();
    if (index < 0 || index >= (int) list.size()) return;
    currentProgram = index;
    const bool keepManual = manualTuningActive() && hasManualNotes();
    applyPreset (apvts, list[(size_t) index]); // volta tudo ao padrão (Modo = Automático)
    if (keepManual) useManualTuning();
    currentPresetName = list[(size_t) index].name;
    autoBase.clear();
    markPresetClean();
}

juce::StringArray MilionProcessor::levelBoosters() const
{
    juce::StringArray b;
    const bool guitar = choice (id::source) == 1;
    if (p (id::outGain) > 0.5f) b.add ("Saída +"_u + juce::String (p (id::outGain), 1) + " dB");
    if (compActive && comp.getMakeupDb() > 4.f) b.add ("compensação do compressor +"_u + juce::String (comp.getMakeupDb(), 1) + " dB");
    if (on (id::punchOn) && p (id::punchAmount) > 40.f) b.add ("Punch");
    if (on (id::harmOn) && choice (id::source) == VoiceMode) b.add ("Harmonias");
    if (on (id::dblOn) && p (id::dblAmount) > 20.f) b.add ("Dobra");
    if (on (id::chOn) && p (id::chMix) > 50.f) b.add ("Modulação"_u);
    if (on (id::dlyOn) && dlyMix01 > 0.2f) b.add ("Delay");
    if (rvbActive && rvbMix01 > 0.25f) b.add ("Reverb");
    if (p (id::width) > 120.f) b.add ("Estéreo "_u + juce::String (juce::roundToInt (p (id::width))) + "%");
    return b;
}

float MilionProcessor::autoBaseFor (const char* pid, float current) const
{
    const auto it = autoBase.find (pid);
    return it != autoBase.end() && std::abs (it->second.second - current) < 1.0e-3f ? it->second.first : current;
}

void MilionProcessor::rememberAutoBase (const char* pid, float base)
{
    autoBase[pid] = { base, p (pid) };
}

double MilionProcessor::inputCorrectionDb (double hz) const
{
    const double sr = currentSr > 0 ? currentSr : 44100.0;
    double db = milion::dsp::ProfileEq::magnitudeDb (activeMicCurve(), p (id::micAmount) / 100.f, sr, hz);
    if (choice (id::source) == 1)
    {
        const int gi = juce::jlimit (0, 1, choice (id::gtrString)) * 2 + juce::jlimit (0, 1, choice (id::gtrPickup));
        db += milion::dsp::ProfileEq::magnitudeDb (guitarProfiles()[(size_t) gi], p (id::gtrAmount) / 100.f, sr, hz);
    }
    return db;
}

double MilionProcessor::hiddenEqResponseDb (double hz) const
{
    const double sr = currentSr > 0 ? currentSr : 44100.0;
    double db = inputCorrectionDb (hz);

    // EQ de referência: as 27 faixas, interpoladas em oitavas.
    if (on (id::matchOn))
    {
        const double amt = p (id::matchAmount) / 100.0;
        const double k = std::log2 (hz / 40.0) * 3.0;
        const int k0 = juce::jlimit (0, kMatchBands - 1, (int) std::floor (k)), k1 = std::min (kMatchBands - 1, k0 + 1);
        const double t = juce::jlimit (0.0, 1.0, k - k0);
        db += amt * (matchGains[(size_t) k0].load() * (1.0 - t) + matchGains[(size_t) k1].load() * t);
    }

    // Macros: o que elas somam por cima dos pontos Abafado, Presença e Brilho, e a prateleira própria do Brilho.
    const auto mc = Macros::fromPercent (p (id::macroPresence), p (id::macroRasp), p (id::macroSpace), p (id::macroBright), p (id::macroControl));
    auto peakDb = [&] (double f, double q, double g) { return BiquadCoeffs::peak (sr, f, q, g).magnitudeDb (sr, hz); };
    const bool tone = on (id::toneOn);
    if (mc.presence != 0.f)
    {
        const float pres = tone ? p (id::presGain) : 0.f;
        db += peakDb (p (id::presFreq), p (id::presQ), mc.presGainDb (pres)) - (tone ? peakDb (p (id::presFreq), p (id::presQ), pres) : 0.0);
        if (on (id::eqcOn))
            db += peakDb (p (id::mudFreq), p (id::mudQ), mc.mudGainDb (p (id::mudGain))) - peakDb (p (id::mudFreq), p (id::mudQ), p (id::mudGain));
    }
    if (mc.bright != 0.f)
    {
        const float air = tone ? p (id::airGain) : 0.f;
        db += BiquadCoeffs::highShelf (sr, p (id::airFreq), 0.7, mc.airGainDb (air)).magnitudeDb (sr, hz)
            - (tone ? BiquadCoeffs::highShelf (sr, p (id::airFreq), 0.7, air).magnitudeDb (sr, hz) : 0.0);
        db += BiquadCoeffs::highShelf (sr, Macros::brightHz, 0.7, mc.brightShelfDb()).magnitudeDb (sr, hz);
    }
    return db;
}

void MilionProcessor::startAnalysis()
{
    // Copia a curva agora (a análise roda em outra thread).
    std::vector<std::pair<double, double>> table;
    for (double f = 40; f < 20000; f *= std::pow (2.0, 1.0 / 12.0)) table.push_back ({ f, inputCorrectionDb (f) });
    assistant.start (choice (id::source) == 1, [table] (double hz)
    {
        auto it = std::lower_bound (table.begin(), table.end(), hz, [] (const auto& e, double v) { return e.first < v; });
        if (it == table.begin()) return table.front().second;
        if (it == table.end()) return table.back().second;
        const auto& a = *(it - 1); const auto& b = *it;
        return a.second + (b.second - a.second) * std::log (hz / a.first) / std::log (b.first / a.first);
    });
}

void MilionProcessor::markPresetClean()
{
    presetBase.clear();
    for (auto* prm : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
            presetBase[r->getParameterID()] = r->getValue();
}

bool MilionProcessor::isPresetModified() const
{
    if (presetBase.empty()) return false; // sem referência (projeto antigo): não pergunta à toa
    for (auto* prm : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            const auto pid = r->getParameterID();
            if (pid == milion::id::source || milion::keptAcrossPresets (pid)) continue;
            const auto it = presetBase.find (pid);
            if (it == presetBase.end() || std::abs (it->second - r->getValue()) > 1.0e-4f) return true;
        }
    return false;
}

// Nome do elemento com os ajustes guardados de cada modo no projeto.
static const char* modeTag (int m) { return m == 0 ? "ModoVoz" : m == 1 ? "ModoViolao" : "ModoVozViolao"; }

juce::String MilionProcessor::baseToString (const PresetBase& b)
{
    juce::StringArray a;
    for (auto& [k, v] : b) a.add (k + "=" + juce::String (v, 6));
    return a.joinIntoString (";");
}

MilionProcessor::PresetBase MilionProcessor::baseFromString (const juce::String& s)
{
    PresetBase b;
    for (auto& t : juce::StringArray::fromTokens (s, ";", ""))
        if (t.contains ("=")) b[t.upToFirstOccurrenceOf ("=", false, false)] = t.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
    return b;
}

bool MilionProcessor::loadUserPresetFile (const juce::File& f)
{
    const bool keepManual = manualTuningActive() && hasManualNotes();
    if (! milion::loadUserPreset (apvts, f)) return false;
    if (keepManual) useManualTuning();
    currentPresetName = f.getFileNameWithoutExtension();
    return true;
}

bool MilionProcessor::hasManualNotes()
{
    const juce::SpinLock::ScopedLockType sl (notes.lock);
    return ! notes.notes.empty();
}

void MilionProcessor::useManualTuning()
{
    if (manualTuningActive()) return;
    if (auto* prm = apvts.getParameter (milion::id::pitchMode))
        prm->setValueNotifyingHost (prm->convertTo0to1 (1.0f));
}

const juce::String MilionProcessor::getProgramName (int index)
{
    const auto& list = factoryPresets();
    if (index < 0 || index >= (int) list.size()) return {};
    return list[(size_t) index].category + " - " + list[(size_t) index].name;
}

void MilionProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    xml->setAttribute ("preset", currentPresetName);
    xml->setAttribute ("baixaLatencia", lowLatency.load());
    if (editorWidth.load() > 0 && editorHeight.load() > 0)
    {
        xml->setAttribute ("janelaLargura", editorWidth.load());
        xml->setAttribute ("janelaAltura", editorHeight.load());
    }
    xml->createNewChildElement ("PresetBase")->setAttribute ("v", baseToString (presetBase));
    // Ruído aprendido (Aprender ruído): vai com o projeto, não com os presets.
    if (const auto prof = denoiser.getProfile(); prof.size() >= 2)
    {
        juce::String v;
        for (auto& [hz, pw] : prof) v << juce::String (hz, 1) << ":" << juce::String (pw, 9) << ";";
        xml->createNewChildElement ("PerfilRuido")->setAttribute ("v", v);
    }
    // Gabinete por arquivo: as amostras vão no projeto (o arquivo pode não existir em outro computador).
    {
        const juce::SpinLock::ScopedLockType sl (cabIrLock);
        if (cabIr.getNumSamples() > 1)
        {
            auto* e = xml->createNewChildElement ("GabineteIR");
            e->setAttribute ("nome", cabIrName);
            e->setAttribute ("sr", cabIrSr);
            e->setAttribute ("canais", cabIr.getNumChannels());
            juce::MemoryBlock mb;
            for (int c = 0; c < cabIr.getNumChannels(); ++c)
                mb.append (cabIr.getReadPointer (c), sizeof (float) * (size_t) cabIr.getNumSamples());
            e->setAttribute ("v", mb.toBase64Encoding());
        }
    }
    auto* notesXml = xml->createNewChildElement ("Notes");
    {
        const juce::SpinLock::ScopedLockType sl (notes.lock);
        for (auto& n : notes.notes)
        {
            auto* e = notesXml->createNewChildElement ("N");
            e->setAttribute ("s", n.start); e->setAttribute ("e", n.end);
            e->setAttribute ("d", n.detected); e->setAttribute ("t", n.target);
            e->setAttribute ("f", n.flatten); e->setAttribute ("on", n.enabled);
            e->setAttribute ("v", n.vibrato);
            if (n.gainDb != 0) e->setAttribute ("g", n.gainDb);
            if (n.formant != 0) e->setAttribute ("fm", n.formant);
            if (n.forced) e->setAttribute ("forcada", true);
            if (n.fromAuto) e->setAttribute ("daAuto", true);
            if (n.autoTarget) e->setAttribute ("alturaAuto", true);
            if (n.autoShape) e->setAttribute ("jeitoAuto", true);
        }
    }
    // Ajustes guardados de cada modo (Voz / Violão / Voz e violão).
    for (int m = 0; m < 3; ++m)
        if (modeSnapshot[(size_t) m].isValid())
        {
            auto* e = xml->createNewChildElement (modeTag (m));
            e->setAttribute ("preset", modePresetName[(size_t) m]);
            e->setAttribute ("base", baseToString (modePresetBase[(size_t) m]));
            if (auto snap = modeSnapshot[(size_t) m].createXml()) e->addChildElement (snap.release());
        }

    // Trechos com harmonia (da música deste projeto: ficam fora dos presets e dos modos).
    {
        auto* hx = xml->createNewChildElement ("TrechosHarmonia");
        hx->setAttribute ("on", harmonySections.isEnabled());
        for (int k = 0; k < milion::dsp::HarmonySections::kVoices; ++k)
        {
            auto* vx = hx->createNewChildElement ("Voz");
            vx->setAttribute ("n", k + 2); // 2ª, 3ª, 4ª voz
            for (const auto& t : harmonySections.get (k))
            {
                auto* e = vx->createNewChildElement ("T");
                e->setAttribute ("s", t.start); e->setAttribute ("e", t.end);
            }
        }
    }

    // Referência: curva aplicada e retratos (para o gráfico).
    auto* mx = xml->createNewChildElement ("Match");
    mx->setAttribute ("ref", refName);
    auto join = [] (auto&& get) { juce::StringArray a; for (int k = 0; k < milion::dsp::kMatchBands; ++k) a.add (juce::String (get (k), 3)); return a.joinIntoString (","); };
    mx->setAttribute ("gains", join ([this] (int k) { return matchGains[(size_t) k].load(); }));
    if (refProfile.valid) mx->setAttribute ("refBands", join ([this] (int k) { return refProfile.bandDb[(size_t) k]; }));
    if (ownProfile.valid) mx->setAttribute ("ownBands", join ([this] (int k) { return ownProfile.bandDb[(size_t) k]; }));
    copyXmlToBinary (*xml, destData);
}

void MilionProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    currentPresetName = xml->getStringAttribute ("preset", "Padrão"_u);
    lowLatency.store (xml->getBoolAttribute ("baixaLatencia", false));
    xml->removeAttribute ("baixaLatencia");
    editorWidth.store (xml->getIntAttribute ("janelaLargura", 0));
    editorHeight.store (xml->getIntAttribute ("janelaAltura", 0));
    xml->removeAttribute ("janelaLargura");
    xml->removeAttribute ("janelaAltura");
    presetBase.clear();
    {
        std::vector<std::pair<float, float>> prof;
        if (auto* rx = xml->getChildByName ("PerfilRuido"))
            for (auto& item : juce::StringArray::fromTokens (rx->getStringAttribute ("v"), ";", ""))
                if (item.contains (":")) prof.push_back ({ item.upToFirstOccurrenceOf (":", false, false).getFloatValue(),
                                                         item.fromFirstOccurrenceOf (":", false, false).getFloatValue() });
        if (auto* rx = xml->getChildByName ("PerfilRuido")) xml->removeChildElement (rx, true); // não vai para o apvts.state
        denoiser.setProfile (prof);
    }
    {
        juce::AudioBuffer<float> ir;
        double irSr = 0;
        juce::String irName;
        if (auto* e = xml->getChildByName ("GabineteIR"))
        {
            juce::MemoryBlock mb;
            const int ch = juce::jlimit (1, 2, e->getIntAttribute ("canais", 1));
            if (mb.fromBase64Encoding (e->getStringAttribute ("v")) && mb.getSize() >= sizeof (float) * 2 * (size_t) ch)
            {
                const int len = (int) (mb.getSize() / (sizeof (float) * (size_t) ch));
                ir.setSize (ch, len);
                for (int c = 0; c < ch; ++c)
                    std::memcpy (ir.getWritePointer (c), static_cast<const char*> (mb.getData()) + sizeof (float) * (size_t) (c * len), sizeof (float) * (size_t) len);
                irSr = e->getDoubleAttribute ("sr", 48000.0);
                irName = e->getStringAttribute ("nome");
            }
            xml->removeChildElement (e, true);
        }
        setCabIr (std::move (ir), irSr, irName);
    }
    if (auto* bx = xml->getChildByName ("PresetBase"))
    {
        presetBase = baseFromString (bx->getStringAttribute ("v"));
        xml->removeChildElement (bx, true);
    }
    std::vector<PitchNote> loaded;
    if (auto* nx = xml->getChildByName ("Notes"))
    {
        for (auto* e : nx->getChildIterator())
        {
            PitchNote n;
            n.start = e->getDoubleAttribute ("s"); n.end = e->getDoubleAttribute ("e");
            n.detected = (float) e->getDoubleAttribute ("d"); n.target = (float) e->getDoubleAttribute ("t");
            n.flatten = (float) e->getDoubleAttribute ("f"); n.enabled = e->getBoolAttribute ("on", true);
            // Projetos antigos: a "firmeza" tirava deriva e vibrato juntos.
            n.vibrato = (float) e->getDoubleAttribute ("v", 1.0 - n.flatten);
            n.gainDb = (float) e->getDoubleAttribute ("g", 0.0);
            n.formant = (float) e->getDoubleAttribute ("fm", 0.0);
            n.forced = e->getBoolAttribute ("forcada", false);
            n.fromAuto = e->getBoolAttribute ("daAuto", false); // projetos antigos: tocam como antes
            n.autoTarget = e->getBoolAttribute ("alturaAuto", false);
            n.autoShape = e->getBoolAttribute ("jeitoAuto", false);
            loaded.push_back (n);
        }
        xml->removeChildElement (nx, true);
    }
    {
        const juce::SpinLock::ScopedLockType sl (notes.lock);
        notes.notes = std::move (loaded);
    }
    for (int m = 0; m < 3; ++m)
        if (auto* e = xml->getChildByName (modeTag (m)))
        {
            modePresetName[(size_t) m] = e->getStringAttribute ("preset");
            modePresetBase[(size_t) m] = baseFromString (e->getStringAttribute ("base"));
            if (auto* snap = e->getFirstChildElement()) modeSnapshot[(size_t) m] = juce::ValueTree::fromXml (*snap);
            xml->removeChildElement (e, true);
        }
    {
        using milion::dsp::HarmonySection;
        std::array<std::vector<HarmonySection>, milion::dsp::HarmonySections::kVoices> secs;
        bool secOn = false;
        if (auto* hx = xml->getChildByName ("TrechosHarmonia"))
        {
            secOn = hx->getBoolAttribute ("on", false);
            auto read = [] (const juce::XmlElement& parent, std::vector<HarmonySection>& out)
            {
                for (auto* e : parent.getChildWithTagNameIterator ("T"))
                    out.push_back ({ e->getDoubleAttribute ("s"), e->getDoubleAttribute ("e") });
            };
            // Projetos da primeira versão: uma linha só (trechos direto aqui) valem para as três vozes.
            std::vector<HarmonySection> shared;
            read (*hx, shared);
            for (auto& v : secs) v = shared;
            for (auto* vx : hx->getChildWithTagNameIterator ("Voz"))
            {
                const int k = vx->getIntAttribute ("n") - 2;
                if (k >= 0 && k < (int) secs.size()) { secs[(size_t) k].clear(); read (*vx, secs[(size_t) k]); }
            }
            xml->removeChildElement (hx, true);
        }
        for (int k = 0; k < (int) secs.size(); ++k) harmonySections.set (k, std::move (secs[(size_t) k]));
        harmonySections.setEnabled (secOn);
    }
    if (auto* mx = xml->getChildByName ("Match"))
    {
        auto parse = [] (const juce::String& s, auto&& put)
        {
            auto a = juce::StringArray::fromTokens (s, ",", "");
            for (int k = 0; k < std::min (a.size(), milion::dsp::kMatchBands); ++k) put (k, a[k].getFloatValue());
            return a.size() >= milion::dsp::kMatchBands;
        };
        refName = mx->getStringAttribute ("ref");
        parse (mx->getStringAttribute ("gains"), [this] (int k, float v) { matchGains[(size_t) k].store (v); });
        refProfile.valid = parse (mx->getStringAttribute ("refBands"), [this] (int k, float v) { refProfile.bandDb[(size_t) k] = v; });
        ownProfile.valid = parse (mx->getStringAttribute ("ownBands"), [this] (int k, float v) { ownProfile.bandDb[(size_t) k] = v; });
        xml->removeChildElement (mx, true);
    }
    apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MilionProcessor(); }

#if MILION_HEADLESS
// App de celular: só o motor de áudio (a tela é do app).
juce::AudioProcessorEditor* MilionProcessor::createEditor() { return nullptr; }
#else
juce::AudioProcessorEditor* MilionProcessor::createEditor() { return new MilionEditor (*this); }
#endif

juce::File MilionProcessor::cabIrFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Milion").getChildFile ("Gabinetes");
}

void MilionProcessor::setCabIr (juce::AudioBuffer<float> ir, double irSampleRate, const juce::String& name)
{
    {
        const juce::SpinLock::ScopedLockType sl (cabIrLock);
        cabIr.makeCopyOf (ir);
        cabIrSr = irSampleRate;
        cabIrName = ir.getNumSamples() > 1 ? name : juce::String();
    }
    amp.loadIr (std::move (ir), irSampleRate);
}

bool MilionProcessor::loadCabIr (const juce::File& f)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr || r->lengthInSamples < 2 || r->sampleRate <= 0) return false;
    const int ch = juce::jlimit (1, 2, (int) r->numChannels);
    const int len = (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) (milion::dsp::AmpSim::kMaxIrSeconds * r->sampleRate));
    juce::AudioBuffer<float> ir (ch, len);
    if (! r->read (&ir, 0, len, 0, true, ch > 1)) return false;
    if (ir.getMagnitude (0, len) < 1e-6f) return false;
    setCabIr (std::move (ir), r->sampleRate, f.getFileNameWithoutExtension());
    // Escolher um IR já liga o gabinete "Arquivo (IR)".
    if (auto* prm = apvts.getParameter (id::ampCab))
        prm->setValueNotifyingHost (prm->convertTo0to1 ((float) milion::dsp::AmpSim::FileIr));
    return true;
}
