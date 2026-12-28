#include "PitchEditor.h"
#include "../dsp/PYin.h"

namespace milion::ui
{
using dsp::PitchNote;
using dsp::CaptureFrame;

PitchEditor::PitchEditor (MilionProcessor& p) : proc (p)
{
    setWantsKeyboardFocus (true);
    startTimerHz (30);
    rebuildTrace();
    const auto s = proc.pitchSettings();
    autoSignature = { (float) s.key, (float) s.scaleMask, s.vibrato };
}

int PitchEditor::keyIndex() const { return (int) proc.apvts.getRawParameterValue (id::pitchKey)->load(); }
int PitchEditor::scaleMask() const
{
    const int s = (int) proc.apvts.getRawParameterValue (id::pitchScale)->load();
    return scales()[(size_t) juce::jlimit (0, (int) scales().size() - 1, s)].mask;
}

float PitchEditor::yForMidi (float m) const { return (float) rulerH + (midiTop - m) * semitonePx; }
float PitchEditor::midiForY (float y) const { return midiTop - (y - (float) rulerH) / semitonePx; }
float PitchEditor::xForTime (double t) const { return (float) keyW + (float) ((t - viewStart) * pxPerSec); }
double PitchEditor::timeForX (float x) const { return viewStart + (x - (float) keyW) / pxPerSec; }

juce::String PitchEditor::noteLabel (float midi, bool withFlat)
{
    static const juce::String flats[12] = { {}, "Ré♭"_u, {}, "Mi♭"_u, {}, {}, "Sol♭"_u, {}, "Lá♭"_u, {}, "Si♭"_u, {} };
    const int m = (int) std::lround (midi);
    const int pc = (m % 12 + 12) % 12;
    const int oct = (m - pc) / 12 - 1;
    juce::String lab = noteNames()[pc] + juce::String (oct);
    if (withFlat && flats[pc].isNotEmpty()) lab << " / " << flats[pc] << juce::String (oct);
    return lab;
}

juce::String PitchEditor::centsLabel (float midi)
{
    const int c = (int) std::lround ((midi - std::round (midi)) * 100.f);
    if (c == 0) return {};
    return (c > 0 ? "+" : "") + juce::String (c) + "c";
}

juce::Rectangle<float> PitchEditor::noteRect (const PitchNote& n) const
{
    const float x0 = xForTime (n.start), x1 = xForTime (n.end);
    const float y = yForMidi (n.target + 0.5f);
    return { x0, y, std::max (3.f, x1 - x0), semitonePx };
}

std::vector<PitchNote> PitchEditor::notesCopy() const
{
    const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
    return proc.notes.notes;
}

int PitchEditor::noteAt (juce::Point<float> pt) const
{
    const auto ns = notesCopy();
    for (int i = (int) ns.size() - 1; i >= 0; --i)
        if (noteRect (ns[(size_t) i]).expanded (0, 2).contains (pt)) return i;
    return -1;
}

int PitchEditor::edgeAt (juce::Point<float> pt, bool& leftEdge) const
{
    const auto ns = notesCopy();
    for (int i = (int) ns.size() - 1; i >= 0; --i)
    {
        const auto r = noteRect (ns[(size_t) i]);
        if (r.getWidth() < 16 || ! r.expanded (0, 2).contains (pt)) continue;
        if (pt.x - r.getX() <= 5) { leftEdge = true; return i; }
        if (r.getRight() - pt.x <= 5) { leftEdge = false; return i; }
    }
    return -1;
}

// ---- Forçar nota ---------------------------------------------------------------------------------
std::optional<PitchNote> PitchEditor::makeForcedNote (const std::vector<PitchNote>& notes,
                                                      const std::vector<CaptureFrame>& trace, double t, float midi)
{
    constexpr double minLen = 0.05, defaultLen = 0.25, reach = 0.15, joinGap = 0.08;

    double lo = 0, hi = 1.0e9; // espaço livre entre as notas vizinhas
    for (const auto& n : notes)
    {
        if (t >= n.start && t <= n.end) return std::nullopt;
        if (n.end < t) lo = std::max (lo, n.end);
        if (n.start > t) hi = std::min (hi, n.start);
    }

    // Quadro com voz mais perto do clique (dentro do espaço livre).
    size_t best = trace.size();
    double bestD = reach;
    for (size_t i = 0; i < trace.size(); ++i)
    {
        const auto& f = trace[i];
        if (f.midi < 0 || f.time <= lo || f.time >= hi) continue;
        const double d = std::abs (f.time - t);
        if (d < bestD) { bestD = d; best = i; }
    }

    double a = t - defaultLen * 0.5, b = t + defaultLen * 0.5;
    if (best < trace.size())
    {
        // Estende pelo trecho com voz, pulando buracos curtos.
        size_t i0 = best, i1 = best;
        for (size_t k = best; k-- > 0;)
        {
            if (trace[k].time <= lo || trace[i0].time - trace[k].time > joinGap) break;
            if (trace[k].midi >= 0) i0 = k;
        }
        for (size_t k = best + 1; k < trace.size(); ++k)
        {
            if (trace[k].time >= hi || trace[k].time - trace[i1].time > joinGap) break;
            if (trace[k].midi >= 0) i1 = k;
        }
        a = std::min (trace[i0].time - 0.003, t);
        b = std::max (trace[i1].time + 0.003, t);
        if (b - a < minLen) { const double c = 0.5 * (a + b); a = c - minLen; b = c + minLen; }
    }
    a = std::max (a, lo);
    b = std::min (b, hi);
    if (b - a < minLen) return std::nullopt;

    // Altura cantada no trecho (mediana); sem curva gravada, a própria nota escolhida.
    std::vector<float> vals;
    for (const auto& f : trace)
        if (f.midi >= 0 && f.time >= a && f.time <= b) vals.push_back (f.midi);
    PitchNote n;
    n.start = a; n.end = b;
    n.target = juce::jlimit (24.f, 96.f, std::round (midi));
    if (vals.empty()) n.detected = n.target;
    else
    {
        std::nth_element (vals.begin(), vals.begin() + (long) vals.size() / 2, vals.end());
        n.detected = vals[vals.size() / 2];
    }
    n.flatten = 0.6f; // onde o detector falhou a voz costuma estar instável: começa mais firme
    n.enabled = true;
    n.forced = true;
    return n;
}

int PitchEditor::addForcedNote (double time, float midi)
{
    const auto before = notesCopy();
    auto n = makeForcedNote (before, trace, time, midi);
    if (! n) return -1;
    // Em volta da nota forçada tudo continua como estava (na automática, se era ela que tocava ali).
    n->fromAuto = before.empty() || std::any_of (before.begin(), before.end(), [] (const PitchNote& x) { return x.fromAuto; });
    pushUndo();
    int index = 0;
    {
        const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
        auto& ns = proc.notes.notes;
        auto it = std::upper_bound (ns.begin(), ns.end(), n->start, [] (double v, const PitchNote& x) { return v < x.start; });
        index = (int) (it - ns.begin());
        ns.insert (it, *n);
    }
    selected = { index };
    if (onSelectionChanged) onSelectionChanged();
    repaint();
    return index;
}

void PitchEditor::resizeNote (std::vector<PitchNote>& ns, int i, bool leftEdge, double t)
{
    if (i < 0 || i >= (int) ns.size()) return;
    constexpr double minLen = 0.04;
    auto& n = ns[(size_t) i];
    if (leftEdge)
    {
        const double lo = i > 0 ? ns[(size_t) i - 1].end : 0.0;
        n.start = std::max (lo, std::min (t, n.end - minLen));
    }
    else
    {
        const double hi = i + 1 < (int) ns.size() ? ns[(size_t) i + 1].start : 1.0e9;
        n.end = std::min (hi, std::max (t, n.start + minLen));
    }
}

// ------------------------------------------------------------------------------------------------
std::vector<PitchNote> PitchEditor::segment (const std::vector<CaptureFrame>& frames)
{
    return dsp::segmentNotes (frames);
}

void PitchEditor::loadAutoFrames()
{
    autoFrames.clear();
    if (! proc.capture.hasAudio()) return;
    const auto audio = proc.capture.copyAudio();
    autoFrames = dsp::engineTrace (audio.data(), (int) audio.size(), proc.capture.audioSampleRate(), proc.capture.audioStartTime());
}

// Nota que a automática mais usa dentro desta nota (-1 = sem gravação deste trecho).
float PitchEditor::autoTargetFor (const PitchNote& n, const std::vector<float>& targets) const
{
    std::array<int, 128> votes {};
    int best = -1;
    auto it = std::lower_bound (autoFrames.begin(), autoFrames.end(), n.start, [] (const CaptureFrame& f, double v) { return f.time < v; });
    for (; it != autoFrames.end() && it->time <= n.end; ++it)
    {
        const int t = (int) std::lround (targets[(size_t) (it - autoFrames.begin())]);
        if (t < 0 || t > 127) continue;
        ++votes[(size_t) t];
        if (best < 0 || votes[(size_t) t] > votes[(size_t) best]) best = t;
    }
    return (float) best;
}

void PitchEditor::followAuto (PitchNote& n) const
{
    n.target = (float) dsp::PitchCorrector::nearestAllowed (n.detected, keyIndex(), scaleMask());
    n.autoTarget = n.autoShape = true;
    n.flatten = 1.0f;
    n.vibrato = proc.pitchSettings().vibrato;
    n.enabled = true;
}

void PitchEditor::refreshAutoTargets (bool settingsChanged)
{
    auto ns = notesCopy();
    if (std::none_of (ns.begin(), ns.end(), [] (const PitchNote& n) { return n.autoTarget; })) return;
    if (autoFrames.empty()) loadAutoFrames(); // ex.: a janela foi fechada e reaberta
    const auto s = proc.pitchSettings();
    const auto targets = dsp::autoTargets (autoFrames, s);
    for (auto& n : ns)
    {
        if (n.autoTarget)
        {
            if (const float t = autoTargetFor (n, targets); t >= 0) n.target = t;
            else if (settingsChanged) n.target = (float) dsp::PitchCorrector::nearestAllowed (n.detected, s.key, s.scaleMask);
        }
        if (n.autoShape) n.vibrato = s.vibrato;
    }
    { const juce::SpinLock::ScopedLockType sl (proc.notes.lock); proc.notes.notes = std::move (ns); }
    if (onSelectionChanged) onSelectionChanged();
    repaint();
}

void PitchEditor::rebuildTrace()
{
    const int n = proc.capture.size();
    trace.clear(); trace.reserve ((size_t) n);
    for (int i = 0; i < n; ++i) trace.push_back (proc.capture[i]);
    std::stable_sort (trace.begin(), trace.end(), [] (const CaptureFrame& a, const CaptureFrame& b) { return a.time < b.time; });
    trace = dsp::cleanPitchTrace (std::move (trace)); // tira as agulhas de erro de oitava
    lastCaptureSize = n;
}

void PitchEditor::setRecording (bool shouldRecord)
{
    if (shouldRecord)
    {
        proc.stopPreview();
        proc.capture.ensureAudio (proc.getSampleRateSafe());
        proc.capture.clear();
        proc.capture.armed.store (true);
        return;
    }
    proc.capture.armed.store (false);
    rebuildTrace();
    // Com o áudio gravado, refaz a curva com o pYIN (mais estável que a detecção ao vivo).
    if (proc.capture.hasAudio())
    {
        const auto audio = proc.capture.copyAudio();
        auto better = dsp::PYin::analyse (audio.data(), (int) audio.size(), proc.capture.audioSampleRate(), proc.capture.audioStartTime());
        const bool anyVoiced = std::any_of (better.begin(), better.end(), [] (const dsp::CaptureFrame& f) { return f.midi >= 0; });
        if (anyVoiced) trace = dsp::cleanPitchTrace (std::move (better));
    }
    // As notas saem da própria afinação automática, com os ajustes de agora: sem edição, o Manual
    // toca igual ao Automático.
    loadAutoFrames();
    auto fresh = dsp::autoNotes (autoFrames.empty() ? trace : autoFrames, proc.pitchSettings());
    if (! fresh.empty())
    {
        // Substitui só o trecho regravado, mantendo as edições fora dele.
        const double a = trace.front().time, b = trace.back().time;
        pushUndo();
        const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
        auto& ns = proc.notes.notes;
        ns.erase (std::remove_if (ns.begin(), ns.end(), [&] (const PitchNote& x) { return x.end > a && x.start < b; }), ns.end());
        ns.insert (ns.end(), fresh.begin(), fresh.end());
        std::sort (ns.begin(), ns.end(), [] (const PitchNote& x, const PitchNote& y) { return x.start < y.start; });
        viewStart = std::max (0.0, a - 0.5);
    }
    selected.clear();
    if (onSelectionChanged) onSelectionChanged();
    repaint();
}

void PitchEditor::loadVoice (const float* mono, int numSamples, double sampleRate)
{
    proc.stopPreview();
    proc.capture.loadAudio (mono, numSamples, sampleRate, 0.0);
    trace.clear();
    live.clear(); // o histórico ao vivo era de outra gravação
    lastCaptureSize = 0;
    if (proc.capture.hasAudio())
    {
        auto frames = dsp::PYin::analyse (mono, numSamples, sampleRate, 0.0);
        for (const auto& f : frames) proc.capture.push (f.time, f.midi, f.rms); // a curva volta ao reabrir a janela
        lastCaptureSize = proc.capture.size();
        trace = dsp::cleanPitchTrace (std::move (frames));
    }
    loadAutoFrames();
    auto fresh = dsp::autoNotes (autoFrames, proc.pitchSettings());
    pushUndo();
    {
        const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
        proc.notes.notes = std::move (fresh);
    }
    viewStart = 0.0;
    selected.clear();
    if (onSelectionChanged) onSelectionChanged();
    repaint();
}

void PitchEditor::clearAll()
{
    proc.stopPreview();
    proc.capture.armed.store (false);
    proc.capture.clear();
    trace.clear();
    autoFrames.clear();
    if (! notesCopy().empty()) pushUndo();
    { const juce::SpinLock::ScopedLockType sl (proc.notes.lock); proc.notes.notes.clear(); }
    selected.clear();
    if (onSelectionChanged) onSelectionChanged();
    repaint();
}

void PitchEditor::snapToScale()
{
    const int key = keyIndex(), mask = scaleMask();
    pushUndo();
    const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
    for (auto& n : proc.notes.notes)
    {
        n.target = (float) dsp::PitchCorrector::nearestAllowed (n.detected, key, mask);
        n.autoTarget = false;
    }
    repaint();
}

void PitchEditor::resetTargets()
{
    pushUndo();
    {
        const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
        for (auto& n : proc.notes.notes)
        {
            n.fromAuto = true; // vale também para notas de projetos antigos
            if (n.forced) { n.target = std::round (n.detected); n.enabled = true; }
            else followAuto (n);
        }
    }
    refreshAutoTargets();
    repaint();
}

float& PitchEditor::field (dsp::PitchNote& n, NoteField f)
{
    switch (f)
    {
        case NoteField::Vibrato: return n.vibrato;
        case NoteField::Gain:    return n.gainDb;
        case NoteField::Formant: return n.formant;
        default:                 return n.flatten;
    }
}

void PitchEditor::setFieldForSelection (NoteField f, float v)
{
    static const int tags[] = { tagFlatten, tagVibrato, tagGain, tagFormant };
    pushUndo (tags[(int) f]);
    const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
    auto& ns = proc.notes.notes;
    auto apply = [&] (PitchNote& n)
    {
        field (n, f) = v;
        // Deriva e Vibrato passam a ser os da nota; Volume e Formante não mudam a afinação.
        if (f == NoteField::Drift || f == NoteField::Vibrato) n.autoTarget = n.autoShape = false;
    };
    if (selected.empty()) for (auto& n : ns) apply (n);
    else for (int i : selected) if (i < (int) ns.size()) apply (ns[(size_t) i]);
    repaint();
}

float PitchEditor::selectionField (NoteField f) const
{
    auto ns = notesCopy();
    if (! selected.empty() && selected[0] < (int) ns.size()) return field (ns[(size_t) selected[0]], f);
    if (! ns.empty()) return field (ns[0], f);
    dsp::PitchNote d; d.flatten = 0.3f;
    return field (d, f);
}

// ---- Desfazer/Refazer ---------------------------------------------------------------------------
void PitchEditor::pushUndo (int tag)
{
    history.push (notesCopy(), tag);
    proc.useManualTuning(); // editar notas só tem efeito na DAW no modo Manual
    historyChanged();
}

void PitchEditor::historyChanged()
{
    if (onHistoryChanged) onHistoryChanged();
}

bool PitchEditor::undo()
{
    bool done;
    { const juce::SpinLock::ScopedLockType sl (proc.notes.lock); done = history.undo (proc.notes.notes); }
    if (! done) return false;
    refreshAutoTargets(); // o tom pode ter mudado desde essa etapa
    selected.clear(); // os índices podem não valer mais
    if (onSelectionChanged) onSelectionChanged();
    historyChanged();
    repaint();
    return true;
}

bool PitchEditor::redo()
{
    bool done;
    { const juce::SpinLock::ScopedLockType sl (proc.notes.lock); done = history.redo (proc.notes.notes); }
    if (! done) return false;
    refreshAutoTargets(); // o tom pode ter mudado desde essa etapa
    selected.clear();
    if (onSelectionChanged) onSelectionChanged();
    historyChanged();
    repaint();
    return true;
}

// ---- Macros de correção --------------------------------------------------------------------------
void PitchEditor::applyCenterCorrection (std::vector<PitchNote>& notes, const std::vector<int>& selection,
                                         float amount, int key, int mask)
{
    amount = juce::jlimit (0.f, 1.f, amount);
    auto apply = [&] (PitchNote& n)
    {
        const float centre = (float) dsp::PitchCorrector::nearestAllowed (n.detected, key, mask);
        n.target = n.detected + amount * (centre - n.detected);
        n.autoTarget = false;
        n.enabled = true;
    };
    if (selection.empty()) for (auto& n : notes) apply (n);
    else for (int i : selection) if (i >= 0 && i < (int) notes.size()) apply (notes[(size_t) i]);
}

void PitchEditor::correctCenter (float amount)
{
    if (notesCopy().empty()) return;
    pushUndo (tagCenter);
    const int key = keyIndex(), mask = scaleMask();
    { const juce::SpinLock::ScopedLockType sl (proc.notes.lock); applyCenterCorrection (proc.notes.notes, selected, amount, key, mask); }
    repaint();
}

// ------------------------------------------------------------------------------------------------
void PitchEditor::timerCallback()
{
    // Tom, escala ou vibrato mudaram: as notas não editadas acompanham a automática.
    if (! proc.capture.armed.load() && ! dragging)
    {
        const auto s = proc.pitchSettings();
        const std::array<float, 3> sig { (float) s.key, (float) s.scaleMask, s.vibrato };
        if (sig != autoSignature) { autoSignature = sig; refreshAutoTargets (true); }
    }

    const bool playing = proc.hostPlaying.load();
    const double t = proc.hostTimeSeconds.load();
    const float det = proc.pitchDetectedMidi();

    if (proc.capture.armed.load() && proc.capture.size() != lastCaptureSize) rebuildTrace();

    if (proc.isPreviewing() && proc.hostPlaying.load()) proc.stopPreview();
    if (proc.isPreviewing())
    {
        const double pt = proc.previewPosition();
        previewStallTicks = std::abs (pt - lastPreviewTime) < 1e-6 ? previewStallTicks + 1 : 0;
        previewBlocked = false;
        lastPreviewTime = pt;
        resumeTime = pt;
        const float w = (float) (getWidth() - keyW);
        if (! dragging && (xForTime (pt) > (float) keyW + w * 0.9f || xForTime (pt) < (float) keyW))
            viewStart = pt - (w * 0.1f) / pxPerSec;
    }
    else { previewStallTicks = 0; }

    if (playing && ! wasPlaying) followPlayhead = true; // play de novo: a tela volta a seguir o cursor
    wasPlaying = playing;
    if (playing)
    {
        live.push_back ({ t, det });
        if (live.size() > 900) live.erase (live.begin(), live.begin() + 300);
        const float w = (float) (getWidth() - keyW);
        if (followPlayhead && ! dragging && (xForTime (t) > (float) keyW + w * 0.85f || xForTime (t) < (float) keyW))
            viewStart = t - (w * 0.15f) / pxPerSec;
        // Centraliza a altura cantada se ela sair da tela.
        if (det > 0 && (det > midiTop - 1 || det < midiForY ((float) getHeight()) + 1))
            midiTop = det + (float) (getHeight() - rulerH) / semitonePx * 0.5f;
    }
    repaint();
}

void PitchEditor::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.fillAll (juce::Colour (0xff17130f));
    const int key = keyIndex(), mask = scaleMask();

    // Alturas em destaque: a nota selecionada (ou sendo arrastada) e a linha sob o mouse.
    std::vector<int> selTargets;
    {
        const auto ns = notesCopy();
        for (int i : selected)
            if (i >= 0 && i < (int) ns.size()) selTargets.push_back ((int) std::lround (ns[(size_t) i].target));
    }
    const int hoverRow = hoverMidi >= 0 && ! dragging ? (int) std::lround (hoverMidi) : -1000;
    auto isSelRow = [&] (int m) { return std::find (selTargets.begin(), selTargets.end(), m) != selTargets.end(); };

    // Linhas das notas (as da escala ficam destacadas). Cada tecla tem o nome da nota; nas pretas,
    // os dois nomes (Fá#/Sol♭). Com o zoom bem pequeno, só os Dós e as notas em destaque.
    static const juce::String blackNames[12] = { {}, "Dó#/Ré♭"_u, {}, "Ré#/Mi♭"_u, {}, {}, "Fá#/Sol♭"_u, {}, "Sol#/Lá♭"_u, {}, "Lá#/Si♭"_u, {} };
    const int mLow = (int) std::floor (midiForY (bounds.getBottom())), mHigh = (int) std::ceil (midiTop);
    for (int m = mLow; m <= mHigh; ++m)
    {
        const float y = yForMidi ((float) m + 0.5f);
        const int pc = ((m - key) % 12 + 12) % 12;
        const int npc = (m % 12 + 12) % 12;
        const bool inScale = (mask >> pc) & 1;
        const bool black = blackNames[npc].isNotEmpty();
        const bool selRow = isSelRow (m), hovRow = m == hoverRow;
        g.setColour (inScale ? juce::Colour (0xff261f1a) : juce::Colour (0xff1a1512));
        g.fillRect (juce::Rectangle<float> ((float) keyW, y, bounds.getWidth() - (float) keyW, semitonePx));
        if (selRow || hovRow)
        {
            g.setColour (selRow ? colours::amber.withAlpha (0.13f) : juce::Colours::white.withAlpha (0.05f));
            g.fillRect (juce::Rectangle<float> ((float) keyW, y, bounds.getWidth() - (float) keyW, semitonePx));
        }
        g.setColour (juce::Colour (0xff2c241f));
        g.drawHorizontalLine ((int) y, (float) keyW, bounds.getRight());
        // Teclado
        juce::Colour keyCol = black ? juce::Colour (0xff2a2420) : juce::Colour (0xffd9cfc6);
        if (selRow) keyCol = colours::amber;
        else if (hovRow) keyCol = black ? juce::Colour (0xff4a3e36) : juce::Colour (0xfff4ebe3);
        g.setColour (keyCol);
        g.fillRect (juce::Rectangle<float> (0, y, (float) keyW - 2, semitonePx - 1));
        if (npc == 0 || semitonePx >= 9 || selRow || hovRow)
        {
            const juce::String lab = black ? blackNames[npc] : noteNames()[npc] + juce::String ((m - npc) / 12 - 1);
            g.setColour (selRow ? juce::Colour (0xff1a1512) : black ? colours::text : juce::Colour (0xff3a2f28));
            g.setFont (juce::FontOptions (juce::jlimit (8.f, 11.f, semitonePx - 1.f), selRow || npc == 0 ? juce::Font::bold : juce::Font::plain));
            g.drawFittedText (lab, juce::Rectangle<float> (2, y, (float) keyW - 6, semitonePx).toNearestInt(),
                              juce::Justification::centredRight, 1, 0.8f);
        }
    }

    // Régua de tempo.
    g.setColour (juce::Colour (0xff221b17));
    g.fillRect (0.f, 0.f, bounds.getWidth(), (float) rulerH);
    const double step = pxPerSec > 200 ? 0.5 : pxPerSec > 60 ? 1.0 : pxPerSec > 25 ? 2.0 : 5.0;
    g.setFont (juce::FontOptions (10.f));
    for (double s = std::floor (viewStart / step) * step; xForTime (s) < bounds.getRight(); s += step)
    {
        const float x = xForTime (s);
        if (x < (float) keyW) continue;
        g.setColour (juce::Colour (0xff3a2f28));
        g.drawVerticalLine ((int) x, (float) rulerH, bounds.getBottom());
        g.setColour (colours::dim);
        const int mins = (int) (s / 60.0); const double secs = s - mins * 60;
        g.drawText (juce::String (mins) + ":" + juce::String (secs, step < 1 ? 1 : 0).paddedLeft ('0', step < 1 ? 4 : 2),
                    juce::Rectangle<float> (x + 2, 2, 60, (float) rulerH - 4), juce::Justification::centredLeft);
    }

    g.saveState();
    g.reduceClipRegion (keyW, rulerH, getWidth() - keyW, getHeight() - rulerH);

    // Melodia captada (cinza).
    auto drawCurve = [&] (const std::vector<std::pair<double, float>>& pts, juce::Colour c, float thick)
    {
        juce::Path path; bool started = false; double lastT = -1;
        for (auto& [t, m] : pts)
        {
            if (m < 0 || (lastT >= 0 && t - lastT > 0.05)) { started = false; }
            if (m >= 0)
            {
                const float x = xForTime (t), y = yForMidi (m);
                if (! started) { path.startNewSubPath (x, y); started = true; } else path.lineTo (x, y);
            }
            lastT = t;
        }
        g.setColour (c);
        g.strokePath (path, juce::PathStrokeType (thick));
    };
    {
        std::vector<std::pair<double, float>> pts;
        const double t0 = timeForX ((float) keyW) - 1, t1 = timeForX (bounds.getRight()) + 1;
        for (auto& f : trace) if (f.time >= t0 && f.time <= t1) pts.push_back ({ f.time, f.midi });
        drawCurve (pts, colours::dim.withAlpha (0.8f), 1.2f);

        // Prévia corrigida (laranja) usando as notas.
        const auto ns = notesCopy();
        std::vector<std::pair<double, float>> corr;
        // A mesma conta do áudio, com os controles de agora (sem transpor, para ficar em cima das notas).
        dsp::PitchCorrector corrector;
        dsp::NoteStore store;
        store.notes = ns;
        auto ps = proc.pitchSettings();
        ps.manual = true; ps.transpose = 0;
        double lastT = -1;
        for (auto& [t, m] : pts)
        {
            dsp::YinDetector::Result r;
            if (m >= 0) { r.hz = dsp::midiToHz (m); r.voiced = true; }
            const float shift = corrector.update (r, (float) std::clamp (t - lastT, 0.0, 0.05), ps, t, store);
            lastT = t;
            corr.push_back ({ t, m < 0 ? -1.f : m + shift });
        }
        drawCurve (corr, colours::amber, 1.6f);

        // Notas.
        for (size_t i = 0; i < ns.size(); ++i)
        {
            const auto r = noteRect (ns[i]);
            if (r.getRight() < (float) keyW || r.getX() > bounds.getRight()) continue;
            const bool sel = std::find (selected.begin(), selected.end(), (int) i) != selected.end();
            const auto base = ! ns[i].enabled ? colours::dim : ns[i].forced ? colours::amber : colours::ember;
            g.setColour (base.withAlpha (sel ? 0.85f : 0.45f));
            g.fillRoundedRectangle (r, 3);
            g.setColour (sel ? juce::Colours::white : base);
            g.drawRoundedRectangle (r, 3, sel ? 1.5f : 1.0f);
            // Marca da altura original.
            const float yd = yForMidi (ns[i].detected);
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.drawHorizontalLine ((int) yd, r.getX(), r.getRight());
            const bool hov = r.expanded (0, 2).contains (mousePos);
            {
                const int tn = (int) std::lround (ns[i].target);
                const float cents = (ns[i].target - (float) tn) * 100.f;
                juce::String lab = noteLabel (ns[i].target, false);
                if (std::abs (cents) >= 1) lab << " " << centsLabel (ns[i].target);
                if (std::abs (ns[i].gainDb) >= 0.1f) lab << "  " << (ns[i].gainDb > 0 ? "+" : "") << juce::String (ns[i].gainDb, 1) << " dB";
                if (std::abs (ns[i].formant) >= 0.1f) lab << "  F" << (ns[i].formant > 0 ? "+" : "") << juce::String (ns[i].formant, 1);
                const juce::Font f (juce::FontOptions (10.f, sel ? juce::Font::bold : juce::Font::plain));
                const float tw = fonts::width (f, lab);
                g.setFont (f);
                if (r.getWidth() >= tw + 8 && semitonePx >= 10)
                {
                    g.setColour (juce::Colours::white);
                    g.drawText (lab, r.reduced (3, 0), juce::Justification::centredLeft);
                }
                else if (sel || hov)
                {
                    // Bloco curto: o nome vai numa etiqueta logo acima, para nunca sumir.
                    juce::Rectangle<float> tag (r.getX(), r.getY() - 16.f, tw + 10.f, 14.f);
                    g.setColour (juce::Colour (0xee1a1512)); g.fillRoundedRectangle (tag, 4.f);
                    g.setColour (sel ? colours::amber : colours::dim); g.drawRoundedRectangle (tag, 4.f, 1.f);
                    g.setColour (juce::Colours::white);
                    g.drawText (lab, tag, juce::Justification::centred);
                }
            }
        }
    }

    // Histórico ao vivo e cursor da DAW.
    {
        // Mediana de 3 pontos: some com as agulhas de erro momentâneo de detecção.
        auto smooth = live;
        for (size_t i = 1; i + 1 < live.size(); ++i)
        {
            float a = live[i - 1].second, b = live[i].second, c = live[i + 1].second;
            if (a < 0 || b < 0 || c < 0) continue;
            smooth[i].second = std::max (std::min (a, b), std::min (std::max (a, b), c));
        }
        drawCurve (smooth, colours::ok.withAlpha (0.7f), 1.2f);
    }
    if (proc.hostPlaying.load())
    {
        const float x = xForTime (proc.hostTimeSeconds.load());
        g.setColour (juce::Colours::white.withAlpha (0.7f));
        g.drawVerticalLine ((int) x, (float) rulerH, bounds.getBottom());
    }
    if (proc.isPreviewing())
    {
        const float x = xForTime (proc.previewPosition());
        g.setColour (colours::amber);
        g.drawLine (x, (float) rulerH, x, bounds.getBottom(), 1.5f);
    }
    const float tgt = proc.pitchTargetMidi(), det = proc.pitchDetectedMidi();
    if (det > 0)
    {
        g.setColour (colours::ok);
        g.fillEllipse (bounds.getRight() - 14, yForMidi (det) - 4, 8, 8);
        if (tgt > 0) { g.setColour (colours::amber); g.drawEllipse (bounds.getRight() - 15, yForMidi (tgt) - 5, 10, 10, 1.5f); }
    }
    g.restoreState();

    // Selo da nota em destaque: durante o arraste mostra para onde a nota vai e o que foi cantado;
    // parado em cima de uma nota, mostra o nome dela; no vazio, o nome da linha sob o mouse.
    if (hoverMidi >= 0 || dragging)
    {
        const auto ns = notesCopy();
        int focus = -1;
        if ((dragging || resizeIndex >= 0) && ! selected.empty()) focus = resizeIndex >= 0 ? resizeIndex : selected.front();
        else focus = noteAt (mousePos);
        juce::String msg;
        if (focus >= 0 && focus < (int) ns.size())
        {
            const auto& n = ns[(size_t) focus];
            msg << (dragging ? "Indo para "_u : "Nota "_u) << noteLabel (n.target);
            if (const auto c = centsLabel (n.target); c.isNotEmpty()) msg << " " << c;
            msg << "   •   cantada: "_u << noteLabel (n.detected, false);
            if (const auto c = centsLabel (n.detected); c.isNotEmpty()) msg << " " << c;
        }
        else if (! dragging && mousePos.x > (float) keyW && mousePos.y > (float) rulerH)
            msg << "Linha: "_u << noteLabel (hoverMidi);
        if (msg.isNotEmpty())
        {
            const juce::Font f (juce::FontOptions (12.5f, juce::Font::bold));
            const float tw = fonts::width (f, msg) + 20.f;
            juce::Rectangle<float> pill (mousePos.x + 16.f, mousePos.y - 30.f, tw, 22.f);
            if (pill.getRight() > bounds.getRight() - 4) pill.setX (mousePos.x - tw - 12.f);
            if (pill.getY() < (float) rulerH + 2) pill.setY (mousePos.y + 18.f);
            pill.setX (std::max (pill.getX(), (float) keyW + 4));
            g.setColour (juce::Colour (0xf01a1512)); g.fillRoundedRectangle (pill, 11.f);
            g.setColour (dragging ? colours::amber : colours::panelEdge); g.drawRoundedRectangle (pill, 11.f, 1.f);
            g.setColour (dragging ? colours::amber : colours::text);
            g.setFont (f);
            g.drawText (msg, pill, juce::Justification::centred);
        }
    }

    // Régua: cursor da prévia e dica num selo legível (abaixo da régua, sem cobrir o tempo).
    if (proc.capture.hasAudio())
    {
        const auto hint = proc.isPreviewing() ? "Tocando prévia  •  Espaço pausa"_u
                                              : "Clique na régua de tempo para ouvir daqui  •  Espaço toca/pausa"_u;
        const juce::Font f (juce::FontOptions (11.5f));
        const float tw = juce::GlyphArrangement::getStringWidth (f, hint) + 20.f;
        juce::Rectangle<float> pill (bounds.getRight() - tw - 10.f, (float) rulerH + 6.f, tw, 20.f);
        g.setColour (juce::Colour (0xee1a1512)); g.fillRoundedRectangle (pill, 10.f);
        g.setColour (colours::panelEdge); g.drawRoundedRectangle (pill, 10.f, 1.f);
        g.setColour (proc.isPreviewing() ? colours::amber : colours::text);
        g.setFont (f);
        g.drawText (hint, pill, juce::Justification::centred);
        if (proc.isPreviewing())
        {
            const float x = xForTime (proc.previewPosition());
            juce::Path tri;
            tri.addTriangle (x - 6, 2, x + 6, 2, x, (float) rulerH - 2);
            g.setColour (colours::amber);
            g.fillPath (tri);
        }
    }
    if (previewBlocked && proc.isPreviewing())
    {
        auto r = getLocalBounds().withTrimmedLeft (keyW).reduced (20).removeFromBottom (54);
        g.setColour (juce::Colour (0xee2a1d16)); g.fillRoundedRectangle (r.toFloat(), 6);
        g.setColour (colours::amber); g.setFont (juce::FontOptions (13.f));
        g.drawFittedText ("A DAW não está deixando o Milion tocar com a reprodução parada.\n"
                          "Neste programa, use a prévia com a faixa em monitoramento ou toque pela DAW."_u,
                          r.reduced (10, 4), juce::Justification::centred, 2);
    }

    // Notas editadas com o Modo em Automático: a prévia toca a edição, mas a DAW não.
    if (! proc.capture.armed.load() && ! proc.manualTuningActive() && ! notesCopy().empty())
    {
        const auto msg = "Modo Automático: as notas editadas só tocam na DAW com o Modo em Manual"_u;
        const juce::Font f (juce::FontOptions (12.f));
        const float tw = juce::GlyphArrangement::getStringWidth (f, msg) + 24.f;
        juce::Rectangle<float> pill ((float) keyW + 10.f, (float) getHeight() - 34.f, tw, 24.f);
        g.setColour (juce::Colour (0xee2a1d16)); g.fillRoundedRectangle (pill, 12.f);
        g.setColour (colours::amber); g.drawRoundedRectangle (pill, 12.f, 1.f);
        g.setFont (f);
        g.drawText (msg, pill, juce::Justification::centred);
    }

    if (proc.capture.armed.load())
    {
        g.setColour (juce::Colours::red);
        g.fillEllipse ((float) keyW + 8, (float) rulerH + 8, 10, 10);
        g.setColour (colours::text);
        g.setFont (juce::FontOptions (12.f));
        g.drawText ("Gravando a melodia: dê play na DAW"_u, keyW + 24, rulerH + 4, 300, 18, juce::Justification::centredLeft);
    }
    else if (trace.empty() && notesCopy().empty())
    {
        // Cartão com fundo próprio, para o texto não brigar com a linha de afinação ao vivo.
        auto area = getLocalBounds().withTrimmedLeft (keyW).withTrimmedTop (rulerH);
        auto card = area.withSizeKeepingCentre (std::min (620, area.getWidth() - 40), 168).toFloat();
        g.setColour (juce::Colour (0xf2191411));
        g.fillRoundedRectangle (card, 10);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (card, 10, 1);
        auto tr = card.reduced (22, 14);
        g.setColour (colours::amber);
        g.setFont (juce::FontOptions (15.f, juce::Font::bold));
        g.drawText ("Como usar a edição manual"_u, tr.removeFromTop (22), juce::Justification::centredLeft);
        tr.removeFromTop (6);
        g.setColour (colours::text);
        g.setFont (juce::FontOptions (13.f));
        g.drawFittedText ("1. Clique em \"Gravar melodia\", dê play na DAW no trecho cantado e clique de novo para parar.\n"
                          "2. Arraste cada nota para cima ou para baixo (Option = ajuste fino em cents).\n"
                          "3. Clique na régua de tempo para ouvir daquele ponto (DAW parada); Espaço pausa.\n"
                          "Duplo clique no vazio força uma nota  •  Arraste a borda para mudar o tamanho\n"
                          "Shift-clique seleciona várias  •  Delete desliga a correção  •  Cmd + roda = zoom"_u,
                          tr.toNearestInt(), juce::Justification::topLeft, 7);
    }
}

// ------------------------------------------------------------------------------------------------
void PitchEditor::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    if (e.position.y < (float) rulerH && e.position.x > (float) keyW)
    {
        if (proc.capture.hasAudio() && ! proc.hostPlaying.load())
        {
            previewStallTicks = 0; previewBlocked = false; lastPreviewTime = -1;
            proc.startPreview (std::max (proc.capture.audioStartTime(), timeForX (e.position.x)));
        }
        repaint();
        return;
    }
    history.breakCoalescing();
    bool left = false;
    const int edge = edgeAt (e.position, left);
    if (edge >= 0 && ! e.mods.isShiftDown())
    {
        // Borda da nota: arrastar muda o começo ou o fim.
        selected = { edge };
        resizeIndex = edge; resizeLeft = left;
        dragBefore = notesCopy(); dragPushed = false;
        if (onSelectionChanged) onSelectionChanged();
        repaint();
        return;
    }
    const int hit = noteAt (e.position);
    if (hit < 0)
    {
        if (! e.mods.isShiftDown()) selected.clear();
        followPlayhead = false;
    }
    else
    {
        const bool already = std::find (selected.begin(), selected.end(), hit) != selected.end();
        if (e.mods.isShiftDown())
        {
            if (already) selected.erase (std::remove (selected.begin(), selected.end(), hit), selected.end());
            else selected.push_back (hit);
        }
        else if (! already) selected = { hit };

        dragging = true;
        dragStartMidi = midiForY (e.position.y);
        dragOrigTargets.clear();
        const auto ns = notesCopy();
        dragBefore = ns;
        dragPushed = false;
        for (int i : selected) dragOrigTargets.push_back (i < (int) ns.size() ? ns[(size_t) i].target : 0.f);
    }
    if (onSelectionChanged) onSelectionChanged();
    repaint();
}

void PitchEditor::mouseMove (const juce::MouseEvent& e)
{
    mousePos = e.position;
    hoverMidi = e.position.y > (float) rulerH ? midiForY (e.position.y) : -1.f;
    repaint();
    bool left = false;
    setMouseCursor (edgeAt (e.position, left) >= 0 ? juce::MouseCursor::LeftRightResizeCursor
                                                   : juce::MouseCursor::NormalCursor);
}

void PitchEditor::mouseDrag (const juce::MouseEvent& e)
{
    mousePos = e.position;
    if (resizeIndex >= 0)
    {
        if (! dragPushed)
        {
            if (e.getDistanceFromDragStart() < 2) return;
            history.push (dragBefore);
            proc.useManualTuning();
            dragPushed = true;
            historyChanged();
        }
        { const juce::SpinLock::ScopedLockType sl (proc.notes.lock); resizeNote (proc.notes.notes, resizeIndex, resizeLeft, timeForX (e.position.x)); }
        repaint();
        return;
    }
    if (! dragging || selected.empty()) return;
    float delta = midiForY (e.position.y) - dragStartMidi;
    const bool fine = e.mods.isAltDown();
    if (! fine) delta = std::round (delta);
    if (! dragPushed)
    {
        if (delta == 0.f) return; // clique sem mover não entra no histórico
        history.push (dragBefore);
        proc.useManualTuning();
        dragPushed = true;
        historyChanged();
    }
    const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
    auto& ns = proc.notes.notes;
    for (size_t k = 0; k < selected.size(); ++k)
        if (selected[k] < (int) ns.size())
        {
            float t = dragOrigTargets[k] + delta;
            if (! fine) t = std::round (t);
            auto& n = ns[(size_t) selected[k]];
            n.target = juce::jlimit (24.f, 96.f, t);
            n.enabled = true;
            // De volta ao lugar de onde saiu, a nota continua sendo a da automática.
            n.autoTarget = delta == 0.f && (size_t) selected[k] < dragBefore.size() && dragBefore[(size_t) selected[k]].autoTarget;
        }
    repaint();
}

void PitchEditor::mouseUp (const juce::MouseEvent& e)
{
    dragging = false; resizeIndex = -1;
    mousePos = e.position;
    hoverMidi = e.position.y > (float) rulerH ? midiForY (e.position.y) : -1.f;
    repaint();
}

void PitchEditor::mouseExit (const juce::MouseEvent&) { hoverMidi = -1; mousePos = { -1000, -1000 }; repaint(); }

void PitchEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.position.y < (float) rulerH || e.position.x < (float) keyW) { followPlayhead = true; return; }
    const int hit = noteAt (e.position);
    if (hit < 0)
    {
        // Forçar nota: o detector deixou uma lacuna aqui; cria a nota na altura clicada.
        addForcedNote (timeForX (e.position.x), std::round (midiForY (e.position.y)));
        return;
    }
    pushUndo();
    {
        const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
        auto& n = proc.notes.notes[(size_t) hit];
        if (n.forced) { n.target = std::round (n.detected); n.enabled = true; }
        else followAuto (n);
    }
    refreshAutoTargets();
    if (onSelectionChanged) onSelectionChanged();
    repaint();
}

void PitchEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown())
    {
        const double tAtMouse = timeForX (e.position.x);
        pxPerSec = juce::jlimit (10.0, 1200.0, pxPerSec * (w.deltaY > 0 ? 1.15 : 1.0 / 1.15));
        viewStart = std::max (0.0, tAtMouse - (e.position.x - (float) keyW) / pxPerSec);
    }
    else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        const float d = std::abs (w.deltaX) > 0 ? w.deltaX : w.deltaY;
        viewStart = std::max (0.0, viewStart - d * 400.0 / pxPerSec);
        followPlayhead = false;
    }
    else if (e.mods.isAltDown())
        semitonePx = juce::jlimit (6.f, 30.f, semitonePx * (w.deltaY > 0 ? 1.1f : 1.0f / 1.1f));
    else
        midiTop = juce::jlimit (30.f, 108.f, midiTop + w.deltaY * 12.f);
    repaint();
}

bool PitchEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::spaceKey)
    {
        if (proc.isPreviewing()) proc.stopPreview();
        else if (proc.capture.hasAudio() && ! proc.hostPlaying.load())
        {
            double t = resumeTime;
            if (t < proc.capture.audioStartTime() || t >= proc.capture.audioEndTime() - 0.05) t = proc.capture.audioStartTime();
            previewStallTicks = 0; previewBlocked = false; lastPreviewTime = -1;
            proc.startPreview (t);
        }
        repaint();
        return true;
    }
    const auto mods = k.getModifiers();
    if (mods.isCommandDown() && (k.getKeyCode() == 'z' || k.getKeyCode() == 'Z'))
    {
        if (mods.isShiftDown()) redo(); else undo();
        return true;
    }
    if (mods.isCommandDown() && (k.getKeyCode() == 'y' || k.getKeyCode() == 'Y')) { redo(); return true; }

    const bool edits = k.isKeyCode (juce::KeyPress::deleteKey) || k.isKeyCode (juce::KeyPress::backspaceKey)
                    || k.isKeyCode (juce::KeyPress::upKey) || k.isKeyCode (juce::KeyPress::downKey);
    if (edits && ! selected.empty()) pushUndo();
  {
    const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
    auto& ns = proc.notes.notes;
    if (k.isKeyCode (juce::KeyPress::deleteKey) || k.isKeyCode (juce::KeyPress::backspaceKey))
    {
        // Notas forçadas são apagadas; as detectadas só ligam/desligam a correção.
        auto order = selected;
        std::sort (order.rbegin(), order.rend());
        bool removed = false;
        for (int i : order)
        {
            if (i >= (int) ns.size()) continue;
            if (ns[(size_t) i].forced) { ns.erase (ns.begin() + i); removed = true; }
            else ns[(size_t) i].enabled = ! ns[(size_t) i].enabled;
        }
        if (removed) selected.clear();
    }
    else if (k.isKeyCode (juce::KeyPress::upKey) || k.isKeyCode (juce::KeyPress::downKey))
    {
        const float d = (k.isKeyCode (juce::KeyPress::upKey) ? 1.f : -1.f) * (k.getModifiers().isAltDown() ? 0.1f : 1.f);
        for (int i : selected)
            if (i < (int) ns.size())
            {
                ns[(size_t) i].target = juce::jlimit (24.f, 96.f, ns[(size_t) i].target + d);
                ns[(size_t) i].autoTarget = false;
            }
    }
    else if (k == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0))
    {
        selected.clear();
        for (int i = 0; i < (int) ns.size(); ++i) selected.push_back (i);
        history.breakCoalescing();
    }
    else return false;
  }
    repaint();
    if (onSelectionChanged) onSelectionChanged();
    return true;
}
} // namespace milion::ui
