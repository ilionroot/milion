package audio.milion.app

import android.content.Context
import android.content.Intent
import android.os.SystemClock
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.core.content.ContextCompat
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Deferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch
import java.io.File

/**
 * Separação da voz e do violão que não depende da tela: roda no processo do app enquanto o
 * SeparationService (com a notificação de progresso) o mantém vivo, mesmo com o app fechado ou a
 * tela apagada. A tela só acompanha (task) e recebe o resultado.
 */
object Separator {
    sealed interface Result {
        data object Done : Result
        data object Cancelled : Result
        data class Failed(val message: String) : Result
    }

    /** Etapa e progresso atuais (null = nada rodando). Estado do Compose: a tela atualiza sozinha. */
    var task by mutableStateOf<SepTask?>(null); private set
    /** Nome do vídeo (para a notificação). */
    var title: String = ""; private set
    /** Projeto do vídeo que está sendo separado (para a notificação abrir nele). */
    @Volatile var projectId: String? = null; private set
    /** Último resultado, para a notificação final. */
    var lastResult: Result? = null; private set

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    @Volatile private var cancelFlag = false
    private var runningKey: String? = null
    private var current: CompletableDeferred<Result>? = null

    val isRunning get() = current?.isActive == true

    /**
     * Separa "source" em voiceOut/guitarOut (baixando a IA antes, se faltar) e grava "key" em keyFile.
     * Se a mesma separação já está rodando, devolve a mesma espera.
     */
    @Synchronized
    fun start(context: Context, key: String, name: String, source: File, voiceOut: File, guitarOut: File, keyFile: File,
              project: String? = null): Deferred<Result> {
        current?.let { if (it.isActive && runningKey == key) return it }
        if (current?.isActive == true) cancelFlag = true // outro vídeo: o anterior para
        val previous = current
        val done = CompletableDeferred<Result>()
        current = done
        runningKey = key
        title = name
        projectId = project
        val app = context.applicationContext
        scope.launch {
            previous?.await()
            cancelFlag = false
            cancelledByUser = false
            val r = run(app, key, source, voiceOut, guitarOut, keyFile)
            lastResult = r
            if (current === done) { task = null; runningKey = null }
            if (r is Result.Cancelled && cancelledByUser && project != null) Projects.load(app, project)?.let { p ->
                // Cancelou pela notificação: o projeto não volta a separar sozinho ao abrir.
                p.settings?.let { Projects.saveSettings(p, it.put("separate", false)) }
            }
            cancelledByUser = false
            done.complete(r)
        }
        ContextCompat.startForegroundService(app, Intent(app, SeparationService::class.java))
        return done
    }

    fun cancel() { cancelFlag = true }

    @Volatile private var cancelledByUser = false
    /** Cancelar pelo botão da notificação. */
    fun cancelFromNotification() { cancelledByUser = true; cancel() }

    private fun run(ctx: Context, key: String, source: File, voiceOut: File, guitarOut: File, keyFile: File): Result {
        try {
            if (!ModelStore.isReady(ctx)) {
                CrashReport.stage(ctx, "baixando a IA")
                val stage = "Baixando a IA (só na primeira vez, 320 MB)"
                task = SepTask(stage, ModelStore.downloaded(ctx))
                ModelStore.download(ctx) { p -> task = SepTask(stage, p); !cancelFlag }
            }
            val stage = "Separando a voz do violão"
            task = SepTask(stage, 0f)
            keyFile.delete()
            CrashReport.stage(ctx, "separando a voz do violão (${source.length() / 1_000_000} MB de áudio)")
            val t0 = SystemClock.elapsedRealtime()
            val vTmp = File(voiceOut.parentFile, "separando-voz.wav")
            val gTmp = File(guitarOut.parentFile, "separando-violao.wav")
            val r = MilionNative.separate(ModelStore.file(ctx).absolutePath, source.absolutePath, vTmp.absolutePath, gTmp.absolutePath) { p ->
                val elapsed = (SystemClock.elapsedRealtime() - t0) / 1000.0
                val left = if (p > 0.03f && elapsed > 5) (elapsed * (1 - p) / p).toInt() else null
                task = SepTask(stage, p, left)
                !cancelFlag
            }
            CrashReport.stage(ctx, null)
            if (r == "cancelado") return Result.Cancelled
            if (!r.startsWith("ok")) return Result.Failed(r.substringAfter('\n', "A separação falhou."))
            voiceOut.delete(); guitarOut.delete()
            if (!vTmp.renameTo(voiceOut) || !gTmp.renameTo(guitarOut)) return Result.Failed("Não consegui guardar as faixas separadas.")
            keyFile.writeText(key)
            CrashReport.stage(ctx, null)
            return Result.Done
        } catch (e: ModelStore.Cancelled) {
            return Result.Cancelled
        } catch (e: Exception) {
            return Result.Failed(e.message ?: e.toString())
        }
    }
}
