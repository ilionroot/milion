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
        macros: FloatArray, cleanup: Float, loudness: Float,
        pitch: FloatArray, notes: FloatArray, progress: Progress
    ): String

    /** Voz e violão separados: cada faixa com seu preset, a voz afinada (tune), e a soma no volume final. */
    @JvmStatic external fun renderStems(
        voiceWav: String, guitarWav: String, outWav: String, voicePreset: String, guitarPreset: String,
        analyse: Boolean, tune: Boolean, macros: FloatArray, cleanup: Float, voiceDb: Float, loudness: Float,
        pitch: FloatArray, notes: FloatArray, only: Int, progress: Progress
    ): String

    /**
     * Notas da voz separada para o editor: [tom, escala, nNotas, nCurva, notas (início, fim, cantada, alvo)...,
     * curva (tempo, midi)...]. Tom/escala -1 se não deu para saber.
     */
    @JvmStatic external fun voiceNotes(voiceWav: String): FloatArray

    /** Separa a voz do violão com a IA (modelo .msep). Devolve "ok", "erro\n<mensagem>" ou "cancelado". */
    @JvmStatic external fun separate(model: String, inWav: String, voiceWav: String, guitarWav: String, progress: Progress): String

    // ---- Prévia ao vivo (o som passa pelo Milion enquanto o vídeo toca)
    @JvmStatic external fun liveCreate(): Long
    @JvmStatic external fun liveDestroy(h: Long)
    @JvmStatic external fun liveLoadSource(h: Long, wav: String): Boolean
    @JvmStatic external fun liveSetSettings(h: Long, mode: Int, preset: String, analyse: Boolean, tune: Boolean,
                                            macros: FloatArray, cleanup: Float, separate: Boolean,
                                            voicePreset: String, guitarPreset: String, voiceDb: Float,
                                            pitch: FloatArray, notes: FloatArray)
    @JvmStatic external fun liveLoadStems(h: Long, voiceWav: String, guitarWav: String): Boolean
    @JvmStatic external fun liveClearStems(h: Long)
    /** Prévia das faixas: 0 = as duas, 1 = só a voz, 2 = só o violão. */
    @JvmStatic external fun liveSetListen(h: Long, which: Int)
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

/** Nomes das notas e escalas (mesma ordem do plugin). */
val NOTE_NAMES = listOf("Dó", "Dó#", "Ré", "Ré#", "Mi", "Fá", "Fá#", "Sol", "Sol#", "Lá", "Lá#", "Si")
val SCALE_NAMES = listOf("Cromática", "Maior", "Menor natural", "Menor harmônica", "Menor melódica", "Dórica",
                         "Mixolídia", "Lídia", "Frígia", "Pentatônica maior", "Pentatônica menor", "Blues")
/** Máscaras das escalas (bit 0 = tônica), iguais às do plugin (Parameters.h). */
val SCALE_MASKS = intArrayOf(0b111111111111, 0b101010110101, 0b010110101101, 0b100110101101, 0b101010101101, 0b011010101101,
                             0b011010110101, 0b101011010101, 0b010110101011, 0b001010010101, 0b010010101001, 0b010011101001)

/** Nome de uma nota MIDI, como no plugin: "Lá3". */
fun noteName(midi: Int): String = NOTE_NAMES[((midi % 12) + 12) % 12] + (Math.floorDiv(midi, 12) - 1)

/** Nota mais perto (em semitons inteiros) dentro do tom e escala. */
fun nearestInScale(midi: Float, key: Int, scale: Int): Int {
    val mask = SCALE_MASKS.getOrElse(scale) { SCALE_MASKS[0] }
    var best = Math.round(midi); var bestD = Float.MAX_VALUE
    for (c in Math.round(midi) - 6..Math.round(midi) + 6) {
        val pc = ((c - key) % 12 + 12) % 12
        if ((mask shr pc) and 1 == 0) continue
        val d = kotlin.math.abs(c - midi)
        if (d < bestD) { bestD = d; best = c }
    }
    return best
}
