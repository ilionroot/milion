<h1 align="center">🔥 Milion</h1>

<p align="center">
  <b>Processador de voz e violão</b> · Audio Unit · VST3 · App independente · macOS, Windows e Linux<br>
  Limpeza, afinação automática e manual, harmonias, compressão, nivelador, de-esser, EQ visual, rouquidão,<br>
  amp de guitarra, modulação, delay e reverb, com presets brasileiros (MPB, R&B, Soul, Intimista e muito mais).
</p>

<p align="center">
  <a href="https://github.com/ilionroot/milion/actions/workflows/build.yml"><img alt="Build" src="https://github.com/ilionroot/milion/actions/workflows/build.yml/badge.svg"></a>
  <a href="LICENSE"><img alt="Licença: AGPL v3" src="https://img.shields.io/badge/licen%C3%A7a-AGPL%20v3-orange"></a>
  <img alt="Plataformas" src="https://img.shields.io/badge/macOS%20%7C%20Windows%20%7C%20Linux-lightgrey">
  <img alt="Formatos" src="https://img.shields.io/badge/formatos-AU%20%7C%20VST3%20%7C%20App-blue">
</p>

<p align="center"><img src="docs/images/mix.png" alt="Aba Mix do Milion: blocos em 5 colunas na ordem da cadeia" width="900"></p>

---

## ✨ O que ele faz

| | |
|---|---|
| 🎙️ **Feito para voz e violão** | Chave **Voz / Violão/Guitarra / Voz e violão** no topo (o terceiro é para os dois gravados juntos no mesmo microfone, como num vídeo de celular). Cada modo tem seus presets e sua análise automática. |
| 📱 **Também no celular** | App Android: grave o vídeo, escolha o modo e o preset, toque em Mixar e salve na galeria. Detalhes em [Milion no celular](Mobile/Android/README.md). |
| 🪄 **Modo "um botão"** | Aba **Simples**: cinco botões grandes (Presença, Rouquidão, Espaço, Brilho, Controle) que mexem na cadeia inteira de uma vez, por cima do preset. |
| 🧠 **Botão Analisar** | Ouve 10 s da faixa e ajusta sozinho filtro de graves, ressonâncias (abafado, nasal, boom), de-esser, compressor, ruído e até o tom da afinação. Tem **Desfazer**. |
| 🎚️ **Referência** | Carregue o áudio de uma voz ou violão com o som que você quer: o Milion compara com a sua faixa e cria um EQ de 27 faixas, além de ajustar compressão, ambiente, largura e "S" para chegar perto. |
| ✂️ **Separar voz e violão (IA)** | Aba **Separar**: abre uma gravação com voz e violão juntos e divide em duas faixas com IA (BS-RoFormer), no seu computador. Toque as duas com volume, mudo e solo, leve a voz para a **Afinação** (com o violão junto na prévia) e exporte a voz afinada e a mix. |
| 🎯 **Afinação automática e manual** | Tom e escala, velocidade, humanizar, tolerância, vibrato, formante. No modo manual você grava a melodia e arrasta as notas num piano-roll, com **Desfazer/Refazer**, o macro **Corrigir centro** e **prévia** que toca direto na saída do computador. |
| 🎶 **Harmonias automáticas** | Até 3 vozes extras no tom (3ª, 5ª, oitava...), cada uma com volume, pan, formante e humanizar. Modo MIDI opcional: as notas do teclado definem as vozes. |
| 🎚️ **Estúdio: telas dedicadas** | Aba **Estúdio** com telas grandes para EQ, afinação, compressor, de-esser, delay e reverb, na ordem do som. Mesmos ajustes da aba Mix, com histórico e medidores ao vivo. |
| 📈 **EQ visual com analisador** | Estúdio, tela **EQ**: arraste os pontos sobre o espectro ao vivo (antes e depois), com 6 bandas livres (que podem ser dinâmicas) e os EQs da aba Mix no mesmo gráfico. |
| ✋ **Edição manual com gráficos** | **Ícone de gráfico** em cada bloco da aba Mix: curva do compressor, gate, de-esser, repetições do delay, cauda do reverb, saturação do amp... tudo arrastável. |
| ⏱️ **Baixa latência para gravar** | Um botão na barra de baixo reduz a latência de ~74 ms para ~32 ms (com afinação) ou 0 ms (sem), para gravar ouvindo o efeito. |
| 🛡️ **Nunca estoura** | Botão **Proteção** sempre à vista: limitador true peak no fim de tudo, com luz que avisa quando está segurando ou quando estourou. |
| 🔥 **Rouquidão** | Saturação só na faixa da aspereza vocal: realça a voz rouca sem distorcer o resto. |
| 🧹 **Limpeza inteligente** | Filtro de graves, anti-pop, anti-zumbido, redução de ruído espectral que aprende sozinha (ou com o botão Aprender) e gate adaptativo. |
| 🎛️ **Dinâmica e cor** | Compressor com 6 estilos (Limpo, Óptico, Vintage, FET, Bus/Glue, Limitador), de-esser relativo, nivelador (vocal rider) e de-breath, EQ corretivo e de timbre, punch paralelo. |
| 🎸 **Som de guitarra** | Simulador de amp (Limpo, Crunch, Overdrive, Distorção, Fuzz) com gabinete 1x12 / 4x12 ou o seu arquivo IR de gabinete. |
| 🌊 **Espaço e movimento** | Modulação (Chorus, Flanger, Phaser, Vibrato), Delay (Digital, Fita, Analógico, Reverso) e Reverb com decaimento separado para graves e agudos (Plate, Sala, Hall, Câmara, Ambiente, Catedral, Mola, Shimmer, Gated). |
| 🎤 **Seu microfone** | Perfis de correção para BM-800, lapela Hollyland Lark A1 e Samsung S25 Ultra, ou **crie o seu** desenhando a curva no gráfico; violão de aço ou nylon, microfonado ou plugado. |
| ⓘ **Explica tudo** | Cada bloco tem um botão ⓘ e cada controle uma dica, em português simples. |

<table>
  <tr>
    <td><img src="docs/images/simples.png" alt="Aba Simples com as cinco macros"></td>
    <td><img src="docs/images/editar.png" alt="Edição manual da rouquidão"></td>
  </tr>
  <tr>
    <td align="center"><sub>Aba Simples: cinco botões que mexem na cadeia inteira</sub></td>
    <td align="center"><sub>Gráfico do bloco: faixa e curva da rouquidão arrastáveis</sub></td>
  </tr>
  <tr>
    <td colspan="2"><img src="docs/images/estudio-compressor.png" alt="Estúdio: tela do compressor"></td>
  </tr>
  <tr>
    <td colspan="2" align="center"><sub>Estúdio: tela do compressor com estilos, histórico e medidores</sub></td>
  </tr>
  <tr>
    <td><img src="docs/images/eq-visual.png" alt="EQ visual com analisador"></td>
    <td><img src="docs/images/estudio-reverb.png" alt="Estúdio: tela do reverb"></td>
  </tr>
  <tr>
    <td align="center"><sub>Estúdio, EQ: pontos arrastáveis sobre o espectro ao vivo</sub></td>
    <td align="center"><sub>Estúdio, Reverb: cauda, filtros e os 9 tipos de espaço</sub></td>
  </tr>
  <tr>
    <td><img src="docs/images/estudio-deesser.png" alt="Estúdio: tela do de-esser"></td>
    <td><img src="docs/images/estudio-delay.png" alt="Estúdio: tela do delay"></td>
  </tr>
  <tr>
    <td align="center"><sub>Estúdio, De-esser: faixa do "S", modo e redução ao vivo</sub></td>
    <td align="center"><sub>Estúdio, Delay: repetições no tempo, filtros e os 4 tipos</sub></td>
  </tr>
  <tr>
    <td><img src="docs/images/afinacao.png" alt="Afinação manual com as notas gravadas"></td>
    <td><img src="docs/images/harmonias.png" alt="Aba Harmonias com três vozes"></td>
  </tr>
  <tr>
    <td align="center"><sub>Estúdio, Afinação: automático ou nota por nota</sub></td>
    <td align="center"><sub>Aba Harmonias: até 3 vozes extras no tom</sub></td>
  </tr>
  <tr>
    <td><img src="docs/images/separar.png" alt="Aba Separar com as faixas Voz e Violão"></td>
    <td><img src="docs/images/separar-afinacao.png" alt="Voz separada na Afinação com o violão junto"></td>
  </tr>
  <tr>
    <td align="center"><sub>Aba Separar: voz e violão em duas faixas, com IA</sub></td>
    <td align="center"><sub>A voz separada na Afinação, com o violão junto na prévia</sub></td>
  </tr>
  <tr>
    <td><img src="docs/images/violao.png" alt="Modo Violão/Guitarra com o bloco Amp"></td>
    <td><img src="docs/images/ajuda.png" alt="Balão de ajuda de um bloco"></td>
  </tr>
  <tr>
    <td align="center"><sub>Modo Violão/Guitarra: aparece o Amp, presets de aço, nylon e guitarra</sub></td>
    <td align="center"><sub>Botão ⓘ: explicação de cada bloco</sub></td>
  </tr>
</table>

## 📦 Instalação

Baixe o arquivo do seu sistema na página de [Releases](https://github.com/ilionroot/milion/releases) (ou no artefato da última execução do [CI](https://github.com/ilionroot/milion/actions)) e reinicie a sua DAW depois de instalar.

| Sistema | Arquivo | Como instalar |
|---|---|---|
| **macOS 11+** (Apple Silicon e Intel) | `Milion-x.y.z.pkg` | Abra o `.pkg` e escolha **Audio Unit** (GarageBand, Logic), **VST3** e/ou o **app independente**. No GarageBand: *Plug-ins › Audio Units › Milion Audio › Milion*. |
| **Windows 10/11** (64 bits) | `Milion-x.y.z-Windows-x64.exe` | Rode o instalador. O VST3 vai para `C:\Program Files\Common Files\VST3` e o app para o menu Iniciar. Prefere sem instalador? Use o `.zip` e copie o `Milion.vst3` para essa mesma pasta. |
| **Linux** (x86_64) | `Milion-x.y.z-Linux-x86_64.tar.gz` | Extraia e rode `./instalar.sh` (sem sudo). O VST3 vai para `~/.vst3` e o app para `~/.local/bin`, com atalho no menu. |
| **Android 8+** (celular) | `Milion-x.y.z-Android.apk` | Abra o `.apk` no celular e permita instalar desta fonte. O app grava o vídeo (ou abre um da galeria) e mixa o áudio com o mesmo motor do plugin. Veja [Milion no celular](Mobile/Android/README.md). |

> **O macOS reclamou que o instalador "não pode ser aberto"?** O pacote ainda não tem assinatura de desenvolvedor da Apple. Clique com o botão direito no `.pkg` › **Abrir** › **Abrir**, ou vá em *Ajustes do Sistema › Privacidade e Segurança › Abrir Mesmo Assim*.
>
> **Não quer aprovar a cada versão nova?** No Terminal, rode `curl -fsSL https://raw.githubusercontent.com/ilionroot/milion/main/scripts/atualizar_milion_macos.sh | bash`. Ele baixa a release mais recente pelo próprio Terminal (download que o macOS não coloca em quarentena), instala o `.pkg` e confere o Audio Unit com o `auval`. Pede a senha do Mac uma vez e não desliga o Gatekeeper.
>
> **O Windows mostrou "O Windows protegeu o computador"?** O instalador também não é assinado. Clique em **Mais informações › Executar assim mesmo**.
>
> O formato **Audio Unit** só existe no macOS. No Windows e no Linux o Milion vem como **VST3** e **app independente**.

## 🚀 Começando em 1 minuto

1. Coloque o Milion na faixa de voz (ou de violão) e escolha **Voz**, **Violão/Guitarra** ou **Voz e violão** (os dois no mesmo microfone) no topo.
2. Escolha um preset, por exemplo **Rouco Presente**, **Soul Carioca (estilo Os Garotin)** ou **Guitarra · Indie com Chorus**.
3. Dê play num trecho com voz e clique em **Analisar**. Não gostou? Clique em **Desfazer ajuste**.
4. Ajuste por ouvido: o jeito mais rápido são os cinco botões da aba **Simples**. Para ir fundo, use a aba **Mix** (e o ícone de gráfico de cada bloco) ou a aba **EQ**. Na dúvida, clique no **ⓘ** de cada bloco.
5. Vai gravar ouvindo o efeito no fone? Ligue **Baixa latência** na barra de baixo.

Guia completo: **[docs/GUIA_DO_USUARIO.md](docs/GUIA_DO_USUARIO.md)**. O que já foi feito e o que vem por aí: **[docs/ROADMAP.md](docs/ROADMAP.md)**.

## 🛠️ Compilar a partir do código

Precisa de CMake 3.22+ e Ninja. O JUCE é baixado automaticamente.

- **macOS 11+:** Xcode com a licença aceita.
- **Windows:** Visual Studio 2022 ou mais novo, com "Desenvolvimento para desktop com C++". Rode os comandos no *Developer PowerShell*.
- **Linux:** `sudo apt install build-essential ninja-build libasound2-dev libjack-jackd2-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev libfreetype-dev libfontconfig1-dev libgl1-mesa-dev` (ou os equivalentes da sua distribuição).

```bash
git clone https://github.com/ilionroot/milion.git
cd milion
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target Milion_VST3 Milion_Standalone   # no macOS, acrescente Milion_AU
scripts/make_installer.sh          # macOS: gera dist/Milion-<versão>.pkg
scripts/atualizar_milion_macos.sh  # macOS: baixa e instala a release mais recente
scripts/package_linux.sh           # Linux: gera dist/Milion-<versão>-Linux-x86_64.tar.gz
```

No Windows, o instalador `.exe` sai do [Inno Setup 6](https://jrsoftware.org/isinfo.php): `iscc /DVersao=1.1.0 installer\windows\Milion.iss`.

Quer contribuir? Leia o **[guia de desenvolvimento](docs/DESENVOLVIMENTO.md)**: arquitetura, cadeia de áudio, como adicionar parâmetros, módulos e presets, testes e como fazer releases.

## 📄 Licença

Milion é software livre sob a **[GNU AGPL v3](LICENSE)**. Ele usa o framework [JUCE](https://juce.com) na sua licença AGPLv3; distribuir uma versão de código fechado exigiria uma licença comercial do JUCE.

A separação de voz usa os pesos do modelo BS-RoFormer *model_bs_roformer_ep_317_sdr_12.9755* (treinado por viperx e distribuído pelo projeto [Ultimate Vocal Remover](https://github.com/Anjok07/ultimatevocalremovergui)), convertidos para o formato do Milion com `Tools/separacao/converter_modelo.py`. O arquivo é baixado na primeira separação; ele não faz parte do instalador.

Os presets "estilo …" são inspirados em estéticas de produção e não têm relação oficial com os artistas citados.
