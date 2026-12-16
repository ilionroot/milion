package audio.milion.app

import android.content.ContentValues
import android.content.Context
import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaExtractor
import android.media.MediaFormat
import android.media.MediaMetadataRetriever
import android.media.MediaMuxer
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.provider.MediaStore
import java.io.File
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder

class MediaException(message: String) : Exception(message)

/** Áudio do vídeo: onde ele começa (µs) e o formato que saiu do decodificador. */
data class ExtractedAudio(val startUs: Long, val sampleRate: Int, val channels: Int)

private const val TIMEOUT_US = 10_000L

private fun MediaExtractor.selectTrack(prefix: String): Int {
    for (i in 0 until trackCount) {
        val mime = getTrackFormat(i).getString(MediaFormat.KEY_MIME) ?: continue
        if (mime.startsWith(prefix)) return i
    }
    return -1
}

/** Escreve um WAV PCM 16 bits: cabeçalho reservado agora e acertado no fim. */
private class WavWriter(file: File) {
    private val raf = RandomAccessFile(file, "rw").apply { setLength(0); write(ByteArray(44)) }
    var dataBytes = 0L
        private set

    fun write(bytes: ByteArray, len: Int) { raf.write(bytes, 0, len); dataBytes += len }

    fun close(sampleRate: Int, channels: Int) {
        val h = ByteBuffer.allocate(44).order(ByteOrder.LITTLE_ENDIAN)
        h.put("RIFF".toByteArray()); h.putInt((36 + dataBytes).toInt()); h.put("WAVE".toByteArray())
        h.put("fmt ".toByteArray()); h.putInt(16); h.putShort(1); h.putShort(channels.toShort())
        h.putInt(sampleRate); h.putInt(sampleRate * channels * 2); h.putShort((channels * 2).toShort()); h.putShort(16)
        h.put("data".toByteArray()); h.putInt(dataBytes.toInt())
        raf.seek(0); raf.write(h.array()); raf.close()
    }
}

/** Decodifica a faixa de áudio do vídeo para um WAV 16 bits. */
fun extractAudioToWav(context: Context, video: Uri, outWav: File, progress: (Float) -> Unit): ExtractedAudio {
    val ex = MediaExtractor()
    ex.setDataSource(context, video, null)
    try {
        val track = ex.selectTrack("audio/")
        if (track < 0) throw MediaException("Este vídeo não tem áudio.")
        ex.selectTrack(track)
        val format = ex.getTrackFormat(track)
        val durationUs = if (format.containsKey(MediaFormat.KEY_DURATION)) format.getLong(MediaFormat.KEY_DURATION) else 0L
        val decoder = MediaCodec.createDecoderByType(format.getString(MediaFormat.KEY_MIME)!!)
        decoder.configure(format, null, null, 0)
        decoder.start()

        var sampleRate = format.getInteger(MediaFormat.KEY_SAMPLE_RATE)
        var channels = format.getInteger(MediaFormat.KEY_CHANNEL_COUNT)
        var floatPcm = false
        var startUs = -1L
        val wav = WavWriter(outWav)
        val info = MediaCodec.BufferInfo()
        var inputDone = false
        var outputDone = false
        var chunk = ByteArray(0)
        try {
            while (!outputDone) {
                if (!inputDone) {
                    val inIdx = decoder.dequeueInputBuffer(TIMEOUT_US)
                    if (inIdx >= 0) {
                        val buf = decoder.getInputBuffer(inIdx)!!
                        val n = ex.readSampleData(buf, 0)
                        if (n < 0) {
                            decoder.queueInputBuffer(inIdx, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM)
                            inputDone = true
                        } else {
                            if (startUs < 0) startUs = ex.sampleTime
                            decoder.queueInputBuffer(inIdx, 0, n, ex.sampleTime, 0)
                            if (durationUs > 0) progress((ex.sampleTime.toFloat() / durationUs).coerceIn(0f, 1f))
                            ex.advance()
                        }
                    }
                }
                val outIdx = decoder.dequeueOutputBuffer(info, TIMEOUT_US)
                when {
                    outIdx == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED -> {
                        val f = decoder.outputFormat
                        sampleRate = f.getInteger(MediaFormat.KEY_SAMPLE_RATE)
                        channels = f.getInteger(MediaFormat.KEY_CHANNEL_COUNT)
                        floatPcm = f.containsKey(MediaFormat.KEY_PCM_ENCODING) &&
                            f.getInteger(MediaFormat.KEY_PCM_ENCODING) == android.media.AudioFormat.ENCODING_PCM_FLOAT
                    }
                    outIdx >= 0 -> {
                        val buf = decoder.getOutputBuffer(outIdx)!!
                        if (info.size > 0) {
                            buf.position(info.offset); buf.limit(info.offset + info.size)
                            val bytes: Int
                            if (floatPcm) {
                                val fb = buf.order(ByteOrder.nativeOrder()).asFloatBuffer()
                                val count = fb.remaining()
                                if (chunk.size < count * 2) chunk = ByteArray(count * 2)
                                for (i in 0 until count) {
                                    val v = (fb.get() * 32767f).toInt().coerceIn(-32768, 32767)
                                    chunk[2 * i] = (v and 0xff).toByte(); chunk[2 * i + 1] = (v shr 8).toByte()
                                }
                                bytes = count * 2
                            } else {
                                if (chunk.size < info.size) chunk = ByteArray(info.size)
                                buf.get(chunk, 0, info.size)
                                bytes = info.size
                            }
                            wav.write(chunk, bytes)
                        }
                        decoder.releaseOutputBuffer(outIdx, false)
                        if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) outputDone = true
                    }
                }
            }
        } finally {
            wav.close(sampleRate, channels)
            decoder.stop(); decoder.release()
        }
        if (wav.dataBytes == 0L) throw MediaException("Não consegui ler o áudio deste vídeo.")
        return ExtractedAudio(maxOf(0L, startUs), sampleRate, channels)
    } finally {
        ex.release()
    }
}

/** Lê o WAV (procura o bloco "data", que pode vir depois de outros) e devolve o início e o tamanho. */
private fun findWavData(raf: RandomAccessFile): Triple<Long, Long, IntArray> {
    val head = ByteArray(12); raf.seek(0); raf.readFully(head)
    if (String(head, 0, 4) != "RIFF" || String(head, 8, 4) != "WAVE") throw MediaException("Áudio mixado inválido.")
    var pos = 12L
    var fmt = intArrayOf(44100, 2, 16)
    val hdr = ByteArray(8)
    while (pos + 8 <= raf.length()) {
        raf.seek(pos); raf.readFully(hdr)
        val id = String(hdr, 0, 4)
        val size = ByteBuffer.wrap(hdr, 4, 4).order(ByteOrder.LITTLE_ENDIAN).int.toLong() and 0xffffffffL
        if (id == "fmt ") {
            val f = ByteArray(16); raf.readFully(f)
            val bb = ByteBuffer.wrap(f).order(ByteOrder.LITTLE_ENDIAN)
            val channels = bb.getShort(2).toInt(); val rate = bb.getInt(4); val bits = bb.getShort(14).toInt()
            fmt = intArrayOf(rate, channels, bits)
        } else if (id == "data") {
            val len = minOf(size, raf.length() - pos - 8)
            return Triple(pos + 8, len, fmt)
        }
        pos += 8 + size + (size and 1)
    }
    throw MediaException("Áudio mixado sem dados.")
}

/** Uma amostra codificada pronta para o muxer. */
private class Sample(val data: ByteArray, val timeUs: Long, val flags: Int)

// O codificador AAC põe ~2112 amostras de "aquecimento" no começo. Pular essas amostras da mixagem
// faz o som tocar exatamente no lugar dele (senão ficaria ~45 ms atrasado em relação à imagem).
private const val AAC_PRIMING = 2112

/** Codifica o WAV mixado em AAC e junta com a imagem do vídeo original num MP4 novo. */
fun muxVideoWithAudio(context: Context, video: Uri, mixedWav: File, audioStartUs: Long, out: File, progress: (Float) -> Unit) {
    // 1) Áudio: WAV -> AAC (na memória; poucos MB mesmo num vídeo longo).
    val samples = ArrayList<Sample>()
    var audioFormat: MediaFormat? = null
    RandomAccessFile(mixedWav, "r").use { raf ->
        val (dataPos, dataLen, fmt) = findWavData(raf)
        val (rate, channels, bits) = fmt.let { Triple(it[0], it[1], it[2]) }
        if (bits != 16) throw MediaException("Áudio mixado em formato inesperado ($bits bits).")
        val frameBytes = channels * 2
        val encFormat = MediaFormat.createAudioFormat(MediaFormat.MIMETYPE_AUDIO_AAC, rate, channels).apply {
            setInteger(MediaFormat.KEY_AAC_PROFILE, MediaCodecInfo.CodecProfileLevel.AACObjectLC)
            setInteger(MediaFormat.KEY_BIT_RATE, 256_000)
            setInteger(MediaFormat.KEY_MAX_INPUT_SIZE, 1024 * frameBytes * 8)
        }
        val enc = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_AUDIO_AAC)
        enc.configure(encFormat, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
        enc.start()
        val skip = minOf(dataLen, AAC_PRIMING.toLong() * frameBytes)
        var readPos = skip
        var framesIn = 0L
        val info = MediaCodec.BufferInfo()
        var inputDone = false
        var outputDone = false
        val tmp = ByteArray(1024 * frameBytes * 8)
        try {
            while (!outputDone) {
                if (!inputDone) {
                    val inIdx = enc.dequeueInputBuffer(TIMEOUT_US)
                    if (inIdx >= 0) {
                        val buf = enc.getInputBuffer(inIdx)!!
                        val want = minOf(buf.capacity().toLong(), tmp.size.toLong(), dataLen - readPos).toInt() / frameBytes * frameBytes
                        val pts = audioStartUs + framesIn * 1_000_000L / rate
                        if (want <= 0) {
                            enc.queueInputBuffer(inIdx, 0, 0, pts, MediaCodec.BUFFER_FLAG_END_OF_STREAM)
                            inputDone = true
                        } else {
                            raf.seek(dataPos + readPos); raf.readFully(tmp, 0, want)
                            buf.clear(); buf.put(tmp, 0, want)
                            enc.queueInputBuffer(inIdx, 0, want, pts, 0)
                            readPos += want; framesIn += want / frameBytes
                            progress(0.5f * readPos / dataLen)
                        }
                    }
                }
                val outIdx = enc.dequeueOutputBuffer(info, TIMEOUT_US)
                when {
                    outIdx == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED -> audioFormat = enc.outputFormat
                    outIdx >= 0 -> {
                        val buf = enc.getOutputBuffer(outIdx)!!
                        val isConfig = info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG != 0
                        if (info.size > 0 && !isConfig) {
                            val bytes = ByteArray(info.size)
                            buf.position(info.offset); buf.get(bytes)
                            samples.add(Sample(bytes, info.presentationTimeUs, info.flags and MediaCodec.BUFFER_FLAG_KEY_FRAME))
                        }
                        enc.releaseOutputBuffer(outIdx, false)
                        if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) outputDone = true
                    }
                }
            }
        } finally {
            enc.stop(); enc.release()
        }
    }
    val aFormat = audioFormat ?: throw MediaException("O codificador de áudio do celular falhou.")

    // 2) Imagem: copia a faixa de vídeo sem recodificar, intercalando com o áudio pelo tempo.
    val ex = MediaExtractor()
    ex.setDataSource(context, video, null)
    val muxer = MediaMuxer(out.absolutePath, MediaMuxer.OutputFormat.MUXER_OUTPUT_MPEG_4)
    try {
        val vTrack = ex.selectTrack("video/")
        if (vTrack < 0) throw MediaException("Este arquivo não tem imagem.")
        ex.selectTrack(vTrack)
        val vFormat = ex.getTrackFormat(vTrack)
        val durationUs = if (vFormat.containsKey(MediaFormat.KEY_DURATION)) vFormat.getLong(MediaFormat.KEY_DURATION) else 0L
        muxer.setOrientationHint(videoRotation(context, video))
        val outV = muxer.addTrack(vFormat)
        val outA = muxer.addTrack(aFormat)
        muxer.start()

        val maxSize = if (vFormat.containsKey(MediaFormat.KEY_MAX_INPUT_SIZE)) vFormat.getInteger(MediaFormat.KEY_MAX_INPUT_SIZE) else 0
        val vBuf = ByteBuffer.allocate(maxOf(maxSize, 4 * 1024 * 1024))
        val vInfo = MediaCodec.BufferInfo()
        val aInfo = MediaCodec.BufferInfo()
        var ai = 0
        var vSize = ex.readSampleData(vBuf, 0)
        while (vSize >= 0 || ai < samples.size) {
            val vTime = if (vSize >= 0) ex.sampleTime else Long.MAX_VALUE
            if (ai < samples.size && samples[ai].timeUs <= vTime) {
                val s = samples[ai++]
                aInfo.set(0, s.data.size, s.timeUs, s.flags)
                muxer.writeSampleData(outA, ByteBuffer.wrap(s.data), aInfo)
            } else {
                val flags = if (ex.sampleFlags and MediaExtractor.SAMPLE_FLAG_SYNC != 0) MediaCodec.BUFFER_FLAG_KEY_FRAME else 0
                vInfo.set(0, vSize, vTime, flags)
                muxer.writeSampleData(outV, vBuf, vInfo)
                if (durationUs > 0) progress(0.5f + 0.5f * (vTime.toFloat() / durationUs).coerceIn(0f, 1f))
                ex.advance()
                vBuf.clear()
                vSize = ex.readSampleData(vBuf, 0)
            }
        }
        muxer.stop()
    } finally {
        muxer.release()
        ex.release()
    }
    progress(1f)
}

private fun videoRotation(context: Context, video: Uri): Int {
    val r = MediaMetadataRetriever()
    return try {
        r.setDataSource(context, video)
        r.extractMetadata(MediaMetadataRetriever.METADATA_KEY_VIDEO_ROTATION)?.toIntOrNull() ?: 0
    } catch (e: Exception) {
        0
    } finally {
        r.release()
    }
}

/** Copia o vídeo para a galeria (Filmes/Milion) e devolve o endereço dele. */
fun saveToGallery(context: Context, file: File, displayName: String): Uri {
    val resolver = context.contentResolver
    val values = ContentValues().apply {
        put(MediaStore.Video.Media.DISPLAY_NAME, displayName)
        put(MediaStore.Video.Media.MIME_TYPE, "video/mp4")
        if (Build.VERSION.SDK_INT >= 29) {
            put(MediaStore.Video.Media.RELATIVE_PATH, Environment.DIRECTORY_MOVIES + "/Milion")
            put(MediaStore.Video.Media.IS_PENDING, 1)
        }
    }
    val collection = if (Build.VERSION.SDK_INT >= 29) MediaStore.Video.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY)
                     else MediaStore.Video.Media.EXTERNAL_CONTENT_URI
    val uri = resolver.insert(collection, values) ?: throw MediaException("Não consegui criar o vídeo na galeria.")
    resolver.openOutputStream(uri)?.use { out -> file.inputStream().use { it.copyTo(out) } }
        ?: throw MediaException("Não consegui gravar na galeria.")
    if (Build.VERSION.SDK_INT >= 29) {
        values.clear(); values.put(MediaStore.Video.Media.IS_PENDING, 0)
        resolver.update(uri, values, null, null)
    }
    return uri
}

/** Grava um WAV em Música/Milion (aparece nos apps de música e de arquivos). */
fun saveAudioToMusic(context: Context, file: File, displayName: String): Uri {
    val resolver = context.contentResolver
    val values = ContentValues().apply {
        put(MediaStore.Audio.Media.DISPLAY_NAME, displayName)
        put(MediaStore.Audio.Media.MIME_TYPE, "audio/wav")
        if (Build.VERSION.SDK_INT >= 29) {
            put(MediaStore.Audio.Media.RELATIVE_PATH, Environment.DIRECTORY_MUSIC + "/Milion")
            put(MediaStore.Audio.Media.IS_PENDING, 1)
        }
    }
    val collection = if (Build.VERSION.SDK_INT >= 29) MediaStore.Audio.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY)
                     else MediaStore.Audio.Media.EXTERNAL_CONTENT_URI
    val uri = resolver.insert(collection, values) ?: throw MediaException("Não consegui criar o arquivo de áudio.")
    resolver.openOutputStream(uri)?.use { out -> file.inputStream().use { it.copyTo(out) } }
        ?: throw MediaException("Não consegui gravar o áudio.")
    if (Build.VERSION.SDK_INT >= 29) {
        values.clear(); values.put(MediaStore.Audio.Media.IS_PENDING, 0)
        resolver.update(uri, values, null, null)
    }
    return uri
}
