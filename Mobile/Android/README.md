# Milion no celular (Android)

App para **gravar o vídeo no celular e já mixar o áudio** com o mesmo motor do plugin.

1. Grave pela câmera do app (frontal ou traseira) ou abra um vídeo da galeria (também dá para usar "Compartilhar → Milion" na galeria).
2. Diga o que tem no vídeo: **Voz**, **Violão** ou **Voz e violão** (os dois no mesmo microfone).
3. Escolha um preset e, se quiser, mexa nos ajustes (Presença, Rouquidão, Espaço, Brilho, Controle e Limpeza de ruído, os mesmos do modo Simples do plugin).
4. Toque em **Mixar**. O app analisa a gravação, mixa e deixa o volume no padrão das redes (-14 LUFS, sem estourar).
5. Compare **Original** e **Milion** no player e toque em **Salvar na galeria** (vai para Filmes/Milion) ou **Compartilhar**.

A mixagem acontece depois de gravar, não ao vivo: no Android o atraso do fone atrapalharia cantar.

## Instalar

Baixe o `Milion-X.Y.Z-Android.apk` da [última release](https://github.com/ilionroot/milion/releases/latest) no celular, abra e permita instalar apps desta fonte quando o Android pedir.

## Como é feito

- `app/src/main/cpp`: biblioteca nativa com o motor (`Source/mobile/MobileEngine.cpp`, o `MilionProcessor` do plugin sem a interface, com `MILION_HEADLESS=1`) e os módulos do JUCE.
- `app/src/main/java/audio/milion/app`: app em Kotlin (Jetpack Compose). Câmera com CameraX; o áudio do vídeo é decodificado para WAV, mixado pelo motor e codificado em AAC de volta junto com a imagem original (sem recodificar a imagem).
- O CI (`.github/workflows/android.yml`) compila o APK. Na main ele vai junto na release.
- Para o celular aceitar uma versão nova por cima da antiga, o APK precisa sair sempre com a mesma chave: segredos `ANDROID_KEYSTORE_B64` (o `.jks` em base64, alias `milion`) e `ANDROID_KEYSTORE_PASSWORD`. Sem eles, o APK sai com uma chave de depuração e é preciso desinstalar antes de atualizar.

Compilar localmente (precisa do Android SDK e do NDK 28): `cd Mobile/Android && ./gradlew assembleRelease`.
