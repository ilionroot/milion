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

    /** Voz e violão separados: cada faixa com seu preset, a voz afinada (tune), e a soma no volume final. */
    @JvmStatic external fun renderStems(
        voiceWav: String, guitarWav: String, outWav: String, voicePreset: String, guitarPreset: String,
        analyse: Boolean, tune: Boolean, macros: FloatArray, cleanup: Float, voiceDb: Float, loudness: Float, progress: Progress
    ): String

    /** Separa a voz do violão com a IA (modelo .msep). Devolve "ok", "erro\n<mensagem>" ou "cancelado". */
    @JvmStatic external fun separate(model: String, inWav: String, voiceWav: String, guitarWav: String, progress: Progress): String

    // ---- Prévia ao vivo (o som passa pelo Milion enquanto o vídeo toca)
    @JvmStatic external fun liveCreate(): Long
    @JvmStatic external fun liveDestroy(h: Long)
    @JvmStatic external fun liveLoadSource(h: Long, wav: String): Boolean
    @JvmStatic external fun liveSetSettings(h: Long, mode: Int, preset: String, analyse: Boolean, tune: Boolean,
                                            macros: FloatArray, cleanup: Float, separate: Boolean,
                                            voicePreset: String, guitarPreset: String, voiceDb: Float)
    @JvmStatic external fun liveLoadStems(h: Long, voiceWav: String, guitarWav: String): Boolean
    @JvmStatic external fun liveClearStems(h: Long)
    @JvmStatic external fun liveSetPositionHint(h: Long, ms: Double)
    @JvmStatic external fun liveMatchLoudness(h: Long): Float
    @JvmStatic external fun liveSummary(h: Long): String
    @JvmStatic external fun livePrepare(h: Long, sampleRate: Int, maxFrames: Int)
    @JvmStatic external fun liveProcess(h: Long, input: java.nio.ByteBuffer, frames: Int, inChannels: Int,
                                        output: java.nio.ByteBuffer, outCapacityFrames: Int): Int
    @JvmStatic external fun liveDrain(h: Long, output: java.nio.ByteBuffer, outCapacityFrames: Int): Int
    @JvmStatic external fun liveFlush(h: Long)
    @JvmStatic external fun liveSetBypass(h: Long, bypass: Boolean)
}

data class PresetInfo(val category: String, val name: String, val description: String)

fun presetsFor(mode: Int): List<PresetInfo> = MilionNative.presets(mode).map {
    val p = it.split('\t')
    PresetInfo(p.getOrElse(0) { "" }, p.getOrElse(1) { "" }, p.getOrElse(2) { "" })
}
