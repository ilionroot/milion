#pragma once
#include <optional>
#include <juce_gui_basics/juce_gui_basics.h>

// Tamanho da janela do Milion.
// A janela pode ser redimensionada pelo canto de baixo à direita. O tamanho fica guardado em dois lugares:
// no projeto (o mesmo projeto abre do mesmo jeito) e num arquivo do usuário (um Milion novo abre
// com o último tamanho usado em qualquer projeto).
namespace milion::ui::window
{
inline constexpr int defaultW = 1420, defaultH = 820;
inline constexpr int minW = 1340, minH = 760;   // cabeçalho com 6 abas
inline constexpr int maxW = 3840, maxH = 2400;

inline juce::Point<int> clamp (int w, int h)
{
    return { juce::jlimit (minW, maxW, w), juce::jlimit (minH, maxH, h) };
}

// Arquivo com o último tamanho usado. Os testes e as capturas usam outro arquivo para não mexer no do usuário.
inline juce::File& storageOverride()
{
    static juce::File f;
    return f;
}
inline juce::File storageFile()
{
    if (storageOverride() != juce::File()) return storageOverride();
    auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    dir = dir.getChildFile ("Application Support");
   #endif
    return dir.getChildFile ("Milion").getChildFile ("janela.xml");
}

// Último tamanho usado; vazio se ainda não houver.
inline std::optional<juce::Point<int>> loadLast()
{
    auto xml = juce::parseXML (storageFile());
    if (xml == nullptr || ! xml->hasTagName ("Janela")) return std::nullopt;
    const int w = xml->getIntAttribute ("largura"), h = xml->getIntAttribute ("altura");
    if (w <= 0 || h <= 0) return std::nullopt;
    return clamp (w, h);
}
inline void saveLast (int w, int h)
{
    const auto s = clamp (w, h);
    if (auto last = loadLast(); last.has_value() && *last == s) return;
    juce::XmlElement xml ("Janela");
    xml.setAttribute ("largura", s.x);
    xml.setAttribute ("altura", s.y);
    auto f = storageFile();
    f.getParentDirectory().createDirectory();
    xml.writeTo (f);
}

// Tamanho para abrir: o do projeto, senão o último usado, senão o padrão.
inline juce::Point<int> initial (int projectW, int projectH)
{
    if (projectW > 0 && projectH > 0) return clamp (projectW, projectH);
    if (auto last = loadLast()) return *last;
    return { defaultW, defaultH };
}
} // namespace milion::ui::window
