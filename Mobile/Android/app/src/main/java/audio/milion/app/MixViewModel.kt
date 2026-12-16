@file:OptIn(androidx.media3.common.util.UnstableApi::class)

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
import androidx.media3.common.MediaItem
import androidx.media3.common.Player
import androidx.media3.exoplayer.DefaultRenderersFactory
import androidx.media3.exoplayer.ExoPlayer
import androidx.media3.exoplayer.audio.AudioSink
import androidx.media3.exoplayer.audio.DefaultAudioSink
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.Job
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.delay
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

/** Separação da voz e do violão pela IA (baixar o modelo e separar), com o tempo que falta (s). */
data class SepTask(val stage: String, val progress: Float, val secondsLeft: Int? = null)

/** Exportação (salvar/compartilhar): o vídeo final é gerado só aí; a prévia é ao vivo. */
sealed interface Phase {
    data object Idle : Phase
    data class Working(val stage: String, val progress: Float) : Phase
    data class Failed(val message: String) : Phase
}

@OptIn(ExperimentalCoroutinesApi::class)
class MixViewModel(app: Application) : AndroidViewModel(app) {
    private val prefs = app.getSharedPreferences("mixagem", Context.MODE_PRIVATE)

    var video by mutableStateOf<Uri?>(null); private set
    var mode by mutableStateOf(Mode.of(prefs.getInt("mode", Mode.Both.index))); private set
    var preset by mutableStateOf(prefs.getString("preset_${mode.index}", "") ?: ""); private set
    var analyse by mutableStateOf(prefs.getBoolean("analyse", true)); private set
    var tune by mutableStateOf(prefs.getBoolean("tune", true)); private set
    val values = mutableStateListOf<Float>().apply { macros().forEach { add(prefs.getFloat(it.key, 0f)) } }
    var phase by mutableStateOf<Phase>(Phase.Idle); private set
    /** Preparando a prévia (lendo e analisando o áudio do vídeo). */
    var preparing by mutableStateOf<String?>(null); private set
    var summary by mutableStateOf(""); private set
    var bypass by mutableStateOf(false); private set
    var savedUri by mutableStateOf<Uri?>(null); private set
    var message by mutableStateOf<String?>(null)

    // Voz e violão separados pela IA (modo Voz e violão).
    /** A pessoa quer separar (a escolha fica salva). */
    var separate by mutableStateOf(prefs.getBoolean("separate", false)); private set
    var voicePreset by mutableStateOf(prefs.getString("voicePreset", "") ?: ""); private set
    var guitarPreset by mutableStateOf(prefs.getString("guitarPreset", "") ?: ""); private set
    /** Voz mais alta (+) ou mais baixa (-) que o equilíbrio padrão, em dB. */
    var voiceDb by mutableStateOf(prefs.getFloat("voiceDb", 0f)); private set
    var sepTask by mutableStateOf<SepTask?>(null); private set
    var sepError by mutableStateOf<String?>(null); private set
    /** As duas faixas deste vídeo estão prontas e tocando na prévia. */
    var stemsReady by mutableStateOf(false); private set
    /** Separado de verdade agora (o que a prévia e a exportação usam). */
    val separated get() = mode == Mode.Both && separate && stemsReady

    // Motor da prévia e o player que passa o som por ele.
    private val engine = MilionNative.liveCreate()
    val player: ExoPlayer = ExoPlayer.Builder(app, object : DefaultRenderersFactory(app) {
        override fun buildAudioSink(context: Context, enableFloatOutput: Boolean, enableAudioTrackPlaybackParams: Boolean): AudioSink =
            DefaultAudioSink.Builder(context).setAudioProcessors(arrayOf(MilionAudioProcessor(engine))).build()
    }).build().apply {
        repeatMode = Player.REPEAT_MODE_ONE
        // Depois de cada pulo (ou volta ao começo), a prévia das faixas separadas sabe onde procurar.
        addListener(object : Player.Listener {
            override fun onPositionDiscontinuity(oldPosition: Player.PositionInfo, newPosition: Player.PositionInfo, reason: Int) {
                MilionNative.liveSetPositionHint(engine, newPosition.positionMs.toDouble())
            }
        })
    }

    // Uma coisa de cada vez no motor (ajustes, análise, medição de volume), fora da thread da tela.
    private val engineThread = Dispatchers.Default.limitedParallelism(1)
    private var loudnessJob: Job? = null
    private var exportJob: Job? = null
    @Volatile private var cancelRequested = false
    private var extracted: ExtractedAudio? = null
    private val work = File(app.cacheDir, "mixagem").apply { mkdirs() }
    private val sourceWav = File(work, "original.wav")
    private val voiceWav = File(work, "separado-voz.wav")
    private val guitarWav = File(work, "separado-violao.wav")
    private val stemsKey = File(work, "separado.txt")   // de que vídeo são as faixas
    private var sepJob: Job? = null
    @Volatile private var sepCancel = false
    private var lastSeparated = false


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
    private fun presetName() = preset.ifEmpty { presets().firstOrNull()?.name ?: "" }

    fun open(uri: Uri) {
        if (uri == video) return
        video = uri
        savedUri = null
        phase = Phase.Idle
        summary = ""
        extracted = null
        // Faixas separadas eram do vídeo anterior.
        sepCancel = true
        stemsReady = false
        sepError = null
        viewModelScope.launch(engineThread) { MilionNative.liveClearStems(engine) }
        pushSettings(measure = false)
        player.setMediaItem(MediaItem.fromUri(uri))
        player.prepare()
        player.playWhenReady = true
        // Lê o áudio inteiro para a análise e para medir o volume; enquanto isso a prévia já toca com o preset.
        viewModelScope.launch(Dispatchers.IO) {
            try {
                preparing = "Analisando a gravação..."
                extracted = extractAudioToWav(getApplication(), uri, sourceWav) {}
                if (video != uri) return@launch
                withContext(engineThread) {
                    MilionNative.liveLoadSource(engine, sourceWav.absolutePath)
                    pushSettingsNow()
                    summary = MilionNative.liveSummary(engine)
                }
                measureLoudness(0)
                if (separate && mode == Mode.Both) withContext(Dispatchers.Main) { startSeparation() }
            } catch (e: Exception) {
                message = e.message ?: "Não consegui ler o áudio do vídeo."
            } finally {
                preparing = null
            }
        }
    }

    // ---------------------------------------------------------------- voz e violão separados

    private fun keyFor(uri: Uri) = "$uri\n${sourceWav.length()}"

    /** Liga/desliga a separação. Ligar baixa a IA (só na primeira vez) e separa este vídeo. */
    fun changeSeparate(on: Boolean) {
        separate = on
        prefs.edit().putBoolean("separate", on).apply()
        if (on) startSeparation() else sepCancel = true
        pushSettings()
    }

    fun cancelSeparation() {
        sepCancel = true
        separate = false
        prefs.edit().putBoolean("separate", false).apply()
        pushSettings()
    }

    fun startSeparation() {
        if (sepJob?.isActive == true || stemsReady) return
        val uri = video ?: return
        val ctx = getApplication<Application>()
        sepError = null
        sepCancel = false
        sepJob = viewModelScope.launch(Dispatchers.IO) {
            try {
                if (!ModelStore.isReady(ctx)) {
                    val stage = "Baixando a IA (só na primeira vez, 320 MB)"
                    sepTask = SepTask(stage, ModelStore.downloaded(ctx))
                    ModelStore.download(ctx) { p -> sepTask = SepTask(stage, p); !sepCancel }
                }
                // Espera o áudio do vídeo (lido ao abrir).
                sepTask = SepTask("Preparando", 0f)
                while (extracted == null || !sourceWav.exists()) {
                    if (sepCancel || video != uri) return@launch
                    if (preparing == null && extracted == null) throw MediaException("Não consegui ler o áudio do vídeo.")
                    delay(200)
                }
                if (!(stemsKey.exists() && stemsKey.readText() == keyFor(uri) && voiceWav.exists() && guitarWav.exists())) {
                    stemsKey.delete()
                    val stage = "Separando a voz do violão"
                    sepTask = SepTask(stage, 0f)
                    val t0 = android.os.SystemClock.elapsedRealtime()
                    val vTmp = File(work, "separando-voz.wav")
                    val gTmp = File(work, "separando-violao.wav")
                    val r = MilionNative.separate(ModelStore.file(ctx).absolutePath, sourceWav.absolutePath,
                                                  vTmp.absolutePath, gTmp.absolutePath) { p ->
                        val elapsed = (android.os.SystemClock.elapsedRealtime() - t0) / 1000.0
                        val left = if (p > 0.03f && elapsed > 5) (elapsed * (1 - p) / p).toInt() else null
                        sepTask = SepTask(stage, p, left)
                        !sepCancel && video == uri
                    }
                    if (r == "cancelado") return@launch
                    if (!r.startsWith("ok")) throw MediaException(r.substringAfter('\n', "A separação falhou."))
                    vTmp.renameTo(voiceWav)
                    gTmp.renameTo(guitarWav)
                    stemsKey.writeText(keyFor(uri))
                }
                if (video != uri || sepCancel) return@launch
                sepTask = SepTask("Preparando a prévia", 1f)
                val ok = withContext(engineThread) { MilionNative.liveLoadStems(engine, voiceWav.absolutePath, guitarWav.absolutePath) }
                if (!ok) throw MediaException("Não consegui abrir as faixas separadas.")
                withContext(Dispatchers.Main) {
                    stemsReady = true
                    savedUri = null
                    pushSettings()
                }
            } catch (e: ModelStore.Cancelled) {
                // a pessoa cancelou
            } catch (e: Exception) {
                sepError = e.message ?: e.toString()
            } finally {
                sepTask = null
            }
        }
    }

    fun chooseVoicePreset(name: String) { voicePreset = name; prefs.edit().putString("voicePreset", name).apply(); pushSettings() }
    fun chooseGuitarPreset(name: String) { guitarPreset = name; prefs.edit().putString("guitarPreset", name).apply(); pushSettings() }
    fun changeVoiceDb(db: Float) {
        if (db == voiceDb) return
        voiceDb = db
        prefs.edit().putFloat("voiceDb", db).apply()
        pushSettings()
    }

    /** Os ajustes como estão agora (lidos na thread da tela: o estado do Compose não é lido nas outras). */
    private class Snapshot(val mode: Int, val preset: String, val analyse: Boolean, val tune: Boolean,
                           val macros: FloatArray, val cleanup: Float, val separated: Boolean,
                           val voicePreset: String, val guitarPreset: String, val voiceDb: Float)
    @Volatile private var current: Snapshot? = null
    private fun snapshot() = Snapshot(mode.index, presetName(), analyse, tune, FloatArray(5) { values[it] }, values[5],
                                      separated, voicePreset, guitarPreset, voiceDb).also { current = it }

    private fun pushSettingsNow(s: Snapshot? = current) {
        s ?: return
        MilionNative.liveSetSettings(engine, s.mode, s.preset, s.analyse, s.tune, s.macros, s.cleanup,
                                     s.separated, s.voicePreset, s.guitarPreset, s.voiceDb)
    }

    /** Manda os ajustes para a prévia; depois de parar de mexer, acerta o volume da prévia. */
    private fun pushSettings(measure: Boolean = true) {
        savedUri = null
        val s = snapshot()
        val switched = s.separated != lastSeparated
        lastSeparated = s.separated
        viewModelScope.launch(engineThread) {
            pushSettingsNow(s)
            summary = MilionNative.liveSummary(engine)
            // Trocou entre o som do vídeo e as faixas separadas: recomeça a prévia do mesmo ponto.
            if (switched) withContext(Dispatchers.Main) { player.seekTo(player.currentPosition) }
        }
        if (measure) measureLoudness(900)
    }

    // Mede o volume da mixagem num trecho e acerta a prévia (roda ao lado dos ajustes, sem travá-los).
    private fun measureLoudness(afterMs: Long) {
        val previous = loudnessJob
        loudnessJob = viewModelScope.launch(Dispatchers.Default) {
            previous?.cancelAndJoin()
            delay(afterMs)
            MilionNative.liveMatchLoudness(engine)
        }
    }

    fun chooseMode(m: Mode) {
        if (m == mode) return
        mode = m
        preset = prefs.getString("preset_${m.index}", "") ?: ""
        prefs.edit().putInt("mode", m.index).apply()
        pushSettings()
        if (m == Mode.Both && separate) startSeparation()
    }

    fun choosePreset(name: String) {
        preset = name
        prefs.edit().putString("preset_${mode.index}", name).apply()
        pushSettings()
    }

    fun changeAnalyse(on: Boolean) { analyse = on; prefs.edit().putBoolean("analyse", on).apply(); pushSettings() }
    fun changeTune(on: Boolean) { tune = on; prefs.edit().putBoolean("tune", on).apply(); pushSettings() }

    fun setValue(i: Int, v: Float) {
        if (values[i] == v) return
        values[i] = v
        prefs.edit().putFloat(macros()[i].key, v).apply()
        pushSettings()
    }

    fun resetValues() { for (i in values.indices) { values[i] = 0f; prefs.edit().putFloat(macros()[i].key, 0f).apply() }; pushSettings() }

    fun toggleBypass(original: Boolean) {
        bypass = original
        MilionNative.liveSetBypass(engine, original)
    }

    private fun fileName(): String =
        "Milion " + SimpleDateFormat("yyyy-MM-dd HH.mm.ss", Locale.US).format(Date()) + ".mp4"

    /** Gera o vídeo final com os ajustes atuais (o mesmo som da prévia, no volume final) e salva na galeria. */
    fun export(then: (Uri) -> Unit = {}) {
        savedUri?.let { then(it); return }
        val src = video ?: return
        if (phase is Phase.Working) return
        cancelRequested = false
        player.pause()
        val ctx = getApplication<Application>()
        val s = snapshot()
        exportJob = viewModelScope.launch(engineThread) {
            try {
                if (extracted == null || !sourceWav.exists()) {
                    phase = Phase.Working("Lendo o áudio do vídeo", 0f)
                    extracted = extractAudioToWav(ctx, src, sourceWav) { p -> phase = Phase.Working("Lendo o áudio do vídeo", 0.1f * p) }
                }
                val audio = extracted!!
                val mixedWav = File(work, "mixado.wav")
                phase = Phase.Working("Mixando com o Milion", 0.1f)
                val report = MilionNative.Progress { p ->
                    phase = Phase.Working("Mixando com o Milion", 0.1f + 0.7f * p)
                    !cancelRequested
                }
                val result = if (s.separated)
                    MilionNative.renderStems(voiceWav.absolutePath, guitarWav.absolutePath, mixedWav.absolutePath,
                        s.voicePreset, s.guitarPreset, s.analyse, s.tune, s.macros, s.cleanup, s.voiceDb, -14f, report)
                else
                    MilionNative.render(sourceWav.absolutePath, mixedWav.absolutePath, s.mode, s.preset, s.analyse, s.tune,
                        s.macros, s.cleanup, -14f, report)
                if (result == "cancelado") { phase = Phase.Idle; return@launch }
                val lines = result.split('\n', limit = 2)
                if (lines[0] != "ok") throw MediaException(lines.getOrElse(1) { "A mixagem falhou." })
                work.listFiles { f -> f.name.startsWith("milion-") && f.name.endsWith(".mp4") }?.forEach { it.delete() }
                val out = File(work, "milion-${System.currentTimeMillis()}.mp4")
                phase = Phase.Working("Juntando com a imagem", 0.8f)
                muxVideoWithAudio(ctx, src, mixedWav, audio.startUs, out) { p -> phase = Phase.Working("Juntando com a imagem", 0.8f + 0.15f * p) }
                phase = Phase.Working("Salvando na galeria", 0.97f)
                val uri = withContext(Dispatchers.IO) { saveToGallery(ctx, out, fileName()) }
                savedUri = uri
                summary = lines.getOrElse(1) { summary }
                phase = Phase.Idle
                message = "Salvo na galeria (Filmes/Milion)"
                withContext(Dispatchers.Main) { then(uri) }
            } catch (e: Exception) {
                phase = Phase.Failed(e.message ?: e.toString())
            }
        }
    }

    fun cancel() { cancelRequested = true }

    fun shareIntent(uri: Uri): Intent =
        Intent.createChooser(Intent(Intent.ACTION_SEND).apply {
            type = "video/mp4"
            putExtra(Intent.EXTRA_STREAM, uri)
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }, "Compartilhar vídeo")

    // Depois de todas as propriedades (a ordem de inicialização importa).
    init { pushSettings(measure = false) }

    override fun onCleared() {
        player.release()
        sepCancel = true
        // O motor só some depois que nada mais o usa: player solto, medição e fila de ajustes no fim.
        val pending = listOfNotNull(loudnessJob, exportJob, sepJob)
        @OptIn(kotlinx.coroutines.DelicateCoroutinesApi::class)
        kotlinx.coroutines.GlobalScope.launch(engineThread) {
            pending.forEach { it.join() }
            MilionNative.liveDestroy(engine)
        }
    }
}
