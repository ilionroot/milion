<h1 align="center">🔥 Milion</h1>

<p align="center">
  <b>Processador de voz e violão</b> · Audio Unit · VST3 · App independente<br>
  Limpeza, afinação automática e manual, compressão, de-esser, textura de rouquidão, amp de guitarra,<br>
  modulação, delay e reverb, com presets brasileiros (MPB, R&B, Soul, Intimista e muito mais).
</p>

<p align="center">
  <a href="https://github.com/ilionroot/milion/actions/workflows/build.yml"><img alt="Build" src="https://github.com/ilionroot/milion/actions/workflows/build.yml/badge.svg"></a>
  <a href="LICENSE"><img alt="Licença: AGPL v3" src="https://img.shields.io/badge/licen%C3%A7a-AGPL%20v3-orange"></a>
  <img alt="macOS" src="https://img.shields.io/badge/macOS-11%2B-lightgrey">
  <img alt="Formatos" src="https://img.shields.io/badge/formatos-AU%20%7C%20VST3%20%7C%20App-blue">
</p>

<p align="center"><img src="docs/images/mix.jpg" alt="Tela principal do Milion" width="900"></p>

---

## ✨ O que ele faz

| | |
|---|---|
| 🎙️ **Feito para voz e violão** | Chave **Voz / Violão** no topo. Cada modo tem seus presets e sua análise automática. |
| 🧠 **Botão Analisar** | Ouve 10 s da faixa e ajusta sozinho filtro de graves, ressonâncias (abafado, nasal, boom), de-esser, compressor, ruído e até o tom da afinação. Tem **Desfazer**. |
| 🎚️ **Referência** | Carregue o áudio de uma voz ou violão com o som que você quer: o Milion compara com a sua faixa e cria um EQ de 27 faixas, além de ajustar compressão, ambiente, largura e "S" para chegar perto. |
| 🎯 **Afinação automática e manual** | Tom e escala, velocidade, humanizar, tolerância, vibrato, formante. No modo manual você grava a melodia e arrasta as notas num piano-roll, com **prévia** que toca direto na saída do computador. |
| 🎶 **Harmonias automáticas** | Até 3 vozes extras no tom (3ª, 5ª, oitava...), cada uma com volume, pan, formante e humanizar. Modo MIDI opcional: as notas do teclado definem as vozes. |
| 🔥 **Textura / rouquidão** | Saturação só na faixa da aspereza vocal: realça a voz rouca sem distorcer o resto. |
| 🧹 **Limpeza inteligente** | Filtro de graves, anti-pop, anti-zumbido, redução de ruído espectral que aprende sozinha e gate adaptativo. |
| 🎛️ **Dinâmica e cor** | Compressor com 6 estilos (Limpo, Óptico, Vintage, FET, Bus/Glue, Limitador), de-esser relativo, vocal rider e de-breath, EQ corretivo e de tom, punch paralelo. |
| 🎸 **Som de guitarra** | Simulador de amp (Limpo, Crunch, Overdrive, Distorção, Fuzz) com gabinete 1x12 / 4x12. |
| 🌊 **Espaço e movimento** | Modulação (Chorus, Flanger, Phaser, Vibrato), Delay (Digital, Fita, Analógico, Reverso) e Reverb FDN (Plate, Sala, Hall, Câmara, Ambiente, Catedral, Mola, Shimmer, Gated). |
| 🎤 **Seu microfone** | Perfis de correção para BM-800, lapela Hollyland Lark A1 e Samsung S25 Ultra; violão de aço ou nylon, microfonado ou plugado. |
| ⓘ **Explica tudo** | Cada bloco tem um botão ⓘ e cada controle uma dica, em português simples. |

<table>
  <tr>
    <td><img src="docs/images/afinacao.jpg" alt="Afinação manual"></td>
    <td><img src="docs/images/ajuda.jpg" alt="Ajuda em cada bloco"></td>
  </tr>
  <tr>
    <td align="center"><sub>Aba Afinação: automático ou nota por nota</sub></td>
    <td align="center"><sub>Botão ⓘ: explicação de cada bloco</sub></td>
  </tr>
  <tr>
    <td colspan="2"><img src="docs/images/presets-violao.jpg" alt="Presets de violão"></td>
  </tr>
  <tr>
    <td colspan="2" align="center"><sub>Modo Violão: presets de aço, nylon e "som de guitarra"</sub></td>
  </tr>
</table>

## 📦 Instalação

1. Baixe o instalador **`Milion-x.y.z.pkg`** na página de [Releases](https://github.com/ilionroot/milion/releases) (ou no artefato da última execução do [CI](https://github.com/ilionroot/milion/actions)).
2. Abra o `.pkg` e escolha o que instalar: **Audio Unit** (GarageBand, Logic), **VST3** (REAPER, Ableton, Studio One…) e/ou o **app independente**.
3. Reinicie a sua DAW. No GarageBand: *Plug-ins › Audio Units › Milion Audio › Milion*.

> **O macOS reclamou que o instalador "não pode ser aberto"?** O pacote ainda não tem assinatura de desenvolvedor da Apple. Clique com o botão direito no `.pkg` › **Abrir** › **Abrir**, ou vá em *Ajustes do Sistema › Privacidade e Segurança › Abrir Mesmo Assim*.

## 🚀 Começando em 1 minuto

1. Coloque o Milion na faixa de voz (ou de violão) e escolha **Voz** ou **Violão/Guitarra** no topo.
2. Escolha um preset, por exemplo **Rouco Presente**, **Soul Carioca (estilo Os Garotin)** ou **Guitarra · Indie com Chorus**.
3. Dê play num trecho com voz e clique em **Analisar**. Não gostou? Clique em **Desfazer**.
4. Ajuste por ouvido. Na dúvida, clique no **ⓘ** de cada bloco.

Guia completo: **[docs/GUIA_DO_USUARIO.md](docs/GUIA_DO_USUARIO.md)**.

## 🛠️ Compilar a partir do código

Precisa de macOS 11+, Xcode (com a licença aceita) e CMake 3.22+. O JUCE é baixado automaticamente.

```bash
git clone https://github.com/ilionroot/milion.git
cd milion
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target Milion_AU Milion_VST3 Milion_Standalone
scripts/make_installer.sh          # gera dist/Milion-<versão>.pkg
```

Quer contribuir? Leia o **[guia de desenvolvimento](docs/DESENVOLVIMENTO.md)**: arquitetura, cadeia de áudio, como adicionar parâmetros, módulos e presets, testes e como fazer releases.

## 📄 Licença

Milion é software livre sob a **[GNU AGPL v3](LICENSE)**. Ele usa o framework [JUCE](https://juce.com) na sua licença AGPLv3; distribuir uma versão de código fechado exigiria uma licença comercial do JUCE.

Os presets "estilo …" são inspirados em estéticas de produção e não têm relação oficial com os artistas citados.
