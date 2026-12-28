# Milion no celular (Android)

App para **gravar o vídeo no celular e já mixar o áudio** com o mesmo motor do plugin.

1. Grave pela câmera do app (frontal ou traseira) ou abra um vídeo da galeria (também dá para usar "Compartilhar → Milion" na galeria).
2. Diga o que tem no vídeo: **Voz**, **Violão** ou **Voz e violão** (os dois no mesmo microfone).
3. Escolha um preset e, se quiser, mexa nos ajustes (Presença, Rouquidão, Espaço, Brilho, Controle e Limpeza de ruído, os mesmos do modo Simples do plugin).
4. Toque em **Mixar**. O app analisa a gravação, mixa e deixa o volume no padrão das redes (-14 LUFS, sem estourar).
5. Compare **Original** e **Milion** no player e toque em **Salvar na galeria** (vai para Filmes/Milion) ou **Compartilhar**.

A mixagem acontece depois de gravar, não ao vivo: no Android o atraso do fone atrapalharia cantar.

## Separar voz e violão (IA) e afinar só a voz

No modo **Voz e violão**, ligue **Separar voz e violão (IA)**:

1. Na primeira vez o app baixa a IA (o mesmo modelo BS-RoFormer do Milion no computador, ~320 MB; melhor no Wi-Fi). Se a internet cair, continua de onde parou. Depois disso tudo roda no celular, sem internet.
2. A IA separa a voz do violão. A barra mostra quanto falta; dá para continuar ouvindo a prévia enquanto isso. **Pode sair do app ou apagar a tela:** a separação continua (com uma notificação mostrando o progresso) e avisa quando terminar. Tocar na notificação abre o app direto nesse vídeo, e o botão **Cancelar** da notificação para a separação. Cada vídeo só é separado uma vez.
3. Separado, cada um ganha o seu preset (**Preset da voz** e **Preset do violão**), **Afinar a voz** afina só a voz (com a afinação do preset da voz ou uma natural, no tom que o Analisar acha na voz) e **Voz x violão** acerta quem fica na frente. A prévia toca as duas faixas pelo Milion ao vivo, e o vídeo salvo soa igual.

**Ouvir na prévia:** *Tudo*, *Só a voz* ou *Só o violão*. **Salvar:** *Tudo*, *Só a voz* ou *Só o violão*, *Com o vídeo* (galeria, Filmes/Milion) ou *Só o áudio* (WAV sem perda em Música/Milion), sempre no volume das redes.

**Afinar a voz** (no modo **Voz** e na voz separada do modo **Voz e violão**) tem dois jeitos:

- **Automática:** escolha o **Tom** e a **Escala** (ou deixe no automático, que usa o tom que o app achou na sua voz), a **Velocidade da correção** (perto de 0 ms dá o efeito robô) e o **Humanizar**.
- **À mão:** parte da automática: o que você não mexer continua tocando igual a ela. O **editor de notas** mostra cada nota cantada (a linha verde é o que você cantou, o bloco laranja é para onde a nota vai), com o nome das notas no teclado. Toque numa nota para ouvir; arraste para cima ou para baixo (ou use as setas) para trocar de nota, meio tom por vez. *Desligar nota* deixa aquela nota como foi cantada. *Encaixar no tom* leva todas para a nota mais perto do tom; *Voltar ao automático* desfaz todas as mudanças (e faz as notas de projetos antigos partirem da automática); *Desfazer* volta o último passo. O vídeo toca com as mudanças na hora, e as notas ficam salvas para aquele vídeo.

No celular a separação usa o modo rápido (emendas de 1 s) e os pesos da IA ficam em meia precisão (metade da memória, ~320 MB); a conta é a mesma do computador.

## Projetos

Cada vídeo gravado ou aberto vira um projeto, com os ajustes, o áudio lido, as faixas separadas e as notas da afinação. O botão **Projetos** na câmera lista todos (o mexido por último primeiro): tocar abre do jeito que estava, a lixeira apaga. Ao abrir o app com uma separação rodando, ele volta direto nela. Vídeo compartilhado de outro app sem acesso permanente é copiado para dentro do projeto.

Com o **acesso aos arquivos** (o app pede ao abrir, ou pelo aviso em Projetos), tudo fica na pasta `Milion` do celular: `Milion/Projetos` (ajustes, áudio lido, faixas separadas, notas), `Milion/Gravações` e `Milion/IA` (o modelo de 320 MB). Essa pasta continua lá se o app for desinstalado, e os projetos voltam ao instalar de novo. Ao dar o acesso, o que estava dentro do app é levado para lá. Vídeos escolhidos da galeria são achados de novo pelo nome e tamanho depois de reinstalar. A pasta tem `.nomedia`, então os áudios e as gravações brutas não aparecem na galeria. Sem o acesso, os projetos ficam dentro do app (somem ao desinstalar).

## Instalar

Baixe o `Milion-X.Y.Z-Android.apk` da [última release](https://github.com/ilionroot/milion/releases/latest) no celular, abra e permita instalar apps desta fonte quando o Android pedir.

## Como é feito

- `app/src/main/cpp`: biblioteca nativa com o motor (`Source/mobile/MobileEngine.cpp`, o `MilionProcessor` do plugin sem a interface, com `MILION_HEADLESS=1`) e os módulos do JUCE.
- `app/src/main/java/audio/milion/app`: app em Kotlin (Jetpack Compose). Câmera com CameraX; o áudio do vídeo é decodificado para WAV, mixado pelo motor e codificado em AAC de volta junto com a imagem original (sem recodificar a imagem).
- Separação: `Source/dsp/Separation.cpp` (o mesmo do plugin) com o núcleo ARM `Source/dsp/SeparationKernelNeon.cpp`; `MobileEngine::separateFile`/`renderStems` e o modo "faixas" do `LiveEngine` (a prévia acha o ponto do vídeo comparando o som do player com o original, amostra por amostra). O modelo é baixado por `ModelStore.kt` e conferido pelo SHA-256.
- O CI (`.github/workflows/android.yml`) compila o APK. Na main ele vai junto na release.
- Para o celular aceitar uma versão nova por cima da antiga, o APK precisa sair sempre com a mesma chave: segredos `ANDROID_KEYSTORE_B64` (o `.jks` em base64, alias `milion`) e `ANDROID_KEYSTORE_PASSWORD`. Sem eles, o APK sai com uma chave de depuração e é preciso desinstalar antes de atualizar.

Compilar localmente (precisa do Android SDK e do NDK 28): `cd Mobile/Android && ./gradlew assembleRelease`.
