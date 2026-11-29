# Roadmap: o que falta no Milion

Mapa do que ainda pode entrar, módulo por módulo. As referências de mercado usadas foram o **Melodyne 5** (edição de notas), o **VOXA** da Acustica Audio (cadeia vocal "pronta em um passo") e ferramentas de harmonia vocal.

**Prioridade:** 🔴 alta (muda o jogo para quem canta) · 🟠 média · 🟢 baixa / polimento
**Esforço:** P (pequeno, horas) · M (médio, 1–3 dias) · G (grande, semanas)

## 1. Afinação e voz (inspirado no Melodyne e em harmonizadores)

| Recurso | O que é | Prioridade | Esforço |
|---|---|---|---|
| **Vozes extras automáticas (harmonias)** | Gera 2ª, 3ª e 4ª vozes a partir da voz principal: intervalos **diatônicos** no tom (3ª acima/abaixo, 5ª, oitava), cada voz com volume, pan, formante, leve atraso e desafinação próprios para soar como outra pessoa cantando. Modo **MIDI** opcional (as notas do teclado definem as vozes). | 🔴 | G |
| **Tempo das notas** (Melodyne: posição e duração) | Arrastar a nota no tempo, esticar/encurtar, cortar e unir notas no piano-roll. Requer time-stretch por nota. | 🔴 | G |
| **Ferramentas por nota** | Ajustar por nota: **deriva de afinação** (pitch drift), **vibrato** (mais/menos), **formante**, **volume** e **transição** entre notas. | 🔴 | M |
| **Macros de correção** | "Corrigir centro" e "Corrigir deriva" em todas as notas de uma vez, com porcentagem. | 🟠 | P |
| **Desfazer/Refazer na edição** | Histórico de edições no piano-roll (Cmd+Z / Cmd+Shift+Z). | 🔴 | P |
| **Ferramenta de sibilância por nota** (Melodyne Studio) | Abaixar/realçar o "S" de uma sílaba específica. | 🟠 | M |
| **Detecção de acordes/tom pela música inteira** | Usar sidechain com o instrumental para acertar o tom (hoje só ouve a voz). | 🟠 | M |
| **Escala personalizada** | Escolher nota a nota quais notas são permitidas; escalas brasileiras e modais extras. | 🟢 | P |
| **Entrada MIDI para afinação** | Afinar para as notas que chegam por MIDI (efeito "T-Pain" controlado). | 🟢 | M |
| **Modo de baixa latência** | Janela menor no afinador e sem redução espectral, para gravar ouvindo o efeito. | 🔴 | M |
| **ARA2** | Integração direta com a linha do tempo da DAW (sem precisar "Gravar melodia"); Logic, Studio One, Cubase, REAPER. | 🟠 | G |

## 2. Dinâmica

| Recurso | O que é | Prioridade | Esforço |
|---|---|---|---|
| ✅ **Vocal rider** (nivelador por sílaba) | Feito: bloco "Rider e respiração". Sobe e desce o volume antes do compressor, como um engenheiro no fader. | 🔴 | M |
| ✅ **De-breath** | Feito: bloco "Rider e respiração". Detecta respirações e abaixa (ou realça) automaticamente. | 🔴 | M |
| **EQ dinâmico** | Bandas que só agem quando a frequência "salta" (ex.: estridência só nas notas altas). | 🟠 | M |
| **Compressor multibanda** | 3–4 bandas com compressão independente. | 🟠 | M |
| **Filtro no sidechain do compressor** (como no VOXA) | Compressor ignora graves ao detectar, para não "bombar" com o "p" e o grave. | 🟠 | P |
| **Ducking externo** | Abaixar a voz/violão quando outra faixa toca (sidechain da DAW). | 🟢 | P |

## 3. Cor e textura

| Recurso | O que é | Prioridade | Esforço |
|---|---|---|---|
| **EQ visual com analisador** | Curva arrastável com espectro ao vivo no fundo, como os EQs de estúdio. | 🔴 | M |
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
| **Modo "um botão"** (como o VOXA) | Uma tela simples com 4–6 macros (Presença, Rouquidão, Espaço, Brilho, Controle) por cima da cadeia completa. | 🔴 | M |
| **Comparação A/B** | Duas memórias para comparar ajustes. | 🔴 | P |
| **Navegador de presets** | Busca, favoritos, tags por estilo, prévia rápida. | 🟠 | M |
| **Medidor de loudness (LUFS) e true peak** | Medidores padrão de mercado na saída. | 🟠 | P |
| **Referência com stem separation** | Separar a voz de uma música completa antes de comparar. | 🟢 | G |
| **Presets em JSON** | Para a comunidade criar e compartilhar presets. | 🟢 | P |

## 6. Plataforma e distribuição

| Recurso | O que é | Prioridade | Esforço |
|---|---|---|---|
| **Assinatura e notarização Apple** | Instalador sem o aviso de "desenvolvedor não identificado" (precisa da conta Apple Developer). | 🔴 | P |
| **Windows e Linux (VST3)** | Compilar e testar no Windows e no Linux; adicionar os dois builds ao CI, junto do build do macOS. | 🟠 | M |
| **Interface em inglês** | Tradução com troca de idioma. | 🟢 | M |
| **Otimização de CPU** | SIMD nos filtros, desligar módulos sem uso por completo. | 🟢 | M |

## Próximos passos sugeridos

1. **Vozes extras automáticas** (harmonias): o pedido mais forte e o maior diferencial.
2. **Desfazer/Refazer no piano-roll** e **macros de correção**: rápidos e muito úteis.
3. **Modo de baixa latência**: para gravar ouvindo o efeito.
4. ✅ **Vocal rider + de-breath**: o "mixador automático" de voz (feito).
5. **EQ visual com analisador** e **modo "um botão"**.
6. **Assinatura/notarização** quando houver conta Apple Developer.
7. **Builds para Windows e Linux** no CI.
