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
    const auto n = makeForcedNote (notesCopy(), trace, time, midi);
    if (! n) return -1;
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
    std::vector<PitchNote> out;
    if (frames.size() < 3) return out;
    const double hop = frames.size() > 1 ? std::max (0.002, frames[1].time - frames[0].time) : 0.006;

    // Mediana de 5 nos quadros com voz, para tirar picos de detecção.
    std::vector<float> m (frames.size(), -1.f);
    for (size_t i = 0; i < frames.size(); ++i)
    {
        if (frames[i].midi < 0) continue;
        std::vector<float> w;
        for (size_t k = i >= 2 ? i - 2 : 0; k <= std::min (frames.size() - 1, i + 2); ++k)
            if (frames[k].midi >= 0) w.push_back (frames[k].midi);
        std::nth_element (w.begin(), w.begin() + (long) w.size() / 2, w.end());
        m[i] = w[w.size() / 2];
    }

    size_t i = 0;
    while (i < frames.size())
    {
        if (m[i] < 0) { ++i; continue; }
        size_t j = i; double mean = m[i]; int cnt = 1;
        std::vector<float> vals { m[i] };
        while (j + 1 < frames.size())
        {
            const size_t k = j + 1;
            if (frames[k].time - frames[j].time > 0.06) break; // salto no tempo (corte ou loop)
            if (m[k] < 0)
            {
                // tolera pequenos buracos sem voz
                size_t look = k; while (look < frames.size() && m[look] < 0 && frames[look].time - frames[j].time < 0.05) ++look;
                if (look < frames.size() && m[look] >= 0 && std::abs (m[look] - mean) < 0.75) { j = look; continue; }
                break;
            }
            if (std::abs (m[k] - (float) mean) > 0.75f) break; // mudou de nota
            j = k; vals.push_back (m[k]);
            mean += (m[k] - mean) / ++cnt;
        }
        const double start = frames[i].time - hop * 0.5, end = frames[j].time + hop * 0.5;
        if (end - start >= 0.06)
        {
            std::nth_element (vals.begin(), vals.begin() + (long) vals.size() / 2, vals.end());
            PitchNote n;
            n.start = start; n.end = end;
            n.detected = vals[vals.size() / 2];
            n.target = std::round (n.detected);
            n.flatten = 0.3f;
            out.push_back (n);
        }
        i = j + 1;
    }
    return out;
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
    auto fresh = segment (trace);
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

void PitchEditor::clearAll()
{
    proc.stopPreview();
    proc.capture.armed.store (false);
    proc.capture.clear();
    trace.clear();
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
    for (auto& n : proc.notes.notes) n.target = (float) dsp::PitchCorrector::nearestAllowed (n.detected, key, mask);
    repaint();
}

void PitchEditor::resetTargets()
{
    pushUndo();
    const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
    for (auto& n : proc.notes.notes) { n.target = std::round (n.detected); n.enabled = true; }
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
    if (selected.empty()) for (auto& n : ns) field (n, f) = v;
    else for (int i : selected) if (i < (int) ns.size()) field (ns[(size_t) i], f) = v;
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
    const auto names = noteNames();

    // Linhas das notas (as da escala ficam destacadas).
    const int mLow = (int) std::floor (midiForY (bounds.getBottom())), mHigh = (int) std::ceil (midiTop);
    for (int m = mLow; m <= mHigh; ++m)
    {
        const float y = yForMidi ((float) m + 0.5f);
        const int pc = ((m - key) % 12 + 12) % 12;
        const bool inScale = (mask >> pc) & 1;
        const bool black = juce::String ("010100101010").substring (m % 12, m % 12 + 1) == "1";
        g.setColour (inScale ? juce::Colour (0xff261f1a) : juce::Colour (0xff1a1512));
        g.fillRect (juce::Rectangle<float> ((float) keyW, y, bounds.getWidth() - (float) keyW, semitonePx));
        g.setColour (juce::Colour (0xff2c241f));
        g.drawHorizontalLine ((int) y, (float) keyW, bounds.getRight());
        // Teclado
        g.setColour (black ? juce::Colour (0xff2a2420) : juce::Colour (0xffd9cfc6));
        g.fillRect (juce::Rectangle<float> (0, y, (float) keyW - 2, semitonePx - 1));
        if (m % 12 == 0 || semitonePx >= 14)
        {
            g.setColour (black ? colours::text : juce::Colour (0xff3a2f28));
            g.setFont (juce::FontOptions (10.f));
            g.drawText (names[m % 12] + juce::String (m / 12 - 1), juce::Rectangle<float> (2, y, (float) keyW - 6, semitonePx),
                        juce::Justification::centredRight);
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
        // Mesma conta do áudio: deriva e vibrato separados pelo DriftFilter, reiniciado a cada nota.
        size_t ni = 0, driftNote = (size_t) -1;
        dsp::DriftFilter drift;
        double lastT = -1;
        for (auto& [t, m] : pts)
        {
            if (m < 0) { corr.push_back ({ t, -1 }); drift.reset(); continue; }
            while (ni < ns.size() && ns[ni].end < t) ++ni;
            float y = m;
            if (ni < ns.size() && t >= ns[ni].start && ns[ni].enabled)
            {
                if (driftNote != ni) { drift.reset(); driftNote = ni; }
                const float slow = drift.process (m, (float) std::clamp (t - lastT, 0.0, 0.05));
                y = ns[ni].corrected (m, slow);
            }
            lastT = t;
            corr.push_back ({ t, y });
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
            if (r.getWidth() > 34 && semitonePx >= 10)
            {
                const int tn = (int) std::lround (ns[i].target);
                const float cents = (ns[i].target - (float) tn) * 100.f;
                juce::String lab = names[(tn % 12 + 12) % 12] + juce::String (tn / 12 - 1);
                if (std::abs (cents) >= 1) lab << (cents > 0 ? " +" : " ") << juce::String ((int) cents) << "c";
                if (std::abs (ns[i].gainDb) >= 0.1f) lab << "  " << (ns[i].gainDb > 0 ? "+" : "") << juce::String (ns[i].gainDb, 1) << " dB";
                if (std::abs (ns[i].formant) >= 0.1f) lab << "  F" << (ns[i].formant > 0 ? "+" : "") << juce::String (ns[i].formant, 1);
                g.setColour (juce::Colours::white);
                g.setFont (juce::FontOptions (10.f));
                g.drawText (lab, r.reduced (3, 0), juce::Justification::centredLeft);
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
    bool left = false;
    setMouseCursor (edgeAt (e.position, left) >= 0 ? juce::MouseCursor::LeftRightResizeCursor
                                                   : juce::MouseCursor::NormalCursor);
}

void PitchEditor::mouseDrag (const juce::MouseEvent& e)
{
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
            ns[(size_t) selected[k]].target = juce::jlimit (24.f, 96.f, t);
            ns[(size_t) selected[k]].enabled = true;
        }
    repaint();
}

void PitchEditor::mouseUp (const juce::MouseEvent&) { dragging = false; resizeIndex = -1; }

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
    const juce::SpinLock::ScopedLockType sl (proc.notes.lock);
    auto& n = proc.notes.notes[(size_t) hit];
    n.target = std::round (n.detected);
    n.enabled = true;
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
        for (int i : selected) if (i < (int) ns.size()) ns[(size_t) i].target = juce::jlimit (24.f, 96.f, ns[(size_t) i].target + d);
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
