# Guia do usuário

Este guia explica, em linguagem simples, como usar o Milion na voz e no violão. Dentro do plugin, cada bloco tem um botão **ⓘ** com a mesma explicação, e cada controle mostra uma dica ao passar o mouse.

- [O topo da janela](#o-topo-da-janela)
- [Fluxo recomendado](#fluxo-recomendado)
- [Os blocos da aba Mix](#os-blocos-da-aba-mix)
- [Aba Afinação](#aba-afinação)
- [Aba Referência](#aba-referência)
- [Presets](#presets)
- [Dicas por microfone](#dicas-por-microfone)
- [Perguntas frequentes](#perguntas-frequentes)

## O topo da janela

| Controle | O que faz |
|---|---|
| **< Preset >** | Escolhe um preset. O menu mostra só os presets do modo atual (voz ou violão). As setas andam entre eles. |
| **Salvar** | Salva o som atual como preset seu (fica em `~/Music/Milion/Presets`). |
| **Voz / Violão** | Muda o modo. Cada modo **guarda os próprios ajustes** (trocar e voltar não perde nada) e a tela se adapta: no Violão a aba Afinação some, o De-esser vira **Ruído de cordas**, a Textura vira **Textura / saturação** e aparecem Cordas e Captação. Também muda a lista de presets e o que o Analisar procura. |
| **Analisar** | Ouve 10 s do que está tocando **na faixa onde o Milion está** e ajusta a cadeia para essa gravação. |
| **Desfazer** | Volta só os controles que o Analisar mudou. |
| **Mix / Afinação** | Alterna entre a tela de efeitos e a tela de afinação. |
| **IN / OUT** | Medidores de entrada e saída. |

## Fluxo recomendado

1. **Escolha o modo** (Voz ou Violão) e, em *Entrada e microfone*, o seu microfone. No violão, escolha também Aço/Nylon e Microfonado/Plugado.
2. **Escolha um preset** próximo do estilo da música.
3. **Dê play num trecho com som e clique em Analisar.** Ele ajusta o corte de graves, os cortes de ressonância, o de-esser, o compressor, a limpeza de ruído e, se tiver certeza, o tom da afinação. O resumo aparece na barra de baixo.
4. **Ajuste por ouvido.** Os controles mais úteis: *Presença* e *Ar* (Tom), *Rouquidão* (Textura), *Mistura* do reverb e do delay.
5. **Compare** desligando o plugin pelo botão de energia da DAW.

## Os blocos da aba Mix

O som passa pelos blocos nesta ordem:

```
Entrada → Limpeza → Ruído → Microfone/Violão → Afinação → EQ corretivo → Compressor → De-esser
        → Amp → Tom → Textura → Punch → Modulação → Doubler → Delay + Reverb → Saída
```

| Bloco | Para que serve |
|---|---|
| **Entrada e microfone** | Ganho, nível automático (iguala o volume de gravações diferentes) e correção do seu microfone ou violão. |
| **Limpeza** | Corte de graves (ronco, vento), anti-pop ("p" e "b" estourados) e anti-zumbido de 60 Hz. |
| **Ruído e chiado** | Redução de ruído que aprende o chiado de fundo sozinha, e gate para as pausas. |
| **EQ corretivo** | Tira o som abafado (~250 Hz) e o nasal (~1 kHz). |
| **Compressor** | Deixa o volume mais constante. 6 estilos: Limpo, Óptico, Vintage, FET, Bus/Glue, Limitador. O medidor GR mostra quanto está reduzindo. |
| **De-esser** | Abaixa só os "S" estridentes (sibilância). "Ouvir 's'" ajuda a achar a frequência certa. |
| **Tom** | Calor (corpo), Presença (voz à frente) e Ar (brilho). |
| **Textura / rouquidão** | Realça a aspereza natural da voz rouca; mais forte nas frases mais fortes. |
| **Amp / guitarra** | Amplificador e gabinete simulados, para o violão soar como guitarra. |
| **Modulação** | Chorus, Flanger, Phaser ou Vibrato. |
| **Punch e doubler** | Punch = compressão paralela (mais firmeza). Doubler = voz dobrada e mais larga. |
| **Delay** | Eco sincronizado com a música. Tipos Digital, Fita, Analógico e Reverso; *Ducking* abaixa o eco enquanto você canta. |
| **Reverb** | Ambiente. 9 tipos, de Plate e Sala a Catedral, Mola, Shimmer e Gated. |
| **Saída** | Volume final, mistura geral, largura estéreo e limitador. |

### Edição manual (gráficos)

Todos os blocos da página Mix, menos o EQ corretivo e o Tom (que ganham o EQ visual), têm o botão **Editar** no cabeçalho, que abre uma tela com o gráfico do bloco ao lado dos mesmos botões giratórios. Arraste os pontos para ajustar à mão; botões e gráfico ficam sempre sincronizados (e a DAW grava a automação).

- **Shift** enquanto arrasta = ajuste fino. **Duplo clique** num ponto = volta ao valor padrão. **Roda do mouse** sobre um ponto = passo a passo. **Esc** ou **Fechar** volta para a página Mix.
- **Entrada**: a curva de correção do microfone (e do violão, no modo Violão), com o ponto no lugar onde ela mais mexe para dosar a correção; barras de ganho e de alvo do nível automático.
- **Limpeza**: o filtro de graves (arraste o corte), a faixa vigiada pelo anti-pop (frequência e sensibilidade) e os entalhes do anti-zumbido.
- **Compressor**: curva de entrada x saída (arraste o limiar, a razão na ponta direita e o joelho na base) e o desenho do ataque e do relaxamento. O ponto verde é o seu som ao vivo. A curva mostra o que o estilo realmente usa: no Bus a razão para em 4:1, no Óptico o joelho é de pelo menos 10 dB, no Limitador razão e ataque são fixos. A linha tracejada é o que os botões pedem.
- **Ruído e chiado** (gate): curva do gate com limiar e atenuação. A linha verde é o piso de ruído aprendido; no modo adaptativo o limiar nunca fica abaixo do piso + 8 dB.
- **De-esser**: arraste o ponto principal para escolher a frequência (horizontal) e o limiar (vertical); o segundo ponto define a redução máxima. A curva verde mostra quanto ele está abaixando agora.
- **Delay**: cada barra é uma repetição. Arraste a primeira para mudar o tempo (com "Sincronizar" ligado ela pula entre as divisões da música) e a mistura; a segunda define quanto cada repetição cai. Embaixo ficam os cortes de grave e de agudo das repetições (Fita e Analógico limitam o agudo).
- **Reverb**: a cauda no tempo. O primeiro ponto muda o pré-atraso e a mistura; o do meio da queda muda o decaimento. Embaixo, os cortes de grave e de agudo da cauda.
- **Modulação**: a onda do LFO. Arraste o pico para mudar a velocidade (horizontal) e a profundidade (vertical); a barra à direita é a mistura. A linha verde é o lado direito.
- **Amp / guitarra**: à esquerda a curva de saturação do tipo escolhido (arraste para cima = mais drive); à direita o timbre com tom, médios e gabinete (arraste os pontos em 5 kHz e 750 Hz).
- **Textura**: a faixa onde ela age (arraste o pico para frequência e mistura, o ponto lateral para a largura) e a curva de saturação (rouquidão).
- **Punch e doubler**: a curva da compressão paralela (pressão = limiar, ponto de baixo = mistura) e onde as vozes dobradas ficam no estéreo (abertura x atraso), com a barra da dobra.
- **Saída**: volume e teto do limitador na curva de entrada x saída, abertura estéreo (de mono até mais largo) e mix geral.

## Aba Afinação

### Modo automático
Escolha **Tom** e **Escala** da música (ex.: Mi + Menor natural). Os controles principais:

- **Velocidade**: rapidez da correção. 0 ms = efeito robótico; 30–60 ms = natural.
- **Humanizar**: deixa as notas longas mais livres (a correção desacelera em notas sustentadas).
- **Tolerância**: notas já quase certas (dentro desses cents) não são mexidas.
- **Vibrato**: preserva a oscilação natural.
- **Intensidade**, **Transpor** e **Formante** (timbre mais fino/grosso sem mudar a nota).

### Modo manual (nota por nota)
1. Clique em **Gravar melodia**, dê play na DAW no trecho cantado e clique de novo para parar.
2. As notas aparecem no piano-roll. **Arraste** uma nota para cima ou para baixo (com **Option**, ajuste fino em cents).
3. **Firmeza das notas**: 0% só move a nota inteira (mantém deslizes); 100% deixa a nota reta e cravada.
4. **Prévia**: com a DAW parada, **clique na régua de tempo** para ouvir dali; **Espaço** pausa. A prévia toca direto na saída de som do computador (só a afinação, sem os outros efeitos).

Atalhos: Shift-clique seleciona várias notas · Delete liga/desliga a correção da nota · duplo clique volta ao original · Cmd + roda = zoom · Shift + roda = rolar o tempo.

## Aba Referência

Para deixar a sua faixa com a sonoridade de outra gravação (uma voz ou violão de que você gosta):

1. Clique em **Carregar referência…** e escolha o arquivo (WAV, AIFF, MP3, M4A, FLAC). O Milion analisa até 3 minutos: equilíbrio tonal, dinâmica, ambiente, largura e sibilância.
2. Clique em **Igualar minha faixa** e dê play num trecho com som. Ele ouve 20 s da sua faixa **já processada** pela cadeia.
3. Ele cria o **EQ de referência** (27 faixas) e ajusta compressor, reverb, largura e de-esser. O gráfico mostra a referência (laranja), a sua faixa (verde tracejado) e o EQ aplicado.
4. Use **Intensidade** para dosar e **Desfazer** (no topo) para voltar.

Dicas: escolha uma referência no mesmo tipo de fonte (voz com voz, violão com violão) e, de preferência, só a voz/violão isolados. A referência aproxima brilho, corpo, compressão e espaço; o timbre e o jeito de cantar continuam sendo os seus.

## Presets

- **Voz:** Rouco Presente (série pensada para voz rouca com presença), MPB, Intimista, R&B, Soul (incluindo *Soul Carioca, estilo Os Garotin*), Bossa Nova, Samba e Pagode, Sertanejo, Gospel, Pop, Rock, Rap e Trap, Lo-fi, Efeitos (Shimmer, Eco de Fita, Delay Reverso, Voz Anos 80), Fala e Microfones.
- **Violão:** Aço, Nylon, Estilos e **Som de guitarra** (Acústico de Palco, Violão Elétrico, Limpa Jazz/Soul, Funk, Indie com Chorus, Dream Pop, Crunch Blues, Rock Clássico, Distorção Pesada, Fuzz, Funk com Phaser, Surf com Mola, Flanger Jato, Solo com Delay).

Escolha o preset **antes** de clicar em Analisar: a análise corrige em cima do caráter do preset.

## Dicas por microfone

| Microfone | Preset/ajuste sugerido |
|---|---|
| **BM-800** | Perfil "BM-800" + preset *BM-800 Ajustado*. Corta a aspereza de 5–9 kHz e o "encaixotado". |
| **Hollyland Lark A1 (lapela)** | Perfil "Lark A1" + *Lapela Lark A1*. Remove a ressonância do peito e devolve presença. Liga a limpeza de ruído. |
| **Samsung S25 Ultra** | Perfil "S25 Ultra" + *Celular S25 Ultra*. Devolve corpo e suaviza o processamento do celular. |

## Perguntas frequentes

**O som atrasa quando eu gravo ouvindo o plugin.** O Milion tem ~72 ms de latência (afinação e limpeza de ruído trabalham à frente). A DAW compensa na mixagem; para gravar ouvindo, desligue o plugin durante a gravação.

**O Analisar ficou em "Ouvindo 0%".** Ele só ouve enquanto há som chegando na faixa. Dê play num trecho com voz.

**O Analisar disse "Tom incerto".** Ele ouve só a sua voz, sem os acordes. Se não tiver certeza, mantém o tom que você escolheu.

**Não ouço a prévia da afinação manual.** Grave a melodia de novo com esta versão e confira se o volume do Mac está aberto; a prévia sai direto pela saída padrão do sistema.
