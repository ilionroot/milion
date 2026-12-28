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

/** De onde vem a nota (os mesmos valores do NoteOrigin em C++): de versão antiga, da automática ou movida à mão. */
const val NOTE_LEGACY = 0
const val NOTE_AUTO = 1
const val NOTE_MOVED = 2

/** Uma nota da voz no editor (segundos; alturas em MIDI). target é a nota para onde ela vai. */
data class EditNote(val start: Float, val end: Float, val detected: Float, val target: Int, val enabled: Boolean = true,
                    val origin: Int = NOTE_AUTO)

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
    /** O projeto aberto (pasta com o áudio, as faixas, as notas e os ajustes deste vídeo). */
    var project by mutableStateOf<Project?>(null); private set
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
    /** Prévia das faixas separadas: 0 = as duas, 1 = só a voz, 2 = só o violão. */
    var listen by mutableStateOf(0); private set
    /** O que salvar: 0 = tudo, 1 = só a voz, 2 = só o violão (só com as faixas separadas). */
    var saveWhat by mutableStateOf(0); private set
    /** Salvar o vídeo (true) ou só o áudio em WAV (false). */
    var saveVideo by mutableStateOf(prefs.getBoolean("saveVideo", true)); private set
    private var savedMime = "video/mp4"
    private var localTask by mutableStateOf<SepTask?>(null)
    /** Etapa da separação (a parte longa roda no Separator, que continua com o app fechado). */
    val sepTask: SepTask? get() = Separator.task?.takeIf { sepRunning && Separator.projectId == project?.id } ?: localTask
    private var sepRunning by mutableStateOf(false)
    var sepError by mutableStateOf<String?>(null); private set
    /** As duas faixas deste vídeo estão prontas e tocando na prévia. */
    var stemsReady by mutableStateOf(false); private set
    /** Separado de verdade agora (o que a prévia e a exportação usam). */
    val separated get() = mode == Mode.Both && separate && stemsReady

    // Afinação da voz separada. Tom e escala são de cada vídeo (-1 = o que o app achou na voz).
    var pitchKey by mutableStateOf(-1); private set
    var pitchScale by mutableStateOf(-1); private set
    var pitchSpeed by mutableStateOf(prefs.getFloat("pitchSpeed", 40f)); private set
    var pitchHumanize by mutableStateOf(prefs.getFloat("pitchHumanize", 40f)); private set
    /** Afinar à mão (pelas notas do editor) em vez de pelo tom. */
    var tuneManual by mutableStateOf(false); private set
    var detectedKey by mutableStateOf(-1); private set
    var detectedScale by mutableStateOf(-1); private set
    val notes = mutableStateListOf<EditNote>()
    /** Curva cantada: tempo, midi, tempo, midi... (midi < 0 = sem voz). */
    var trace by mutableStateOf(FloatArray(0)); private set
    var notesLoading by mutableStateOf(false); private set
    var canUndo by mutableStateOf(false); private set
    private val undoStack = ArrayDeque<List<EditNote>>()
    private var notesJob: Job? = null
    private var saveJob: Job? = null
    fun keyInUse() = if (pitchKey >= 0) pitchKey else detectedKey
    fun scaleInUse() = if (pitchScale >= 0) pitchScale else detectedScale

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
    // Arquivos do projeto aberto (trocam junto com o projeto).
    private var sourceWav = File(work, "original.wav")
    private var voiceWav = File(work, "separado-voz.wav")
    private var guitarWav = File(work, "separado-violao.wav")
    private var stemsKey = File(work, "separado.txt")   // de que vídeo são as faixas
    // Notas editadas (com a chave do vídeo): da voz separada ou do áudio do vídeo (modo Voz).
    private var notesFileSep = File(work, "notas.txt")
    private var traceFileSep = File(work, "curva.bin")
    private var notesFileSrc = File(work, "notas-original.txt")
    private var traceFileSrc = File(work, "curva-original.bin")
    private var projectSaveJob: Job? = null
    private var notesFile = notesFileSep
    private var traceFile = traceFileSep
    private var notesFor: String? = null   // de que áudio são as notas carregadas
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

    /** Abre um vídeo novo (cria o projeto dele). */
    fun open(uri: Uri) { openProject(Projects.create(getApplication(), uri).id) }

    /** Abre um projeto com tudo como estava. false = o projeto não existe mais. */
    fun openProject(id: String): Boolean {
        if (project?.id == id && project?.dir?.exists() == true) return true
        val p = Projects.load(getApplication(), id)?.let { Projects.relinkVideo(getApplication(), it) } ?: return false
        sepJob?.cancel()   // a separação do projeto anterior continua no Separator, só a espera daqui para
        sepRunning = false; localTask = null
        project = p
        sourceWav = p.sourceWav; voiceWav = p.voiceWav; guitarWav = p.guitarWav; stemsKey = p.stemsKey
        notesFileSep = File(p.dir, "notas.txt"); traceFileSep = File(p.dir, "curva.bin")
        notesFileSrc = File(p.dir, "notas-original.txt"); traceFileSrc = File(p.dir, "curva-original.bin")
        notesFile = notesFileSep; traceFile = traceFileSep
        val uri = p.video
        video = uri
        savedUri = null
        phase = Phase.Idle
        summary = ""
        extracted = null
        // Faixas separadas eram do vídeo anterior.
        sepCancel = true
        stemsReady = false
        sepError = null
        notesJob?.cancel()
        notes.clear(); trace = FloatArray(0); undoStack.clear(); canUndo = false; notesFor = null
        pitchKey = -1; pitchScale = -1; tuneManual = false; detectedKey = -1; detectedScale = -1
        listen = 0; saveWhat = 0
        p.settings?.let(::applySettings)
        MilionNative.liveSetListen(engine, 0)
        viewModelScope.launch(engineThread) { MilionNative.liveClearStems(engine) }
        pushSettings(measure = false)
        player.setMediaItem(MediaItem.fromUri(uri))
        player.prepare()
        player.playWhenReady = true
        // Lê o áudio inteiro para a análise e para medir o volume; enquanto isso a prévia já toca com o preset.
        // Projeto já aberto antes: o áudio lido fica na pasta dele.
        viewModelScope.launch(Dispatchers.IO) {
            try {
                preparing = "Analisando a gravação..."
                keepVideo(p)
                extracted = readAudioInfo(p) ?: run {
                    p.audioInfo.delete()
                    extractAudioToWav(getApplication(), uri, p.sourceWav) {}.also { a ->
                        p.audioInfo.writeText("${a.startUs} ${a.sampleRate} ${a.channels}")
                    }
                }
                if (project?.id != p.id) return@launch
                withContext(engineThread) {
                    MilionNative.liveLoadSource(engine, p.sourceWav.absolutePath)
                    pushSettingsNow()
                    summary = MilionNative.liveSummary(engine)
                }
                measureLoudness(0)
                if (separate && mode == Mode.Both) withContext(Dispatchers.Main) { startSeparation() }
                if (mode == Mode.Voice && tuneManual) withContext(Dispatchers.Main) { ensureNotes(keepManual = true) }
            } catch (e: Exception) {
                message = if (!Projects.videoAvailable(getApplication(), p)) "O vídeo deste projeto não abre mais (foi apagado da galeria?)."
                          else e.message ?: "Não consegui ler o áudio do vídeo."
            } finally {
                preparing = null
            }
        }
        return true
    }

    private fun readAudioInfo(p: Project): ExtractedAudio? = try {
        if (!p.audioInfo.exists() || !p.sourceWav.exists()) null
        else p.audioInfo.readText().trim().split(' ').let { ExtractedAudio(it[0].toLong(), it[1].toInt(), it[2].toInt()) }
    } catch (_: Exception) { null }

    /**
     * Vídeo que veio de outro app sem acesso duradouro: copia para a pasta do projeto, para dar
     * para voltar nele depois.
     */
    private fun keepVideo(p: Project) {
        val ctx = getApplication<Application>()
        if (p.video.scheme != "content") return
        if (ctx.contentResolver.persistedUriPermissions.any { it.uri == p.video && it.isReadPermission }) return
        val copy = File(p.dir, "video.mp4")
        val tmp = File(p.dir, "video.tmp")
        ctx.contentResolver.openInputStream(p.video)?.use { input -> tmp.outputStream().use { input.copyTo(it) } } ?: return
        tmp.renameTo(copy)
        val np = Projects.withVideo(p, Uri.fromFile(copy))
        if (project?.id == p.id) project = np
    }

    // ---------------------------------------------------------------- ajustes do projeto

    private fun settingsJson() = org.json.JSONObject().apply {
        put("mode", mode.index); put("preset", preset); put("analyse", analyse); put("tune", tune)
        put("values", org.json.JSONArray(values.map { it.toDouble() }))
        put("separate", separate); put("voicePreset", voicePreset); put("guitarPreset", guitarPreset)
        put("voiceDb", voiceDb.toDouble()); put("pitchSpeed", pitchSpeed.toDouble()); put("pitchHumanize", pitchHumanize.toDouble())
        put("tuneManual", tuneManual); put("saveVideo", saveVideo)
    }

    private fun applySettings(o: org.json.JSONObject) {
        mode = Mode.of(o.optInt("mode", mode.index))
        preset = o.optString("preset", preset)
        analyse = o.optBoolean("analyse", analyse)
        tune = o.optBoolean("tune", tune)
        o.optJSONArray("values")?.let { a -> for (i in values.indices) if (i < a.length()) values[i] = a.getDouble(i).toFloat() }
        separate = o.optBoolean("separate", separate)
        voicePreset = o.optString("voicePreset", voicePreset)
        guitarPreset = o.optString("guitarPreset", guitarPreset)
        voiceDb = o.optDouble("voiceDb", voiceDb.toDouble()).toFloat()
        pitchSpeed = o.optDouble("pitchSpeed", pitchSpeed.toDouble()).toFloat()
        pitchHumanize = o.optDouble("pitchHumanize", pitchHumanize.toDouble()).toFloat()
        tuneManual = o.optBoolean("tuneManual", false)
        saveVideo = o.optBoolean("saveVideo", saveVideo)
    }

    /** Guarda os ajustes no projeto (logo depois de parar de mexer). */
    private fun saveProjectSoon() {
        val p = project ?: return
        val json = settingsJson()
        projectSaveJob?.cancel()
        projectSaveJob = viewModelScope.launch(Dispatchers.IO) {
            delay(400)
            try {
                val np = Projects.saveSettings(Projects.load(getApplication(), p.id) ?: return@launch, json)
                withContext(Dispatchers.Main) { if (project?.id == np.id) project = np }
            } catch (_: Exception) {}
        }
    }

    // ---------------------------------------------------------------- voz e violão separados

    private fun keyFor(uri: Uri) = "${project?.id ?: uri}\n${sourceWav.length()}"

    /** Liga/desliga a separação. Ligar baixa a IA (só na primeira vez) e separa este vídeo. */
    fun changeSeparate(on: Boolean) {
        separate = on
        prefs.edit().putBoolean("separate", on).apply()
        if (on) startSeparation() else { sepCancel = true; Separator.cancel() }
        pushSettings()
    }

    fun cancelSeparation() {
        sepCancel = true
        Separator.cancel()
        separate = false
        prefs.edit().putBoolean("separate", false).apply()
        pushSettings()
    }

    fun startSeparation() {
        if (sepJob?.isActive == true || stemsReady) return
        val uri = video ?: return
        val p = project ?: return
        val ctx = getApplication<Application>()
        sepError = null
        sepCancel = false
        sepJob = viewModelScope.launch(Dispatchers.IO) {
            try {
                // Espera o áudio do vídeo (lido ao abrir).
                localTask = SepTask("Preparando", 0f)
                while (extracted == null || !p.sourceWav.exists()) {
                    if (sepCancel || project?.id != p.id) return@launch
                    if (preparing == null && extracted == null) throw MediaException("Não consegui ler o áudio do vídeo.")
                    delay(200)
                }
                val key = "${p.id}\n${p.sourceWav.length()}"
                if (!(p.hasStems && p.stemsKey.readText() == key)) {
                    // Uma separação de cada vez: se outro projeto está separando, espera a vez.
                    while (Separator.isRunning && Separator.projectId != p.id) {
                        localTask = SepTask("Na fila: outro vídeo está sendo separado", 0f)
                        if (sepCancel || project?.id != p.id) return@launch
                        delay(1000)
                    }
                    File(p.dir, "notas.txt").delete(); File(p.dir, "curva.bin").delete()
                    if (notesFor == "sep") notesFor = null
                    // Roda fora da tela (serviço com notificação): continua com o app em segundo plano.
                    sepRunning = true
                    val r = Separator.start(ctx, key, p.name, p.sourceWav, p.voiceWav, p.guitarWav, p.stemsKey, p.id).await()
                    sepRunning = false
                    when (r) {
                        is Separator.Result.Cancelled -> {
                            // Cancelado pela notificação: a chave de separar desliga.
                            if (!sepCancel && project?.id == p.id) withContext(Dispatchers.Main) {
                                separate = false
                                prefs.edit().putBoolean("separate", false).apply()
                                pushSettings(measure = false)
                            }
                            return@launch
                        }
                        is Separator.Result.Failed -> throw MediaException(r.message)
                        else -> {}
                    }
                }
                if (project?.id != p.id || sepCancel) return@launch
                localTask = SepTask("Preparando a prévia", 1f)
                val ok = withContext(engineThread) { MilionNative.liveLoadStems(engine, p.voiceWav.absolutePath, p.guitarWav.absolutePath) }
                if (!ok) throw MediaException("Não consegui abrir as faixas separadas.")
                withContext(Dispatchers.Main) {
                    if (project?.id != p.id) return@withContext
                    stemsReady = true
                    savedUri = null
                    pushSettings()
                    ensureNotes()
                }
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Exception) {
                if (project?.id == p.id) sepError = e.message ?: e.toString()
            } finally {
                if (project?.id == p.id) { sepRunning = false; localTask = null }
            }
        }
    }

    fun chooseListen(which: Int) { listen = which; MilionNative.liveSetListen(engine, which) }
    fun chooseSaveWhat(which: Int) { if (which != saveWhat) { saveWhat = which; savedUri = null } }
    fun chooseSaveVideo(on: Boolean) { if (on != saveVideo) { saveVideo = on; savedUri = null; prefs.edit().putBoolean("saveVideo", on).apply(); saveProjectSoon() } }

    fun chooseVoicePreset(name: String) { voicePreset = name; prefs.edit().putString("voicePreset", name).apply(); pushSettings() }
    fun chooseGuitarPreset(name: String) { guitarPreset = name; prefs.edit().putString("guitarPreset", name).apply(); pushSettings() }
    fun changeVoiceDb(db: Float) {
        if (db == voiceDb) return
        voiceDb = db
        prefs.edit().putFloat("voiceDb", db).apply()
        pushSettings()
    }

    // ---------------------------------------------------------------- afinação da voz

    fun choosePitchKey(k: Int) { pitchKey = k; retargetAutoNotes(); afterPitchChange() }
    fun choosePitchScale(sc: Int) { pitchScale = sc; retargetAutoNotes(); afterPitchChange() }
    fun changePitchSpeed(v: Float) { if (v == pitchSpeed) return; pitchSpeed = v; prefs.edit().putFloat("pitchSpeed", v).apply(); pushSettings(measure = false) }
    fun changePitchHumanize(v: Float) { if (v == pitchHumanize) return; pitchHumanize = v; prefs.edit().putFloat("pitchHumanize", v).apply(); pushSettings(measure = false) }
    fun changeTuneManual(on: Boolean) { tuneManual = on; ensureNotes(keepManual = true); saveNotesSoon(); pushSettings(measure = false) }

    /** Dá para afinar à mão: modo Voz ou voz separada. */
    val canTuneByHand get() = mode == Mode.Voice || separated

    /** Carrega as notas do áudio que está sendo afinado (voz separada ou o áudio do vídeo no modo Voz). */
    private fun ensureNotes(keepManual: Boolean = false) {
        val uri = video ?: return
        if (extracted == null) return
        val want = when {
            separated -> "sep"
            mode == Mode.Voice -> "src"
            else -> return
        }
        if (notesFor == want) return
        notesFor = want
        notesFile = if (want == "sep") notesFileSep else notesFileSrc
        traceFile = if (want == "sep") traceFileSep else traceFileSrc
        notes.clear(); trace = FloatArray(0); undoStack.clear(); canUndo = false
        loadVoiceNotes(keyFor(uri), if (want == "sep") voiceWav else sourceWav, if (keepManual) tuneManual else null)
    }

    /** A nota que a automática escolhe para esta altura no tom em uso (sem tom: o semitom mais perto). */
    private fun autoTarget(detected: Float): Int {
        val k = keyInUse()
        return if (k >= 0) nearestInScale(detected, k, scaleInUse().coerceAtLeast(0)) else Math.round(detected)
    }

    /** As notas não editadas acompanham o tom e a escala, como a automática. */
    private fun retargetAutoNotes() {
        for (i in notes.indices)
            if (notes[i].origin == NOTE_AUTO) notes[i] = notes[i].copy(target = autoTarget(notes[i].detected))
    }

    private fun afterPitchChange() { saveNotesSoon(); pushSettings(measure = false) }

    private fun pushUndo() {
        undoStack.addLast(notes.toList())
        if (undoStack.size > 50) undoStack.removeFirst()
        canUndo = true
    }

    private fun notesChanged() {
        savedUri = null
        saveNotesSoon()
        if (tuneManual) pushSettings(measure = false)
    }

    /** Muda a nota de destino (o arrastar no editor; empurra o desfazer só no começo do gesto). */
    fun setNoteTarget(i: Int, target: Int, newGesture: Boolean) {
        if (i !in notes.indices || notes[i].target == target) return
        if (newGesture) pushUndo()
        notes[i] = notes[i].copy(target = target.coerceIn(24, 96), enabled = true, origin = moved(notes[i]))
        notesChanged()
    }

    private fun moved(n: EditNote) = if (n.origin == NOTE_LEGACY) NOTE_LEGACY else NOTE_MOVED

    fun toggleNote(i: Int) {
        if (i !in notes.indices) return
        pushUndo()
        notes[i] = notes[i].copy(enabled = !notes[i].enabled)
        notesChanged()
    }

    /** Todas as notas para a nota mais perto no tom e escala em uso. */
    fun snapNotesToScale() {
        val k = keyInUse().coerceAtLeast(0)
        val sc = scaleInUse().let { if (it < 0) 0 else it }
        pushUndo()
        for (i in notes.indices) notes[i] = notes[i].copy(target = nearestInScale(notes[i].detected, k, sc), enabled = true, origin = moved(notes[i]))
        notesChanged()
    }

    /** Desfaz as edições: todas as notas voltam a tocar como na afinação automática. */
    fun resetNotes() {
        pushUndo()
        for (i in notes.indices) notes[i] = notes[i].copy(target = autoTarget(notes[i].detected), enabled = true, origin = NOTE_AUTO)
        notesChanged()
    }

    fun undoNotes() {
        val prev = undoStack.removeLastOrNull() ?: return
        notes.clear(); notes.addAll(prev)
        retargetAutoNotes() // o tom pode ter mudado desde essa etapa
        canUndo = undoStack.isNotEmpty()
        notesChanged()
    }

    private fun loadVoiceNotes(key: String, audio: File, manual: Boolean? = null) {
        notesJob?.cancel()
        notesLoading = true
        notesJob = viewModelScope.launch(Dispatchers.IO) {
            try {
                var loaded = false
                if (notesFile.exists() && traceFile.exists()) {
                    val lines = notesFile.readLines()
                    if (lines.size >= 2 && lines[0] == key.replace('\n', ' ')) {
                        val h = lines[1].split(' ')
                        val list = lines.drop(2).mapNotNull { l ->
                            val f = l.split(' ')
                            if (f.size < 5) null else EditNote(f[0].toFloat(), f[1].toFloat(), f[2].toFloat(), f[3].toInt(), f[4] == "1",
                                                                       f.getOrNull(5)?.toIntOrNull() ?: NOTE_LEGACY)
                        }
                        val tr = java.io.DataInputStream(traceFile.inputStream().buffered()).use { d -> FloatArray(d.readInt()) { d.readFloat() } }
                        withContext(Dispatchers.Main) {
                            detectedKey = h[0].toInt(); detectedScale = h[1].toInt()
                            pitchKey = h[2].toInt(); pitchScale = h[3].toInt(); tuneManual = manual ?: (h[4] == "1")
                            notes.clear(); notes.addAll(list); trace = tr
                        }
                        loaded = true
                    }
                }
                if (!loaded) {
                    val a = MilionNative.voiceNotes(audio.absolutePath)
                    val nNotes = a[2].toInt(); val nTrace = a[3].toInt()
                    val list = (0 until nNotes).map { i ->
                        val o = 4 + i * 4
                        EditNote(a[o], a[o + 1], a[o + 2], Math.round(a[o + 3]))
                    }
                    val tr = a.copyOfRange(4 + nNotes * 4, 4 + nNotes * 4 + nTrace * 2)
                    java.io.DataOutputStream(traceFile.outputStream().buffered()).use { d -> d.writeInt(tr.size); tr.forEach { d.writeFloat(it) } }
                    withContext(Dispatchers.Main) {
                        detectedKey = a[0].toInt(); detectedScale = a[1].toInt()
                        notes.clear(); notes.addAll(list); trace = tr
                        undoStack.clear(); canUndo = false
                        if (pitchKey >= 0 || pitchScale >= 0) retargetAutoNotes() // tom escolhido antes de ler as notas
                    }
                    writeNotes(key)
                }
                withContext(Dispatchers.Main) { pushSettings(measure = false) }
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Exception) {
                message = "Não consegui ler as notas da voz."
            } finally {
                notesLoading = false
            }
        }
    }

    private fun writeNotes(key: String) {
        val sb = StringBuilder()
        sb.append(key.replace('\n', ' ')).append('\n')
        sb.append("$detectedKey $detectedScale $pitchKey $pitchScale ${if (tuneManual) 1 else 0}\n")
        for (n in notes.toList()) sb.append("${n.start} ${n.end} ${n.detected} ${n.target} ${if (n.enabled) 1 else 0} ${n.origin}\n")
        notesFile.writeText(sb.toString())
    }

    private fun saveNotesSoon() {
        val uri = video ?: return
        if (notesFor == null || notesLoading) return
        val key = keyFor(uri)
        saveJob?.cancel()
        saveJob = viewModelScope.launch(Dispatchers.IO) {
            delay(600)
            try { writeNotes(key) } catch (_: Exception) {}
        }
    }

    private fun pitchArray(): FloatArray {
        val k = keyInUse(); val sc = scaleInUse()
        return floatArrayOf(k.toFloat(), (if (k >= 0) sc else -1).toFloat(), pitchSpeed, pitchHumanize, if (tuneManual) 1f else 0f)
    }

    private fun notesArray(): FloatArray {
        if (!tuneManual) return FloatArray(0)
        val list = notes.toList()
        val out = FloatArray(list.size * 6)
        list.forEachIndexed { i, n ->
            val o = i * 6
            out[o] = n.start; out[o + 1] = n.end; out[o + 2] = n.detected
            out[o + 3] = n.target.toFloat(); out[o + 4] = if (n.enabled) 1f else 0f
            out[o + 5] = n.origin.toFloat()
        }
        return out
    }

    /** Os ajustes como estão agora (lidos na thread da tela: o estado do Compose não é lido nas outras). */
    private class Snapshot(val mode: Int, val preset: String, val analyse: Boolean, val tune: Boolean,
                           val macros: FloatArray, val cleanup: Float, val separated: Boolean,
                           val voicePreset: String, val guitarPreset: String, val voiceDb: Float,
                           val pitch: FloatArray, val notes: FloatArray)
    @Volatile private var current: Snapshot? = null
    private fun snapshot() = Snapshot(mode.index, presetName(), analyse, tune, FloatArray(5) { values[it] }, values[5],
                                      separated, voicePreset, guitarPreset, voiceDb, pitchArray(), notesArray()).also { current = it }

    private fun pushSettingsNow(s: Snapshot? = current) {
        s ?: return
        MilionNative.liveSetSettings(engine, s.mode, s.preset, s.analyse, s.tune, s.macros, s.cleanup,
                                     s.separated, s.voicePreset, s.guitarPreset, s.voiceDb, s.pitch, s.notes)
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
        saveProjectSoon()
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
        if (tuneManual) ensureNotes(keepManual = true)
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

    private fun fileName(suffix: String, ext: String): String =
        "Milion " + SimpleDateFormat("yyyy-MM-dd HH.mm.ss", Locale.US).format(Date()) + suffix + "." + ext

    /** Gera o vídeo final com os ajustes atuais (o mesmo som da prévia, no volume final) e salva na galeria. */
    fun export(then: (Uri) -> Unit = {}) {
        savedUri?.let { then(it); return }
        val src = video ?: return
        if (phase is Phase.Working) return
        cancelRequested = false
        player.pause()
        val ctx = getApplication<Application>()
        val s = snapshot()
        val what = if (s.separated) saveWhat else 0
        val asVideo = saveVideo
        val suffix = when (what) { 1 -> " - voz"; 2 -> " - violão"; else -> "" }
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
                        s.voicePreset, s.guitarPreset, s.analyse, s.tune, s.macros, s.cleanup, s.voiceDb, -14f,
                        s.pitch, s.notes, what, report)
                else
                    MilionNative.render(sourceWav.absolutePath, mixedWav.absolutePath, s.mode, s.preset, s.analyse, s.tune,
                        s.macros, s.cleanup, -14f, s.pitch, s.notes, report)
                if (result == "cancelado") { phase = Phase.Idle; return@launch }
                val lines = result.split('\n', limit = 2)
                if (lines[0] != "ok") throw MediaException(lines.getOrElse(1) { "A mixagem falhou." })
                val uri: Uri
                if (asVideo) {
                    work.listFiles { f -> f.name.startsWith("milion-") && f.name.endsWith(".mp4") }?.forEach { it.delete() }
                    val out = File(work, "milion-${System.currentTimeMillis()}.mp4")
                    phase = Phase.Working("Juntando com a imagem", 0.8f)
                    muxVideoWithAudio(ctx, src, mixedWav, audio.startUs, out) { p -> phase = Phase.Working("Juntando com a imagem", 0.8f + 0.15f * p) }
                    phase = Phase.Working("Salvando na galeria", 0.97f)
                    uri = withContext(Dispatchers.IO) { saveToGallery(ctx, out, fileName(suffix, "mp4")) }
                    savedMime = "video/mp4"
                    message = "Salvo na galeria (Filmes/Milion)"
                } else {
                    phase = Phase.Working("Salvando o áudio", 0.95f)
                    uri = withContext(Dispatchers.IO) { saveAudioToMusic(ctx, mixedWav, fileName(suffix, "wav")) }
                    savedMime = "audio/wav"
                    message = "Áudio salvo em Música/Milion"
                }
                savedUri = uri
                summary = lines.getOrElse(1) { summary }
                phase = Phase.Idle
                withContext(Dispatchers.Main) { then(uri) }
            } catch (e: Exception) {
                phase = Phase.Failed(e.message ?: e.toString())
            }
        }
    }

    fun cancel() { cancelRequested = true }

    fun shareIntent(uri: Uri): Intent =
        Intent.createChooser(Intent(Intent.ACTION_SEND).apply {
            type = savedMime
            putExtra(Intent.EXTRA_STREAM, uri)
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }, if (savedMime.startsWith("audio")) "Compartilhar áudio" else "Compartilhar vídeo")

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
