package audio.milion.app

import android.content.Context

/** Motor do Milion (C++): o mesmo processamento do plugin, rodando no celular. */
object MilionNative {
    fun interface Progress {
        /** p de 0 a 1. Devolver false cancela. */
        fun onProgress(p: Float): Boolean
    }

    @Volatile private var ready = false

    /** Carrega a biblioteca e prepara o JUCE. Chamar na thread principal. */
    @Synchronized
    fun init(context: Context) {
        if (ready) return
        com.rmsl.juce.Java.initialiseJUCE(context.applicationContext) // carrega libjuce_jni.so
        nativeInit()
        ready = true
    }

    @JvmStatic private external fun nativeInit()

    /** Presets de um modo (0 Voz, 1 Violão/Guitarra, 2 Voz e violão). */
    @JvmStatic external fun presets(mode: Int): Array<String>

    @JvmStatic external fun render(
        inWav: String, outWav: String, mode: Int, preset: String, analyse: Boolean, tune: Boolean,
        macros: FloatArray, cleanup: Float, loudness: Float, progress: Progress
    ): String
}

data class PresetInfo(val category: String, val name: String, val description: String)

fun presetsFor(mode: Int): List<PresetInfo> = MilionNative.presets(mode).map {
    val p = it.split('\t')
    PresetInfo(p.getOrElse(0) { "" }, p.getOrElse(1) { "" }, p.getOrElse(2) { "" })
}
