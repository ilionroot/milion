#pragma once
#include "../Text.h"
#include <map>

// Explicações para quem está aprendendo: um texto por bloco (botão ⓘ) e uma frase por controle (dica do mouse).
namespace milion::help
{
inline juce::String module (const juce::String& title, bool guitar = false);
inline juce::String param (const juce::String& pid, bool guitar = false);

namespace detail
{
// Troca trechos de um texto (para montar a versão do violão a partir da versão da voz).
inline juce::String adapt (juce::String t, std::initializer_list<std::pair<const char*, const char*>> swaps)
{
    for (auto& [from, to] : swaps) t = t.replace (juce::String::fromUTF8 (from), juce::String::fromUTF8 (to));
    return t;
}

// Explicações dos blocos no modo Violão/Guitarra, quando a da voz fala de cantar.
inline juce::String guitarModule (const juce::String& title)
{
    auto base = [] (const char* t) { return module (juce::String::fromUTF8 (t), false); };
    static const std::map<juce::String, juce::String> m {
        { "Limpeza"_u, adapt (base ("Limpeza"), {
            { "Tira sons que não são a voz.", "Tira sons que não são o instrumento." },
            { "remove ronco, vento e batidas no pedestal, que ficam abaixo da voz e só embolam",
              "remove ronco, batidas no corpo e no pedestal e o 'boom' exagerado, que ficam abaixo das notas e só embolam" },
            { "• Anti-pop: o 'p' e o 'b' sopram o microfone e geram um estouro grave. Ele percebe e abaixa só esse estouro.\n", "" },
            { "(60 Hz no Brasil).", "(60 Hz no Brasil), comum em violão plugado e em guitarra." },
            { "ou só o pop, só o zumbido", "ou só o zumbido" },
            { "aprender o pop num trecho com pop e o zumbido em outro", "aprender o zumbido num trecho e os graves em outro" } }) },
        { "Ruído e gate"_u, adapt (base ("Ruído e gate"), {
            { "chiado do microfone) nos momentos em que você não canta", "chiado do cabo ou do amp) nos momentos em que você não está tocando" },
            { "deixa a voz 'metálica'", "deixa o som 'metálico'" },
            { "quando você não está cantando, para o ruído não aparecer nas pausas.",
              "quando você não está tocando, para o ruído não aparecer nas pausas. Essencial com distorção no Amp." } }) },
        { "EQ corretivo"_u, adapt (base ("EQ corretivo"), {
            { "Sua voz tem bastante energia aqui.", "É onde o corpo do violão costuma sobrar." },
            { "som de 'nariz', fanhoso.", "som fanhoso, comum no violão plugado (captador piezo)." } }) },
        { "Compressor"_u, adapt (base ("Compressor"), {
            { "Diminui a diferença entre as partes fortes e fracas. A voz fica mais constante, presente e 'na cara'.",
              "Diminui a diferença entre as notas fortes e fracas. O violão fica mais constante e presente, sem sumir nos trechos tocados mais leve." },
            { "tira a vida das sílabas", "tira o ataque da palheta e dos dedos" },
            { "suave e musical, ótimo para voz", "suave e musical, ótimo para violão dedilhado" },
            { "deixa a voz 'na cara' (estilo 1176)", "bom para batida forte e guitarra (estilo 1176)" },
            { "Limitador de voz: segura a voz num teto", "Limitador: segura o som num teto" } }) },
        { "Timbre"_u, adapt (base ("Timbre"), {
            { "para deixar a voz bonita", "para deixar o violão bonito" },
            { "deixa a voz à frente e fácil de entender. Ótimo para realçar a voz rouca.",
              "deixa o ataque das cordas à frente e definido na mixagem." },
            { "ar e sopro nos agudos", "ar e cintilância das cordas" } }) },
        { "Punch"_u, adapt (base ("Punch"), {
            { "uma cópia da voz é comprimida", "uma cópia do som é comprimida" },
            { "A voz fica mais firme e cheia sem perder a naturalidade.", "O violão fica mais firme e cheio sem perder a dinâmica do toque." } }) },
        { "Dobra"_u, adapt (base ("Dobra"), {
            { "imita você ter gravado a mesma voz duas vezes", "imita você ter gravado a mesma parte duas vezes" },
            { "e a voz fica mais larga. Bom em refrões.", "e o violão fica mais largo. Bom em bases de violão e de guitarra." } }) },
        { "Punch e dobra"_u, adapt (base ("Punch e dobra"), {
            { "uma cópia da voz é comprimida", "uma cópia do som é comprimida" },
            { "A voz fica mais firme e cheia sem perder a naturalidade.", "O violão fica mais firme e cheio sem perder a dinâmica do toque." },
            { "imita você ter gravado a mesma voz duas vezes", "imita você ter gravado a mesma parte duas vezes" },
            { "e a voz fica mais larga. Bom em refrões.", "e o violão fica mais largo. Bom em bases de violão e de guitarra." } }) },
        { "Delay"_u, adapt (base ("Delay"), {
            { "repetições da sua voz", "repetições do seu som" },
            { "enquanto você canta", "enquanto você toca" } }) },
        { "Reverb"_u, adapt (base ("Reverb"), {
            { "Plate (brilhante, clássico em voz)", "Plate (brilhante e liso)" },
            { "que mantém a voz clara", "que mantém claro o ataque das notas" },
            { "enquanto você canta", "enquanto você toca" } }) },
        { "Saída"_u, adapt (base ("Saída"), {
            { "mistura a voz original (0%) com a processada (100%)", "mistura o som original (0%) com o processado (100%)" } }) },
        { "Referência"_u, adapt (base ("Referência"), {
            { "(uma voz ou violão com o som que você quer)", "(um violão ou uma guitarra com o som que você quer)" },
            { "o jeito de cantar", "o jeito de tocar" } }) },
    };
    auto it = m.find (title);
    return it != m.end() ? it->second : juce::String();
}

// Dicas dos controles no modo Violão/Guitarra, quando a da voz fala de cantar.
inline juce::String guitarParam (const juce::String& pid)
{
    static const std::map<juce::String, juce::String> m {
        { "autoLevel", "Ajusta sozinho o volume médio do instrumento para o Alvo."_u },
        { "dnReduction", "Quanto de ruído tirar. Exagerar deixa o som metálico."_u },
        { "gateOn", "Abaixa o som nas pausas, quando você não está tocando."_u },
        { "mudFreq", "Onde está o som abafado/embolado (o 'boom' do corpo)."_u },
        { "nasalFreq", "Onde está o som fanhoso (comum no violão plugado)."_u },
        { "compRatio", "Força da compressão (2:1 a 4:1 costuma bastar para violão)."_u },
        { "compAutoRelease", "Solta mais devagar em notas longas e rápido em ataques curtos."_u },
        { "compScHpf", "Tira os graves do que o compressor ouve: bordões e batidas no corpo não afundam o som. No mínimo (20 Hz) fica desligado."_u },
        { "compStyle", "Limpo = transparente, Óptico = suave, Vintage = com cor. Limitador segura o som num teto (a Proteção, na Saída, é outra coisa)."_u },
        { "dsFreq", "Onde está o chiado das cordas (normalmente 2,5–5 kHz no aço)."_u },
        { "dsThresh", "Sensibilidade: a partir de quanto chiado ele age."_u },
        { "dsRange", "Quanto no máximo ele abaixa o chiado."_u },
        { "dsListen", "Toca só o chiado das cordas que ele está pegando."_u },
        { "dsMode", "Só agudos = abaixa só a faixa do chiado. Banda inteira = abaixa o som todo por um instante (mais natural em instrumento solo)."_u },
        { "warmthGain", "Corpo / grave gostoso do violão."_u },
        { "presGain", "Deixa o ataque das cordas à frente e definido."_u },
        { "airGain", "Brilho e cintilância das cordas."_u },
        { "gritDrive", "Intensidade da saturação."_u },
        { "gritBlend", "Quanto da saturação entra."_u },
        { "gritFreq", "Faixa onde a saturação age."_u },
        { "gritDynamic", "Mais saturação quando você toca forte."_u },
        { "punchOn", "Liga a compressão paralela (som mais firme e cheio)."_u },
        { "dblOn", "Liga a dobra (som mais largo, como gravado 2 vezes)."_u },
        { "dlyDuck", "Abaixa o eco enquanto você toca."_u },
        { "rvbPredelay", "Intervalo antes do reverb entrar (ataque das notas mais claro)."_u },
        { "rvbDuck", "Abaixa o reverb enquanto você toca."_u },
        { "mix", "0% = som original, 100% = processado."_u },
        { "riderOn", "Liga o nivelador: sobe as notas fracas e desce as fortes antes do compressor."_u },
        { "riderSpeed", "Rapidez: valores baixos seguem cada nota, altos seguem trechos inteiros."_u },
        { "riderMusic", "Acompanha a música: quando a base cresce (um refrão mais cheio), o instrumento sobe junto. Precisa mandar a música para a entrada lateral (sidechain) do Milion na DAW. O GarageBand não tem essa opção."_u },
        { "macroPresence", "Som mais à frente (para a direita) ou mais recuado (para a esquerda)."_u },
        { "macroRasp", "Mais pegada: liga e aumenta a saturação."_u },
        { "macroControl", "Som mais constante: comprime mais forte, ligando o compressor se precisar."_u },
    };
    auto it = m.find (pid);
    return it != m.end() ? it->second : juce::String();
}
} // namespace detail

// Explicação do bloco (botão ⓘ). No modo Violão/Guitarra o texto fala do instrumento.
inline juce::String module (const juce::String& title, bool guitar)
{
    if (guitar)
        if (auto g = detail::guitarModule (title); g.isNotEmpty()) return g;
    static const std::map<juce::String, juce::String> m {
        { "Entrada e microfone"_u,
          "Prepara o som antes de tudo.\n\n"
          "• Ganho: volume que entra no plugin.\n"
          "• Ganho auto: ajusta sozinho o volume médio para o Alvo. Assim os presets soam iguais com gravação alta ou baixa. Com ele ligado o Ganho fica apagado (o Ganho auto já acerta o volume). Não confundir com o Nivelador, que corrige sílaba por sílaba.\n"
          "• Microfone: escolha o seu (BM-800, lapela, celular) para corrigir os defeitos típicos dele. Correção mic = quanto dessa correção usar.\n"
          "• Cordas / Captação / Correção violão: só no modo Violão. Compensam aço ou nylon e violão microfonado ou plugado (no cabo)."_u },
        { "Entrada e captação"_u,
          "Prepara o som do violão antes de tudo.\n\n"
          "• Ganho: volume que entra no plugin.\n"
          "• Ganho auto: ajusta sozinho o volume médio para o Alvo (com ele ligado o Ganho fica apagado).\n"
          "• Microfone: se o violão foi gravado com microfone, escolha o seu para corrigir os defeitos dele.\n"
          "• Cordas: aço ou nylon. Captação: microfonado ou plugado (no cabo, captador piezo).\n"
          "• Correção violão: quanto da correção do tipo de violão usar. Ela tira o 'boom' do corpo e, no plugado, o som fanhoso do piezo."_u },
        { "Ruído de cordas"_u,
          "No violão, este bloco abaixa o chiado agudo dos dedos deslizando nas cordas (o 'squeak' das trocas de acorde) e o excesso de brilho da palheta.\n\n"
          "• Frequência: onde está o chiado (normalmente 2,5–5 kHz no aço).\n"
          "• Limiar: sensibilidade.\n"
          "• Redução máx.: quanto no máximo ele abaixa.\n"
          "• Ouvir 's': toca só o que ele está pegando, para você achar a frequência certa."_u },
        { "Saturação"_u,
          "Satura (esquenta) só uma faixa do som, dando mais 'pegada' e harmônicos ao violão sem distorcer tudo. Para distorção de guitarra, use o bloco Amp.\n\n"
          "• Intensidade: quanto satura.\n"
          "• Mistura: quanto do efeito entra.\n"
          "• Frequência / Q: onde ele age (Q alto = faixa estreita).\n"
          "• Caráter: mais redondo ou mais áspero.\n"
          "• Dinâmica: mais saturação quando você toca forte."_u },
        { "Limpeza"_u,
          "Tira sons que não são a voz.\n\n"
          "• Corta graves: remove ronco, vento e batidas no pedestal, que ficam abaixo da voz e só embolam. 24 dB/oit corta mais firme que 12.\n"
          "• Anti-pop: o 'p' e o 'b' sopram o microfone e geram um estouro grave. Ele percebe e abaixa só esse estouro.\n"
          "• Anti-zumbido: tira o 'hummm' da rede elétrica (60 Hz no Brasil).\n\n"
          "• Aprender: vá até um trecho que tem o problema, dê play e escolha o que aprender: tudo de uma vez, ou só o pop, só o zumbido, "
          "só os graves ou só o ruído de fundo. Ele ouve até 10 s (Parar aprende antes) e acerta só os controles daquele problema. "
          "Assim dá para aprender o pop num trecho com pop e o zumbido em outro. \"Desfazer ajuste\" volta."_u },
        { "Ruído e gate"_u,
          "• Redutor de ruído: aprende o chiado de fundo (ventilador, ar-condicionado, chiado do microfone) nos momentos em que você não canta, e tira só isso.\n"
          "   Ruído = quanto tirar (exagerar deixa a voz 'metálica'). Sensibilidade = quão agressivo. Chiado = foca nos agudos, no 'ssshhh' de fundo.\n\n"
          "• Gate: abaixa o som quando você não está cantando, para o ruído não aparecer nas pausas.\n"
          "   Gate adaptativo = descobre sozinho o nível do ruído. Gate limiar = abaixo de que volume fecha. Gate atenuação = quanto abaixa."_u },
        { "EQ corretivo"_u,
          "EQ (equalizador) sobe ou desce faixas de frequência, do grave ao agudo. Aqui ele TIRA problemas:\n\n"
          "• Abafado (~200–400 Hz): som de 'caixa', embolado. Sua voz tem bastante energia aqui.\n"
          "• Nasal (~800–1500 Hz): som de 'nariz', fanhoso.\n\n"
          "Hz = onde mexe. dB = quanto (negativo corta). Q = largura: Q alto é um corte estreito e cirúrgico, Q baixo é largo e suave."_u },
        { "EQ visual"_u,
          "Liga ou desliga as 6 bandas livres do EQ (aba Estúdio).\n\n"
          "• Arraste os pontos no gráfico: para os lados muda a frequência, para cima e para baixo o ganho (Shift = só frequência).\n"
          "• Roda do mouse = Q (largura). Duplo clique = zera o ganho. Botão direito = tipo e liga/desliga.\n"
          "• Os pontos quadrados são os EQs dos blocos da aba Mix (corta graves, Abafado, Nasal, Calor, Presença, Brilho).\n"
          "• Analisador: mostra o espectro antes e depois do EQ visual, ao vivo."_u },
        { "Compressor"_u,
          "Diminui a diferença entre as partes fortes e fracas. A voz fica mais constante, presente e 'na cara'.\n\n"
          "• Limiar: a partir de que volume ele começa a agir.\n"
          "• Razão: quão forte. 4:1 = a cada 4 dB acima do limiar, só 1 dB passa.\n"
          "• Ataque: quão rápido segura. Rápido demais tira a vida das sílabas.\n"
          "• Relaxamento: quão rápido solta. Relaxamento auto = solta devagar depois de reduções longas e rápido depois de picos.\n"
          "• Joelho: transição mais suave no começo da compressão.\n"
          "• Ganho auto: devolve sozinho o volume que a compressão tirou. Ganho: soma por cima disso.\n"
          "• Estilos:\n"
          "   Limpo: transparente, não muda a cor.\n"
          "   Óptico: suave e musical, ótimo para voz.\n"
          "   Vintage: válvula, mais cor e calor.\n"
          "   FET (rápido): agressivo e com pegada, deixa a voz 'na cara' (estilo 1176).\n"
          "   Bus / Glue: compressão leve que 'cola' e encorpa sem aparecer.\n"
          "   Limitador de voz: segura a voz num teto, antes dos efeitos. Não é a Proteção (que fica no fim e protege a saída).\n"
          "• GR (no topo): quanto ele está abaixando agora."_u },
        { "Nivelador e respiração"_u,
          "Dois ajudantes que trabalham antes do compressor, como um engenheiro com a mão no fader.\n\n"
          "• Nivelador (vocal rider): sobe as sílabas e palavras que saíram fracas e desce as que saíram fortes, em volta do nível médio do seu canto. "
          "O compressor passa a trabalhar menos e a voz fica constante sem perder a naturalidade. Ele não mexe nas pausas nem nas respirações.\n"
          "   Intensidade = quanto da diferença ele corrige. Alcance = o máximo que ele sobe ou desce. "
          "Velocidade = quão rápido reage (rápido segue cada sílaba; lento segue frases inteiras).\n\n"
          "• Abaixar respiração (de-breath): percebe as respirações entre as frases (som de sopro, bem mais baixo que o canto) e abaixa só elas.\n"
          "   Sensibilidade = quão fácil ele considera um som como respiração. Respiração dB = volume da respiração: negativo abaixa, positivo realça (bom em baladas intimistas).\n"
          "   Ouvir respiração = toca só o que ele está pegando, para você acertar a sensibilidade.\n"
          "• RESP (no topo): quanto ele está abaixando agora."_u },
        { "Nivelador",
          "No violão, o nivelador (rider) sobe as partes tocadas mais fraco e desce as mais fortes, em volta do nível médio, antes do compressor. "
          "Bom para dedilhados irregulares e para o violão não sumir no arranjo.\n\n"
          "• Intensidade: quanto da diferença ele corrige.\n"
          "• Alcance: o máximo que ele sobe ou desce.\n"
          "• Velocidade: rápido segue cada nota; lento segue trechos inteiros."_u },
        { "De-esser"_u,
          "Sibilância é o chiado exagerado do 'S', 'X', 'Z' e 'CH', aquele som que 'fura' o ouvido. Aumenta quando a voz é comprimida ou ganha brilho.\n\n"
          "O de-esser abaixa só esses momentos, sem deixar a voz abafada.\n"
          "• Frequência: onde está o seu 'S' (normalmente 5–8 kHz).\n"
          "• Limiar: sensibilidade.\n"
          "• Redução máx.: quanto no máximo ele abaixa.\n"
          "• Ouvir 's': toca só o que ele está pegando, para você achar a frequência certa."_u },
        { "Timbre"_u,
          "EQ de 'cor', para deixar a voz bonita:\n\n"
          "• Calor (~150–250 Hz): corpo, grave gostoso.\n"
          "• Presença (~2–5 kHz): deixa a voz à frente e fácil de entender. Ótimo para realçar a voz rouca.\n"
          "• Brilho (~10 kHz ou mais): ar e sopro nos agudos.\n\n"
          "Os botões de Hz escolhem a região. Presença Q é a largura da presença."_u },
        { "Rouquidão"_u,
          "Satura (esquenta, distorce de leve) só a faixa onde mora a rouquidão. Isso realça o 'rasgado' da sua voz sem distorcer o resto.\n\n"
          "• Intensidade: quanto satura.\n"
          "• Mistura: quanto do efeito entra.\n"
          "• Frequência / Q: onde ele age (Q alto = faixa estreita).\n"
          "• Caráter: mais redondo ou mais áspero.\n"
          "• Dinâmica: mais rouquidão quando você canta forte, como numa voz real."_u },
        { "Amp"_u,
          "Simula um amplificador de guitarra e a caixa do alto-falante, para o violão ganhar som de guitarra elétrica.\n\n"
          "• Tipo: Limpo (sem distorção), Crunch (leve rasgado, blues), Overdrive (rock clássico), Distorção (rock pesado), Fuzz (anos 70, bem sujo).\n"
          "• Drive: quanto o amp satura.\n"
          "• Agudos: mais escuro ou mais brilhante.\n"
          "• Médios: realça ou tira o 'miolo' do som (médios altos = guitarra mais à frente).\n"
          "• Volume: o nível já é ajustado sozinho; aqui você acerta por cima.\n"
          "• Mistura: 100% = só o amp; menos = mistura com o violão limpo.\n"
          "• Gabinete: a caixa do alto-falante. Combo 1x12 (mais aberto), Stack 4x12 (grande, pesado). É o que transforma distorção em som de guitarra.\n\n"
          "Dica: em distorção, ligue o Gate (bloco Ruído) para cortar o chiado nas pausas."_u },
        { "Modulação"_u,
          "Efeitos que fazem o som 'ondular':\n"
          "• Chorus: cópias que oscilam de afinação, brilho largo e ondulante (guitarra limpa, anos 80, indie).\n"
          "• Flanger: som de 'avião passando', jato metálico que sobe e desce.\n"
          "• Phaser: 'redemoinho' suave, clássico em guitarra funk e psicodélica.\n"
          "• Vibrato: a afinação inteira balança, como alavanca de guitarra ou fita velha.\n\n"
          "• Velocidade: quão rápido ondula.\n"
          "• Profundidade: quão forte é a ondulação.\n"
          "• Mistura: quanto do efeito entra.\n"
          "• Estéreo: quanto o efeito se espalha para esquerda e direita."_u },
        { "Punch"_u,
          "Compressão paralela: uma cópia da voz é comprimida com força e misturada por baixo da original. A voz fica mais firme e cheia sem perder a naturalidade.\n\n"
          "• Punch: quanto da cópia entra.\n"
          "• Pressão: quanto a cópia é 'esmagada'."_u },
        { "Dobra"_u,
          "Doubler: imita você ter gravado a mesma voz duas vezes. Cria cópias levemente atrasadas e desafinadas, abertas para os lados, e a voz fica mais larga. Bom em refrões.\n\n"
          "• Dobra: volume das cópias.\n"
          "• Estéreo: quanto vão para os lados.\n"
          "• Desafinar e Atraso (no gráfico do bloco): diferença de afinação e distância entre as cópias."_u },
        { "Punch e dobra"_u,
          "• Punch (compressão paralela): uma cópia da voz é comprimida com força e misturada por baixo da original. A voz fica mais firme e cheia sem perder a naturalidade.\n"
          "   Pressão = quanto a cópia é 'esmagada'. Punch = quanto dela entra.\n\n"
          "• Dobra (doubler): imita você ter gravado a mesma voz duas vezes. Cria cópias levemente atrasadas e desafinadas, abertas para os lados, e a voz fica mais larga. Bom em refrões.\n"
          "   Dobra = volume das cópias. Estéreo = quanto vão para os lados. Desafinar = diferença de afinação. Atraso = distância entre elas."_u },
        { "Delay"_u,
          "Eco: repetições da sua voz.\n\n"
          "• Tipo: Digital (limpo e fiel), Fita (oscila e satura, as repetições vão 'envelhecendo'), Analógico (repetições escuras e quentes), Reverso (cada repetição toca de trás para frente; lindo em finais de frase).\n"
          "• Sincronizar: casa as repetições com o andamento da música (1/4 = uma por tempo, 1/8 = duas por tempo).\n"
          "• Repetições: quantas vezes ecoa.\n"
          "• Mistura: volume do eco.\n"
          "• Ducking: abaixa o eco enquanto você canta e solta nas pausas, para não embolar.\n"
          "• Ping-pong: alterna as repetições entre esquerda e direita.\n"
          "• Corta graves / agudos: deixa o eco mais fino e discreto."_u },
        { "Reverb"_u,
          "Simula o som de um ambiente: sala, salão, placa metálica.\n\n"
          "• Tipo: Plate (brilhante, clássico em voz), Sala, Hall (grande), Câmara (vintage), Ambiente (bem curto), "
          "Catedral (enorme), Mola (o 'boing' dos amps antigos), Shimmer (cauda brilhante com oitava acima, etérea) "
          "e Gated (anos 80: o reverb é cortado de repente quando o som para).\n"
          "• Mistura: quanto ambiente.\n"
          "• Decaimento: quanto tempo o som demora para sumir.\n"
          "• Pré-atraso: um intervalo antes do reverb entrar, que mantém a voz clara.\n"
          "• Tamanho: tamanho do espaço.\n"
          "• Corta agudos / graves: reverb mais escuro e limpo.\n"
          "• Modulação: movimento suave na cauda.\n"
          "• Ducking: abaixa o reverb enquanto você canta."_u },
        { "Saída"_u,
          "• Saída: volume final do plugin.\n"
          "• Processado: mistura a voz original (0%) com a processada (100%).\n"
          "• Estéreo: abre (mais de 100%) ou fecha (menos de 100%) a imagem entre esquerda e direita.\n"
          "• Proteção / Teto: impedem que o som passe do máximo e distorça (estouro). A proteção é o último passo do plugin, "
          "depois de reverb, delay, dobra, estéreo, Saída e Processado, e mede também os picos entre as amostras (true peak). "
          "Ela fica ligada por padrão; o botão Proteção na barra de baixo mostra o estado em todas as abas "
          "(verde = protegido, laranja = segurando um pico, vermelho = estourou com a proteção desligada)."_u },
        { "Referência"_u,
          "Iguala a sonoridade da sua faixa à de um áudio de referência (uma voz ou violão com o som que você quer).\n\n"
          "1. Carregue o áudio de referência.\n"
          "2. Clique em 'Igualar minha faixa' e dê play num trecho com som; o Milion ouve 20 s.\n"
          "3. Ele cria um EQ de 27 faixas que leva o seu timbre para o da referência e ajusta compressão, ambiente, largura e 'S'.\n\n"
          "• Intensidade: quanto do EQ de referência aplicar.\n"
          "• O botão Desfazer (no topo) volta tudo o que a referência mudou.\n\n"
          "Ele aproxima o brilho, o corpo, a compressão e o espaço. O timbre e o jeito de cantar continuam sendo os seus."_u },
        { "Afinação"_u,
          "Corrige notas fora do tom.\n\n"
          "• Automático: puxa cada nota para a nota mais próxima da escala escolhida, em tempo real.\n"
          "• Manual: parte da automática; você grava a melodia e muda só as notas que quiser no quadro à direita.\n"
          "• Tom e Escala: o tom da música, por exemplo Mi + Menor natural = Mi menor. Se não souber, o botão Analisar tenta descobrir."_u },
        { "Correção automática"_u,
          "• Velocidade: quão rápido ele puxa para a nota certa. 0 ms dá o efeito 'robótico' do trap; 30–60 ms soa natural.\n"
          "• Humanizar: deixa as notas longas mais livres, para não soarem 'retas' demais.\n"
          "• Tolerância: notas que já estão quase certas (dentro desses cents) não são mexidas. 100 cents = 1 semitom.\n"
          "• Vibrato: preserva a sua oscilação natural nas notas longas."_u },
        { "Ajustes"_u,
          "• Intensidade: quanto da correção aplicar (100% = toda).\n"
          "• Transpor: sobe ou desce a voz em semitons (12 = uma oitava).\n"
          "• Formante: muda o 'tamanho' do timbre, voz mais fina ou mais grossa, sem mudar a nota."_u },
        { "Edição manual"_u,
          "Parte da afinação automática: o que você não mexer continua tocando igual ao Automático.\n\n"
          "1. Clique em Gravar melodia e dê play na DAW no trecho cantado.\n"
          "2. Clique de novo para parar: as notas aparecem no quadro.\n"
          "3. Arraste uma nota para cima ou para baixo para mudar a altura (Option = ajuste fino).\n\n"
          "• Forçar nota: onde o detector deixou uma lacuna, dê duplo clique no vazio, na altura desejada. A nota nova (mais clara) "
          "ocupa o trecho cantado ali e é afinada como as outras; Delete apaga.\n"
          "• Arraste a borda de uma nota para mudar onde ela começa ou termina.\n"
          "• Encaixar na escala: coloca todas as notas na nota da escala mais próxima.\n"
          "• Voltar ao automático: desfaz as mudanças e as notas voltam a tocar como no Automático (duplo clique faz isso numa nota só).\n"
          "• Desfazer / Refazer: volta ou refaz uma edição por vez (Cmd+Z e Cmd+Shift+Z).\n"
          "• Corrigir centro: aproxima o centro das notas (selecionadas ou todas) da nota da escala, na porcentagem escolhida; 100% = no centro.\n"
          "• Correção das notas: 0% só move a nota inteira e mantém deslizes e vibrato; 100% deixa a nota reta, cravada no alvo."_u },
        { "Harmonias"_u,
          "Cria até 3 vozes extras a partir da sua voz, como um coro cantando junto.\n\n"
          "• Escala (automático): cada voz segue a sua melodia num intervalo da escala (3ª, 5ª, oitava...). "
          "Usa o Tom e a Escala daqui, que são os mesmos da Afinação (aba Estúdio). Acerte o tom (ou use Analisar) para as vozes não desafinarem.\n"
          "• MIDI (teclado): as notas que você segura no teclado viram as vozes, da mais grave para a mais aguda. "
          "Funciona em DAWs que mandam MIDI para efeitos (VST3, app independente). No GarageBand use o modo Escala.\n\n"
          "As vozes entram antes do EQ, compressor e reverb, então soam na mesma sala que a voz principal. "
          "Funciona melhor com voz solo (uma nota por vez)."_u },
        { "2ª voz"_u, "Primeira voz extra. Escolha o intervalo e ajuste volume, posição, timbre e quanto ela soa 'humana'."_u },
        { "3ª voz"_u, "Segunda voz extra. Escolha o intervalo e ajuste volume, posição, timbre e quanto ela soa 'humana'."_u },
        { "4ª voz"_u, "Terceira voz extra. Escolha o intervalo e ajuste volume, posição, timbre e quanto ela soa 'humana'."_u },
    };
    auto it = m.find (title);
    return it != m.end() ? it->second : juce::String();
}

// Dica do mouse de um controle. No modo Violão/Guitarra o texto fala do instrumento.
inline juce::String param (const juce::String& pid, bool guitar)
{
    if (guitar)
        if (auto g = detail::guitarParam (pid); g.isNotEmpty()) return g;
    static const std::map<juce::String, juce::String> m {
        { "inGain", "Volume que entra no plugin."_u },
        { "autoLevel", "Ganho auto: ajusta sozinho o volume médio da voz para o Alvo (com ele ligado o Ganho fica apagado)."_u },
        { "autoLevelTarget", "Volume médio desejado para o nível automático."_u },
        { "micProfile", "Seu microfone: corrige os defeitos típicos dele. Em \"Novo microfone...\" você cria o seu e desenha a curva no gráfico."_u },
        { "micAmount", "Quanto da correção do microfone usar."_u },
        { "gtrString", "Violão de cordas de aço ou de nylon (modo Violão)."_u },
        { "gtrPickup", "Violão gravado com microfone ou plugado no cabo (modo Violão)."_u },
        { "gtrAmount", "Quanto da correção do violão usar."_u },
        { "hpfFreq", "Abaixo desta frequência tudo é cortado (ronco, vento, batidas)."_u },
        { "hpfSlope", "Quão firme é o corte de graves."_u },
        { "popOn", "Abaixa o estouro grave do 'p' e do 'b'."_u },
        { "popAmount", "Sensibilidade do anti-pop."_u },
        { "popFreq", "Até que frequência o anti-pop atua."_u },
        { "humOn", "Remove o zumbido da rede elétrica."_u },
        { "humFreq", "Frequência da rede: 60 Hz no Brasil."_u },
        { "dnReduction", "Quanto de ruído tirar. Exagerar deixa a voz metálica."_u },
        { "dnSensitivity", "Quão agressiva é a redução de ruído."_u },
        { "dnHiss", "Foca a limpeza no chiado agudo."_u },
        { "gateOn", "Abaixa o som nas pausas, quando você não canta."_u },
        { "gateAuto", "O gate descobre sozinho o nível do ruído."_u },
        { "gateThresh", "Abaixo deste volume o gate fecha."_u },
        { "gateRange", "Quanto o gate abaixa quando fecha."_u },
        { "mudFreq", "Onde está o som abafado/embolado."_u },
        { "mudGain", "Quanto cortar do abafado (negativo = corta)."_u },
        { "mudQ", "Largura do corte do abafado (alto = estreito)."_u },
        { "nasalFreq", "Onde está o som nasal/fanhoso."_u },
        { "nasalGain", "Quanto cortar do nasal (negativo = corta)."_u },
        { "nasalQ", "Largura do corte do nasal."_u },
        { "compStyle", "Limpo = transparente, Óptico = suave, Vintage = com cor. Limitador de voz segura a voz num teto (a Proteção, na Saída, é outra coisa)."_u },
        { "compThresh", "Volume a partir do qual o compressor age."_u },
        { "compRatio", "Força da compressão (4:1 = forte o bastante para voz)."_u },
        { "compAttack", "Quão rápido ele segura os picos."_u },
        { "compRelease", "Quão rápido ele solta depois."_u },
        { "compAutoRelease", "Solta mais devagar em notas longas e rápido em sílabas curtas."_u },
        { "compKnee", "Transição suave no começo da compressão."_u },
        { "compMakeup", "Volume extra depois de comprimir."_u },
        { "compAutoMakeup", "Devolve sozinho o volume que a compressão tirou."_u },
        { "compScHpf", "Tira os graves do que o compressor ouve: notas graves e 'p' não afundam a voz. No mínimo (20 Hz) fica desligado."_u },
        { "dsFreq", "Onde está o seu 'S' (normalmente 5–8 kHz)."_u },
        { "dsThresh", "Sensibilidade do de-esser."_u },
        { "dsRange", "Quanto no máximo ele abaixa o 'S'."_u },
        { "dsListen", "Toca só o 'S' que ele está pegando."_u },
        { "dsMode", "Só agudos = abaixa só a faixa do 'S'. Banda inteira = abaixa a voz toda por um instante, como os de-essers de voz solo (soa mais natural)."_u },
        { "warmthGain", "Corpo / grave gostoso da voz."_u },
        { "warmthFreq", "Região do calor."_u },
        { "presGain", "Deixa a voz à frente e inteligível."_u },
        { "presFreq", "Região da presença (2–5 kHz)."_u },
        { "presQ", "Largura da presença."_u },
        { "airGain", "Brilho e sopro nos agudos."_u },
        { "airFreq", "A partir de onde entra o ar."_u },
        { "gritDrive", "Intensidade da rouquidão realçada."_u },
        { "gritBlend", "Quanto do efeito de rouquidão entra."_u },
        { "gritFreq", "Faixa onde a rouquidão é realçada."_u },
        { "gritWidth", "Largura dessa faixa."_u },
        { "gritCharacter", "Mais redondo ou mais áspero."_u },
        { "gritDynamic", "Mais rouquidão quando você canta forte."_u },
        { "ampType", "Tipo de amplificador: do limpo ao fuzz."_u },
        { "ampDrive", "Quanto o amp satura."_u },
        { "ampTone", "Som mais escuro ou mais brilhante."_u },
        { "ampMid", "Realça ou tira os médios do amp."_u },
        { "ampLevel", "Volume do amp (o nível já é automático)."_u },
        { "ampMix", "Mistura do amp com o som limpo."_u },
        { "ampCab", "Caixa do alto-falante simulada. \"Arquivo (IR)\" usa um gabinete gravado (IR .wav/.aiff) escolhido no botão IR do bloco Amp."_u },
        { "chMode", "Chorus, Flanger, Phaser ou Vibrato."_u },
        { "dlyMode", "Digital, Fita, Analógico ou Reverso."_u },
        { "chRate", "Velocidade da ondulação."_u },
        { "chDepth", "Intensidade da ondulação."_u },
        { "chMix", "Quanto do chorus entra."_u },
        { "chWidth", "Quanto o chorus se abre no estéreo."_u },
        { "punchOn", "Liga a compressão paralela (voz mais firme)."_u },
        { "punchAmount", "Quanto da cópia comprimida entra (o volume total se mantém)."_u },
        { "punchDrive", "Quanto a cópia é comprimida."_u },
        { "dblOn", "Liga a dobra (voz mais larga, como gravada 2 vezes)."_u },
        { "dblAmount", "Volume das cópias da dobra."_u },
        { "dblWidth", "Quanto as cópias vão para os lados."_u },
        { "dblDetune", "Diferença de afinação das cópias."_u },
        { "dblDelay", "Atraso das cópias."_u },
        { "dlySync", "Casa o eco com o andamento da música."_u },
        { "dlyDiv", "Ritmo do eco (1/4 = um por tempo)."_u },
        { "dlyTime", "Tempo do eco quando não está sincronizado."_u },
        { "dlyFeedback", "Quantas vezes o eco se repete."_u },
        { "dlyMix", "Volume do eco."_u },
        { "dlyDuck", "Abaixa o eco enquanto você canta."_u },
        { "dlyPingPong", "Eco alternando entre esquerda e direita."_u },
        { "dlyHP", "Tira grave do eco."_u },
        { "dlyLP", "Tira agudo do eco (mais discreto)."_u },
        { "rvbType", "Tipo de ambiente."_u },
        { "rvbMix", "Quanto ambiente."_u },
        { "rvbDecay", "Quanto tempo o reverb demora para sumir."_u },
        { "rvbPredelay", "Intervalo antes do reverb entrar (voz mais clara)."_u },
        { "rvbSize", "Tamanho do espaço."_u },
        { "rvbDamp", "A partir de onde os agudos do reverb somem mais rápido (mais baixo = mais escuro)."_u },
        { "rvbBassMult", "Quanto os graves do reverb duram em relação ao Decaimento (1× = igual, mais = cauda mais encorpada)."_u },
        { "rvbHighMult", "Quanto os agudos do reverb duram em relação ao Decaimento (menos = cauda mais escura e natural)."_u },
        { "rvbLowCut", "Tira grave do reverb (mais limpo)."_u },
        { "rvbMod", "Movimento suave na cauda do reverb."_u },
        { "rvbDuck", "Abaixa o reverb enquanto você canta."_u },
        { "outGain", "Volume final (vale para o som todo, inclusive a parte seca do Processado)."_u },
        { "mix", "0% = só a voz limpa, nivelada e afinada (sem compressor, EQ de tom e efeitos). 100% = tudo."_u },
        { "width", "Abre ou fecha o estéreo (100% = normal)."_u },
        { "limOn", "Proteção contra estouro: nenhum pico passa do Teto, nem entre as amostras. Deixe ligada."_u },
        { "limCeiling", "Volume máximo permitido na saída."_u },
        { "riderOn", "Liga o vocal rider: sobe as sílabas fracas e desce as fortes antes do compressor."_u },
        { "riderAmount", "Quanto da diferença de volume ele corrige (100% = tudo)."_u },
        { "riderRange", "O máximo que ele pode subir ou descer, em dB."_u },
        { "riderSpeed", "Rapidez: valores baixos seguem cada sílaba, altos seguem frases inteiras."_u },
        { "riderMusic", "Acompanha a música: quando a base cresce (um refrão mais cheio), a voz sobe junto. Precisa mandar a música para a entrada lateral (sidechain) do Milion na DAW. O GarageBand não tem essa opção."_u },
        { "breathOn", "Liga o de-breath: abaixa (ou realça) as respirações entre as frases."_u },
        { "breathSens", "Quão fácil um som é considerado respiração. Alto demais pode pegar sílabas sopradas."_u },
        { "breathGain", "Volume das respirações: negativo abaixa, positivo realça."_u },
        { "breathListen", "Toca só as respirações que ele está pegando."_u },
        { "pitchMode", "Automático = em tempo real. Manual = parte do automático e você muda nota por nota."_u },
        { "pitchKey", "Tom da música (a nota principal)."_u },
        { "pitchScale", "Escala da música (maior, menor...)."_u },
        { "pitchSpeed", "Rapidez da correção. 0 = robótico, 30–60 ms = natural."_u },
        { "pitchHumanize", "Deixa as notas longas mais livres."_u },
        { "pitchTolerance", "Notas quase certas (dentro destes cents) não são mexidas."_u },
        { "pitchVibrato", "Preserva o seu vibrato natural."_u },
        { "pitchAmount", "Quanto da correção aplicar."_u },
        { "pitchTranspose", "Sobe ou desce a voz em semitons."_u },
        { "pitchFormant", "Timbre mais fino ou mais grosso, sem mudar a nota."_u },
        { "harmOn", "Liga as vozes extras (harmonias)."_u },
        { "harmMode", "Escala = as vozes seguem a escala sozinhas. MIDI = as notas do teclado definem as vozes."_u },
        { "hv1On", "Liga ou desliga esta voz."_u },
        { "hv1Interval", "Distância desta voz até a sua, contada na escala (no modo MIDI vale a nota do teclado)."_u },
        { "hv1Level", "Volume desta voz."_u },
        { "hv1Pan", "Posição no estéreo: E = esquerda, C = centro, D = direita."_u },
        { "hv1Formant", "Timbre da voz: mais fina (+) ou mais grossa (-), para soar como outra pessoa."_u },
        { "hv1Humanize", "Leve atraso e desafinação próprios, como alguém cantando junto de verdade."_u },
        { "hv2On", "Liga ou desliga esta voz."_u },
        { "hv2Interval", "Distância desta voz até a sua, contada na escala (no modo MIDI vale a nota do teclado)."_u },
        { "hv2Level", "Volume desta voz."_u },
        { "hv2Pan", "Posição no estéreo: E = esquerda, C = centro, D = direita."_u },
        { "hv2Formant", "Timbre da voz: mais fina (+) ou mais grossa (-), para soar como outra pessoa."_u },
        { "hv2Humanize", "Leve atraso e desafinação próprios, como alguém cantando junto de verdade."_u },
        { "hv3On", "Liga ou desliga esta voz."_u },
        { "hv3Interval", "Distância desta voz até a sua, contada na escala (no modo MIDI vale a nota do teclado)."_u },
        { "hv3Level", "Volume desta voz."_u },
        { "hv3Pan", "Posição no estéreo: E = esquerda, C = centro, D = direita."_u },
        { "hv3Formant", "Timbre da voz: mais fina (+) ou mais grossa (-), para soar como outra pessoa."_u },
        { "hv3Humanize", "Leve atraso e desafinação próprios, como alguém cantando junto de verdade."_u },
        { "macroPresence", "Voz mais à frente (para a direita) ou mais recuada (para a esquerda)."_u },
        { "macroRasp", "Realça a rouquidão: liga e aumenta a textura."_u },
        { "macroSpace", "Mais ambiente: aumenta o reverb (e o delay, se estiver ligado)."_u },
        { "macroBright", "Mais ar e brilho (direita) ou som mais escuro (esquerda). O de-esser acompanha."_u },
        { "macroControl", "Voz mais constante: comprime mais forte, ligando o compressor se precisar."_u },
    };
    auto it = m.find (pid);
    if (it != m.end()) return it->second;
    // Bandas do EQ visual (veq1Dyn ... veq6Thr): mesma explicação em todas.
    if (pid.startsWith ("veq") && pid.endsWith ("Dyn"))
        return guitar ? "Banda dinâmica: o ganho só entra quando esta faixa passa do Limiar (ex.: cortar um ressoo que só aparece nas notas fortes)."_u
                      : "Banda dinâmica: o ganho só entra quando esta faixa passa do Limiar (ex.: cortar um 'grito' em 3 kHz que só aparece nas notas fortes)."_u;
    if (pid.startsWith ("veq") && pid.endsWith ("Thr"))
        return "A partir de que nível desta faixa a banda dinâmica começa a agir. 10 dB acima dele ela aplica o ganho todo."_u;
    return {};
}
} // namespace milion::help
