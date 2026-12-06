# Roadmap: o que falta no Milion

Mapa do que ainda pode entrar, módulo por módulo. As referências de mercado usadas foram o **Melodyne 5** (edição de notas), o **VOXA** da Acustica Audio (cadeia vocal "pronta em um passo") e ferramentas de harmonia vocal.

**Prioridade:** 🔴 alta (muda o jogo para quem canta) · 🟠 média · 🟢 baixa / polimento
**Esforço:** P (pequeno, horas) · M (médio, 1–3 dias) · G (grande, semanas)

## ✅ Já feito

| Recurso | Onde fica | PR |
|---|---|---|
| **Modo "um botão"** | Aba **Simples**: 5 macros (Presença, Rouquidão, Espaço, Brilho, Controle) por cima de toda a cadeia, como o VOXA. | #8 |
| **Desfazer/Refazer no piano-roll** | Aba Afinação, modo manual: botões e Cmd+Z / Cmd+Shift+Z. | #9 |
| **Macros de correção** | "Corrigir centro" (com porcentagem) e Deriva, Vibrato, Volume e Formante por nota, nas notas selecionadas ou em todas. | #9 |
| **Vocal rider e de-breath** | Bloco **Nivelador e respiração** da aba Mix, antes do compressor. | #10 |
| **Harmonias automáticas** | Aba **Harmonias**: até 3 vozes no tom (3ª, 5ª, oitava...), com volume, pan, formante e humanizar; modo MIDI opcional. | #11 |
| **Windows e Linux** | VST3 e app independente; instaladores `.exe`/`.zip` (Windows) e `.tar.gz` (Linux) gerados pelo CI depois de cada merge na `main`. | #12, #18 |
| **EQ visual com analisador** | Aba **EQ**: 6 bandas livres arrastáveis, mais os EQs da aba Mix, com espectro antes/depois. | #13 |
| **Edição manual com gráficos** | Botão **Editar** nos blocos da aba Mix: gráficos arrastáveis (curva do compressor, gate, de-esser, delay, reverb, amp...). | #14 |
| **Modo de baixa latência** | Botão **Baixa latência** na barra de baixo: ~32 ms com afinação, 0 ms sem (era ~72 ms). | #15 |
| **Presets com as novidades** | Presets de voz já usam o Nivelador e o Abaixar respiração na medida do estilo; alguns usam o EQ visual. | #20 |
| **Meu microfone** | Menu do microfone na Entrada: **Novo microfone...** cria o seu, com a curva de 5 bandas arrastável no gráfico; renomear, excluir e reaproveitar em qualquer projeto. | #26 |
| **Interface reorganizada** | Mix em 5 colunas na ordem do sinal, nomes mais claros (Timbre, Rouquidão, Nivelador, Processado...), Amp só no Violão/Guitarra, cabeçalho em grupos e macros visíveis na Mix. | #19, #21, #22, #23 |

## 1. Afinação e voz (inspirado no Melodyne e em harmonizadores)

| Recurso | O que é | Prioridade | Esforço |
|---|---|---|---|
| **Tempo das notas** (Melodyne: posição e duração) | Arrastar a nota no tempo, esticar/encurtar, cortar e unir notas no piano-roll. Requer time-stretch por nota. | 🔴 | G |
| **Ferramentas por nota** | Ajustar por nota: **deriva de afinação** (pitch drift), **vibrato** (mais/menos), **formante**, **volume** e **transição** entre notas. | 🔴 | M |
| **Ferramenta de sibilância por nota** (Melodyne Studio) | Abaixar/realçar o "S" de uma sílaba específica. | 🟠 | M |
| **Detecção de acordes/tom pela música inteira** | Usar sidechain com o instrumental para acertar o tom (hoje só ouve a voz). | 🟠 | M |
| **Escala personalizada** | Escolher nota a nota quais notas são permitidas; escalas brasileiras e modais extras. | 🟢 | P |
| **Entrada MIDI para afinação** | Afinar para as notas que chegam por MIDI (efeito "T-Pain" controlado). | 🟢 | M |
| **ARA2** | Integração direta com a linha do tempo da DAW (sem precisar "Gravar melodia"); Logic, Studio One, Cubase, REAPER. | 🟠 | G |

## 2. Dinâmica

| Recurso | O que é | Prioridade | Esforço |
|---|---|---|---|
| **EQ dinâmico** | Bandas que só agem quando a frequência "salta" (ex.: estridência só nas notas altas). | 🟠 | M |
| **Compressor multibanda** | 3–4 bandas com compressão independente. | 🟠 | M |
| **Filtro no sidechain do compressor** (como no VOXA) | Compressor ignora graves ao detectar, para não "bombar" com o "p" e o grave. | 🟠 | P |
| **Ducking externo** | Abaixar a voz/violão quando outra faixa toca (sidechain da DAW). | 🟢 | P |

## 3. Cor e textura

| Recurso | O que é | Prioridade | Esforço |
|---|---|---|---|
| **Saturação com tipos** | Fita, válvula, transformador; com controle de mistura. | 🟠 | P |
| **Exciter / "sparkle"** (como o VOXA) | Realça os detalhes do topo e as nuances baixinhas da voz. | 🟠 | P |
| **Reverb com EQ e "freeze"** | EQ da cauda e congelar o reverb (pads). | 🟢 | P |
| **Delay multi-tap e com modulação** | Mais padrões rítmicos, swing, filtro com LFO. | 🟢 | P |
| **Efeito de rádio/telefone/megafone** | Filtros e saturação rápidos para efeitos. | 🟢 | P |

## 4. Violão e guitarra

| Recurso | O que é | Prioridade | Esforço |
|---|---|---|---|
| **Gabinete por IR (resposta ao impulso)** | Carregar IRs reais de caixas de guitarra e de corpo de violão. | 🔴 | M |
| **Simulador de corpo para piezo** | Faz o violão plugado soar microfonado. | 🔴 | M |
| **Pedais extras** | Wah/auto-wah, octaver, tremolo, compressor de pedal, boost. | 🟠 | M |
| **12 cordas / dobra de oitava** | Simula um violão de 12 cordas a partir do de 6. | 🟢 | M |
| **Supressor de microfonia** (ao vivo) | Detecta e corta frequências que realimentam. | 🟢 | M |
| **Afinador** | Afinador visual no próprio plugin. | 🟢 | P |

## 5. Inteligência e fluxo de trabalho

| Recurso | O que é | Prioridade | Esforço |
|---|---|---|---|
| **Comparação A/B** | Duas memórias para comparar ajustes. | 🔴 | P |
| **Navegador de presets** | Busca, favoritos, tags por estilo, prévia rápida. | 🟠 | M |
| **Medidor de loudness (LUFS) e true peak** | Medidores padrão de mercado na saída. | 🟠 | P |
| **Referência com stem separation** | Separar a voz de uma música completa antes de comparar. | 🟢 | G |
| **Presets em JSON** | Para a comunidade criar e compartilhar presets. | 🟢 | P |

## 6. Plataforma e distribuição

| Recurso | O que é | Prioridade | Esforço |
|---|---|---|---|
| **Assinatura e notarização Apple** | Instalador sem o aviso de "desenvolvedor não identificado" (precisa da conta Apple Developer). | 🔴 | P |
| **Interface em inglês** | Tradução com troca de idioma. | 🟢 | M |
| **Otimização de CPU** | SIMD nos filtros, desligar módulos sem uso por completo. | 🟢 | M |

## Próximos passos sugeridos

1. **Assinatura/notarização Apple** quando houver conta Apple Developer (o instalador de Windows também pode ganhar assinatura).
2. **Comparação A/B**: rápido e muito útil para decidir entre ajustes.
3. **Ferramentas por nota** e **tempo das notas** no piano-roll: o próximo passo rumo ao Melodyne.
4. **Gabinete por IR** e **simulador de corpo para piezo** no violão.
5. **Medidor de loudness (LUFS)** e **filtro no sidechain do compressor**.
