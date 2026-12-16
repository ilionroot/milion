import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

// Versão do app = versão do plugin no CMakeLists.txt da raiz (o CI troca pela da release).
val milionVersion: String = run {
    val cm = rootDir.resolve("../../CMakeLists.txt").readText()
    Regex("""project\(Milion VERSION ([0-9.]+)""").find(cm)?.groupValues?.get(1) ?: "1.0.0"
}
val milionVersionCode: Int = milionVersion.split(".").map { it.toIntOrNull() ?: 0 }
    .let { (it.getOrElse(0) { 0 } * 10000) + (it.getOrElse(1) { 0 } * 100) + it.getOrElse(2) { 0 } }

// Assinatura: chave fixa vinda do CI (segredos) para o celular aceitar atualizar por cima;
// sem ela, usa a chave de depuração.
val keystoreProps = Properties().apply {
    val f = rootDir.resolve("keystore.properties")
    if (f.exists()) f.inputStream().use { load(it) }
}

android {
    namespace = "audio.milion.app"
    compileSdk = 35
    ndkVersion = "28.1.13356709"

    defaultConfig {
        applicationId = "audio.milion.app"
        minSdk = 26
        targetSdk = 35
        versionCode = milionVersionCode
        versionName = milionVersion
        // Celulares: arm64. O teste no emulador do CI compila x86_64 (-Pabis=x86_64).
        ndk { abiFilters += ((project.findProperty("abis") as String?) ?: "arm64-v8a").split(",") }
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DANDROID_STL=c++_static",
                    "-DANDROID_CPP_FEATURES=exceptions rtti",
                    "-DANDROID_ARM_NEON=TRUE",
                    // O JUCE usa APIs do Android 29+ quando existem (fontes); com isto ele as chama só se o aparelho tiver.
                    "-DANDROID_WEAK_API_DEFS=ON"
                )
                (project.findProperty("juceDir") as String?)?.let { arguments += "-DJUCE_DIR=$it" }
            }
        }
    }

    signingConfigs {
        create("milion") {
            if (keystoreProps.containsKey("storeFile")) {
                storeFile = rootDir.resolve(keystoreProps.getProperty("storeFile"))
                storePassword = keystoreProps.getProperty("storePassword")
                keyAlias = keystoreProps.getProperty("keyAlias")
                keyPassword = keystoreProps.getProperty("keyPassword")
            }
        }
    }

    // O teste no emulador roda na versão release (a debug do motor é lenta demais).
    testBuildType = (project.findProperty("testBuildType") as String?) ?: "debug"

    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfig = if (keystoreProps.containsKey("storeFile")) signingConfigs.getByName("milion")
                            else signingConfigs.getByName("debug")
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
    buildFeatures { compose = true }
    lint {
        // O media3 marca partes da API como "instável" (só aviso aqui; as versões são fixas).
        disable += "UnsafeOptInUsageError"
        abortOnError = false
    }
}

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2024.12.01")
    implementation(composeBom)
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-extended")
    implementation("androidx.activity:activity-compose:1.9.3")
    implementation("androidx.core:core-ktx:1.15.0")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.8.7")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.8.7")

    val camerax = "1.4.1"
    implementation("androidx.camera:camera-core:$camerax")
    implementation("androidx.camera:camera-camera2:$camerax")
    implementation("androidx.camera:camera-lifecycle:$camerax")
    implementation("androidx.camera:camera-video:$camerax")
    implementation("androidx.camera:camera-view:$camerax")

    val media3 = "1.5.1"
    implementation("androidx.media3:media3-exoplayer:$media3")
    implementation("androidx.media3:media3-ui:$media3")

    androidTestImplementation("androidx.test:runner:1.6.2")
    androidTestImplementation("androidx.test:rules:1.6.1")
    androidTestImplementation("androidx.test:core-ktx:1.6.1")
    androidTestImplementation("androidx.test.ext:junit:1.2.1")
}
