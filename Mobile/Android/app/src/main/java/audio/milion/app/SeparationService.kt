package audio.milion.app

import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import androidx.core.app.NotificationCompat
import androidx.core.app.NotificationManagerCompat
import androidx.core.app.ServiceCompat
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlin.math.roundToInt

/**
 * Mantém a separação rodando com o app em segundo plano ou a tela apagada: notificação com o
 * progresso e o processador acordado. Some sozinho quando a separação termina, deixando um aviso.
 */
class SeparationService : Service() {
    companion object {
        private const val CHANNEL = "separacao"
        private const val ONGOING_ID = 41
        private const val DONE_ID = 42
        const val ACTION_CANCEL = "audio.milion.app.CANCELAR_SEPARACAO"
    }

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    private var wake: PowerManager.WakeLock? = null
    private var watching = false

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        CrashReport.install(this)
        val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        if (Build.VERSION.SDK_INT >= 26)
            nm.createNotificationChannel(NotificationChannel(CHANNEL, "Separar voz e violão", NotificationManager.IMPORTANCE_LOW))
        wake = (getSystemService(Context.POWER_SERVICE) as PowerManager)
            .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "milion:separacao").apply { acquire(4 * 60 * 60 * 1000L) }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_CANCEL) {
            // Botão Cancelar da notificação: para a separação; o serviço fecha sozinho logo depois.
            Separator.cancelFromNotification()
            if (!watching) { stopSelf(); return START_NOT_STICKY }
        }
        val type = when {
            Build.VERSION.SDK_INT >= 35 -> ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROCESSING
            Build.VERSION.SDK_INT >= 29 -> ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC
            else -> 0
        }
        // Direto no Service: o ServiceCompat desta versão do androidx não conhece o tipo
        // mediaProcessing (Android 15+) e o trocava por "nenhum", o que derruba o app.
        if (Build.VERSION.SDK_INT >= 29) startForeground(ONGOING_ID, progressNotification(), type)
        else startForeground(ONGOING_ID, progressNotification())
        if (!watching) {
            watching = true
            scope.launch {
                // Atualiza a notificação até a separação acabar.
                while (Separator.isRunning) {
                    NotificationManagerCompat.from(this@SeparationService).let {
                        if (it.areNotificationsEnabled()) try { it.notify(ONGOING_ID, progressNotification()) } catch (_: SecurityException) {}
                    }
                    delay(1000)
                }
                finished()
            }
        }
        return START_NOT_STICKY
    }

    /** Abre o app direto no projeto que está sendo separado. */
    private fun openApp(): PendingIntent {
        val i = Intent(this, MainActivity::class.java).apply {
            flags = Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP
            Separator.projectId?.let { putExtra(MainActivity.EXTRA_PROJECT, it) }
        }
        return PendingIntent.getActivity(this, 0, i, PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
    }

    private fun cancelAction(): PendingIntent =
        PendingIntent.getService(this, 1, Intent(this, SeparationService::class.java).setAction(ACTION_CANCEL),
                                 PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)

    private fun progressNotification() = NotificationCompat.Builder(this, CHANNEL)
        .setSmallIcon(android.R.drawable.stat_notify_sync)
        .setContentTitle(Separator.task?.stage ?: "Separando a voz do violão")
        .setContentText(Separator.task?.let { t ->
            val pct = "${(t.progress * 100).roundToInt()}%"
            t.secondsLeft?.let { "$pct, faltam ${timeLeftText(it)}" } ?: pct
        } ?: Separator.title)
        .setProgress(1000, ((Separator.task?.progress ?: 0f) * 1000).roundToInt(), Separator.task == null)
        .setOngoing(true)
        .setOnlyAlertOnce(true)
        .setContentIntent(openApp())
        .addAction(android.R.drawable.ic_menu_close_clear_cancel, "Cancelar", cancelAction())
        .build()

    private fun finished() {
        val r = Separator.lastResult
        if (r != null && r !is Separator.Result.Cancelled) {
            val (title, text) = when (r) {
                is Separator.Result.Failed -> "A separação não deu certo" to r.message
                else -> "Voz e violão separados ✓" to "Toque para abrir o Milion. ${Separator.title}".trim()
            }
            val n = NotificationCompat.Builder(this, CHANNEL)
                .setSmallIcon(android.R.drawable.stat_notify_sync)
                .setContentTitle(title)
                .setContentText(text)
                .setAutoCancel(true)
                .setContentIntent(openApp())
                .build()
            try { NotificationManagerCompat.from(this).notify(DONE_ID, n) } catch (_: SecurityException) {}
        }
        ServiceCompat.stopForeground(this, ServiceCompat.STOP_FOREGROUND_REMOVE)
        stopSelf()
    }

    override fun onDestroy() {
        scope.cancel()
        wake?.let { if (it.isHeld) it.release() }
        super.onDestroy()
    }
}

fun timeLeftText(seconds: Int): String = when {
    seconds < 60 -> "menos de 1 min"
    seconds < 3600 -> "~${(seconds + 30) / 60} min"
    else -> "~${seconds / 3600} h ${(seconds % 3600) / 60} min"
}
