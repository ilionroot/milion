# Guia de desenvolvimento

Tudo o que você precisa para compilar, entender e continuar o Milion.

- [Ambiente](#ambiente)
- [Estrutura do projeto](#estrutura-do-projeto)
- [Arquitetura e cadeia de áudio](#arquitetura-e-cadeia-de-áudio)
- [Regras do código em tempo real](#regras-do-código-em-tempo-real)
- [Receitas](#receitas)
- [Testes](#testes)
- [CI, instalador e releases](#ci-instalador-e-releases)
- [Limitações conhecidas e próximos passos](#limitações-conhecidas-e-próximos-passos)

## Ambiente

- **CMake 3.22+** e, de preferência, **Ninja**, mais o compilador do seu sistema:
  - **macOS 11+:** **Xcode** com a licença aceita (`sudo xcodebuild -license accept`);
  - **Windows 10/11:** **Visual Studio 2022+** com "Desenvolvimento para desktop com C++" (rode o CMake no *Developer PowerShell* para o Ninja achar o `cl`);
  - **Linux:** GCC 11+ ou Clang 14+ e as bibliotecas do JUCE: `sudo apt install ninja-build libasound2-dev libjack-jackd2-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev libfreetype-dev libfontconfig1-dev libgl1-mesa-dev`.
- O **JUCE 8.0.17** é baixado automaticamente pelo CMake (`FetchContent`). Para trabalhar offline, coloque uma cópia em `deps/JUCE` e o CMake usa ela.

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target Milion_AU Milion_VST3 Milion_Standalone MilionRender   # fora do macOS, sem o Milion_AU
```

O código precisa compilar nas três plataformas: use só JUCE e a biblioteca padrão (nada de APIs do macOS), e não dependa de caminhos fixos (use `juce::File::getSpecialLocation`). O `CMakeLists.txt` liga `/utf-8` no MSVC para os acentos do `"texto"_u` e usa o runtime estático, para o plugin não depender do "Visual C++ Redistributable".

Os produtos ficam em `build/Milion_artefacts/Release/{AU,VST3,Standalone}`. Onde instalar para testar: no Windows, `C:\Program Files\Common Files\VST3`; no Linux, `~/.vst3`. No macOS, copie para `~/Library/Audio/Plug-Ins/Components` (AU) e `~/Library/Audio/Plug-Ins/VST3`, e rode `killall -9 AudioComponentRegistrar`. **A DAW precisa ser reiniciada** para carregar uma versão nova do binário.

## Estrutura do projeto

```
CMakeLists.txt            # alvos do plugin e da ferramenta de testes; baixa o JUCE
Source/
  Parameters.h/.cpp       # IDs, faixas e formatos de todos os parâmetros; perfis de microfone/violão; escalas
  PluginProcessor.h/.cpp  # cadeia de áudio, latência, estado, Analisar/Desfazer, prévia
  PluginEditor.h/.cpp     # janela: cabeçalho, aba Mix, Afinação, Harmonias e Referência
  Presets.h/.cpp          # presets de fábrica (por categoria) e presets do usuário
  Text.h                  # literal "texto"_u para strings UTF-8 com acento
  dsp/
    Biquad.h              # filtros RBJ, seguidor de envelope
    Dynamics.h            # compressor (6 estilos), de-esser, gate adaptativo, nivelador, anti-pop, limitador true peak (proteção)
    Rider.h               # vocal rider (nivelador por sílaba) e de-breath (detecção de respirações)
    Denoiser.h            # redução de ruído espectral (STFT 1024/256, rastreio de mínimo)
    Pitch.h               # YIN, PSOLA, lógica de correção, notas e gravação da melodia
    Preview.h             # prévia da afinação manual tocando direto na saída do sistema
    Effects.h             # textura (ADAA), doubler, modulação, delay, reverb (FDN de 16 linhas com decaimento por faixa + plate de Dattorro), EQs de perfil, anti-zumbido
    Amp.h                 # simulador de amp (oversampling 4x) e gabinete
    Assistant.h           # análise do botão Analisar (espectro, tom, sibilância, ruído)
    KeyDetect.h           # detecção de tom: notas da voz ou cromagrama do violão, escala e candidatas
    Match.h               # Referência: retrato sonoro, curva de correspondência e EQ de 27 faixas
    VisualEq.h            # EQ visual: bandas livres com transições suaves (arrastar sem estalos)
    Spectrum.h            # analisador: ponto de escuta sem travas (áudio -> interface) e FFT em escala log
    Macros.h              # modo "um botão": como as 5 macros somam por cima dos parâmetros
  ui/
    Widgets.h             # look & feel, botões giratórios, painéis, ⓘ
    Help.h                # textos de ajuda (blocos e controles), com a versão do modo Violão/Guitarra
    WindowSize.h          # tamanho da janela: limites, último tamanho usado (arquivo do usuário)
    PitchEditor.h/.cpp    # piano-roll da afinação manual
    MatchGraph.h          # gráfico da aba Referência
    ModuleGraphs.h        # edição manual: gráficos arrastáveis dos módulos (entrada, limpeza, compressor, gate, de-esser, delay, reverb, modulação, amp, textura, punch/doubler, saída) e a tela de edição manual (aberta pelo ícone de gráfico)
    EqGraph.h             # gráfico do EQ (Estúdio): pontos arrastáveis (bandas livres + EQs da aba Mix) e espectro
    OneKnobPage.h         # aba Simples (modo "um botão")
    Studio.h              # aba Estúdio: faixa Cadeia, telas dos módulos, ladrilhos de escolha, histórico e medidores
    SeparatePage.h        # aba Separar: faixas Voz e Violão (forma de onda, volume, mudo, solo) e botões
  SeparationSession.h/.cpp # aba Separar: baixar o modelo, separar numa thread, gravar/abrir as faixas, tocar
  dsp/Separation.h/.cpp   # rede BS-RoFormer (só inferência), STFT/iSTFT, emendas e troca de taxa
  dsp/SeparationKernel*.cpp # multiplicação de matrizes (genérica e AVX2/FMA; no Mac usa o Accelerate)
Tools/Render.cpp          # MilionRender: renderiza um WAV pela cadeia (testes offline)
Tools/separacao/          # converter o modelo (.ckpt -> .msep) e gerar a referência do teste da separação
Tools/Shots.cpp           # MilionRender shots: gera as capturas de tela de docs/images
scripts/make_installer.sh # gera dist/Milion-<versão>.pkg
installer/                # distribution.xml e recursos do instalador
.github/workflows/        # CI
```

## Arquitetura e cadeia de áudio

O processamento acontece em `MilionProcessor::processBlock`, em sub-blocos de até `maxBlock` amostras, sempre em **estéreo interno** (entrada mono é duplicada):

```mermaid
flowchart LR
  IN[Entrada + ganho] --> AL[Ganho automático] --> HPF[Corte de graves] --> POP[Anti-pop] --> HUM[Anti-zumbido]
  HUM --> DN[Redução de ruído<br/>latência fixa] --> GATE[Gate] --> MIC[Perfil mic/violão]
  MIC --> PITCH[Afinação PSOLA<br/>latência fixa] --> DRY[[cópia seca do Processado]] --> HARM[Harmonias] --> EQC[EQ corretivo] --> BR[De-breath] --> RIDER[Vocal rider] --> COMP[Compressor]
  COMP --> AMP[Amp] --> TONE[EQ de tom] --> VEQ[EQ visual<br/>+ analisador] --> GRIT[Textura] --> DS[De-esser] --> PUNCH[Punch] --> MOD[Modulação] --> DBL[Doubler]
  DBL --> DLY[Delay] & RVB[Reverb]
  DLY --> OUT[Largura + mix geral + saída] --> LIM[Proteção: limitador true peak<br/>antecipação 1,5 ms]
  RVB --> OUT
```

- **Latência constante.** O redutor de ruído (1024 amostras) e o afinador (~2150 amostras a 44,1 kHz) ficam **sempre** no caminho; quando desligados, linhas de atraso equivalentes mantêm o alinhamento. `setLatencySamples` informa a DAW. O caminho seco do "Processado" (`mix`) é copiado logo depois da afinação (e do `mainGate` do "só harmonias"); dali até o mix nada tem latência, então não precisa de atraso. A Saída vem depois do mix.
- **Baixa latência** (`setLowLatency`, fora do APVTS para não mudar com presets nem com Voz/Violão; salvo no estado como `baixaLatencia`). Há dois `PitchEngine` prontos: o normal e o `pitchLow` (`prepare (sr, true)`: YIN a ~11 kHz com integração mínima de 96 amostras, voz a partir de 100 Hz, salto de 64 amostras, ~1430 amostras a 44,1 kHz). O redutor de ruído sai do caminho. Com a afinação desligada a latência é 0. `latencyFor (baixa, afinação)` calcula o valor; a troca acontece entre blocos, sem alocar, e a DAW é avisada pela thread de mensagens (`AsyncUpdater`).
- **Parâmetros** ficam num `AudioProcessorValueTreeState`. `updateModules()` lê todos no início de cada bloco e reconfigura os módulos (coeficientes de filtro etc.).
- **Vocal rider e de-breath** (`dsp/Rider.h`), sem latência. O de-breath compara duas bandas (320 Hz, corpo da voz, e 3,5 kHz, sopro) e o nível com o nível aprendido do canto: respiração é som acima do piso de ruído, bem abaixo do canto e sem grave. Ele marca as amostras de respiração numa máscara que o rider usa para não subi-las. O rider mede o RMS na faixa de 150 Hz a 5 kHz, aprende o nível médio do canto (3 s) e aplica `Intensidade × (médio − atual)`, limitado ao Alcance; não sobe fins de frase (quando o nível rápido despenca) nem pausas. Os dois usam o piso da entrada somado ao ganho do Ganho automático. O gate tem dois detectores (`AdaptiveGate`): o da entrada (`analyse`, piso para nivelador/rider/medidores) e o do ponto onde ele age (`process`), para o limiar adaptativo acompanhar o Ganho automático.
- **Modo "um botão"** (`dsp/Macros.h`, aba Simples): as 5 macros **nunca gravam** nos outros parâmetros. Em `updateModules()`, `Macros` recebe o valor do preset e devolve o valor efetivo (ex.: `macros.presGainDb (p (id::presGain))`) e se o bloco precisa ser ligado (`compActive`, `gritActive`, `rvbActive`). No zero, toda função devolve a entrada sem mudança, então o som é idêntico ao do preset (há teste para isso).
- **Analisar** (`dsp/Assistant.h`): o áudio grava num buffer sem travas; quando enche, uma `juce::Thread` analisa e o editor aplica com `applyAnalysis`, que guarda os valores antigos para o **Desfazer**.
- **Referência** (`dsp/Match.h`): `SoundProfile::analyse` tira o retrato (espectro em 1/3 de oitava normalizado, dinâmica, ambiente, correlação, sibilância) da referência e de 20 s da faixa capturados antes da modulação/delay/reverb. `matchCurve` calcula a diferença suavizada com zona morta de 0,75 dB, e `MatchEq` ajusta iterativamente os 27 picos para a soma bater com a curva. `MILION_REF=arquivo.wav` no `MilionRender` testa tudo offline.
- **Afinação**: `YinDetector` (detecção), `PitchCorrector` (decide o deslocamento: escala, tolerância, humanizar, vibrato ou notas manuais) e `PitchEngine` (PSOLA com marcas alinhadas aos pulsos glotais). Com intensidade 0 a saída é idêntica à entrada (teste nulo).
- **Harmonias** (`dsp/Pitch.h`, `dsp/Harmony.h`): a mesma análise do `PitchEngine` alimenta até 3 sínteses PSOLA extras. O `HarmonyPlanner` escolhe a nota de cada voz (graus da escala com `harmonyTarget`, ou notas MIDI seguradas) e o `HarmonyMixer` aplica atraso humano, volume e pan. As vozes saem alinhadas com a voz principal, então a latência não muda. Os trechos com/sem harmonia (`HarmonySections`, uma lista por voz, em tempos/ppq da DAW) viram um ganho por amostra e por voz no `HarmonyMixer` com rampa de 25 ms; o tempo de cada amostra desconta a latência do motor. A linha do tempo fica em `ui/HarmonySections.h` e os trechos são salvos no estado (`TrechosHarmonia`, com um filho `Voz n=2..4` por voz; trechos `T` soltos são do formato antigo e valem para as três), fora dos presets.
- **Separar voz e violão** (`dsp/Separation.*`, `SeparationSession.*`): BS-RoFormer escrito do zero em C++ (sem ONNX/PyTorch), lendo o formato `.msep` (cabeçalho JSON + tensores float16; ver `Tools/separacao/converter_modelo.py`). Trechos de 8 s a 44,1 kHz (STFT 2048/441, 801 quadros) passam pela divisão em 62 bandas, 12 pares de transformers (tempo e frequência, RoPE, atenção com portas) e os estimadores de máscara; voz = espectro x máscara complexa, violão = mistura - voz. Os trechos se emendam com rampas seno² (50% de sobreposição na qualidade máxima, 1 s na rápida). Outras taxas passam por sinc com janela de Kaiser sem atraso. As multiplicações de matriz usam o Accelerate no Mac e um núcleo próprio no Windows/Linux (AVX2/FMA escolhido na hora, se o processador tiver). O modelo é baixado da release `modelo-separacao-v1` (SHA-256 conferido) para `~/Music/Milion/Modelos`. A sessão vive no processador (a separação segue com a janela fechada). "Afinar a voz" usa `PitchCapture::loadAudio` + pYIN, e o violão entra na prévia por `PreviewPlayer::setBacking`. `MilionRender separar modelo.msep entrada.wav pasta` separa pela linha de comando.
- **Edição manual**: `PitchCapture` guarda altura e áudio durante a gravação; `NoteStore` (protegido por `SpinLock`, o áudio só usa `try-lock`) guarda as notas; `PreviewPlayer` toca a prévia por um `AudioDeviceManager` próprio, independente da DAW.

## Regras do código em tempo real

Dentro de `processBlock` e dos `process()` dos módulos:

- **Nada de alocação** (`new`, `push_back` que cresce, `std::string` montada, etc.). Pré-aloque em `prepare()`.
- **Nada de travas bloqueantes.** Use atômicos ou `SpinLock::ScopedTryLockType`.
- **Nada de E/S** (arquivos, logs, rede).
- Cada módulo segue o padrão `prepare(sampleRate)` → `reset()` → `set(...)` (no começo do bloco) → `process(...)`.
- Textos com acento: sempre `"Violão"_u` (literal UTF-8 de `Text.h`). Sem o `_u`, o JUCE mostra caracteres quebrados.

## Receitas

### Adicionar um parâmetro
1. `Parameters.h`: acrescente o ID com `MILION_ID (meuParam)`.
2. `Parameters.cpp`: crie-o em `createParameterLayout()` com faixa, padrão e formato (`dB()`, `hz()`, `ms()`, `pct()`…). **Em listas de escolha, só acrescente itens no fim**, para não quebrar presets e projetos salvos.
3. `PluginProcessor.cpp`: leia com `p (id::meuParam)` / `on (...)` / `choice (...)` em `updateModules()` ou no `processBlock`.
4. `PluginEditor.cpp`: adicione ao painel com `.knob (id::meuParam, "Nome")`, `.toggle (...)` ou `.combo (...)`.
5. `ui/Help.h`: escreva a dica em `param()` e, se for um bloco novo, o texto em `module()`. Se o texto fala de voz ou de cantar e o controle aparece no modo Violão/Guitarra, escreva também a versão do instrumento em `guitarParam()` / `guitarModule()` (um teste confere que nada no violão fala de voz).

### Adicionar um preset
Em `Presets.cpp`, dentro de `build()`:
```cpp
add ("Categoria", "Nome do preset"_u, "Descrição curta."_u,
     voice + tone (1, 3, 3000, 2) + comp (Opto, -22, 4, 10, 90) + verb (Plate, 1.2f, 12)
         + V { { id::dlyMode, 1 } });
```
`voice`/`guitar` são as bases; `tone`, `comp`, `verb`, `echo`, `tune`, `rasp`, `amp`, `chorus`, `punch` e `dbl` são atalhos. O que não for definido volta ao padrão. Presets de violão usam a categoria `"Violão"_u` (o menu agrupa por prefixo do nome: `Aço`, `Nylon`, `Guitarra · `).

### Adicionar um módulo de DSP
1. Crie a classe em `Source/dsp/` seguindo o padrão `prepare/reset/set/process`.
2. Instancie em `PluginProcessor.h`, prepare em `prepareToPlay`, configure em `updateModules` e chame no ponto certo da cadeia em `processBlock`.
3. Crie os parâmetros, um painel na grade da aba Mix (`cells[]` em `PluginEditor::resized`) e o texto de ajuda.
4. Escreva um teste com `MilionRender` (veja abaixo).

## Testes

### MilionRender
Ferramenta de linha de comando que passa um WAV pela cadeia, com latência compensada:
```bash
build/MilionRender_artefacts/Release/MilionRender entrada.wav saida.wav "Rouco Presente" [analisar] [param=valor ...]
```
- `-` no lugar do preset usa os valores padrão.
- `analisar` roda o Analisar no arquivo antes de processar (e imprime o resumo).
- `MILION_DUMP=1` (variável de ambiente) lista todos os parâmetros antes de processar.

### Capturas de tela (docs/images)
As imagens do README e do guia saem da própria interface, com uma voz sintética tocando (medidores, analisador do EQ e afinação com notas gravadas):
```bash
build/MilionRender_artefacts/Release/MilionRender shots docs/images
```
Gera `mix`, `ajuda`, `editar`, `simples`, `eq-visual`, as telas do Estúdio, `afinacao`, `harmonias`, `violao`, `separar` e `separar-afinacao` (PNG, 1420x820). No Linux sem tela, rode dentro de `xvfb-run -a -s "-screen 0 1920x1080x24"` com um gerenciador de janelas leve (ex.: `openbox &` antes); sem ele o X recusa a janela. Depois de mudar a interface, gere de novo e confira as imagens antes do PR.

### Testes automatizados (MilionTests)
```bash
cmake --build build --target MilionTests
ctest --test-dir build --output-on-failure
```
`Tests/MilionTests.cpp` usa `juce::UnitTest` com sinais sintéticos (não depende de gravações). Cobre: teste nulo, afinação neutra e afinação de uma nota desafinada, todos os presets e todas as opções de compressor/delay/reverb/modulação/amp (sem `NaN`, sem passar de 0 dBFS, sem silêncio indevido), salvar/reabrir o estado, Desfazer do Analisar e a Referência. **Todo recurso novo deve vir com teste.** Para rodar só alguns testes: `MILION_TEST=Espaço ./MilionTests` (roda os que têm o trecho no nome).

### Testes que devem continuar passando
- **Teste nulo:** com todos os módulos desligados, a saída deve ser idêntica à entrada (resíduo < -80 dB). Roda no CI.
- **Afinação neutra:** `pitchOn=1 pitchAmount=0` também deve dar resíduo < -70 dB e desalinhamento 0.
- **auval:** `auval -v aufx Mil1 Miln` deve terminar com `AU VALIDATION SUCCEEDED`. Roda no CI.
- Ao mexer em DSP, renderize presets reais e confira pico (sem clipping), RMS e ausência de `NaN`.

## CI, instalador e releases

- **Fluxo de trabalho:** a `main` é protegida por rulesets do GitHub:
  - todo código entra por **pull request** (sem aprovação obrigatória por enquanto), com merge só por **squash** e histórico linear;
  - o merge só é liberado quando o check **Testes** passa, com o branch atualizado com a `main`;
  - a `main` não pode ser apagada nem receber force push, e ninguém tem exceção (nem administradores);
  - tags de versão (`v*`) são **imutáveis**: não podem ser apagadas nem movidas, para o instalador de uma release nunca mudar;
  - o branch do PR é apagado automaticamente depois do merge.
- **CI** (`.github/workflows/build.yml`):
  - **Testes** (em cada PR e na `main`): compila e roda o `MilionTests` (ctest). É o único job que roda em pull requests.
  - Os builds abaixo rodam só depois do merge: na `main`, em tags `v*` ou disparados à mão em *Run workflow*.
  - **Build (AU, VST3, App):** compila universal (arm64 + x86_64), roda o `auval`, gera o `.pkg` e publica como artefato.
  - **Build Windows (VST3, App):** compila com MSVC (x64), roda os testes e o [pluginval](https://github.com/Tracktion/pluginval) no VST3, gera o instalador `.exe` (Inno Setup) e um `.zip`.
  - **Build Linux (VST3, App):** compila no Ubuntu 22.04 (para rodar em distribuições mais antigas também), roda os testes e o pluginval, gera o `.tar.gz` com `scripts/package_linux.sh`.
  - **Versão** e **Publicar release** (só na `main` e em tags): logo depois dos builds de cada merge na `main`, o CI cria a tag e a release numerada `vX.Y.Z` com o `.pkg`, o `.exe`, o `.zip` e o `.tar.gz` e notas em português. Uma execução da `main` por vez, para duas releases não pegarem o mesmo número.
- **Release**: é automática a cada merge na `main`. O número vem de `scripts/next_version.sh`: se a versão de `project(Milion VERSION ...)` no `CMakeLists.txt` ainda não tem tag, usa ela; senão, o próximo patch (`1.1.0`, `1.1.1`, `1.1.2`...). Para uma versão nova (`1.2.0`, `2.0.0`), mude a versão no `CMakeLists.txt` no PR. O CI grava esse número no build (plugin, `.pkg`, `.exe`, `.tar.gz`).
- **Notas da release**: `scripts/release_notes.sh` junta o texto de `docs/releases/vX.Y.Z.md` (opcional, para versões com novidades grandes) com a lista dos PRs desde a tag anterior e os downloads. Uma tag `v*` criada à mão também publica a release dela.
- **Instalador local**: depois de compilar, `scripts/make_installer.sh` (macOS), `scripts/package_linux.sh` (Linux) ou `iscc /DVersao=X.Y.Z installer\windows\Milion.iss` (Windows, com o Inno Setup 6).
- **Assinatura**: o `.pkg` ainda não é assinado/notarizado (precisa de uma conta Apple Developer). Para assinar, use `productsign` e `xcrun notarytool` no fim do script. O `.exe` do Windows também não é assinado (o SmartScreen avisa na primeira vez). Enquanto isso, `scripts/atualizar_milion_macos.sh` instala a release mais recente sem a tela de Privacidade e Segurança: baixa com `curl` (sem quarentena), roda o `installer`, reassina ad-hoc se preciso e valida com `auval`.

## Limitações conhecidas e próximos passos

- **Latência ~74 ms** no modo normal; para gravar ouvindo existe o modo de baixa latência (~32 ms com afinação, 0 ms sem). Abaixo disso a afinação precisaria de outro algoritmo (os grãos PSOLA de dois períodos são o limite).
- **Prévia da afinação manual** toca só a afinação (sem o resto da cadeia).
- **Detecção de tom** usa só a melodia; pode errar entre tons relativos.
- Ideias: assinatura/notarização, mais perfis de microfone, presets em JSON.
