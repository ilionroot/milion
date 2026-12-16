// Gera as capturas de tela do README e do guia: MilionRender shots <pasta>
// No Linux sem tela, rode com xvfb-run (ex.: xvfb-run -s "-screen 0 1920x1080x24" ./MilionRender shots docs/images).
// Toca uma voz (ou violão) sintética em tempo real para os medidores, o analisador e a afinação terem o que mostrar.
#include "../Source/SeparationSession.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/Presets.h"

namespace
{
// Transporte de mentira: a "DAW" está tocando e o tempo anda junto com o áudio.
struct FakePlayHead : juce::AudioPlayHead
{
    std::atomic<double> seconds { 0 };
    std::atomic<bool> playing { true };
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (playing.load());
        p.setTimeInSeconds (seconds.load());
        p.setTimeInSamples ((juce::int64) (seconds.load() * 48000.0));
        p.setBpm (90.0);
        return p;
    }
};

// Voz sintética: série harmônica com formantes simples, vibrato, ar e uma melodia um pouco desafinada.
struct FakeVoice
{
    double sr = 48000, phase = 0, t = 0;
    juce::Random rnd { 7 };
    std::atomic<bool> guitar { false }, mute { false };
    // Karplus-Strong para o violão.
    std::vector<std::vector<float>> strings;
    std::vector<size_t> pos;

    float midiAt (double time, float& amp) const
    {
        // Mi menor: E4 G4 A4 B4 A4 G4 F#4 E4 (com desvios em cents para a afinação ter o que corrigir).
        static const float notes[] = { 64.f, 67.25f, 69.f, 70.8f, 69.15f, 66.8f, 66.2f, 63.85f };
        static const float lens[] = { 0.7f, 0.5f, 0.6f, 1.1f, 0.5f, 0.5f, 0.6f, 1.2f };
        double total = 0; for (auto l : lens) total += l + 0.18;
        double x = std::fmod (time, total);
        for (int i = 0; i < 8; ++i)
        {
            if (x < lens[i]) { amp = (float) juce::jmin (1.0, x / 0.04, (lens[i] - x) / 0.06); return notes[i]; }
            x -= lens[i];
            if (x < 0.18) { amp = 0; return notes[i]; }
            x -= 0.18;
        }
        amp = 0; return 64.f;
    }

    void pluck (double time)
    {
        static const float chord[] = { 40, 47, 52, 55, 59, 64 }; // Mi menor
        strings.resize (6); pos.assign (6, 0);
        for (int s = 0; s < 6; ++s)
        {
            const auto len = (size_t) (sr / juce::MidiMessage::getMidiNoteInHertz ((int) chord[s]));
            strings[(size_t) s].assign (len, 0.f);
            for (auto& v : strings[(size_t) s]) v = (rnd.nextFloat() * 2 - 1) * 0.35f;
        }
        juce::ignoreUnused (time);
    }

    void render (float* out, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            float s = 0;
            if (guitar)
            {
                if (std::fmod (t, 1.5) < 1.0 / sr) pluck (t);
                for (size_t k = 0; k < strings.size(); ++k)
                {
                    auto& b = strings[k]; if (b.empty()) continue;
                    const auto p0 = pos[k], p1 = (p0 + 1) % b.size();
                    const float v = b[p0];
                    b[p0] = 0.4985f * (b[p0] + b[p1]);
                    pos[k] = p1;
                    s += v;
                }
                s *= 0.5f;
            }
            else
            {
                float amp = 0;
                const float m = midiAt (t, amp) + 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 5.5 * t);
                const double f0 = 440.0 * std::pow (2.0, (m - 69.0) / 12.0);
                phase += f0 / sr; if (phase > 1) phase -= 1;
                for (int h = 1; h <= 30; ++h)
                {
                    const double fh = f0 * h; if (fh > 12000) break;
                    // Formantes de um "a" aberto: ~800, 1200 e 2800 Hz.
                    auto bump = [fh] (double c, double w) { const double d = (fh - c) / w; return std::exp (-d * d); };
                    const double g = 0.25 / std::pow ((double) h, 0.9) * (0.25 + bump (800, 250) + 0.6 * bump (1200, 300) + 0.35 * bump (2800, 500));
                    s += (float) (g * std::sin (juce::MathConstants<double>::twoPi * phase * h));
                }
                s = s * amp + (rnd.nextFloat() * 2 - 1) * 0.004f * (0.3f + amp);
            }
            out[i] = mute.load() ? 0.f : s * 0.5f;
            t += 1.0 / sr;
        }
    }
};

// Toca o áudio no processador em tempo real numa thread separada.
struct Player : juce::Thread
{
    MilionProcessor& proc; FakePlayHead& head; FakeVoice voice;
    Player (MilionProcessor& p, FakePlayHead& h) : juce::Thread ("player"), proc (p), head (h) {}
    void run() override
    {
        const int n = 480;
        juce::AudioBuffer<float> buf (2, n); juce::MidiBuffer midi;
        auto next = juce::Time::getMillisecondCounterHiRes();
        while (! threadShouldExit())
        {
            voice.render (buf.getWritePointer (0), n);
            buf.copyFrom (1, 0, buf, 0, 0, n);
            proc.processBlock (buf, midi);
            head.seconds = head.seconds.load() + n / 48000.0;
            next += 10.0;
            const auto wait = next - juce::Time::getMillisecondCounterHiRes();
            if (wait > 0) juce::Thread::sleep ((int) wait);
        }
    }
};

bool visibleIn (juce::Component* c, juce::Component& root)
{
    for (; c != nullptr && c != &root; c = c->getParentComponent())
        if (! c->isVisible()) return false;
    return c == &root;
}

void collectButtons (juce::Component& root, const juce::String& text, std::vector<juce::Button*>& out)
{
    for (auto* c : root.getChildren())
    {
        if (auto* b = dynamic_cast<juce::Button*> (c))
            if (visibleIn (b, root) && (b->getButtonText() == text || (text == "info" && b->getName() == "info")))
                out.push_back (b);
        collectButtons (*c, text, out);
    }
}

juce::Button* findButton (juce::Component& root, const juce::String& text, int nth = 0)
{
    std::vector<juce::Button*> all;
    collectButtons (root, text, all);
    return nth < (int) all.size() ? all[(size_t) nth] : nullptr;
}

void wait (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

void click (juce::Component& root, const juce::String& text, int nth = 0)
{
    if (auto* b = findButton (root, text, nth)) { b->triggerClick(); wait (250); }
    else std::cerr << "botao nao achado: " << text << "\n";
}

void setReal (MilionProcessor& p, const char* id, float v)
{
    if (auto* prm = p.apvts.getParameter (id)) prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

void loadPreset (MilionProcessor& p, const juce::String& name)
{
    const auto& list = milion::factoryPresets();
    for (int i = 0; i < (int) list.size(); ++i)
        if (list[(size_t) i].name == name) { p.setCurrentProgram (i); return; }
    std::cerr << "preset nao achado: " << name << "\n";
}

void save (juce::Component& c, const juce::File& dir, const juce::String& name)
{
    c.repaint(); wait (200);
    auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
    auto f = dir.getChildFile (name + ".png");
    f.deleteFile();
    juce::FileOutputStream out (f);
    juce::PNGImageFormat png;
    png.writeImageToStream (img, out);
    std::cout << "salvo: " << f.getFullPathName() << "\n";
}
} // namespace

int runShots (const juce::File& dir)
{
    dir.createDirectory();
    // Capturas sempre no tamanho padrão, sem ler nem gravar o último tamanho de janela do usuário.
    milion::ui::window::storageOverride() = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("milion-shots-janela.xml");
    milion::ui::window::storageOverride().deleteFile();
    MilionProcessor proc;
    FakePlayHead head;
    proc.setPlayHead (&head);
    proc.setPlayConfigDetails (2, 2, 48000, 480);
    proc.prepareToPlay (48000, 480);

    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    ed->setOpaque (true);
    ed->addToDesktop (0); // precisa estar na tela para o analisador e os medidores andarem
    ed->setTopLeftPosition (0, 0);
    ed->setVisible (true);
    auto& editor = *ed;
    juce::Desktop::setMousePosition ({ 1900, 1060 }); // mouse fora da janela: sem dicas na captura

    Player player (proc, head);
    player.startThread();

    // 1) Mix, modo Voz
    click (editor, "Voz");
    loadPreset (proc, "Rouco Presente");
    click (editor, "Mix");
    wait (2500);
    save (editor, dir, "mix");

    // 2) Ajuda (botão ⓘ do bloco de rouquidão/timbre)
    {
        int idx = 0; juce::Button* target = nullptr;
        while (auto* b = findButton (editor, "info", idx++))
        {
            auto* panel = dynamic_cast<milion::ui::ModulePanel*> (b->getParentComponent());
            if (panel != nullptr && panel->getModuleTitle().containsIgnoreCase ("Rouquid"_u)) { target = b; break; }
        }
        if (target)
        {
            // Mesmo balão que o botão ⓘ abre, montado aqui para sair na captura.
            auto* panel = static_cast<milion::ui::ModulePanel*> (target->getParentComponent());
            milion::ui::HelpView view (milion::help::module (panel->getModuleTitle()));
            juce::CallOutBox box (view, editor.getLocalArea (target, target->getLocalBounds()), &editor);
            box.setArrowSize (10.f);
            wait (600);
            save (editor, dir, "ajuda");
            editor.removeChildComponent (&box);
        }
        else std::cerr << "info da rouquidao nao achado\n";
        wait (400);
    }

    // 3) Editar (gráfico da rouquidão)
    if (auto* me = dynamic_cast<MilionEditor*> (&editor))
    {
        me->openManual (MilionEditor::Manual::Texture);
        wait (1500);
        save (editor, dir, "editar");
        click (editor, "Fechar");
    }

    // 4) Simples: macros com valores para o arco aparecer
    click (editor, "Simples");
    setReal (proc, milion::id::macroPresence, 35);
    setReal (proc, milion::id::macroRasp, 25);
    setReal (proc, milion::id::macroSpace, 20);
    setReal (proc, milion::id::macroBright, 15);
    setReal (proc, milion::id::macroControl, 30);
    wait (1500);
    save (editor, dir, "simples");

    // 5) EQ visual com analisador (algumas bandas mexidas para a curva aparecer)
    setReal (proc, milion::veqId (2, milion::VeqField::Gain), -3.5f);
    setReal (proc, milion::veqId (3, milion::VeqField::Gain), 2.5f);
    setReal (proc, milion::veqId (4, milion::VeqField::Gain), 3.0f);
    setReal (proc, milion::veqId (5, milion::VeqField::Gain), 2.0f);
    click (editor, "EQ");
    wait (3000);
    save (editor, dir, "eq-visual");

    // 5b) Estúdio: telas dedicadas do compressor, de-esser, delay e reverb
    if (auto* me = dynamic_cast<MilionEditor*> (&editor))
    {
        me->showPage (MilionEditor::CompPage);
        wait (3000);
        save (editor, dir, "estudio-compressor");
        me->showPage (MilionEditor::DeEsserPage);
        wait (3000);
        save (editor, dir, "estudio-deesser");
        me->showPage (MilionEditor::DelayPage);
        wait (1500);
        save (editor, dir, "estudio-delay");
        me->showPage (MilionEditor::ReverbPage);
        wait (1500);
        save (editor, dir, "estudio-reverb");
    }

    // 6) Afinação: grava a melodia por uns segundos
    click (editor, "Afinação"_u);
    setReal (proc, milion::id::pitchOn, 1);
    head.seconds = 0;
    click (editor, "Gravar melodia");
    wait (8600);
    click (editor, "Parar e gerar notas");
    wait (600);
    player.voice.mute = true; // silêncio antes de voltar, para o traço ao vivo não ligar o fim ao começo
    wait (400);
    head.seconds = 0.4; // volta o "play" para o começo: o piano-roll rola até a melodia gravada
    wait (250);
    head.playing = false;
    wait (1200);
    save (editor, dir, "afinacao");
    head.playing = true;
    player.voice.mute = false;

    // 7) Harmonias
    loadPreset (proc, "Coro em 3ª e 5ª"_u);
    proc.harmonySections.set (0, { { 8, 24 }, { 40, 56 } }); // 2ª voz: (sem) - (com) - (sem) - (com) - (sem)
    proc.harmonySections.set (1, { { 16, 24 }, { 40, 64 } }); // 3ª voz só no fim de cada parte
    proc.harmonySections.set (2, { { 40, 56 } });
    proc.harmonySections.setEnabled (true);
    head.seconds = 10.0;
    click (editor, "Harmonias");
    wait (2500);
    save (editor, dir, "harmonias");
    proc.harmonySections.setEnabled (false);

    // 8) Violão/Guitarra
    player.voice.guitar = true;
    click (editor, "Violão/Guitarra"_u);
    loadPreset (proc, "Guitarra · Crunch Blues"_u);
    click (editor, "Mix");
    wait (2500);
    save (editor, dir, "violao");

    // 9) Separar: duas faixas (voz e violão sintéticos, como se tivessem vindo da IA)
    if (auto* me = dynamic_cast<MilionEditor*> (&editor))
    {
        head.playing = false;
        const double sr = 44100.0;
        const int n = (int) (sr * 24.0);
        juce::AudioBuffer<float> voz (2, n), vio (2, n);
        voz.clear(); vio.clear();
        juce::Random rnd (5);
        const double notes[] = { 57, 59, 60, 62, 60, 59, 57, 55, 57, 60, 64, 62 };
        for (int k = 0; k < 12; ++k) // frases cantadas de 1,6 s com pausas
        {
            const int a = (int) (sr * (0.6 + k * 1.9)), len = (int) (sr * 1.5);
            const double hz = 440.0 * std::pow (2.0, (notes[k] - 69.0) / 12.0);
            double ph = 0;
            for (int i = 0; i < len && a + i < n; ++i)
            {
                const double env = std::sin (juce::MathConstants<double>::pi * i / len);
                double v = 0;
                for (int h = 1; h <= 6; ++h) v += std::sin (ph * h) / h;
                ph += 2.0 * juce::MathConstants<double>::pi * hz * (1.0 + 0.004 * std::sin (i / sr * 33.0)) / sr;
                for (int c = 0; c < 2; ++c) voz.setSample (c, a + i, (float) (0.32 * env * v));
            }
        }
        for (int beat = 0; beat * (int) (sr * 0.62) < n; ++beat) // batida do violão
        {
            const int a = beat * (int) (sr * 0.62);
            const float amp = (beat % 2 == 0) ? 0.30f : 0.16f;
            for (int i = 0; i < (int) (sr * 0.6) && a + i < n; ++i)
            {
                const double t = i / sr, env = std::exp (-t * 6.0);
                const double v = std::sin (2 * juce::MathConstants<double>::pi * 110 * t) + 0.6 * std::sin (2 * juce::MathConstants<double>::pi * 165 * t)
                               + 0.4 * std::sin (2 * juce::MathConstants<double>::pi * 220 * t) + 0.05 * (rnd.nextFloat() * 2 - 1);
                for (int c = 0; c < 2; ++c) vio.addSample (c, a + i, (float) (amp * env * v));
            }
        }
        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("milion-shots-separacao");
        tmp.deleteRecursively();
        milion::SeparationSession::writeWav (tmp.getChildFile ("Voz.wav"), voz, sr);
        milion::SeparationSession::writeWav (tmp.getChildFile ("Violão.wav"_u), vio, sr);
        juce::String err;
        if (proc.separation.openFolder (tmp, err))
        {
            me->showPage (MilionEditor::SeparatePage);
            wait (800);
            me->getSeparatePage().getPlayer().seek (7.3);
            wait (800);
            save (editor, dir, "separar");
            me->tuneSeparatedVoice();
            wait (1500);
            save (editor, dir, "separar-afinacao");
        }
        else std::cerr << "separacao: " << err << "\n";
        tmp.deleteRecursively();
    }

    player.stopThread (2000);
    proc.setPlayHead (nullptr);
    ed.reset();
    return 0;
}
