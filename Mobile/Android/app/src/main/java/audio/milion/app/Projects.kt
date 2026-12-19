package audio.milion.app

import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.media.MediaMetadataRetriever
import android.net.Uri
import android.provider.OpenableColumns
import org.json.JSONObject
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * Um vídeo que a pessoa abriu no app, com tudo o que fez nele: ajustes, áudio lido, faixas
 * separadas e notas da afinação. Fica numa pasta própria (files/projetos/<id>) até ela apagar.
 */
data class Project(
    val id: String,
    val dir: File,
    val video: Uri,
    val name: String,
    val created: Long,
    val updated: Long,
    /** Ajustes salvos (null = projeto novo, usa os últimos ajustes do app). */
    val settings: JSONObject?,
) {
    val sourceWav get() = File(dir, "original.wav")
    val voiceWav get() = File(dir, "separado-voz.wav")
    val guitarWav get() = File(dir, "separado-violao.wav")
    /** De que áudio são as faixas separadas (escrito só quando a separação termina). */
    val stemsKey get() = File(dir, "separado.txt")
    /** Começo, taxa e canais do áudio lido (escrito só quando a leitura termina). */
    val audioInfo get() = File(dir, "audio.txt")
    val thumb get() = File(dir, "capa.jpg")
    val hasStems get() = stemsKey.exists() && voiceWav.exists() && guitarWav.exists()
    val modeLabel get() = settings?.let { Mode.of(it.optInt("mode", Mode.Both.index)).label }
}

object Projects {
    private const val INFO = "projeto.json"

    fun root(ctx: Context) = File(ctx.filesDir, "projetos").apply { mkdirs() }
    private fun recordings(ctx: Context) = File(ctx.filesDir, "gravacoes")

    /** Novo projeto para um vídeo. Guarda o acesso ao vídeo para poder voltar nele depois. */
    fun create(ctx: Context, video: Uri, created: Long = System.currentTimeMillis()): Project {
        if (video.scheme == "content") {
            try { ctx.contentResolver.takePersistableUriPermission(video, Intent.FLAG_GRANT_READ_URI_PERMISSION) } catch (_: Exception) {}
        }
        var id = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(Date(created))
        while (File(root(ctx), id).exists()) id += "x"
        val dir = File(root(ctx), id).apply { mkdirs() }
        val p = Project(id, dir, video, nameOf(ctx, video, created), created, created, null)
        write(p)
        return p
    }

    fun load(ctx: Context, id: String): Project? = read(File(root(ctx), id))

    /** Todos, o mexido por último primeiro. Gravações do app sem projeto (de versões antigas) entram também. */
    fun list(ctx: Context): List<Project> {
        val all = root(ctx).listFiles()?.mapNotNull { read(it) }.orEmpty().toMutableList()
        val known = all.map { it.video.toString() }.toSet()
        recordings(ctx).listFiles { f -> f.name.endsWith(".mp4") && f.length() > 0 }?.forEach { f ->
            if (Uri.fromFile(f).toString() !in known) all += create(ctx, Uri.fromFile(f), f.lastModified())
        }
        return all.sortedByDescending { it.updated }
    }

    fun saveSettings(p: Project, settings: JSONObject): Project {
        val np = p.copy(settings = settings, updated = System.currentTimeMillis())
        write(np)
        return np
    }

    fun withVideo(p: Project, video: Uri): Project = p.copy(video = video).also { write(it) }

    /** Apaga o projeto. A gravação feita pela câmera do app (que só existe aqui) vai junto. */
    fun delete(ctx: Context, p: Project) {
        if (Separator.projectId == p.id) Separator.cancel()
        p.dir.deleteRecursively()
        val path = p.video.path
        if (p.video.scheme == "file" && path != null && File(path).parentFile == recordings(ctx)) File(path).delete()
    }

    fun isAppRecording(ctx: Context, p: Project): Boolean =
        p.video.scheme == "file" && p.video.path?.let { File(it).parentFile == recordings(ctx) } == true

    /** O vídeo ainda abre? (pode ter sido apagado da galeria) */
    fun videoAvailable(ctx: Context, p: Project): Boolean = try {
        ctx.contentResolver.openFileDescriptor(p.video, "r")?.use { true } ?: false
    } catch (_: Exception) { false }

    fun sizeBytes(p: Project): Long = p.dir.walkTopDown().filter { it.isFile }.sumOf { it.length() }

    /** Capa do projeto (um quadro do vídeo, guardado na pasta). */
    fun thumbnail(ctx: Context, p: Project): Bitmap? {
        if (p.thumb.exists()) BitmapFactory.decodeFile(p.thumb.absolutePath)?.let { return it }
        val r = MediaMetadataRetriever()
        return try {
            r.setDataSource(ctx, p.video)
            val frame = r.getFrameAtTime(500_000) ?: return null
            val scale = 240f / maxOf(frame.width, frame.height)
            val small = Bitmap.createScaledBitmap(frame, (frame.width * scale).toInt().coerceAtLeast(1), (frame.height * scale).toInt().coerceAtLeast(1), true)
            p.thumb.outputStream().use { small.compress(Bitmap.CompressFormat.JPEG, 80, it) }
            small
        } catch (_: Exception) {
            null
        } finally {
            r.release()
        }
    }

    private fun nameOf(ctx: Context, video: Uri, created: Long): String {
        if (video.scheme == "content") {
            try {
                ctx.contentResolver.query(video, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
                    if (c.moveToFirst()) c.getString(0)?.substringBeforeLast('.')?.takeIf { it.isNotBlank() }?.let { return it }
                }
            } catch (_: Exception) {}
        }
        return "Gravação de " + SimpleDateFormat("dd/MM 'às' HH:mm", Locale("pt", "BR")).format(Date(created))
    }

    private fun write(p: Project) {
        val o = JSONObject()
            .put("video", p.video.toString())
            .put("name", p.name)
            .put("created", p.created)
            .put("updated", p.updated)
        p.settings?.let { o.put("settings", it) }
        val tmp = File(p.dir, "$INFO.tmp")
        tmp.writeText(o.toString())
        tmp.renameTo(File(p.dir, INFO))
    }

    private fun read(dir: File): Project? = try {
        val o = JSONObject(File(dir, INFO).readText())
        Project(dir.name, dir, Uri.parse(o.getString("video")), o.optString("name", dir.name),
                o.optLong("created"), o.optLong("updated"), o.optJSONObject("settings"))
    } catch (_: Exception) { null }
}
