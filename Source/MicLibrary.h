#pragma once
#include "Parameters.h"

// Microfones do usuário: curvas de correção de 5 bandas criadas e ajustadas à mão.
// A curva em uso fica no estado do plugin (vai junto com o projeto e com os presets do usuário);
// a biblioteca guarda cada microfone num arquivo .milionmic em ~/Music/Milion/Microfones,
// para reaproveitar em qualquer projeto.
namespace milion
{
// Índice da opção "Meu microfone" no parâmetro micProfile (logo depois dos perfis prontos).
inline constexpr int kCustomMicIndex = (int) std::tuple_size_v<std::decay_t<decltype (micProfiles())>>;

struct CustomMic
{
    juce::String name;
    std::array<MicBand, 5> bands;

    bool operator== (const CustomMic& o) const
    {
        if (name != o.name) return false;
        for (size_t i = 0; i < bands.size(); ++i)
        {
            const auto &a = bands[i], &b = o.bands[i];
            if (a.type != b.type || std::abs (a.freq - b.freq) > 0.01f || std::abs (a.gainDb - b.gainDb) > 0.001f || std::abs (a.q - b.q) > 0.001f)
                return false;
        }
        return true;
    }
    bool operator!= (const CustomMic& o) const { return ! (*this == o); }

    // Limites de cada banda (os mesmos do arrastar no gráfico).
    static constexpr float kMinHz = 30.f, kMaxHz = 18000.f, kMaxDb = 12.f, kMinQ = 0.3f, kMaxQ = 6.f;
    static MicBand clamp (MicBand b)
    {
        b.freq = juce::jlimit (kMinHz, kMaxHz, b.freq);
        b.gainDb = juce::jlimit (-kMaxDb, kMaxDb, b.gainDb);
        b.q = juce::jlimit (kMinQ, kMaxQ, b.q);
        return b;
    }

    // Ponto de partida: plano (nenhuma correção), com as bandas espalhadas pela voz.
    static CustomMic flat (const juce::String& n = "Meu microfone")
    {
        return { n, {{ { BandType::LowShelf, 120.f, 0.f, 0.7f }, { BandType::Peak, 400.f, 0.f, 1.0f },
                       { BandType::Peak, 1500.f, 0.f, 1.0f }, { BandType::Peak, 5000.f, 0.f, 1.0f },
                       { BandType::HighShelf, 11000.f, 0.f, 0.7f } }} };
    }
    // Cópia de um perfil pronto (para criar o seu a partir de um parecido).
    static CustomMic from (const MicProfileDef& p, const juce::String& n)
    {
        CustomMic m { n, p.bands };
        for (auto& b : m.bands) b = clamp (b);
        return m;
    }

    // Nome de cada banda, para os pontos do gráfico.
    static juce::String bandLabel (int i)
    {
        static const char* const names[] = { "Graves", "Faixa 1", "Faixa 2", "Faixa 3", "Agudos" };
        return names[juce::jlimit (0, 4, i)];
    }

    // ---- Formato: um ValueTree (dentro do estado do plugin e nos arquivos)
    static constexpr const char* kType = "MeuMicrofone";

    juce::ValueTree toTree() const
    {
        juce::ValueTree t (kType);
        t.setProperty ("nome", name, nullptr);
        for (size_t i = 0; i < bands.size(); ++i)
        {
            juce::ValueTree b ("Banda");
            b.setProperty ("tipo", (int) bands[i].type, nullptr);
            b.setProperty ("freq", bands[i].freq, nullptr);
            b.setProperty ("ganho", bands[i].gainDb, nullptr);
            b.setProperty ("q", bands[i].q, nullptr);
            t.appendChild (b, nullptr);
        }
        return t;
    }
    // Copia as bandas para uma árvore existente (sem recriar: quem escuta vê só a mudança).
    void writeTo (juce::ValueTree& t) const
    {
        if (t.getNumChildren() != (int) bands.size()) { t.copyPropertiesAndChildrenFrom (toTree(), nullptr); return; }
        t.setProperty ("nome", name, nullptr);
        for (size_t i = 0; i < bands.size(); ++i)
        {
            auto b = t.getChild ((int) i);
            b.setProperty ("tipo", (int) bands[i].type, nullptr);
            b.setProperty ("freq", bands[i].freq, nullptr);
            b.setProperty ("ganho", bands[i].gainDb, nullptr);
            b.setProperty ("q", bands[i].q, nullptr);
        }
    }
    static std::optional<CustomMic> fromTree (const juce::ValueTree& t)
    {
        if (! t.hasType (kType) || t.getNumChildren() < 5) return std::nullopt;
        CustomMic m = flat (t.getProperty ("nome").toString());
        if (m.name.trim().isEmpty()) m.name = "Meu microfone";
        for (int i = 0; i < 5; ++i)
        {
            const auto b = t.getChild (i);
            const int type = juce::jlimit (0, 2, (int) b.getProperty ("tipo", (int) m.bands[(size_t) i].type));
            m.bands[(size_t) i] = clamp ({ (BandType) type, (float) b.getProperty ("freq", m.bands[(size_t) i].freq),
                                           (float) b.getProperty ("ganho", 0.f), (float) b.getProperty ("q", m.bands[(size_t) i].q) });
        }
        return m;
    }
};

// ---- Biblioteca (arquivos do usuário)
// Pasta usada no lugar da padrão (os testes apontam para uma pasta temporária).
inline juce::File& userMicFolderOverride() { static juce::File f; return f; }

inline juce::File userMicFolder()
{
    if (userMicFolderOverride() != juce::File()) { userMicFolderOverride().createDirectory(); return userMicFolderOverride(); }
    auto f = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Milion").getChildFile ("Microfones");
    f.createDirectory();
    return f;
}

inline juce::File userMicFile (const juce::String& name, const juce::File& folder = userMicFolder())
{
    return folder.getChildFile (juce::File::createLegalFileName (name.trim()) + ".milionmic");
}

inline std::optional<CustomMic> loadUserMic (const juce::File& f)
{
    if (auto xml = juce::XmlDocument::parse (f))
        return CustomMic::fromTree (juce::ValueTree::fromXml (*xml));
    return std::nullopt;
}

// Todos os microfones salvos, em ordem alfabética.
inline std::vector<CustomMic> userMics (const juce::File& folder = userMicFolder())
{
    auto files = folder.findChildFiles (juce::File::findFiles, false, "*.milionmic");
    std::vector<CustomMic> out;
    for (auto& f : files)
        if (auto m = loadUserMic (f)) out.push_back (*m);
    std::sort (out.begin(), out.end(), [] (const CustomMic& a, const CustomMic& b) { return a.name.compareNatural (b.name) < 0; });
    return out;
}

inline bool userMicExists (const juce::String& name, const juce::File& folder = userMicFolder())
{
    return userMicFile (name, folder).existsAsFile();
}

inline bool saveUserMic (const CustomMic& m, const juce::File& folder = userMicFolder())
{
    if (m.name.trim().isEmpty()) return false;
    folder.createDirectory();
    if (auto xml = m.toTree().createXml()) return xml->writeTo (userMicFile (m.name, folder));
    return false;
}

inline bool deleteUserMic (const juce::String& name, const juce::File& folder = userMicFolder())
{
    return userMicFile (name, folder).deleteFile();
}

// Renomeia o arquivo (e o nome guardado dentro dele). Falha se já existir outro com o nome novo.
inline bool renameUserMic (const juce::String& oldName, const juce::String& newName, const juce::File& folder = userMicFolder())
{
    const auto src = userMicFile (oldName, folder), dst = userMicFile (newName, folder);
    if (newName.trim().isEmpty() || (dst.existsAsFile() && dst != src)) return false;
    auto m = src.existsAsFile() ? loadUserMic (src) : std::nullopt;
    if (! m) return false;
    m->name = newName.trim();
    if (! saveUserMic (*m, folder)) return false;
    if (dst != src) src.deleteFile();
    return true;
}

// Nome livre na biblioteca: "Nome", "Nome 2", "Nome 3"...
inline juce::String uniqueMicName (const juce::String& wanted, const juce::File& folder = userMicFolder())
{
    const auto base = wanted.trim().isEmpty() ? juce::String ("Meu microfone") : wanted.trim();
    if (! userMicExists (base, folder)) return base;
    for (int i = 2;; ++i)
        if (const auto n = base + " " + juce::String (i); ! userMicExists (n, folder)) return n;
}
} // namespace milion
