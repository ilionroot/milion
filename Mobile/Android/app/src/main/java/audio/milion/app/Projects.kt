package audio.milion.app

import android.Manifest
import android.content.ContentUris
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Environment
import android.provider.MediaStore
import android.provider.Settings
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.media.MediaMetadataRetriever
import android.net.Uri
import android.provider.OpenableColumns
import androidx.compose.runtime.getValue
import androidx.compose.runtime.setValue
import org.json.JSONObject
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * Onde o app guarda projetos, gravações e a IA. Com acesso aos arquivos, numa pasta "Milion" no
 * armazenamento do celular, que fica lá mesmo se o app for desinstalado (e volta ao reinstalar).
 * Sem o acesso, dentro do app (some ao desinstalar).
 */
object Storage {
    /** Muda quando os projetos trocam de pasta (a lista recarrega). */
    var version by androidx.compose.runtime.mutableStateOf(0)
    /** Para os testes: força guardar dentro do app mesmo com o acesso dado. */
    @Volatile var forceInternal = false
    /** Para os testes: age como se o acesso aos arquivos estivesse dado (mudá-lo de verdade reinicia o app). */
    @Volatile var forceExternal = false
    /** Para os testes: outra pasta no lugar de /sdcard/Milion. */
    @Volatile var externalOverride: File? = null

    fun hasFileAccess(ctx: Context): Boolean = when {
        Build.VERSION.SDK_INT >= 30 -> Environment.isExternalStorageManager()
        else -> ctx.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED
    }

    fun externalRoot(): File = externalOverride ?: File(Environment.getExternalStorageDirectory(), "Milion")

    fun isExternal(ctx: Context) = !forceInternal && (forceExternal || hasFileAccess(ctx)) &&
        externalRoot().let { (it.isDirectory || it.mkdirs()) && it.canWrite() }

    /** Pasta raiz em uso agora. */
    fun root(ctx: Context): File {
        if (!isExternal(ctx)) return ctx.filesDir
        val r = externalRoot()
        // Áudios e gravações brutas não aparecem na galeria nem nos apps de música.
        File(r, ".nomedia").let { if (!it.exists()) try { it.createNewFile() } catch (_: Exception) {} }
        return r
    }

    fun projects(ctx: Context) = File(root(ctx), if (isExternal(ctx)) "Projetos" else "projetos")
    fun recordings(ctx: Context) = File(root(ctx), if (isExternal(ctx)) "Gravações" else "gravacoes")
    fun models(ctx: Context) = File(root(ctx), if (isExternal(ctx)) "IA" else "modelos")

    /** Abre a tela do Android para dar acesso aos arquivos (Android 11+). */
    fun accessIntent(ctx: Context): Intent? =
        if (Build.VERSION.SDK_INT >= 30)
            Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + ctx.packageName))
        else null

    /**
     * Acesso acabou de ser dado: leva o que estava dentro do app (projetos, gravações e a IA) para
     * a pasta Milion. Pula o que está em uso agora (vai na próxima vez). Devolve quantos projetos foram.
     */
    @Synchronized
    fun migrate(ctx: Context, inUse: Set<String> = emptySet()): Int {
        if (!isExternal(ctx)) return 0
        val oldRec = File(ctx.filesDir, "gravacoes")
        val newRec = recordings(ctx).apply { mkdirs() }
        var moved = 0
        File(ctx.filesDir, "projetos").listFiles()?.forEach { dir ->
            if (dir.name in inUse || Separator.projectId == dir.name && Separator.isRunning) return@forEach
            try {
                var dest = File(projects(ctx), dir.name)
                while (dest.exists()) dest = File(dest.path + "x")
                dir.copyRecursively(dest)
                // Gravação do app: vai junto para Milion/Gravações.
                val info = File(dest, "projeto.json")
                val o = JSONObject(info.readText())
                val v = Uri.parse(o.getString("video"))
                if (v.scheme == "file" && v.path?.let { File(it).parentFile == oldRec } == true) {
                    val src = File(v.path!!)
                    val to = File(newRec, src.name)
                    if (src.exists() && !to.exists()) src.copyTo(to)
                    if (to.exists()) { o.put("video", Uri.fromFile(to).toString()); src.delete() }
                }
                info.writeText(o.toString())
                dir.deleteRecursively()
                moved++
            } catch (_: Exception) {}
        }
        // Gravações sem projeto.
        oldRec.listFiles()?.forEach { f ->
            try { val to = File(newRec, f.name); if (!to.exists()) f.copyTo(to); f.delete() } catch (_: Exception) {}
        }
        // A IA (320 MB): não precisa baixar de novo depois de reinstalar.
        if (!Separator.isRunning) {
            val old = File(File(ctx.filesDir, "modelos"), ModelStore.FILE_NAME)
            val new = File(models(ctx).apply { mkdirs() }, ModelStore.FILE_NAME)
            if (old.isFile && old.length() == ModelStore.SIZE && !(new.isFile && new.length() == ModelStore.SIZE)) {
                try {
                    val tmp = File(new.path + ".copiando")
                    old.copyTo(tmp, overwrite = true)
                    if (tmp.renameTo(new)) old.delete()
                } catch (_: Exception) {}
            }
        }
        return moved
    }
}

/**
 * Um vídeo que a pessoa abriu no app, com tudo o que fez nele: ajustes, áudio lido, faixas
 * separadas e notas da afinação. Fica numa pasta própria (Milion/Projetos/<id>) até ela apagar.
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
    /** Nome e tamanho do vídeo na galeria: para achar de novo depois de reinstalar o app. */
    val videoName: String = "",
    val videoSize: Long = 0,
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

    fun root(ctx: Context) = Storage.projects(ctx).apply { mkdirs() }
    private fun recordings(ctx: Context) = Storage.recordings(ctx)

    /** Novo projeto para um vídeo. Guarda o acesso ao vídeo para poder voltar nele depois. */
    fun create(ctx: Context, video: Uri, created: Long = System.currentTimeMillis()): Project {
        if (video.scheme == "content") {
            try { ctx.contentResolver.takePersistableUriPermission(video, Intent.FLAG_GRANT_READ_URI_PERMISSION) } catch (_: Exception) {}
        }
        var id = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(Date(created))
        while (File(root(ctx), id).exists()) id += "x"
        val dir = File(root(ctx), id).apply { mkdirs() }
        val (vName, vSize) = galleryInfo(ctx, video)
        val p = Project(id, dir, video, nameOf(ctx, video, created), created, created, null, vName, vSize)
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

    /**
     * Depois de reinstalar, o acesso ao vídeo escolhido na galeria se perde. Com o acesso aos
     * arquivos, acha o mesmo vídeo pelo nome e tamanho e guarda o endereço novo.
     */
    fun relinkVideo(ctx: Context, p: Project): Project {
        if (videoAvailable(ctx, p) || p.videoName.isEmpty()) return p
        try {
            val col = MediaStore.Video.Media.EXTERNAL_CONTENT_URI
            ctx.contentResolver.query(col, arrayOf(MediaStore.Video.Media._ID, MediaStore.Video.Media.SIZE),
                "${MediaStore.Video.Media.DISPLAY_NAME} = ?", arrayOf(p.videoName), null)?.use { c ->
                while (c.moveToNext()) {
                    val size = if (c.isNull(1)) 0L else c.getLong(1)
                    if (p.videoSize > 0 && size > 0 && size != p.videoSize) continue
                    val uri = ContentUris.withAppendedId(col, c.getLong(0))
                    val np = p.copy(video = uri)
                    if (videoAvailable(ctx, np)) return withVideo(p, uri)
                }
            }
        } catch (_: Exception) {}
        return p
    }

    private fun galleryInfo(ctx: Context, video: Uri): Pair<String, Long> {
        if (video.scheme == "file") return File(video.path ?: "").let { it.name to it.length() }
        return try {
            ctx.contentResolver.query(video, arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE), null, null, null)?.use { c ->
                if (c.moveToFirst()) (c.getString(0) ?: "") to (if (c.isNull(1)) 0L else c.getLong(1)) else null
            } ?: ("" to 0L)
        } catch (_: Exception) { "" to 0L }
    }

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
            .put("videoName", p.videoName)
            .put("videoSize", p.videoSize)
        p.settings?.let { o.put("settings", it) }
        val tmp = File(p.dir, "$INFO.tmp")
        tmp.writeText(o.toString())
        tmp.renameTo(File(p.dir, INFO))
    }

    private fun read(dir: File): Project? = try {
        val o = JSONObject(File(dir, INFO).readText())
        Project(dir.name, dir, Uri.parse(o.getString("video")), o.optString("name", dir.name),
                o.optLong("created"), o.optLong("updated"), o.optJSONObject("settings"),
                o.optString("videoName", ""), o.optLong("videoSize", 0))
    } catch (_: Exception) { null }
}
