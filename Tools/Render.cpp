// Renderizador offline para testes: MilionRender <entrada.wav> <saida.wav> <preset|"-"> [analisar] [chave=valor ...]
// Capturas de tela do README: MilionRender shots <pasta> (veja Tools/Shots.cpp)
#include <juce_audio_formats/juce_audio_formats.h>
#include "../Source/PluginProcessor.h"
#include "../Source/Presets.h"

int runShots (const juce::File& dir); // Shots.cpp

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc >= 3 && juce::String (argv[1]) == "shots")
        return runShots (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[2])));
    if (argc >= 2 && juce::String (argv[1]) == "testdn")
    {
        milion::dsp::Denoiser dn; dn.prepare (44100); dn.set (false, 12, 0.5f, 0.5f);
        const int N = 44100; std::vector<float> x ((size_t) N), y ((size_t) N);
        juce::Random r (1); for (auto& v : x) v = r.nextFloat() * 2 - 1;
        y = x; float* d[2] = { y.data(), y.data() };
        dn.process (d, 1, N);
        const int L = milion::dsp::Denoiser::latencySamples(); double e = 0, s = 0;
        for (int i = 4 * L; i < N; ++i) { const double df = y[(size_t) i] - x[(size_t) (i - L)]; e += df * df; s += (double) x[(size_t) i] * x[(size_t) i]; }
        std::cout << "denoiser identidade: residuo " << 10 * std::log10 (e / s + 1e-30) << " dB\n";
        for (int lag = L - 3; lag <= L + 3; ++lag) { double ee = 0; for (int i = 4 * L; i < N; ++i) { const double df = y[(size_t) i] - x[(size_t) (i - lag)]; ee += df * df; } std::cout << " lag " << lag << ": " << 10 * std::log10 (ee / s) << "\n"; }
        return 0;
    }
    if (argc < 4) { std::cerr << "uso: MilionRender in.wav out.wav preset [analisar] [param=valor...]\n"; return 1; }

    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (juce::File (juce::String::fromUTF8 (argv[1]))));
    if (! reader) { std::cerr << "nao abriu a entrada\n"; return 1; }
    const double sr = reader->sampleRate;
    const int len = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> in (2, len);
    reader->read (&in, 0, len, 0, true, true);
    if (reader->numChannels == 1) in.copyFrom (1, 0, in, 0, 0, len);

    MilionProcessor proc;
    proc.setPlayConfigDetails (2, 2, sr, 512);
    const juce::String presetName = juce::String::fromUTF8 (argv[3]);
    const auto& list = milion::factoryPresets();
    for (int i = 0; i < (int) list.size(); ++i)
        if (list[(size_t) i].name == presetName) proc.setCurrentProgram (i);

    bool analyse = false;
    for (int a = 4; a < argc; ++a)
    {
        const juce::String arg = juce::String::fromUTF8 (argv[a]);
        if (arg == "analisar") { analyse = true; continue; }
        const auto key = arg.upToFirstOccurrenceOf ("=", false, false), val = arg.fromFirstOccurrenceOf ("=", false, false);
        if (auto* prm = proc.apvts.getParameter (key)) prm->setValueNotifyingHost (prm->convertTo0to1 (val.getFloatValue()));
        else std::cerr << "parametro desconhecido: " << key << "\n";
    }

    if (analyse)
    {
        std::vector<float> mono ((size_t) len);
        for (int i = 0; i < len; ++i) mono[(size_t) i] = 0.5f * (in.getSample (0, i) + in.getSample (1, i));
        const auto r = milion::dsp::Assistant::analyse (mono, sr, (int) proc.apvts.getRawParameterValue ("source")->load() == 1);
        std::cout << "ANALISE: " << r.summary << "\n";
        std::cout << "  hpf=" << r.hpfHz << " mud=" << r.mudHz << "/" << r.mudGainDb << " nasal=" << r.nasalHz << "/" << r.nasalGainDb
                  << " sib=" << r.sibilanceHz << " dsThr=" << r.dsThreshDb << " pres+=" << r.presDeltaDb << " air+=" << r.airDeltaDb
                  << " key=" << r.key << " scale=" << r.scaleIndex << " conf=" << r.keyConfidence << "\n";
        std::vector<float> before;
        for (auto* prm : proc.getParameters()) before.push_back (prm->getValue());
        proc.applyAnalysis (r);
        int changed = 0;
        { int i = 0; for (auto* prm : proc.getParameters()) changed += std::abs (prm->getValue() - before[(size_t) i++]) > 1e-6f; }
        std::cout << "analise mudou " << changed << " controles\n";
        if (juce::SystemStats::getEnvironmentVariable ("MILION_TESTE_DESFAZER", "").isNotEmpty())
        {
            proc.undoAnalysis();
            int diff = 0, i = 0;
            for (auto* prm : proc.getParameters()) diff += std::abs (prm->getValue() - before[(size_t) i++]) > 1e-6f;
            std::cout << "depois de desfazer: " << diff << " controles diferentes do original\n";
        }
    }

    if (juce::SystemStats::getEnvironmentVariable ("MILION_DUMP", "").isNotEmpty())
        for (auto* prm : proc.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
                std::cout << rp->getParameterID() << "=" << rp->getCurrentValueAsText() << "  ";
    std::cout << "\n";
    proc.prepareToPlay (sr, 512);
    const int lat = proc.getLatencySamples();

    // Teste da Referência: MILION_REF=arquivo.wav -> carrega, ouve a entrada uma vez e iguala.
    const auto refPath = juce::SystemStats::getEnvironmentVariable ("MILION_REF", "");
    if (refPath.isNotEmpty())
    {
        juce::String err;
        if (! proc.loadReference (juce::File (refPath), err)) { std::cerr << err << "\n"; return 1; }
        std::cout << "referencia: " << proc.refProfile.describe() << "\n";
        proc.startOwnCapture();
        juce::AudioBuffer<float> blk (2, 512); juce::MidiBuffer m;
        for (int pos = 0; pos < len && ! proc.ownCaptureReady(); pos += 512)
        {
            const int k = std::min (512, len - pos);
            blk.setSize (2, k, false, false, true);
            for (int c = 0; c < 2; ++c) blk.copyFrom (c, 0, in, c, pos, k);
            proc.processBlock (blk, m);
        }
        std::cout << "resultado: " << proc.applyMatch() << "\n";
        std::cout << "sua faixa: " << proc.ownProfile.describe() << "\n";
        proc.prepareToPlay (sr, 512); // zera os estados antes de renderizar
    }
    std::cout << "latencia=" << lat << " amostras\n";

    const int tail = (int) (2.0 * sr);
    juce::AudioBuffer<float> out (2, len + lat + tail), block (2, 512);
    juce::MidiBuffer midi;
    for (int pos = 0; pos < len + lat + tail; pos += 512)
    {
        const int n = std::min (512, len + lat + tail - pos);
        block.setSize (2, n, false, false, true);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) block.setSample (c, i, pos + i < len ? in.getSample (c, pos + i) : 0.f);
        proc.processBlock (block, midi);
        for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, block, c, 0, n);
    }
    // Compensa a latência para comparar com a entrada.
    juce::AudioBuffer<float> aligned (2, len + tail);
    for (int c = 0; c < 2; ++c) aligned.copyFrom (c, 0, out, c, lat, len + tail);

    juce::File outF (juce::String::fromUTF8 (argv[2]));
    outF.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (outF), sr, 2, 24, {}, 0));
    if (! w) { std::cerr << "nao criou a saida\n"; return 1; }
    w->writeFromAudioSampleBuffer (aligned, 0, aligned.getNumSamples());
    std::cout << "ok: " << outF.getFullPathName() << "\n";
    return 0;
}
