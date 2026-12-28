package audio.milion.app

import android.content.Context
import android.os.StatFs
import java.io.File
import java.io.FileInputStream
import java.io.RandomAccessFile
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest

/**
 * O modelo de IA que separa a voz do violão (BS-RoFormer, o mesmo do Milion no computador).
 * Baixado uma vez (~320 MB) para a pasta do app; se a internet cair, continua de onde parou.
 */
object ModelStore {
    const val URL_MODEL = "https://github.com/ilionroot/milion/releases/download/modelo-separacao-v1/milion-voz-bsroformer-v1.msep"
    const val SIZE = 319_579_928L
    private const val SHA256 = "5700b88c5ce3d8fe632b399d18fbf6a02d5567acaa53740e06ea7339d986d0a8"

    /** Só para os testes no emulador: um modelo minúsculo no lugar do de 320 MB. */
    @Volatile var testModel: File? = null

    const val FILE_NAME = "milion-voz-bsroformer-v1.msep"

    /** Na pasta Milion/IA do celular quando dá (sobrevive a reinstalar o app), senão dentro do app. */
    fun file(context: Context): File {
        testModel?.let { return it }
        val f = File(Storage.models(context), FILE_NAME)
        if (f.isFile && f.length() == SIZE) return f
        // Ainda dentro do app (não deu para levar para a pasta Milion): usa de lá, sem baixar de novo.
        val old = File(File(context.filesDir, "modelos"), FILE_NAME)
        return if (old.isFile && old.length() == SIZE) old else f
    }
    private fun partial(context: Context) = File(file(context).path + ".parte")

    fun isReady(context: Context): Boolean = testModel?.isFile ?: file(context).let { it.isFile && it.length() == SIZE }

    /** Quanto já foi baixado (0..1), para mostrar antes de continuar. */
    fun downloaded(context: Context): Float = (partial(context).takeIf { it.exists() }?.length() ?: 0L).toFloat() / SIZE

    class Cancelled : Exception("cancelado")

    /** Baixa (ou continua baixando). progress(0..1) devolve false para parar. Lança MediaException com a mensagem para a pessoa. */
    fun download(context: Context, progress: (Float) -> Boolean) {
        if (isReady(context)) return
        val dest = file(context)
        dest.parentFile?.mkdirs()
        val part = partial(context)
        val free = StatFs(dest.parentFile!!.path).availableBytes
        if (free + part.length() < SIZE + 50_000_000L)
            throw MediaException("Falta espaço no celular: o modelo precisa de uns 370 MB livres.")

        var attempts = 0
        while (true) {
            try {
                fetch(part, progress)
                break
            } catch (e: Cancelled) {
                throw e
            } catch (e: java.io.IOException) {
                // Internet instável: tenta de novo algumas vezes, continuando do ponto em que parou.
                if (++attempts >= 4) throw MediaException("Não consegui baixar o modelo (${e.message ?: "sem internet"}). Tente de novo: continua de onde parou.")
                Thread.sleep(1500L * attempts)
            }
        }
        if (part.length() != SIZE || !sha256(part).equals(SHA256, ignoreCase = true)) {
            part.delete()
            throw MediaException("O modelo baixado veio com defeito. Tente de novo.")
        }
        if (!part.renameTo(dest)) throw MediaException("Não consegui guardar o modelo.")
    }

    private fun fetch(part: File, progress: (Float) -> Boolean) {
        var have = if (part.exists()) part.length() else 0L
        if (have > SIZE) { part.delete(); have = 0 }
        if (have == SIZE) return
        var url = URL(URL_MODEL)
        fun connect(u: URL): HttpURLConnection = (u.openConnection() as HttpURLConnection).apply {
            instanceFollowRedirects = false
            connectTimeout = 20_000
            readTimeout = 30_000
            if (have > 0) setRequestProperty("Range", "bytes=$have-")
        }
        var conn = connect(url)
        var redirects = 0
        while (conn.responseCode in 300..399 && redirects < 5) {
            url = URL(url, conn.getHeaderField("Location"))
            conn.disconnect()
            conn = connect(url)
            redirects++
        }
        try {
            val code = conn.responseCode
            if (code == 200 && have > 0) have = 0 // o servidor não continua: começa do zero
            else if (code != 200 && code != 206) throw java.io.IOException("resposta $code do servidor")
            RandomAccessFile(part, "rw").use { raf ->
                raf.setLength(have)
                raf.seek(have)
                val buf = ByteArray(1 shl 16)
                conn.inputStream.use { input ->
                    var lastReport = 0L
                    while (true) {
                        val n = input.read(buf)
                        if (n < 0) break
                        raf.write(buf, 0, n)
                        have += n
                        if (have - lastReport > 1_000_000L) {
                            lastReport = have
                            if (!progress(have.toFloat() / SIZE)) throw Cancelled()
                        }
                    }
                }
            }
            if (have != SIZE) throw java.io.IOException("download interrompido")
            progress(1f)
        } finally {
            conn.disconnect()
        }
    }

    private fun sha256(f: File): String {
        val md = MessageDigest.getInstance("SHA-256")
        FileInputStream(f).use { input ->
            val buf = ByteArray(1 shl 16)
            while (true) {
                val n = input.read(buf)
                if (n < 0) break
                md.update(buf, 0, n)
            }
        }
        return md.digest().joinToString("") { "%02x".format(it) }
    }
}
