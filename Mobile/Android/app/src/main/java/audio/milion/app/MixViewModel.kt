package audio.milion.app

import android.app.Application
import android.content.Context
import android.content.Intent
import android.net.Uri
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/** Os três modos do Milion (mesmos índices do plugin). */
enum class Mode(val index: Int, val label: String) {
    Voice(0, "Voz"), Guitar(1, "Violão"), Both(2, "Voz e violão");
    companion object { fun of(i: Int) = entries.firstOrNull { it.index == i } ?: Both }
}

/** Uma macro na tela (mesmas do modo Simples do plugin). */
data class Macro(val key: String, val label: String, val min: Float, val max: Float, val left: String, val right: String)

sealed interface Phase {
    data object Idle : Phase
    data class Working(val stage: String, val progress: Float) : Phase
    data class Done(val file: File, val summary: String) : Phase
    data class Failed(val message: String) : Phase
}

class MixViewModel(app: Application) : AndroidViewModel(app) {
    private val prefs = app.getSharedPreferences("mixagem", Context.MODE_PRIVATE)

    var video by mutableStateOf<Uri?>(null); private set
    var mode by mutableStateOf(Mode.of(prefs.getInt("mode", Mode.Both.index))); private set
    var preset by mutableStateOf(prefs.getString("preset_${mode.index}", "") ?: ""); private set
    var analyse by mutableStateOf(prefs.getBoolean("analyse", true)); private set
    var tune by mutableStateOf(prefs.getBoolean("tune", true)); private set
    val values = mutableStateListOf<Float>().apply { macros().forEach { add(prefs.getFloat(it.key, 0f)) } }
    var phase by mutableStateOf<Phase>(Phase.Idle); private set
    var savedUri by mutableStateOf<Uri?>(null); private set
    /** A mixagem na tela já não corresponde aos controles (mexeram depois de mixar). */
    var outdated by mutableStateOf(false); private set
    var message by mutableStateOf<String?>(null)

    private var job: Job? = null
    @Volatile private var cancelRequested = false
    private var extractedFor: Uri? = null
    private var extracted: ExtractedAudio? = null
    private val work = File(app.cacheDir, "mixagem").apply { mkdirs() }

    fun macros(): List<Macro> {
        val gtr = mode == Mode.Guitar
        return listOf(
            Macro("macroPresence", "Presença", -100f, 100f, "recuado", "à frente"),
            Macro("macroRasp", if (gtr) "Saturação" else "Rouquidão", 0f, 100f, "limpo", if (gtr) "com pegada" else "rouco"),
            Macro("macroSpace", "Espaço", 0f, 100f, "seco", "ambiente"),
            Macro("macroBright", "Brilho", -100f, 100f, "escuro", "brilhante"),
            Macro("macroControl", "Controle", 0f, 100f, "solto", "constante"),
            Macro("cleanup", "Limpeza de ruído", 0f, 100f, "como gravou", "bem limpo"),
        )
    }

    fun presets(): List<PresetInfo> = presetsFor(mode.index)

    fun open(uri: Uri) {
        if (uri != video) {
            video = uri
            phase = Phase.Idle
            savedUri = null
            outdated = false
        }
    }

    private fun changed() { if (phase is Phase.Done) outdated = true; savedUri = null }

    fun chooseMode(m: Mode) {
        if (m == mode) return
        mode = m
        preset = prefs.getString("preset_${m.index}", "") ?: ""
        prefs.edit().putInt("mode", m.index).apply()
        changed()
    }

    fun choosePreset(name: String) {
        preset = name
        prefs.edit().putString("preset_${mode.index}", name).apply()
        changed()
    }

    fun changeAnalyse(on: Boolean) { analyse = on; prefs.edit().putBoolean("analyse", on).apply(); changed() }
    fun changeTune(on: Boolean) { tune = on; prefs.edit().putBoolean("tune", on).apply(); changed() }

    fun setValue(i: Int, v: Float) {
        values[i] = v
        prefs.edit().putFloat(macros()[i].key, v).apply()
        changed()
    }

    fun resetValues() { for (i in values.indices) setValue(i, 0f) }

    fun mix() {
        val src = video ?: return
        if (phase is Phase.Working) return
        cancelRequested = false
        val ctx = getApplication<Application>()
        job = viewModelScope.launch(Dispatchers.Default) {
            try {
                val inWav = File(work, "original.wav")
                if (extractedFor != src || extracted == null || !inWav.exists()) {
                    phase = Phase.Working("Lendo o áudio do vídeo", 0f)
                    extracted = extractAudioToWav(ctx, src, inWav) { p -> phase = Phase.Working("Lendo o áudio do vídeo", 0.15f * p) }
                    extractedFor = src
                }
                val audio = extracted!!
                val mixedWav = File(work, "mixado.wav")
                phase = Phase.Working("Mixando com o Milion", 0.15f)
                val presetName = preset.ifEmpty { presets().firstOrNull()?.name ?: "" }
                val result = MilionNative.render(
                    inWav.absolutePath, mixedWav.absolutePath, mode.index, presetName, analyse, tune,
                    FloatArray(5) { values[it] }, values[5], -14f
                ) { p ->
                    phase = Phase.Working("Mixando com o Milion", 0.15f + 0.7f * p)
                    !cancelRequested
                }
                if (result == "cancelado") { phase = Phase.Idle; return@launch }
                val lines = result.split('\n', limit = 2)
                if (lines[0] != "ok") throw MediaException(lines.getOrElse(1) { "A mixagem falhou." })
                work.listFiles { f -> f.name.startsWith("milion-") && f.name.endsWith(".mp4") }?.forEach { it.delete() }
                val out = File(work, "milion-${System.currentTimeMillis()}.mp4")
                phase = Phase.Working("Juntando com a imagem", 0.85f)
                muxVideoWithAudio(ctx, src, mixedWav, audio.startUs, out) { p ->
                    phase = Phase.Working("Juntando com a imagem", 0.85f + 0.15f * p)
                }
                outdated = false
                savedUri = null
                phase = Phase.Done(out, lines.getOrElse(1) { "" })
            } catch (e: Exception) {
                phase = Phase.Failed(e.message ?: e.toString())
            }
        }
    }

    fun cancel() { cancelRequested = true }

    private fun fileName(): String =
        "Milion " + SimpleDateFormat("yyyy-MM-dd HH.mm.ss", Locale.US).format(Date()) + ".mp4"

    fun save(onSaved: (Uri) -> Unit = {}) {
        val done = phase as? Phase.Done ?: return
        savedUri?.let { onSaved(it); return }
        viewModelScope.launch {
            try {
                val uri = withContext(Dispatchers.IO) { saveToGallery(getApplication(), done.file, fileName()) }
                savedUri = uri
                message = "Salvo na galeria (Filmes/Milion)"
                onSaved(uri)
            } catch (e: Exception) {
                message = e.message ?: "Não consegui salvar."
            }
        }
    }

    fun shareIntent(uri: Uri): Intent =
        Intent.createChooser(Intent(Intent.ACTION_SEND).apply {
            type = "video/mp4"
            putExtra(Intent.EXTRA_STREAM, uri)
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }, "Compartilhar vídeo")
}
