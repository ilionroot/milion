#pragma once
// Aba Separar: abre um áudio com voz e violão juntos, separa com IA e mostra as duas faixas.
#include <juce_gui_basics/juce_gui_basics.h>
#include "Widgets.h"
#include "../SeparationSession.h"

namespace milion::ui
{
// Uma faixa (Voz ou Violão): nome, forma de onda, volume, Mudo e Solo.
class StemLane : public juce::Component
{
public:
    StemLane (const juce::String& name, juce::Colour c) : colour (c)
    {
        title.setText (name, juce::dontSendNotification);
        title.setFont (fonts::title (12.f));
        title.setColour (juce::Label::textColourId, colours::text);
        addAndMakeVisible (title);
        volume.setSliderStyle (juce::Slider::LinearHorizontal);
        volume.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        volume.setRange (0.0, 2.0, 0.01);
        volume.setValue (1.0, juce::dontSendNotification);
        volume.setDoubleClickReturnValue (true, 1.0);
        volume.setTooltip ("Volume desta faixa (duplo clique volta ao normal)."_u);
        addAndMakeVisible (volume);
        volLabel.setFont (fonts::label (11.5f));
        volLabel.setColour (juce::Label::textColourId, colours::dim);
        volLabel.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (volLabel);
        for (auto* b : { &muteButton, &soloButton })
        {
            b->setClickingTogglesState (true);
            addAndMakeVisible (*b);
        }
        muteButton.setTooltip ("Silencia esta faixa."_u);
        soloButton.setTooltip ("Ouve só esta faixa."_u);
        volume.onValueChange = [this] { updateVolLabel(); if (onChange) onChange(); };
        muteButton.onClick = [this] { if (onChange) onChange(); };
        soloButton.onClick = [this] { if (onChange) onChange(); };
        updateVolLabel();
    }

    void setAudio (const juce::AudioBuffer<float>* b)
    {
        peaks.clear();
        if (b != nullptr && b->getNumSamples() > 0)
        {
            constexpr int buckets = 2400;
            peaks.resize (buckets, 0.f);
            const int n = b->getNumSamples();
            for (int k = 0; k < buckets; ++k)
            {
                const int a = (int) ((juce::int64) n * k / buckets), e = std::max (a + 1, (int) ((juce::int64) n * (k + 1) / buckets));
                float m = 0;
                for (int c = 0; c < b->getNumChannels(); ++c) m = std::max (m, b->getMagnitude (c, a, std::min (n, e) - a));
                peaks[(size_t) k] = m;
            }
            const float top = *std::max_element (peaks.begin(), peaks.end());
            if (top > 0) for (auto& p : peaks) p /= top;
        }
        repaint();
    }
    void setPlayhead (double frac) { if (std::abs (frac - playhead) > 1.0e-4) { playhead = frac; repaint (waveArea()); } }

    float gain() const { return (float) volume.getValue(); }
    bool muted() const { return muteButton.getToggleState(); }
    bool soloed() const { return soloButton.getToggleState(); }
    std::function<void()> onChange;
    std::function<void (double)> onSeek; // 0..1

    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.f);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8.f, 1.f);
        auto w = waveArea().toFloat();
        g.setColour (colours::display);
        g.fillRoundedRectangle (w, 5.f);
        if (! peaks.empty())
        {
            const float mid = w.getCentreY(), half = w.getHeight() * 0.46f;
            const bool silent = muted() || volume.getValue() <= 0.001;
            g.setColour (silent ? colours::dim.withAlpha (0.35f) : colour.withAlpha (0.85f));
            const int px = (int) w.getWidth();
            for (int x = 0; x < px; ++x)
            {
                const size_t k0 = (size_t) ((double) x / px * (double) peaks.size());
                const size_t k1 = std::max (k0 + 1, (size_t) ((double) (x + 1) / px * (double) peaks.size()));
                float m = 0;
                for (size_t k = k0; k < std::min (k1, peaks.size()); ++k) m = std::max (m, peaks[k]);
                const float h = std::max (0.5f, m * half);
                g.fillRect (w.getX() + (float) x, mid - h, 1.f, 2.f * h);
            }
            g.setColour (colours::text);
            g.fillRect (w.getX() + (float) (playhead * w.getWidth()), w.getY(), 1.5f, w.getHeight());
        }
        else
        {
            g.setColour (colours::dim);
            g.setFont (fonts::label (12.f));
            g.drawText ("Sem áudio"_u, w.toNearestInt(), juce::Justification::centred);
        }
        g.setColour (colour);
        g.fillRoundedRectangle (juce::Rectangle<float> (4.f, 8.f, 3.f, (float) getHeight() - 16.f), 1.5f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 8);
        auto side = r.removeFromLeft (190);
        title.setBounds (side.removeFromTop (24));
        side.removeFromTop (4);
        auto row = side.removeFromTop (24);
        muteButton.setBounds (row.removeFromLeft (70)); row.removeFromLeft (8);
        soloButton.setBounds (row.removeFromLeft (70));
        side.removeFromTop (6);
        auto vr = side.removeFromTop (22);
        volLabel.setBounds (vr.removeFromRight (52));
        volume.setBounds (vr);
    }

    void mouseDown (const juce::MouseEvent& e) override { seekTo (e); }
    void mouseDrag (const juce::MouseEvent& e) override { seekTo (e); }

private:
    juce::Rectangle<int> waveArea() const { return getLocalBounds().reduced (14, 8).withTrimmedLeft (204); }
    void seekTo (const juce::MouseEvent& e)
    {
        const auto w = waveArea();
        if (! w.contains (e.getMouseDownPosition()) || onSeek == nullptr) return;
        onSeek (juce::jlimit (0.0, 1.0, (double) (e.position.x - (float) w.getX()) / (double) std::max (1, w.getWidth())));
    }
    void updateVolLabel()
    {
        const double v = volume.getValue();
        volLabel.setText (v <= 0.001 ? juce::String ("-inf") : juce::String (juce::Decibels::gainToDecibels (v), 1) + " dB", juce::dontSendNotification);
        repaint();
    }
    juce::Colour colour;
    juce::Label title, volLabel;
    juce::Slider volume;
    juce::TextButton muteButton { "Mudo" }, soloButton { "Solo" };
    std::vector<float> peaks;
    double playhead = 0;
};

class SeparatePage : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    explicit SeparatePage (SeparationSession& s) : session (s)
    {
        heading.setText (upperPt ("Separar voz e violão"_u), juce::dontSendNotification);
        heading.setFont (fonts::title (13.f));
        heading.setColour (juce::Label::textColourId, colours::text);
        addAndMakeVisible (heading);
        help.setText ("1. Abra uma gravação com voz e violão juntos (WAV, AIFF, FLAC, MP3 ou M4A). A IA do Milion separa em duas faixas, Voz e Violão,\n"
                      "    e grava as duas em WAV (somadas, dão exatamente o áudio original). Tudo roda no seu computador.\n"
                      "2. \"Afinar a voz\" leva a voz para a Afinação, com as notas detectadas; o violão toca junto na prévia.\n"
                      "3. \"Exportar voz afinada\" grava a voz corrigida e a mix com o violão na pasta da separação."_u,
                      juce::dontSendNotification);
        help.setFont (fonts::label (12.5f));
        help.setColour (juce::Label::textColourId, colours::dim);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);

        for (auto* b : { &openButton, &openSavedButton, &cancelButton, &playButton, &tuneButton, &exportButton, &folderButton })
            addAndMakeVisible (*b);
        openButton.setTooltip ("Escolhe o áudio e começa a separar."_u);
        openSavedButton.setTooltip ("Abre de novo uma separação feita antes (pasta com Voz.wav e Violão.wav)."_u);
        tuneButton.setTooltip ("Leva a voz separada para a aba Afinação, com as notas já detectadas."_u);
        exportButton.setTooltip ("Grava \"Voz afinada.wav\" e \"Mix com a voz afinada.wav\" na pasta da separação."_u);
        folderButton.setTooltip ("Mostra a pasta com as faixas separadas."_u);
        quality.setButtonText ("Qualidade máxima (mais lenta)"_u);
        quality.setToggleState (true, juce::dontSendNotification);
        quality.setTooltip ("Ligado: cada trecho é ouvido duas vezes pela IA (um pouco mais limpo, o dobro do tempo)."_u);
        addAndMakeVisible (quality);

        status.setFont (fonts::label (12.5f));
        status.setColour (juce::Label::textColourId, colours::text);
        status.setMinimumHorizontalScale (0.85f);
        addAndMakeVisible (status);
        timeLabel.setFont (fonts::label (12.5f));
        timeLabel.setColour (juce::Label::textColourId, colours::dim);
        addAndMakeVisible (timeLabel);

        openButton.onClick = [this] { chooseAudio(); };
        openSavedButton.onClick = [this] { chooseSaved(); };
        cancelButton.onClick = [this] { session.cancel(); };
        playButton.onClick = [this] { togglePlay(); };
        folderButton.onClick = [this] { if (auto st = session.getStems()) st->voiceFile.revealToUser(); };
        tuneButton.onClick = [this] { player.pause(); if (onTuneVoice) onTuneVoice(); };
        exportButton.onClick = [this] { player.pause(); if (onExportTuned) onExportTuned(); };

        for (auto* lane : { &voiceLane, &guitarLane })
        {
            addAndMakeVisible (*lane);
            lane->onChange = [this] { pushMix(); };
            lane->onSeek = [this] (double f) { if (auto st = session.getStems()) player.seek (f * st->seconds()); };
        }
        session.addChangeListener (this);
        refreshStems();
        updateUi();
        startTimerHz (20);
    }
    ~SeparatePage() override
    {
        session.removeChangeListener (this);
        player.shutdown();
    }

    // Chamados pelo editor.
    std::function<void()> onTuneVoice, onExportTuned;
    float voiceGain() const { return voiceLane.muted() ? 0.0f : voiceLane.gain(); }
    float guitarGain() const { return guitarLane.muted() ? 0.0f : guitarLane.gain(); }
    void setMessage (const juce::String& m) { message = m; updateUi(); }
    void stopPlayback() { player.pause(); }
    StemPlayer& getPlayer() { return player; }
    juce::Button& getTuneButton() { return tuneButton; }

    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::panel);
        g.fillRoundedRectangle (topArea.toFloat(), 8.f);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (topArea.toFloat().reduced (0.5f), 8.f, 1.f);
        // Barra de progresso
        if (session.isBusy())
        {
            auto b = progressArea.toFloat();
            g.setColour (colours::track);
            g.fillRoundedRectangle (b, 3.f);
            g.setColour (colours::ember);
            g.fillRoundedRectangle (b.withWidth (b.getWidth() * juce::jlimit (0.f, 1.f, session.getProgress())), 3.f);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        topArea = r.removeFromTop (156);
        auto t = topArea.reduced (16, 12);
        auto row1 = t.removeFromTop (26);
        heading.setBounds (row1.removeFromLeft (300));
        t.removeFromTop (4);
        help.setBounds (t.removeFromTop (66));
        t.removeFromTop (4);
        auto row2 = t.removeFromTop (30);
        openButton.setBounds (row2.removeFromLeft (150)); row2.removeFromLeft (8);
        openSavedButton.setBounds (row2.removeFromLeft (220)); row2.removeFromLeft (14);
        quality.setBounds (row2.removeFromLeft (260)); row2.removeFromLeft (14);
        cancelButton.setBounds (row2.removeFromRight (100)); row2.removeFromRight (10);
        progressArea = row2.removeFromRight (std::min (220, std::max (0, row2.getWidth() / 3))).withSizeKeepingCentre (std::min (220, std::max (0, row2.getWidth() / 3)), 6);
        status.setBounds (row2);
        r.removeFromTop (8);
        auto bottom = r.removeFromBottom (40);
        auto lanes = r;
        voiceLane.setBounds (lanes.removeFromTop (lanes.getHeight() / 2).withTrimmedBottom (4));
        guitarLane.setBounds (lanes.withTrimmedTop (4));
        bottom.removeFromTop (8);
        playButton.setBounds (bottom.removeFromLeft (110)); bottom.removeFromLeft (10);
        timeLabel.setBounds (bottom.removeFromLeft (130));
        folderButton.setBounds (bottom.removeFromRight (120)); bottom.removeFromRight (8);
        exportButton.setBounds (bottom.removeFromRight (190)); bottom.removeFromRight (8);
        tuneButton.setBounds (bottom.removeFromRight (140));
    }

private:
    static juce::String clock (double s)
    {
        const int t = (int) std::max (0.0, s);
        return juce::String (t / 60) + ":" + juce::String (t % 60).paddedLeft ('0', 2);
    }

    void chooseAudio()
    {
        chooser = std::make_unique<juce::FileChooser> ("Escolha o áudio com voz e violão"_u, juce::File(),
                                                       "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.m4a;*.caf;*.ogg");
        juce::Component::SafePointer<SeparatePage> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& fc)
                              {
                                  if (safe == nullptr || ! fc.getResult().existsAsFile()) return;
                                  safe->player.setStems (nullptr);
                                  safe->message.clear();
                                  safe->session.start (fc.getResult(), safe->quality.getToggleState());
                                  safe->updateUi();
                              });
    }

    void chooseSaved()
    {
        chooser = std::make_unique<juce::FileChooser> ("Escolha a pasta de uma separação"_u, SeparationSession::outputRoot());
        juce::Component::SafePointer<SeparatePage> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [safe] (const juce::FileChooser& fc)
                              {
                                  if (safe == nullptr || ! fc.getResult().isDirectory()) return;
                                  juce::String err;
                                  if (! safe->session.openFolder (fc.getResult(), err)) safe->setMessage (err);
                              });
    }

    void togglePlay()
    {
        if (player.isPlaying()) { player.pause(); updateUi(); return; }
        juce::String err;
        pushMix();
        if (! player.play (err) && err.isNotEmpty()) message = "Não consegui tocar: "_u + err;
        updateUi();
    }

    void pushMix()
    {
        player.gain[0].store (voiceLane.gain()); player.gain[1].store (guitarLane.gain());
        player.mute[0].store (voiceLane.muted()); player.mute[1].store (guitarLane.muted());
        player.solo[0].store (voiceLane.soloed()); player.solo[1].store (guitarLane.soloed());
    }

    void refreshStems()
    {
        auto st = session.getStems();
        if (st == shownStems) return;
        shownStems = st;
        player.setStems (st);
        voiceLane.setAudio (st != nullptr ? &st->voice : nullptr);
        guitarLane.setAudio (st != nullptr ? &st->guitar : nullptr);
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        refreshStems();
        updateUi();
    }

    void updateUi()
    {
        const bool busy = session.isBusy();
        const bool have = session.getStems() != nullptr;
        openButton.setEnabled (! busy);
        openSavedButton.setEnabled (! busy);
        quality.setEnabled (! busy);
        cancelButton.setVisible (busy);
        for (auto* b : { &playButton, &tuneButton, &exportButton, &folderButton }) b->setEnabled (have && ! busy);
        playButton.setButtonText (player.isPlaying() ? "Pausar" : "Tocar");
        juce::String text = session.getStatus();
        if (busy)
        {
            text << "  " << juce::String (juce::roundToInt (session.getProgress() * 100.f)) << "%";
            const double left = session.secondsLeft();
            if (left > 0 && session.getState() == SeparationSession::State::Separating)
                text << " (faltam ~" << (left < 90 ? juce::String (juce::roundToInt (left)) + " s" : juce::String (juce::roundToInt (left / 60.0)) + " min") << ")";
        }
        else if (message.isNotEmpty()) text = message;
        else if (text.isEmpty())
            text = SeparationSession::modelInstalled() ? juce::String ("Escolha um áudio para começar."_u)
                                                       : "Na primeira vez o Milion baixa o modelo de IA (~320 MB)."_u;
        status.setText (text, juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, session.getState() == SeparationSession::State::Failed && ! busy ? colours::amber : colours::text);
        status.setTooltip (text);
        repaint();
    }

    void timerCallback() override
    {
        if (session.isBusy()) updateUi();
        if (auto st = shownStems)
        {
            const double len = std::max (0.001, st->seconds());
            const double p = player.position();
            voiceLane.setPlayhead (p / len);
            guitarLane.setPlayhead (p / len);
            timeLabel.setText (clock (p) + " / " + clock (len), juce::dontSendNotification);
        }
        else timeLabel.setText ({}, juce::dontSendNotification);
        if (wasPlaying != player.isPlaying()) { wasPlaying = player.isPlaying(); updateUi(); }
    }

    SeparationSession& session;
    StemPlayer player;
    std::shared_ptr<const Stems> shownStems;
    juce::Label heading, help, status, timeLabel;
    juce::TextButton openButton { "Abrir áudio..."_u }, openSavedButton { "Abrir separação salva..."_u }, cancelButton { "Cancelar" },
                     playButton { "Tocar" }, tuneButton { "Afinar a voz" }, exportButton { "Exportar voz afinada" }, folderButton { "Abrir pasta" };
    juce::ToggleButton quality;
    StemLane voiceLane { "VOZ", colours::ember }, guitarLane { "VIOLÃO"_u, colours::amber };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> topArea, progressArea;
    juce::String message;
    bool wasPlaying = false;
};
} // namespace milion::ui
