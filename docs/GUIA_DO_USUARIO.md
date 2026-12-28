# Guia do usuário

Este guia explica, em linguagem simples, como usar o Milion na voz e no violão. Dentro do plugin, cada bloco tem um botão **ⓘ** com a mesma explicação, e cada controle mostra uma dica ao passar o mouse.

> **Windows e Linux:** onde este guia diz **Cmd**, use **Ctrl**; onde diz **Option**, use **Alt**. O formato Audio Unit (GarageBand, Logic) só existe no Mac; nos outros sistemas use o VST3 ou o app independente.

- [O topo da janela](#o-topo-da-janela)
- [Baixa latência (para gravar)](#baixa-latência-para-gravar)
- [Fluxo recomendado](#fluxo-recomendado)
- [Aba Simples (modo "um botão")](#aba-simples-modo-um-botão)
- [Os blocos da aba Mix](#os-blocos-da-aba-mix)
  - [Edição manual (gráficos)](#edição-manual-gráficos)
- [Aba Estúdio (telas dedicadas)](#aba-estúdio-telas-dedicadas)
  - [Estúdio: EQ](#estúdio-eq)
  - [Estúdio: Afinação](#estúdio-afinação)
- [Aba Harmonias](#aba-harmonias)
- [Aba Referência](#aba-referência)
- [Presets](#presets)
- [Dicas por microfone](#dicas-por-microfone)
- [Perguntas frequentes](#perguntas-frequentes)

## O topo da janela

O cabeçalho tem três grupos: à esquerda o modo e o preset, no centro as abas, à direita o Analisar e os medidores.

| Controle | O que faz |
|---|---|
| **Voz / Violão/Guitarra** | Muda o modo. Cada modo **guarda os próprios ajustes** (trocar e voltar não perde nada) e a tela se adapta: no Violão/Guitarra a Afinação (no Estúdio) e a aba Harmonias somem, aparece o bloco **Amp**, o De-esser vira **Ruído de cordas**, a Rouquidão vira **Saturação** e aparecem Cordas e Captação. As explicações do **ⓘ** e as dicas do mouse passam a falar do instrumento em vez da voz. Também muda a lista de presets e o que o Analisar procura. |
| **Voz e violão** | Para voz e violão gravados **juntos no mesmo microfone** (um vídeo no celular, um luau, um ensaio). A afinação, as harmonias e o abaixar respiração somem, porque com o violão junto eles puxariam as notas do violão ou abaixariam o violão nas pausas da voz. O Analisar não sobe o filtro de graves acima de 70 Hz (o Mi grave do violão fica) e não liga o gate (ele cortaria a cauda das notas). Tem presets próprios: Natural, Celular, Intimista, Ao Vivo e Roda. |
| **◀ Preset ▾ ▶** | Escolhe um preset. O menu mostra só os presets do modo atual. As setas andam entre eles. Um **\*** depois do nome quer dizer que você mexeu e ainda não salvou: trocar de preset aí pergunta antes (**Salvar antes**, **Descartar e trocar** ou **Cancelar**). Trocar de preset **não** mexe no Tom e na Escala da música, no Microfone escolhido nem no Ganho e Ganho auto da Entrada (a não ser que o próprio preset escolha um microfone). |
| **Salvar** | Salva o som atual como preset seu (fica em `Milion/Presets`, dentro da pasta Música do seu usuário; no Mac, `~/Music/Milion/Presets`). |
| **Simples · Mix · Estúdio \| Harmonias \| Referência** | As abas: o modo simples (cinco botões), os blocos de efeito, as telas grandes de cada módulo (EQ, afinação, compressor, de-esser, delay e reverb), as harmonias e a referência. A aba ativa fica destacada. |
| **Analisar** | Ouve 10 s do que está tocando **na faixa onde o Milion está** e ajusta a cadeia para essa gravação. |
| **Desfazer ajuste** | Volta só os controles que o Analisar mudou. |
| **IN / OUT** | Medidores de entrada e saída. |
| **Baixa latência** (barra de baixo, à direita) | Para **gravar ouvindo o efeito**. Ver abaixo. |

![Modo Violão/Guitarra: aparece o bloco Amp](images/violao.png)

### Tamanho da janela

A janela do Milion pode ser aumentada ou diminuída: arraste o **canto de baixo à direita** (os três risquinhos). Os blocos, os gráficos e os medidores crescem junto. O tamanho mínimo é 1340 x 760.

O tamanho fica guardado **no projeto** (abrir o mesmo projeto depois volta do mesmo jeito) e também como **último tamanho usado**: um Milion novo, em outro projeto, já abre nesse tamanho. Funciona no GarageBand e no Logic (AU), nas DAWs com VST3 e no app independente.

## Baixa latência (para gravar)

Normalmente o Milion trabalha ~74 ms "à frente" do som: a afinação e a redução de ruído precisam ouvir um pouco do futuro. Para mixar não importa (a DAW compensa), mas para gravar ouvindo o plugin no fone o atraso atrapalha.

Ligue **Baixa latência** no canto direito da barra de baixo antes de gravar:

| | Latência a 44,1 kHz |
|---|---|
| Normal | ~79 ms |
| Baixa latência, com Afinação ou Harmonias ligadas | ~32 ms |
| Baixa latência, sem Afinação nem Harmonias | **0 ms** |

O que muda enquanto ela está ligada:

- A **redução de ruído** fica pausada (a barra de baixo avisa). O gate, o anti-pop e o resto continuam.
- A **afinação** usa uma janela de análise menor: segue a voz a partir de ~100 Hz (vozes muito graves, abaixo de Sol2, passam sem correção) e pode ficar um pouco menos estável em notas longas.
- O botão vale para o projeto inteiro: não muda ao trocar de preset nem entre Voz e Violão/Guitarra, e fica salvo com o projeto.

Depois de gravar, desligue para mixar com a qualidade máxima. A latência atual aparece sempre na barra de baixo.

## Proteção contra estouro

O botão **Proteção** na barra de baixo (aparece em todas as abas, inclusive no Simples) garante que o som nunca passe do máximo e distorça. Ela vem **ligada** e você não precisa mexer em nada:

| Luz | O que quer dizer |
|---|---|
| 🟢 Verde, "Proteção ligada" | Tudo certo: nenhum pico passa do Teto (-1 dB). |
| 🟠 Laranja | Está segurando um pico agora. "Proteção: muito alto" = está segurando muito; passe o mouse para ver **o que está somando volume** (Saída, compensação do compressor, Punch, Harmonias, Dobra, Reverb, Estéreo...) e abaixe um deles. |
| ⚪ Apagada, "Proteção desligada" | Sem proteção: se algo somar volume demais, o som pode estourar. |
| 🔴 Vermelha, "Estourou! Ligar proteção" | O som passou do máximo com a proteção desligada. Um clique liga a proteção e apaga o aviso. |

Ela é o último passo do plugin, depois de reverb, delay, dobra, estéreo, Saída e Processado, então nada que você aumente consegue estourar. Mede também os picos que aparecem *entre* as amostras (true peak, como pedem os serviços de streaming) e antecipa 1,5 ms para segurar o pico sem distorcer. Um pico isolado é solto rápido (sem "buraco" depois dele); num trecho alto e denso ela solta devagar, para o volume não bombear. O **Teto** fica no bloco **Saída** (padrão -1 dB). No modo Baixa latência ela segura sem antecipar (sem somar latência).

## Fluxo recomendado

1. **Escolha o modo** (Voz, Violão/Guitarra ou Voz e violão) e, em *Entrada e microfone*, o seu microfone. No violão, escolha também Aço/Nylon e Microfonado/Plugado.
2. **Escolha um preset** próximo do estilo da música.
3. **Dê play num trecho com som e clique em Analisar.** Ele ajusta o corte de graves, os cortes de ressonância, o de-esser, o compressor, a limpeza de ruído e, se tiver certeza, o tom da afinação. O resumo aparece na barra de baixo.
4. **Ajuste por ouvido.** O jeito mais rápido é a aba **Simples**: cinco botões grandes que mexem em tudo de uma vez. Na aba Mix, os controles mais úteis são *Presença* e *Brilho* (Timbre), *Intensidade* (Rouquidão), *Mistura* do reverb e do delay.
5. **Compare** desligando o plugin pelo botão de energia da DAW.

## Aba Simples (modo "um botão")

![Aba Simples](images/simples.png)

Para quem quer resultado rápido sem abrir bloco por bloco. Escolha um preset e ajuste só estes cinco botões. Eles agem **por cima** da cadeia completa: no zero, o som é exatamente o do preset, e os blocos da aba Mix continuam valendo por baixo (os botões de lá não se mexem).

| Botão | Para a esquerda | Para a direita | O que ele mexe |
|---|---|---|---|
| **Presença** | voz recuada | voz à frente | Presença do Timbre (±9 dB em ~3 kHz) e, para a direita, um pouco menos de abafado. |
| **Rouquidão** (no violão, **Saturação**) | (zero = como está) | mais rouca / com pegada | Liga a Rouquidão e aumenta a Intensidade e a Mistura. |
| **Espaço** | (zero = como está) | mais ambiente | Liga o Reverb, aumenta a mistura e o decaimento e diminui o ducking (o reverb não some enquanto você canta); aumenta o Delay se ele estiver ligado. |
| **Brilho** | mais escuro | mais ar e brilho | Agudos a partir de 4,5 kHz (±8 dB) e um pouco do Brilho do Timbre. Para a direita o de-esser trabalha mais, para o "s" não estourar. |
| **Controle** | (zero = como está) | voz mais constante | Liga o Compressor, baixa o limiar e aumenta a razão. Se o preset usa o Nivelador, sobe a intensidade dele e mexe pouco no compressor, para a voz não bombear. |

**Zerar macros** volta os cinco para o zero. Trocar de preset também zera. As macros ficam salvas no projeto e no preset do usuário, e cada modo (Voz, Violão/Guitarra e Voz e violão) guarda as suas. Dá para automatizar na DAW (aparecem como "Macro: …").

Cada botão diz em quais blocos mexe ("mexe em: ..."). Na aba Mix, um **arco verde** nos botões afetados mostra o valor que realmente está tocando com a macro.

## Os blocos da aba Mix

![Aba Mix](images/mix.png)

O som passa pelos blocos nesta ordem:

```
Entrada → Limpeza → Ruído e gate → Microfone/Violão → Afinação + Harmonias → EQ corretivo → Respiração → Nivelador → Compressor → Amp → Timbre → EQ visual → Rouquidão → De-esser → Punch → Modulação → Dobra → Delay/Reverb → Estéreo → Processado → Saída → Proteção

O De-esser fica **depois** de tudo que realça agudo (Timbre, macro Brilho, EQ visual, Rouquidão), para esses realces não devolverem o "s".
        → Amp → Timbre → EQ visual → Rouquidão → Punch → Modulação → Dobra → Delay + Reverb → Saída
```

A tela segue essa ordem em 5 colunas: **1 · Limpar** (Entrada, Limpeza, Ruído e gate, EQ corretivo), **2 · Controlar** (Nivelador, Compressor, De-esser), **3 · Timbre** (Amp, Timbre, Rouquidão, Punch), **4 · Espaço** (Dobra, Modulação, Delay, Reverb) e **5 · Saída** (Saída e medidores de entrada, saída, compressor e limitador).

Cada bloco mostra só os ajustes principais. Os finos (ataque do compressor, frequências do EQ, tamanho do reverb etc.) ficam no **gráfico do bloco** (o ícone de gráfico no cabeçalho). A Modulação fica recolhida na voz enquanto estiver desligada: clique no título para abrir.

| Bloco | Para que serve |
|---|---|
| **Entrada e microfone** | Ganho, nível automático (iguala o volume de gravações diferentes) e correção do seu microfone ou violão. |
| **Limpeza** | Corta graves (ronco, vento), anti-pop ("p" e "b" estourados) e anti-zumbido de 60 Hz. **Aprender ▾**: vá até um trecho que tem o problema, dê play e escolha o que aprender: **tudo de uma vez** (pop, zumbido e graves) ou **só o pop**, **só o zumbido**, **só os graves** ou **só o ruído de fundo**. Ele ouve até 10 s (clique em **Parar** para aprender antes) e acerta só os controles daquele problema, então dá para aprender o pop num trecho com pop e o zumbido em outro. Se o trecho não tiver o problema, nada muda. **Desfazer ajuste** volta os controles. |
| **Ruído e gate** | Redutor de ruído que mede o chiado de fundo sozinho (ou aprende com o botão **Aprender**), e gate para as pausas. Ele estima o ruído faixa por faixa e só tira o que está abaixo da voz, então a voz fica sem o som "aquático" dos redutores simples. **Aprender**: toque 2 s de um trecho só com o ruído (sem cantar) e clique; o redutor passa a usar esse ruído como base, o que ajuda quando a gravação quase não tem pausas. O ruído aprendido vai junto com o projeto; clique em **Esquecer** para voltar a medir sozinho. Não funciona na Baixa latência. |
| **EQ corretivo** | Tira o som abafado (~250 Hz) e o nasal (~1 kHz). |
| **Nivelador e respiração** | *Nivelador* (vocal rider): sobe as sílabas fracas e desce as fortes antes do compressor, como um engenheiro no fader (Intensidade, Alcance e Velocidade). *Seguir música*: mande a música (a base) para a entrada lateral (sidechain) do Milion na DAW e a voz sobe quando a base cresce e desce quando ela esvazia, como o Vocal Rider faz. O GarageBand não tem entrada lateral para plugins. *Abaixar respiração* (de-breath): acha as respirações entre as frases e abaixa (ou realça, com Respiração dB positivo); "Ouvir respiração" toca só o que ele pega e o medidor RESP mostra quanto está abaixando. Nos modos Violão/Guitarra e Voz e violão sobra só o *Nivelador*. |
| **Compressor** | Deixa o volume mais constante. 6 estilos: Limpo, Óptico, Vintage, FET, Bus/Glue, Limitador de voz (segura a voz num teto antes dos efeitos; não é a Proteção, que protege a saída). A compensação automática devolve 3/4 do volume que a compressão tirou (até 9 dB), para não empurrar os picos para a Proteção. O **Filtro detector** (no gráfico do bloco, padrão 100 Hz) tira os graves do que o compressor ouve, para notas graves e "p" não afundarem a voz. Vintage e FET saturam sem aliasing. O medidor GR mostra quanto está reduzindo. |
| **De-esser** | Abaixa só os "S" estridentes (sibilância). Ouve 5 ms à frente, então o começo do "S" já sai reduzido (na Baixa latência ele não antecipa). Modo *Só agudos* abaixa só a faixa do "S"; *Banda inteira* abaixa a voz toda por um instante, o que costuma soar mais natural em voz solo. "Ouvir 's'" ajuda a achar a frequência certa. |
| **Timbre** | Calor (corpo), Presença (voz à frente) e Brilho (ar nos agudos). |
| **Rouquidão** (Saturação no violão) | Realça a aspereza natural da voz rouca; mais forte nas frases mais fortes. |
| **Amp** | Amplificador e gabinete simulados, para o violão soar como guitarra. Só aparece (e só age) no modo Violão/Guitarra. O botão **IR** carrega um gabinete gravado (arquivo IR .wav/.aiff, como os que vêm com caixas de guitarra; a pasta sugerida é Música/Milion/Gabinetes) e já muda o Gabinete para **Arquivo (IR)**. O som do IR vai salvo dentro do projeto, então abre igual em outro computador. |
| **Modulação** | Chorus, Flanger, Phaser ou Vibrato. |
| **Punch** | Compressão paralela: mais firmeza sem perder a naturalidade. |
| **Dobra** | Doubler: voz dobrada e mais larga, como um segundo take: a desafinação e o atraso de cada cópia andam devagar e sem repetir. Desafinar e Atraso ficam no gráfico do bloco. |
| **Delay** | Eco sincronizado com a música. Tipos Digital, Fita, Analógico e Reverso; *Ducking* abaixa o eco enquanto você canta. |
| **Reverb** | Ambiente. 9 tipos, de Plate e Sala a Catedral, Mola, Shimmer e Gated. Cauda estéreo com reflexões iniciais nas salas; no gráfico do bloco, **Cauda grave** e **Cauda aguda** dizem quanto graves e agudos duram em relação ao Decaimento (graves mais longos encorpam, agudos mais curtos deixam a cauda natural). |
| **Saída** | Volume final (vale para o som todo), Processado, largura estéreo e Proteção contra estouro (com o Teto). **Processado** abaixo de 100% mistura a voz já limpa, nivelada e afinada (sem compressor, EQ de tom, harmonias e efeitos): assim nunca volta a voz desafinada, o ruído ou a voz principal no "Ouvir só as harmonias". |

### Edição manual (gráficos)

![Edição manual da rouquidão](images/editar.png)

Todos os blocos da página Mix têm um **ícone de gráfico** no cabeçalho, ao lado do ⓘ (passe o mouse por cima para ver a dica). No EQ corretivo e no Timbre ele leva para o EQ do Estúdio, onde você arrasta as curvas; no Compressor, De-esser, Delay e Reverb ele abre a tela do módulo no [Estúdio](#aba-estúdio-telas-dedicadas); nos outros ele abre uma tela com o gráfico do bloco ao lado dos mesmos botões giratórios. Arraste os pontos para ajustar à mão; botões e gráfico ficam sempre sincronizados (e a DAW grava a automação).

- **Shift** enquanto arrasta = ajuste fino. **Duplo clique** num ponto = volta ao valor padrão. **Roda do mouse** sobre um ponto = passo a passo. **Esc** ou **Fechar** volta para a página Mix.
- **Entrada**: a curva de correção do microfone (e do violão, no modo Violão/Guitarra), com o ponto no lugar onde ela mais mexe para dosar a correção; barras de ganho e de alvo do nível automático. Com um microfone seu escolhido, os pontos viram as 5 bandas da curva dele (veja [Criar o seu microfone](#criar-o-seu-microfone)).
- **Limpeza**: o filtro de graves (arraste o corte), a faixa vigiada pelo anti-pop (frequência e sensibilidade) e os entalhes do anti-zumbido.
- **Compressor**: curva de entrada x saída (arraste o limiar, a razão na ponta direita e o joelho na base) e o desenho do ataque e do relaxamento. O ponto verde é o seu som ao vivo. A curva mostra o que o estilo realmente usa: no Bus a razão para em 4:1, no Óptico o joelho é de pelo menos 10 dB, no Limitador razão e ataque são fixos. A linha tracejada é o que os botões pedem.
- **Ruído e gate**: curva do gate com limiar e atenuação. A linha verde é o piso de ruído aprendido; no modo adaptativo o limiar nunca fica abaixo do piso + 8 dB.
- **De-esser**: arraste o ponto principal para escolher a frequência (horizontal) e o limiar (vertical); o segundo ponto define a redução máxima. A curva verde mostra quanto ele está abaixando agora.
- **Delay**: cada barra é uma repetição. Arraste a primeira para mudar o tempo (com "Sincronizar" ligado ela pula entre as divisões da música) e a mistura; a segunda define quanto cada repetição cai. Embaixo ficam os cortes de grave e de agudo das repetições (Fita e Analógico limitam o agudo).
- **Reverb**: a cauda no tempo. O primeiro ponto muda o pré-atraso e a mistura; o do meio da queda muda o decaimento. As linhas tracejadas mostram quanto duram os graves e os agudos. Embaixo, os cortes de grave e de agudo da cauda.
- **Modulação**: a onda do LFO. Arraste o pico para mudar a velocidade (horizontal) e a profundidade (vertical); a barra à direita é a mistura. A linha verde é o lado direito.
- **Amp** (só no Violão/Guitarra): à esquerda a curva de saturação do tipo escolhido (arraste para cima = mais drive); à direita o timbre com agudos, médios e gabinete (arraste os pontos em 5 kHz e 750 Hz).
- **Rouquidão**: a faixa onde ela age (arraste o pico para frequência e mistura, o ponto lateral para a largura) e a curva de saturação (rouquidão).
- **Punch** e **Dobra** (mesma tela): a curva da compressão paralela (pressão = limiar, ponto de baixo = mistura) e onde as vozes dobradas ficam no estéreo (estéreo x atraso), com a barra da dobra.
- **Saída**: volume e teto do limitador na curva de entrada x saída, abertura estéreo (de mono até mais largo) e Processado.
- **Nivelador e respiração**: quanto o nivelador sobe as frases baixas e desce as altas (o ponto muda a intensidade e o alcance de uma vez), a velocidade, e o volume e a sensibilidade do Abaixar respiração.

## Aba Estúdio (telas dedicadas)

![Estúdio: compressor](images/estudio-compressor.png)

O Estúdio junta as **telas grandes** dos módulos principais, no estilo dos plugins de estúdio. Embaixo do cabeçalho aparece a faixa **Cadeia**, com os módulos na ordem em que o som passa por eles: **Afinação → Compressor → EQ → De-esser → Delay → Reverb**. A bolinha de cada um acende quando o módulo está ligado. A aba abre na última tela que você usou.

Tudo aqui é o **mesmo ajuste** dos blocos da aba Mix: mexer numa tela muda o bloco, e o contrário também. Não existe uma cópia separada.

- **Compressor:** a curva de entrada x saída e o tempo (ataque e relaxamento) arrastáveis, os **6 estilos** em ladrilhos (clique para trocar), o **histórico dos últimos 6 s** (o que entra em cinza, o que sai em âmbar e a redução em laranja, com a linha tracejada do Limiar) e os medidores grandes **IN / GR / OUT**. Embaixo, todos os botões do compressor numa linha só.
- **De-esser** (no violão, **Ruído de cordas**): a faixa onde ele age, o modo (**Só agudos** ou **Banda inteira**) em ladrilhos, o histórico com a redução e os medidores IN / GR.
- **Delay:** as repetições no tempo, o tipo (Digital, Fita, Analógico, Reverso) em ladrilhos e todos os controles.
- **Reverb:** a cauda no tempo (com as caudas grave e aguda), os filtros da cauda, os **9 tipos de espaço** em ladrilhos com uma frase sobre cada um e todos os controles.

![Estúdio: de-esser](images/estudio-deesser.png)

![Estúdio: delay](images/estudio-delay.png)

![Estúdio: reverb](images/estudio-reverb.png)

## Estúdio: EQ

![EQ do Estúdio](images/eq-visual.png)

Um equalizador que você ajusta **arrastando os pontos** sobre o espectro do som ao vivo, como nos EQs de estúdio.

- **Pontos redondos (1 a 6):** as bandas livres do EQ visual. Cada uma pode ser **Sino**, **Prateleira grave/aguda**, **Corta graves/agudos** ou **Notch**. Com ganho 0 elas não mudam nada no som.
- **Pontos quadrados:** os EQs que os blocos da aba Mix já usam (**HP** = corte de graves, **A** = Abafado, **N** = Nasal, **C** = Calor, **P** = Presença, **B** = Brilho). Arrastar aqui é o mesmo que girar os botões de lá, e o contrário também.
- **Linha amarela:** a soma de todos esses EQs, ou seja, o que o seu som recebe. Ao passar o mouse num ponto, a área colorida mostra só aquela banda.
- **Espectro:** laranja é o som **depois** do EQ visual; a linha clara é o som **antes** dele. Escolha em **Analisador** (Desligado, Depois do EQ, Antes e depois). Ele só trabalha com a aba aberta.

Como mexer:

- **Arrastar:** esquerda/direita = frequência, cima/baixo = ganho. Com **Shift**, só a frequência.
- **Roda do mouse** sobre o ponto: Q (largura). Q alto = estreito e cirúrgico.
- **Duplo clique** num ponto zera o ganho. Duplo clique num lugar vazio liga uma banda livre que esteja desligada, ali mesmo.
- **Botão direito** no ponto: tipo da banda, ligar/desligar, zerar.
- Os botões embaixo do gráfico mostram os mesmos valores (cada banda com a cor do ponto dela). Na barra de cima ficam o liga/desliga do EQ visual, o **Analisador** e o **Zerar bandas**, que volta as 6 bandas livres ao começo, sem mexer nos blocos da aba Mix.

**Banda dinâmica (Din):** liga no botão **Din** do painel da banda (só Sino e Prateleiras). Aí o ganho da banda só aparece quando aquela faixa passa do **Limiar**: abaixo dele a banda não faz nada; 10 dB acima, ela aplica o ganho todo. Serve para tirar uma ressonância ou um "ardido" só nas notas fortes, sem deixar a voz opaca nas partes calmas. No gráfico, o ponto mostra o ganho que está sendo aplicado agora.

Os sinos e prateleiras do Milion seguem a curva de um EQ analógico até perto de 20 kHz (filtros "casados"), em vez de ficar mais estreitos nos agudos como os EQs digitais simples. Um "ar" em 12 kHz soa do jeito que o gráfico mostra.

O EQ visual fica depois do Timbre e antes da Rouquidão na cadeia. As mudanças são suavizadas, então dá para arrastar com o som tocando sem estalos.

## Estúdio: Afinação

### Modo automático
Escolha **Tom** e **Escala** da música (ex.: Mi + Menor natural). Os controles principais:

- **Velocidade**: rapidez da correção. 0 ms = efeito robótico; 30–60 ms = natural.
- **Humanizar**: deixa as notas longas mais livres (a correção desacelera em notas sustentadas).
- **Tolerância**: notas já quase certas (dentro desses cents) não são mexidas.
- **Vibrato**: preserva a oscilação natural.
- **Intensidade**, **Transpor** e **Formante** (timbre mais fino/grosso sem mudar a nota).

### Modo manual (nota por nota)
![Afinação manual](images/afinacao.png)

A edição manual **parte da automática**: as notas aparecem na altura que o Automático escolheu (com o seu Tom, Escala, Velocidade, Humanizar, Tolerância e Vibrato) e tocam igual a ele. Só muda o que você editar: uma nota arrastada vai para a altura nova com o mesmo jeito da automática, e as outras ficam como estavam. Se você mudar o Tom ou a Escala depois, as notas não editadas acompanham. **Voltar ao automático** desfaz as edições de todas as notas.

Em projetos salvos em versões anteriores, as notas continuam tocando como antes; clique em **Voltar ao automático** (ou grave a melodia de novo) para elas partirem da automática.

1. Clique em **Gravar melodia**, dê play na DAW no trecho cantado e clique de novo para parar. Ao parar, o Milion refaz a curva com o **pYIN** (uma detecção mais cuidadosa, que olha o trecho inteiro): menos erros de oitava e notas sopradas sem buracos. Leva cerca de 2 a 3 s a cada 3 min gravados.
2. As notas aparecem no piano-roll. **Arraste** uma nota para cima ou para baixo (com **Option**, ajuste fino em cents).
   Cada tecla do piano mostra o nome da nota; as pretas trazem os dois nomes (ex.: **Fá#/Sol♭**). A nota selecionada fica destacada no teclado e na linha dela, e um selo ao lado do mouse mostra o nome: ao arrastar, **"Indo para Sol4"** e a nota que foi cantada. Notas curtas ganham uma etiqueta logo acima quando selecionadas ou com o mouse em cima.
3. **Notas (selecionadas ou todas)**, como nos editores de estúdio:
   Mexer na Deriva ou no Vibrato faz a nota usar esses dois valores no lugar dos controles da automática.
   - **Deriva**: os deslizes lentos da altura dentro da nota. 0% mantém como cantou; 100% centra a nota no alvo.
   - **Vibrato**: a oscilação rápida, separada da deriva. 100% = como cantou, 0% = reto, 200% = o dobro. Dá para tirar a deriva e manter o vibrato (o som mais natural) ou o contrário.
   - **Volume** (±12 dB) e **Formante** (±6, timbre mais escuro ou mais claro sem mudar a nota) da nota. Aparecem escritos na nota quando mudados.
   Projetos antigos abrem soando igual: a antiga "Firmeza" vira a Deriva e tira o mesmo tanto do vibrato.
   **Corrigir centro**: aproxima o centro das notas (selecionadas ou todas) da nota da escala mais próxima. Use a porcentagem ao lado: 100% = no centro, 50% = metade do caminho.
   **Desfazer / Refazer**: voltam uma edição por vez (também com **Cmd+Z** e **Cmd+Shift+Z**).
4. **Prévia**: com a DAW parada, **clique na régua de tempo** para ouvir dali; **Espaço** pausa. A prévia toca direto na saída de som do computador (só a afinação, sem os outros efeitos).

Atalhos: Cmd+Z desfaz e Cmd+Shift+Z refaz · Shift-clique seleciona várias notas · Delete liga/desliga a correção da nota · duplo clique volta a nota para a automática · Cmd + roda = zoom · Shift + roda = rolar o tempo.

## Aba Harmonias

![Aba Harmonias](images/harmonias.png)

Cria até **3 vozes extras** (2ª, 3ª e 4ª vozes) a partir da sua voz, como um coro cantando junto. Funciona melhor com voz solo, uma nota por vez.

1. Ligue **Harmonias** e confira o **Tom** e a **Escala** da música. São os mesmos da aba Afinação (mudar em uma muda na outra) e o **Analisar** também tenta acertar.
2. Em cada voz, escolha o **intervalo**, contado na escala: *3ª acima* e *5ª acima* formam o coro clássico; *3ª abaixo* e *Oitava abaixo* dão corpo; *Uníssono* faz uma dobra. Como os intervalos seguem a escala, a 3ª às vezes é maior e às vezes menor, como um cantor de apoio faria.
3. Ajuste cada voz:
   - **Volume**: deixe as vozes um pouco abaixo da principal (−6 a −10 dB costuma funcionar).
   - **Pan**: posição no estéreo (E = esquerda, C = centro, D = direita).
   - **Formante**: timbre mais fino (+) ou mais grosso (−), para soar como outra pessoa.
   - **Humanizar**: leve atraso (8 a 30 ms) e desafinação lenta próprios de cada voz.
4. O quadro mostra os últimos segundos da sua voz (branco) e de cada voz extra (cores), sobre as notas da escala.
5. Para conferir as vozes extras sem a sua voz por cima: **Ouvir só as harmonias** tira a voz principal e deixa só as vozes extras; o botão **Solo** no topo de cada voz toca só aquela voz. Tudo continua passando pelo EQ, compressor e reverb, então você ouve as vozes como elas vão soar na mixagem. Enquanto um desses estiver ligado, o botão fica laranja e a barra de baixo avisa; clique de novo para voltar. Esse modo de escuta não vai para o preset nem para o projeto: ao reabrir, o som volta ao normal.

### Onde as harmonias entram (linha do tempo)

Embaixo do quadro fica uma linha do tempo da música, em compassos, que segue o cursor da DAW, com **uma faixa para cada voz** (2ª, 3ª e 4ª, nas mesmas cores do quadro). Nela você escolhe se as harmonias vão na **Faixa toda** (padrão) ou **Só nos trechos marcados**, por exemplo *(sem) – (com) – (sem)*, e cada voz pode entrar em trechos diferentes (a 2ª no refrão inteiro e a 3ª só no fim dele, por exemplo):

- **Clique** num compasso vazio da faixa de uma voz para marcar aquele compasso; **arraste** para marcar vários. Com **Shift**, a marcação encaixa no tempo em vez do compasso; com **Alt/Option**, fica **livre**, sem grade (dá para deixar a voz entrar ou sair no meio de um tempo). Marcar o primeiro trecho já liga *Só nos trechos marcados*. Com esse modo ligado, uma voz sem nenhum trecho fica muda.
- **Clique no nome da voz** (à esquerda da faixa) para **copiar os trechos dela para as outras vozes** ou **limpar só ela**.
- **Arraste o meio** de um trecho para movê-lo e **a borda** para esticar ou encurtar (os mesmos atalhos valem: Shift no tempo, Alt/Option livre, e dá para apertar ou soltar no meio do arraste). Trechos que se encostam viram um só.
- **Ctrl/Cmd+Z** desfaz; **Ctrl+Y** ou **Ctrl/Cmd+Shift+Z** refaz. Vale para marcar, mover, apagar, copiar, limpar e trocar o modo (clique na linha do tempo antes, para ela receber o teclado).
- **Ouvir:** com a DAW parada, **clique na régua** dos compassos para ouvir dali a sua voz gravada **com as harmonias**, só nos trechos marcados, como na prévia da aba Afinação; **Espaço** pausa e continua. Antes, grave a voz uma vez com **Gravar voz** e a música tocando (é a mesma gravação do *Gravar melodia* da Afinação). A prévia respeita o *Ouvir só as harmonias* e o *Solo*, e toca direto na saída de som do computador.
- **Duplo clique** (ou botão direito) num trecho apaga. **Limpar trechos** apaga os de todas as vozes.
- **Roda do mouse** anda pela música; **Ctrl/Cmd + roda** dá zoom. Tocando, a janela acompanha o cursor.
- À direita aparece quais vozes estão soando agora.

A entrada e a saída de cada trecho têm uma rampa curta (25 ms), sem clique. Os trechos são da música: ficam salvos **no projeto** (projetos feitos com a linha única abrem com a mesma marcação nas três vozes), não nos presets, e trocar de preset ou de modo não apaga. Eles só valem com a DAW **tocando**: parada (ou no app independente, que não tem linha do tempo), as harmonias soam sempre, para você ensaiar. Outra forma de fazer o mesmo é automatizar o botão **Harmonias** na DAW.

**Modo MIDI (teclado):** as notas que você segura no teclado viram as vozes, da mais grave para a mais aguda (a nota igual à que você canta é ignorada). Precisa de uma DAW que mande MIDI para efeitos de áudio: funciona no **app independente** e em DAWs com **VST3**. No GarageBand (Audio Unit de efeito) não chega MIDI; use o modo Escala.

As vozes entram logo depois da afinação e passam pelo EQ, compressor, de-esser e efeitos junto com a voz principal, então soam na mesma sala. Ligar as harmonias **não aumenta a latência**. Presets prontos: categoria **Harmonias** (*Coro em 3ª e 5ª*, *Gospel em Bloco*, *Oitava Abaixo*). Se a afinação estiver ligada, as vozes seguem a nota já corrigida; se estiver desligada, seguem a sua voz como ela é, mas sempre caem na nota certa da escala.

## Aba Separar (voz e violão com IA)

Para quando a voz e o violão foram gravados juntos (no mesmo microfone, num vídeo de celular, num ensaio) e você quer mexer só na voz, por exemplo **afinar**.

![Aba Separar](images/separar.png)

1. Clique em **Abrir áudio…** e escolha a gravação (WAV, AIFF, FLAC, MP3 ou M4A, até 20 minutos).
2. Na primeira vez, o Milion baixa o modelo de IA (~320 MB) para `Música/Milion/Modelos`. Depois disso tudo roda no seu computador, sem internet.
3. A IA separa em duas faixas, **Voz** e **Violão**. A barra mostra o progresso e o tempo que falta; **Cancelar** para no meio. As duas faixas ficam em `Música/Milion/Separações/<nome do áudio>` como `Voz.wav` e `Violão.wav`. Somadas, elas dão exatamente o áudio original (o violão é "tudo o que não é voz").
4. **Tocar** toca as duas juntas. Cada faixa tem **volume**, **Mudo** e **Solo**; clique na forma de onda para pular para aquele ponto.
5. **Afinar a voz** leva a voz para a tela **Afinação** (passa para o modo Voz, se precisar), com as notas já detectadas e o modo Manual ligado. Arraste as notas como sempre; ao clicar na régua para ouvir, o **violão toca junto** (a chave *Violão junto na prévia* e o volume ficam acima do piano-roll). Clicar de novo em *Afinar a voz* volta para a mesma voz sem perder as edições.
6. **Exportar voz afinada** grava na pasta da separação a `Voz afinada.wav` e a `Mix com a voz afinada.wav` (voz afinada + violão, com os volumes das faixas na aba Separar).

![Voz separada na Afinação](images/separar-afinacao.png)

**Qualidade máxima (mais lenta):** ligada, cada trecho de 8 s é ouvido duas vezes pela IA, o que limpa um pouco mais as emendas; desligada, leva perto da metade do tempo. No Mac (Apple Silicon) uma música de 3 minutos leva alguns minutos; em computadores sem placa de vídeo dedicada a separação usa só o processador e pode demorar mais. A separação continua mesmo com a janela do Milion fechada.

**Na DAW:** arraste `Voz.wav` e `Violão.wav` para duas faixas e coloque o Milion na voz. Se a voz começar no início do projeto (0:00), as notas editadas na aba Afinação valem também na DAW.

**Abrir separação salva…** abre de novo uma pasta separada antes, sem rodar a IA outra vez.

**No celular (app Android):** no modo *Voz e violão*, a chave **Separar voz e violão (IA)** faz o mesmo direto no vídeo: separa, dá um preset para a voz e outro para o violão, afina só a voz e junta de novo no vídeo salvo. Veja [Milion no celular](../Mobile/Android/README.md).

## Aba Referência

Para deixar a sua faixa com a sonoridade de outra gravação (uma voz ou violão de que você gosta):

1. Clique em **Carregar referência…** e escolha o arquivo (WAV, AIFF, MP3, M4A, FLAC). O Milion analisa até 3 minutos: equilíbrio tonal, dinâmica, ambiente, largura e sibilância.
2. Clique em **Igualar minha faixa** e dê play num trecho com som. Ele ouve 20 s da sua faixa **já processada** pela cadeia.
3. Ele cria o **EQ de referência** (27 faixas) e ajusta compressor, reverb, largura e de-esser. O gráfico mostra a referência (laranja), a sua faixa (verde tracejado) e o EQ aplicado.
4. Use **Intensidade** para dosar e **Desfazer ajuste** (no topo) para voltar.

Dicas: escolha uma referência no mesmo tipo de fonte (voz com voz, violão com violão) e, de preferência, só a voz/violão isolados. A referência aproxima brilho, corpo, compressão e espaço; o timbre e o jeito de cantar continuam sendo os seus.

## Presets

- **Voz:** Rouco Presente (série pensada para voz rouca com presença), MPB, Intimista, R&B, Soul (incluindo *Soul Carioca, estilo Os Garotin*), Bossa Nova, Samba e Pagode, Sertanejo, Gospel, Pop, Rock, Rap e Trap, Lo-fi, Efeitos (Shimmer, Eco de Fita, Delay Reverso, Voz Anos 80), Harmonias (Coro em 3ª e 5ª, Gospel em Bloco, Oitava Abaixo), Fala e Microfones.
- **Violão/Guitarra:** Aço, Nylon, Estilos e **Som de guitarra** (Acústico de Palco, Violão Elétrico, Limpa Jazz/Soul, Funk, Indie com Chorus, Dream Pop, Crunch Blues, Rock Clássico, Distorção Pesada, Fuzz, Funk com Phaser, Surf com Mola, Flanger Jato, Solo com Delay).
- **Voz e violão:** Natural, Celular (tira o chiado e devolve corpo), Intimista, Ao Vivo e Roda.

Os presets de voz já ligam o **Nivelador** e o **Abaixar respiração** na medida do estilo: quase nada na bossa e no samba de roda, mais forte no pop, sertanejo, R&B e fala. Alguns também usam bandas do **EQ visual** (Lo-fi, Soul Carioca, Rap Seco, Vocal de Fundo, Aço Dedilhado, Violão Lo-fi). As **harmonias** só vêm ligadas nos presets da categoria Harmonias.

Os presets também usam os recursos da revisão de qualidade: cada reverb tem **Cauda grave** e **Cauda aguda** do seu tipo (plate e sala com agudo vivo, hall e câmara com grave mais longo, lo-fi escuro); as vozes suaves (bossa, MPB, intimistas, podcast) usam o de-esser em **Banda inteira**, e os estilos brilhantes ficam em *Só agudos* para não apagar o ar; pop, R&B, sertanejo, pagode, gospel e trap já vêm com **Seguir música** (só age se a base estiver na entrada lateral); os brilhantes têm uma **banda dinâmica** em ~3,5 kHz que só tira a aspereza nas notas fortes; e o **Filtro detector** do compressor sobe onde o grave afundaria a voz (perto do mic, rap, rock, violão em batida). Nenhum preset usa gabinete por arquivo IR, porque o arquivo é seu.

Escolha o preset **antes** de clicar em Analisar: a análise corrige em cima do caráter do preset. Rodar o Analisar de novo não soma a correção de tom outra vez (parte do mesmo ponto, a não ser que você tenha mexido no botão), e ela já conta com a **correção do microfone** escolhido. O mesmo vale para o reverb e o estéreo do **Igualar minha faixa** (Referência). Quando o Analisar liga o Redutor de ruído, ele só liga o Gate junto se o ruído for muito alto.

## Dicas por microfone

| Microfone | Preset/ajuste sugerido |
|---|---|
| **BM-800** | Perfil "BM-800" + preset *BM-800 Ajustado*. Corta a aspereza de 5–9 kHz e o "encaixotado". |
| **Hollyland Lark A1 (lapela)** | Perfil "Lark A1" + *Lapela Lark A1*. Remove a ressonância do peito e devolve presença. Liga a limpeza de ruído. |
| **Samsung S25 Ultra** | Perfil "S25 Ultra" + *Celular S25 Ultra*. Devolve corpo e suaviza o processamento do celular. |
| **Outro microfone (o seu)** | No menu do microfone, **Novo microfone...**. Veja abaixo. |

### Criar o seu microfone

1. No bloco **Entrada**, abra o menu do microfone e escolha **Novo microfone...**. Dê um nome. Ele começa com a curva do microfone escolhido naquele momento (escolha antes o perfil mais parecido com o seu, ou *Nenhum* para começar plano).
2. O gráfico da Entrada abre com **5 pontos** na linha cinza: Graves, Faixa 1, Faixa 2, Faixa 3 e Agudos. Arraste para os lados (frequência) e para cima ou para baixo (ganho, até ±12 dB). A roda do mouse muda a largura (Q) da faixa, Shift dá ajuste fino e o duplo clique volta a banda para 0 dB.
3. Pronto: cada ajuste fica salvo na hora. O botão **Correção mic** continua dosando quanto da curva usar.

Os seus microfones aparecem em **Meus microfones**, no mesmo menu, em qualquer projeto. No menu também ficam **Editar curva...**, **Renomear...** e **Excluir...**. Eles ficam em arquivos `.milionmic` na pasta `Música/Milion/Microfones` (dá para copiar para outro computador). A curva também vai junto com o projeto e com os presets salvos, então um projeto aberto em outro computador soa igual; lá ela aparece como "(deste projeto)".

## Perguntas frequentes

**O som atrasa quando eu gravo ouvindo o plugin.** O Milion tem ~79 ms de latência (afinação, limpeza de ruído e de-esser trabalham à frente). A DAW compensa na mixagem; para gravar ouvindo, ligue **Baixa latência** na barra de baixo (~32 ms com afinação, 0 ms sem). Veja [Baixa latência](#baixa-latência-para-gravar).

**O Analisar ficou em "Ouvindo 0%".** Ele só ouve enquanto há som chegando na faixa. Dê play num trecho com voz.

**O Analisar disse "Tom incerto".** Quando não tem certeza, ele mantém o tom que você escolheu. Três jeitos de resolver:
- Clique no botão **Tom** da barra de baixo e escolha entre os tons mais prováveis. Cada um aparece com a relativa (por exemplo, Fá# menor e Lá maior), que tem as mesmas notas e corrige igual.
- Clique em **Analisar** de novo em outro trecho da música. As análises se somam (o resumo diz "somando N análises"). Para começar de novo, use **Recomeçar a contagem do tom** no botão Tom.
- Analise também o violão ou a base no modo **Violão/Guitarra**: o tom dos acordes entra na mesma soma e ajuda a análise da voz.

**Não ouço a prévia da afinação manual.** Grave a melodia de novo com esta versão e confira se o volume do computador está aberto; a prévia sai direto pela saída padrão do sistema.

**O vocal rider deixou a voz baixa demais ou "bombando".** Diminua a Intensidade ou o Alcance, ou aumente a Velocidade (valores maiores seguem frases inteiras em vez de cada sílaba). Ele trabalha em volta do nível médio do seu canto, então o compressor depois dele precisa de menos redução.

**O de-breath está cortando pedaços de palavras.** Abaixe a Sensibilidade (bloco Nivelador e respiração) e use "Ouvir respiração" para conferir o que ele pega. Sílabas sopradas e muito baixinhas podem parecer respiração.
