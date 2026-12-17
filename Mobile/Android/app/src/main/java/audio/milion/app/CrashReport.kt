package audio.milion.app

import android.app.ActivityManager
import android.app.ApplicationExitInfo
import android.content.Context
import android.os.Build
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * Quando o app fecha sozinho, guarda o motivo para mostrar na próxima vez que abrir
 * (a pessoa copia e manda para a gente, sem precisar de cabo nem de logcat).
 */
object CrashReport {
    private fun file(ctx: Context) = File(ctx.filesDir, "ultimo-erro.txt")
    private fun etapa(ctx: Context) = File(ctx.filesDir, "etapa.txt")

    /** Erros do Kotlin/Java: grava a pilha e deixa o Android fechar o app como sempre. */
    fun install(ctx: Context) {
        val app = ctx.applicationContext
        val previous = Thread.getDefaultUncaughtExceptionHandler()
        if (previous is Handler) return
        Thread.setDefaultUncaughtExceptionHandler(Handler(app, previous))
    }

    private class Handler(val app: Context, val previous: Thread.UncaughtExceptionHandler?) : Thread.UncaughtExceptionHandler {
        override fun uncaughtException(t: Thread, e: Throwable) {
            try {
                file(app).writeText(header(app) + "Erro na linha \"${t.name}\":\n" + e.stackTraceToString().take(12_000))
            } catch (_: Throwable) {}
            previous?.uncaughtException(t, e)
        }
    }

    /** Marca o que o app está fazendo (ex.: separando), para saber onde estava se fechar sem aviso. */
    fun stage(ctx: Context, what: String?) {
        try { if (what == null) etapa(ctx).delete() else etapa(ctx).writeText(what) } catch (_: Exception) {}
    }

    private fun header(ctx: Context): String {
        val pkg = try { ctx.packageManager.getPackageInfo(ctx.packageName, 0).versionName } catch (_: Exception) { "?" }
        val doing = try { etapa(ctx).takeIf { it.exists() }?.readText() } catch (_: Exception) { null }
        return "Milion $pkg • Android ${Build.VERSION.RELEASE} (API ${Build.VERSION.SDK_INT}) • ${Build.MANUFACTURER} ${Build.MODEL}\n" +
               (if (doing != null) "Fazendo: $doing\n" else "")
    }

    /**
     * O que aconteceu da última vez, se o app fechou sozinho (erro, travou, falta de memória).
     * Devolve o texto para mostrar e copiar, ou null. Cada fechamento aparece uma vez só.
     */
    fun takeLast(ctx: Context): String? {
        val sb = StringBuilder()
        val f = file(ctx)
        if (f.exists()) { sb.append(f.readText()).append("\n\n"); f.delete() }
        if (Build.VERSION.SDK_INT >= 30) try {
            val am = ctx.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
            val prefs = ctx.getSharedPreferences("milion", Context.MODE_PRIVATE)
            val seen = prefs.getLong("lastExitSeen", 0L)
            val info = am.getHistoricalProcessExitReasons(ctx.packageName, 0, 1).firstOrNull()
            if (info != null && info.timestamp > seen) {
                prefs.edit().putLong("lastExitSeen", info.timestamp).apply()
                val bad = info.reason in setOf(ApplicationExitInfo.REASON_CRASH, ApplicationExitInfo.REASON_CRASH_NATIVE,
                    ApplicationExitInfo.REASON_ANR, ApplicationExitInfo.REASON_LOW_MEMORY, ApplicationExitInfo.REASON_SIGNALED,
                    ApplicationExitInfo.REASON_INITIALIZATION_FAILURE, ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE)
                if (bad) {
                    if (sb.isEmpty()) sb.append(header(ctx))
                    val reason = when (info.reason) {
                        ApplicationExitInfo.REASON_CRASH -> "erro no app"
                        ApplicationExitInfo.REASON_CRASH_NATIVE -> "erro no motor de áudio (nativo)"
                        ApplicationExitInfo.REASON_ANR -> "travou (sem responder)"
                        ApplicationExitInfo.REASON_LOW_MEMORY -> "falta de memória"
                        ApplicationExitInfo.REASON_SIGNALED -> "fechado pelo sistema (sinal ${info.status})"
                        ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE -> "uso excessivo de recursos"
                        else -> "falha ao iniciar"
                    }
                    val at = SimpleDateFormat("dd/MM HH:mm:ss", Locale.US).format(Date(info.timestamp))
                    sb.append("Motivo: $reason ($at)\n")
                    info.description?.let { sb.append("Detalhe: $it\n") }
                    sb.append("Memória: ${info.pss / 1024} MB (pss), ${info.rss / 1024} MB (rss)\n")
                    // Erro nativo (Android 12+) e travamento: o sistema guarda o rastro.
                    if (info.reason == ApplicationExitInfo.REASON_ANR ||
                        (info.reason == ApplicationExitInfo.REASON_CRASH_NATIVE && Build.VERSION.SDK_INT >= 31)) {
                        try {
                            info.traceInputStream?.use { s ->
                                val bytes = s.readBytes()
                                val txt = if (info.reason == ApplicationExitInfo.REASON_ANR) String(bytes) else nativeSummary(bytes)
                                sb.append('\n').append(txt.take(6000))
                            }
                        } catch (_: Exception) {}
                    }
                }
            }
        } catch (_: Exception) {}
        stage(ctx, null)
        return sb.toString().trim().ifEmpty { null }
    }

    /** O rastro nativo vem em protobuf (tombstone): tira dele as linhas de texto legíveis. */
    private fun nativeSummary(bytes: ByteArray): String {
        val out = StringBuilder()
        var cur = StringBuilder()
        for (b in bytes) {
            val c = b.toInt() and 0xff
            if (c in 0x20..0x7e) cur.append(c.toChar())
            else { if (cur.length >= 6) out.append(cur).append('\n'); cur = StringBuilder() }
        }
        if (cur.length >= 6) out.append(cur)
        return out.toString()
    }
}
