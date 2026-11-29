#pragma once
#include "Widgets.h"
#include "../PluginProcessor.h"

// Escolha do microfone com os microfones do usuário: além dos perfis prontos, lista os
// microfones salvos e deixa criar, editar a curva, renomear e excluir.
namespace milion::ui
{
class MicCombo : public juce::ComboBox, private juce::Timer
{
public:
    // onEditCurve: abre o gráfico da entrada para arrastar as bandas do microfone.
    MicCombo (MilionProcessor& p, std::function<void()> onEditCurve)
        : proc (p), editCurve (std::move (onEditCurve))
    {
        setTooltip (help::param (id::micProfile));
        refresh();
        startTimerHz (5);
    }

    // Ids dos itens do menu (públicos para os testes).
    enum { kNewMic = 200, kEditCurve, kRename, kDelete, kSessionMic = 90, kLibraryBase = 100 };

    juce::PopupMenu buildMenu()
    {
        juce::PopupMenu m;
        const int cur = currentIndex();
        for (int i = 0; i < kCustomMicIndex; ++i)
            m.addItem (i + 1, micProfiles()[(size_t) i].name, true, cur == i);

        library = userMics();
        const auto session = proc.hasCustomMic() ? std::optional<CustomMic> (proc.getCustomMic()) : std::nullopt;
        const bool customOn = cur == kCustomMicIndex;
        bool sessionListed = false;
        m.addSectionHeader ("Meus microfones");
        for (size_t k = 0; k < library.size(); ++k)
        {
            const bool ticked = customOn && session && session->name == library[k].name;
            sessionListed = sessionListed || (session && session->name == library[k].name);
            m.addItem (kLibraryBase + (int) k, library[k].name, true, ticked);
        }
        // Curva que veio com o projeto mas não está na biblioteca deste computador.
        if (session && ! sessionListed)
            m.addItem (kSessionMic, session->name + " (deste projeto)", true, customOn);
        if (library.empty() && ! session)
            m.addItem (-1, "(nenhum ainda)", false);

        m.addSeparator();
        m.addItem (kNewMic, "Novo microfone...");
        m.addItem (kEditCurve, "Editar curva...", customOn);
        m.addItem (kRename, "Renomear...", customOn);
        m.addItem (kDelete, "Excluir...", customOn);
        return m;
    }

    void showPopup() override
    {
        juce::Component::SafePointer<MicCombo> safe (this);
        buildMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()),
                                   [safe] (int r) { if (safe != nullptr) safe->handleMenu (r); });
    }

    void handleMenu (int r)
    {
        if (r <= 0) return;
        if (r <= kCustomMicIndex) { selectIndex (r - 1); return; }
        if (r == kSessionMic) { proc.useCustomMic (proc.getCustomMic()); return; }
        if (r >= kLibraryBase && r < kLibraryBase + (int) library.size()) { proc.useCustomMic (library[(size_t) (r - kLibraryBase)]); return; }
        if (r == kEditCurve) { openCurve(); return; }
        if (r == kNewMic)
            askName ("Novo microfone",
                     "Nome do microfone. Ele começa com a curva do microfone escolhido agora; depois arraste os pontos "
                     "no gráfico para ajustar."_u,
                     uniqueMicName (currentIndex() > 0 ? juce::String ("Meu ") + proc.activeMicCurve().name : juce::String ("Meu microfone")),
                     [this] (const juce::String& n) { createMic (n); openCurve(); });
        if (r == kRename)
            askName ("Renomear microfone", "Novo nome:", proc.getCustomMic().name,
                     [this] (const juce::String& n)
                     {
                         if (! renameCurrent (n))
                             juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Renomear microfone",
                                                                     "Já existe um microfone com esse nome."_u);
                     });
        if (r == kDelete)
        {
            juce::Component::SafePointer<MicCombo> safe (this);
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                                              .withTitle ("Excluir microfone")
                                              .withMessage ("Excluir \"" + proc.getCustomMic().name
                                                            + "\" dos seus microfones? Este projeto volta para \"Nenhum\"."_u)
                                              .withButton ("Excluir").withButton ("Cancelar").withAssociatedComponent (this),
                                          [safe] (int ok) { if (ok == 1 && safe != nullptr) safe->deleteCurrent(); });
        }
    }

    // ---- Ações (usadas pelo menu e pelos testes)
    void selectIndex (int i)
    {
        if (auto* prm = proc.apvts.getParameter (id::micProfile))
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) juce::jlimit (0, kCustomMicIndex, i)));
            prm->endChangeGesture();
        }
        refresh();
    }
    // Cria um microfone a partir da curva escolhida agora, salva na biblioteca e passa a usar.
    CustomMic createMic (const juce::String& wanted)
    {
        const int cur = currentIndex();
        auto m = cur == kCustomMicIndex ? proc.getCustomMic()
               : cur > 0 ? CustomMic::from (micProfiles()[(size_t) cur], {}) : CustomMic::flat();
        m.name = uniqueMicName (wanted);
        saveUserMic (m);
        proc.useCustomMic (m);
        refresh();
        return m;
    }
    bool renameCurrent (const juce::String& newName)
    {
        auto m = proc.getCustomMic();
        const auto n = newName.trim();
        if (n.isEmpty()) return false;
        if (n == m.name) return true;
        if (userMicExists (m.name)) { if (! renameUserMic (m.name, n)) return false; }
        else if (userMicExists (n)) return false;
        m.name = n;
        saveUserMic (m);
        proc.setCustomMic (m);
        refresh();
        return true;
    }
    void deleteCurrent()
    {
        deleteUserMic (proc.getCustomMic().name);
        selectIndex (0);
    }

private:
    int currentIndex() const { return juce::jlimit (0, kCustomMicIndex, (int) proc.apvts.getRawParameterValue (id::micProfile)->load()); }
    void refresh()
    {
        const int i = currentIndex();
        const auto t = i == kCustomMicIndex ? proc.getCustomMic().name : micProfiles()[(size_t) i].name;
        if (getText() != t) setText (t, juce::dontSendNotification);
    }
    void timerCallback() override { refresh(); }
    // Abre o gráfico depois deste clique: a tela de edição pode recriar este próprio menu.
    void openCurve() { if (auto f = editCurve) juce::MessageManager::callAsync (std::move (f)); }

    void askName (const juce::String& title, const juce::String& msg, const juce::String& initial, std::function<void (const juce::String&)> onOk)
    {
        auto* w = new juce::AlertWindow (title, msg, juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", initial);
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<MicCombo> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, onOk] (int result)
        {
            if (result != 1 || safe == nullptr) return;
            const auto n = w->getTextEditorContents ("name").trim();
            if (n.isNotEmpty()) onOk (n);
        }), true);
    }

    MilionProcessor& proc;
    std::function<void()> editCurve;
    std::vector<CustomMic> library;
};
} // namespace milion::ui
