@file:OptIn(androidx.media3.common.util.UnstableApi::class)

package audio.milion.app

import androidx.media3.common.C
import androidx.media3.common.audio.AudioProcessor.AudioFormat
import androidx.media3.common.audio.AudioProcessor.UnhandledAudioFormatException
import androidx.media3.common.audio.BaseAudioProcessor
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Passa o som do vídeo pelo Milion enquanto ele toca (dentro do player, que cuida de manter
 * som e imagem juntos). O motor desconta a própria latência, então a saída fica alinhada.
 */
class MilionAudioProcessor(private val engine: Long) : BaseAudioProcessor() {
    private var inChannels = 1
    private var inBuf: ByteBuffer = ByteBuffer.allocateDirect(0)
    private var outBuf: ByteBuffer = ByteBuffer.allocateDirect(0)

    private fun direct(current: ByteBuffer, bytes: Int): ByteBuffer =
        if (current.capacity() >= bytes) current.also { it.clear() }
        else ByteBuffer.allocateDirect(bytes).order(ByteOrder.nativeOrder())

    override fun onConfigure(inputAudioFormat: AudioFormat): AudioFormat {
        if (inputAudioFormat.encoding != C.ENCODING_PCM_16BIT || inputAudioFormat.channelCount !in 1..2)
            throw UnhandledAudioFormatException(inputAudioFormat)
        inChannels = inputAudioFormat.channelCount
        MilionNative.livePrepare(engine, inputAudioFormat.sampleRate, 8192)
        return AudioFormat(inputAudioFormat.sampleRate, 2, C.ENCODING_PCM_16BIT)
    }

    override fun queueInput(inputBuffer: ByteBuffer) {
        val bytes = inputBuffer.remaining()
        if (bytes == 0) return
        val frames = bytes / (2 * inChannels)
        inBuf = direct(inBuf, bytes)
        inBuf.put(inputBuffer)
        // A saída pode ter um pouco mais que a entrada quando a latência do Milion diminui.
        val capacity = frames + 16384
        outBuf = direct(outBuf, capacity * 4)
        val written = MilionNative.liveProcess(engine, inBuf, frames, inChannels, outBuf, capacity)
        emit(written)
    }

    override fun onQueueEndOfStream() {
        outBuf = direct(outBuf, 16384 * 4)
        emit(MilionNative.liveDrain(engine, outBuf, 16384))
    }

    private fun emit(frames: Int) {
        if (frames <= 0) return
        val out = replaceOutputBuffer(frames * 4)
        outBuf.position(0)
        outBuf.limit(frames * 4)
        out.put(outBuf)
        out.flip()
    }

    override fun onFlush() {
        MilionNative.liveFlush(engine)
    }
}
