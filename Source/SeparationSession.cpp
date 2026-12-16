#include "SeparationSession.h"
#include "Text.h"
#include <juce_cryptography/juce_cryptography.h>

namespace milion
{
namespace
{
juce::String fileStem (const juce::File& f)
{
    auto n = f.getFileNameWithoutExtension().trim();
    for (auto c : juce::String ("/\\:*?\"<>|"))
        n = n.replaceCharacter (c, '-');
    return n.isEmpty() ? juce::String ("Áudio"_u) : n;
}
const juce::String voiceName() { return "Voz.wav"; }
const juce::String guitarName() { return "Violão.wav"_u; }
} // namespace

std::vector<float> Stems::voiceMono() const
{
    const int n = voice.getNumSamples(), ch = voice.getNumChannels();
    std::vector<float> m ((size_t) n, 0.f);
    for (int c = 0; c < ch; ++c)
    {
        const float* x = voice.getReadPointer (c);
        for (int i = 0; i < n; ++i) m[(size_t) i] += x[i] / (float) ch;
    }
    return m;
}

SeparationSession::SeparationSession() : juce::Thread ("Milion separar") {}

SeparationSession::~SeparationSession()
{
    cancelPendingUpdate();
    stopThread (30000);
}

juce::File SeparationSession::modelFile()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Milion")
        .getChildFile ("Modelos").getChildFile ("milion-voz-bsroformer-v1.msep");
}
juce::String SeparationSession::modelUrl()
{
    return "https://github.com/ilionroot/milion/releases/download/modelo-separacao-v1/milion-voz-bsroformer-v1.msep";
}
juce::String SeparationSession::modelSha256() { return "5700b88c5ce3d8fe632b399d18fbf6a02d5567acaa53740e06ea7339d986d0a8"; }
bool SeparationSession::modelInstalled() { return modelFile().getSize() > 1000000; }

juce::File SeparationSession::outputRoot()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Milion").getChildFile ("Separações"_u);
}

juce::File SeparationSession::uniqueFolderFor (const juce::File& audio)
{
    const auto base = fileStem (audio);
    auto dir = outputRoot().getChildFile (base);
    for (int i = 2; dir.exists(); ++i) dir = outputRoot().getChildFile (base + " (" + juce::String (i) + ")");
    return dir;
}

juce::String SeparationSession::getStatus() const
{
    const juce::ScopedLock sl (lock);
    return status;
}

void SeparationSession::setStatus (State s, const juce::String& text)
{
    {
        const juce::ScopedLock sl (lock);
        status = text;
    }
    state.store (s);
    triggerAsyncUpdate();
}

double SeparationSession::secondsLeft() const
{
    const float p = progress.load();
    const double elapsed = juce::Time::getMillisecondCounterHiRes() / 1000.0 - startedAt.load();
    if (p < 0.03f || elapsed < 5.0) return -1.0;
    return elapsed * (1.0 - p) / p;
}

std::shared_ptr<const Stems> SeparationSession::getStems() const
{
    const juce::ScopedLock sl (lock);
    return stems;
}

bool SeparationSession::start (const juce::File& audio, bool bestQuality)
{
    if (isThreadRunning()) return false;
    pendingAudio = audio;
    pendingBest = bestQuality;
    progress.store (0);
    startedAt.store (juce::Time::getMillisecondCounterHiRes() / 1000.0);
    setStatus (State::Separating, "Preparando..."_u);
    startThread (juce::Thread::Priority::low);
    return true;
}

void SeparationSession::cancel()
{
    signalThreadShouldExit();
}

bool SeparationSession::readAudio (const juce::File& f, juce::AudioBuffer<float>& out, double& sampleRate, juce::String& error)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr)
    {
        error = "Não consegui abrir esse arquivo de áudio (use WAV, AIFF, FLAC, MP3 ou M4A)."_u;
        return false;
    }
    if (r->lengthInSamples <= 0 || r->sampleRate <= 0) { error = "O arquivo está vazio."_u; return false; }
    if ((double) r->lengthInSamples / r->sampleRate > 20.0 * 60.0) { error = "O áudio tem mais de 20 minutos. Corte em partes menores."_u; return false; }
    const int ch = (int) juce::jlimit (1u, 2u, r->numChannels);
    out.setSize (ch, (int) r->lengthInSamples);
    r->read (&out, 0, out.getNumSamples(), 0, true, ch > 1);
    sampleRate = r->sampleRate;
    return true;
}

bool SeparationSession::writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double sampleRate)
{
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
    if (os == nullptr) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), sampleRate, (unsigned) b.getNumChannels(), 24, {}, 0));
    if (w == nullptr) return false;
    os.release(); // o writer cuida do stream
    return w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

bool SeparationSession::openFolder (const juce::File& folder, juce::String& error)
{
    auto st = std::make_shared<Stems>();
    double srV = 0, srG = 0;
    st->folder = folder;
    st->voiceFile = folder.getChildFile (voiceName());
    st->guitarFile = folder.getChildFile (guitarName());
    if (! readAudio (st->voiceFile, st->voice, srV, error) || ! readAudio (st->guitarFile, st->guitar, srG, error))
    {
        error = "Essa pasta não tem uma separação do Milion (Voz.wav e Violão.wav)."_u;
        return false;
    }
    st->sampleRate = srV;
    const int n = std::min (st->voice.getNumSamples(), st->guitar.getNumSamples());
    st->voice.setSize (st->voice.getNumChannels(), n, true);
    st->guitar.setSize (st->guitar.getNumChannels(), n, true);
    st->source = folder;
    {
        const juce::ScopedLock sl (lock);
        stems = st;
    }
    progress.store (1.0f);
    setStatus (State::Done, "Separação aberta: "_u + folder.getFileName());
    return true;
}

bool SeparationSession::separateNow (const sep::Model& model, const juce::File& audio, const juce::File& outFolder,
                                     bool bestQuality, juce::String& error)
{
    juce::AudioBuffer<float> mix;
    double sr = 0;
    if (! readAudio (audio, mix, sr, error)) return false;
    auto st = std::make_shared<Stems>();
    st->source = audio;
    st->sampleRate = sr;
    const auto res = sep::separateVoice (model, mix, sr, st->voice, [this] (float p)
    {
        progress.store (p);
        return ! threadShouldExit();
    }, bestQuality);
    if (res.cancelled) { error = "Separação cancelada."_u; return false; }
    if (! res.ok) { error = res.error; return false; }
    st->guitar = sep::accompaniment (mix, st->voice);
    st->folder = outFolder;
    st->voiceFile = outFolder.getChildFile (voiceName());
    st->guitarFile = outFolder.getChildFile (guitarName());
    if (! outFolder.createDirectory() || ! writeWav (st->voiceFile, st->voice, sr) || ! writeWav (st->guitarFile, st->guitar, sr))
    {
        error = "Não consegui gravar as faixas em "_u + outFolder.getFullPathName();
        return false;
    }
    {
        const juce::ScopedLock sl (lock);
        stems = st;
    }
    return true;
}

bool SeparationSession::downloadModel (juce::String& error)
{
    const auto target = modelFile();
    target.getParentDirectory().createDirectory();
    const auto tmp = target.getSiblingFile (target.getFileName() + ".baixando");
    tmp.deleteFile();
    setStatus (State::Downloading, "Baixando o modelo de IA (só na primeira vez, ~320 MB)..."_u);
    std::unique_ptr<juce::URL::DownloadTask> task (juce::URL (modelUrl()).downloadToFile (tmp, juce::URL::DownloadTaskOptions()));
    if (task == nullptr)
    {
        error = "Não consegui baixar o modelo. Baixe à mão em "_u + modelUrl() + " e coloque em " + target.getParentDirectory().getFullPathName();
        return false;
    }
    while (! task->isFinished())
    {
        if (threadShouldExit()) { task.reset(); tmp.deleteFile(); return false; }
        const auto total = task->getTotalLength();
        if (total > 0) progress.store ((float) ((double) task->getLengthDownloaded() / (double) total));
        triggerAsyncUpdate();
        wait (200);
    }
    if (task->hadError() || task->statusCode() >= 400 || tmp.getSize() < 1000000)
    {
        tmp.deleteFile();
        error = "O download do modelo falhou (sem internet?). Tente de novo ou baixe à mão em "_u + modelUrl()
              + " e coloque em " + target.getParentDirectory().getFullPathName();
        return false;
    }
    setStatus (State::Downloading, "Conferindo o modelo baixado..."_u);
    if (juce::SHA256 (tmp).toHexString() != modelSha256())
    {
        tmp.deleteFile();
        error = "O modelo baixado veio corrompido. Tente de novo."_u;
        return false;
    }
    target.deleteFile();
    if (! tmp.moveFileTo (target)) { error = "Não consegui guardar o modelo em "_u + target.getFullPathName(); return false; }
    return true;
}

void SeparationSession::run()
{
    juce::String error;
    if (! modelInstalled() && ! downloadModel (error))
    {
        if (threadShouldExit()) setStatus (State::Cancelled, "Cancelado."_u);
        else setStatus (State::Failed, error);
        return;
    }
    progress.store (0);
    setStatus (State::Separating, "Carregando o modelo de IA..."_u);
    sep::Model model;
    if (! model.load (modelFile(), error))
    {
        modelFile().deleteFile(); // arquivo estragado: baixa de novo na próxima
        setStatus (State::Failed, error + " Tente de novo (o modelo será baixado outra vez).");
        return;
    }
    if (threadShouldExit()) { setStatus (State::Cancelled, "Cancelado."_u); return; }
    startedAt.store (juce::Time::getMillisecondCounterHiRes() / 1000.0);
    setStatus (State::Separating, "Separando voz e violão: "_u + pendingAudio.getFileName());
    const auto folder = uniqueFolderFor (pendingAudio);
    if (! separateNow (model, pendingAudio, folder, pendingBest, error))
    {
        if (threadShouldExit()) setStatus (State::Cancelled, "Cancelado."_u);
        else setStatus (State::Failed, error);
        return;
    }
    progress.store (1.0f);
    setStatus (State::Done, "Pronto! Faixas salvas em "_u + folder.getFullPathName());
}

bool SeparationSession::saveTuned (const juce::AudioBuffer<float>& tunedVoice, float voiceGain, float guitarGain, juce::String& error) const
{
    auto st = getStems();
    if (st == nullptr) { error = "Separe um áudio primeiro."_u; return false; }
    const int n = st->length();
    const int ch = std::max (tunedVoice.getNumChannels(), st->guitar.getNumChannels());
    juce::AudioBuffer<float> voice (ch, n), mix (ch, n);
    voice.clear();
    for (int c = 0; c < ch; ++c)
        voice.copyFrom (c, 0, tunedVoice, std::min (c, tunedVoice.getNumChannels() - 1), 0, std::min (n, tunedVoice.getNumSamples()));
    for (int c = 0; c < ch; ++c)
    {
        mix.copyFrom (c, 0, voice, c, 0, n);
        mix.applyGain (c, 0, n, voiceGain);
        mix.addFrom (c, 0, st->guitar, std::min (c, st->guitar.getNumChannels() - 1), 0, n, guitarGain);
    }
    // Sem estourar: se o pico passar de -0,3 dBFS, abaixa tudo junto.
    const float peak = mix.getMagnitude (0, n);
    if (peak > 0.966f) mix.applyGain (0.966f / peak);
    if (! writeWav (st->folder.getChildFile ("Voz afinada.wav"), voice, st->sampleRate)
        || ! writeWav (st->folder.getChildFile ("Mix com a voz afinada.wav"), mix, st->sampleRate))
    {
        error = "Não consegui gravar em "_u + st->folder.getFullPathName();
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
void StemPlayer::setStems (std::shared_ptr<const Stems> s)
{
    pause();
    stems = std::move (s);
    pos.store (0);
    pendingSeek.store (-1.0);
}

bool StemPlayer::play (juce::String& error)
{
    if (stems == nullptr) return false;
    if (pos.load() >= stems->seconds() - 0.05) pos.store (0);
    if (! deviceOpen)
    {
        const auto err = devices.initialiseWithDefaultDevices (0, 2);
        if (err.isNotEmpty()) { error = err; return false; }
        deviceOpen = true;
    }
    playing.store (true);
    devices.addAudioCallback (this);
    return true;
}

void StemPlayer::pause()
{
    if (deviceOpen) devices.removeAudioCallback (this);
    playing.store (false);
}

void StemPlayer::shutdown()
{
    pause();
    if (deviceOpen) { devices.closeAudioDevice(); deviceOpen = false; }
}

float StemPlayer::effectiveGain (int t) const
{
    const bool anySolo = solo[0].load() || solo[1].load();
    if (mute[t].load() || (anySolo && ! solo[t].load())) return 0.0f;
    return gain[t].load();
}

void StemPlayer::render (float* const* out, int numOut, int n)
{
    for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], n);
    if (! playing.load() || stems == nullptr) return;
    const auto& st = *stems;
    const double step = st.sampleRate / deviceSr;
    if (const double sk = pendingSeek.exchange (-1.0); sk >= 0) pos.store (sk);
    double p = pos.load() * st.sampleRate;
    const int len = st.length();
    const float g[2] = { effectiveGain (0), effectiveGain (1) };
    const juce::AudioBuffer<float>* tracks[2] = { &st.voice, &st.guitar };
    for (int i = 0; i < n; ++i, p += step)
    {
        if (p >= (double) (len - 1)) { playing.store (false); break; }
        const int i0 = (int) p; const float f = (float) (p - i0);
        for (int c = 0; c < numOut; ++c)
        {
            if (out[c] == nullptr) continue;
            float s = 0;
            for (int t = 0; t < 2; ++t)
            {
                if (g[t] <= 0.0f) continue;
                const float* x = tracks[t]->getReadPointer (std::min (c, tracks[t]->getNumChannels() - 1));
                s += g[t] * (x[i0] + f * (x[i0 + 1] - x[i0]));
            }
            out[c][i] = s;
        }
    }
    pos.store (p / st.sampleRate);
}
} // namespace milion
