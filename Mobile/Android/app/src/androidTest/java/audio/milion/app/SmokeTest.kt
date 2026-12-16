package audio.milion.app

import android.Manifest
import android.media.MediaExtractor
import android.media.MediaFormat
import android.net.Uri
import androidx.lifecycle.Lifecycle
import androidx.test.core.app.ActivityScenario
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import androidx.test.rule.GrantPermissionRule
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.BeforeClass
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import java.io.File

/** Teste no emulador: motor nativo, caminho completo de um vídeo e a abertura do app. */
@RunWith(AndroidJUnit4::class)
class SmokeTest {
    @get:Rule val permissions: GrantPermissionRule =
        GrantPermissionRule.grant(Manifest.permission.CAMERA, Manifest.permission.RECORD_AUDIO)

    companion object {
        @JvmStatic @BeforeClass fun init() {
            val ctx = InstrumentationRegistry.getInstrumentation().targetContext
            InstrumentationRegistry.getInstrumentation().runOnMainSync { MilionNative.init(ctx) }
        }
    }

    private val ctx get() = InstrumentationRegistry.getInstrumentation().targetContext

    private fun tracks(file: File): Map<String, MediaFormat> {
        val ex = MediaExtractor()
        ex.setDataSource(file.absolutePath)
        val m = (0 until ex.trackCount).associate { i ->
            val f = ex.getTrackFormat(i); f.getString(MediaFormat.KEY_MIME)!!.substringBefore('/') to f
        }
        ex.release()
        return m
    }

    @Test fun presetsDosTresModos() {
        for (mode in 0..2) assertTrue("modo $mode sem presets", presetsFor(mode).isNotEmpty())
        assertTrue(presetsFor(2).all { it.category == "Voz e violão" })
    }

    @Test fun videoInteiroNosTresModos() {
        val video = File(ctx.cacheDir, "teste.mp4")
        InstrumentationRegistry.getInstrumentation().context.assets.open("teste.mp4").use { input ->
            video.outputStream().use { input.copyTo(it) }
        }
        val uri = Uri.fromFile(video)
        val wav = File(ctx.cacheDir, "teste.wav")
        val audio = extractAudioToWav(ctx, uri, wav) {}
        assertEquals(48000, audio.sampleRate)
        assertTrue("WAV pequeno demais: ${wav.length()}", wav.length() > 48000 * 2 * 3)

        for (mode in 0..2) {
            val mixed = File(ctx.cacheDir, "mixado-$mode.wav")
            var last = 0f
            val r = MilionNative.render(wav.absolutePath, mixed.absolutePath, mode, "", true, true,
                floatArrayOf(10f, 0f, 20f, 0f, 10f), 30f, -14f) { p -> last = p; true }
            assertTrue("modo $mode: $r", r.startsWith("ok"))
            assertEquals(1f, last, 0.001f)

            val out = File(ctx.cacheDir, "saida-$mode.mp4")
            muxVideoWithAudio(ctx, uri, mixed, audio.startUs, out) {}
            val t = tracks(out)
            assertTrue("sem vídeo", t.containsKey("video"))
            assertTrue("sem áudio", t.containsKey("audio"))
            val vDur = t["video"]!!.getLong(MediaFormat.KEY_DURATION)
            val aDur = t["audio"]!!.getLong(MediaFormat.KEY_DURATION)
            assertTrue("durações muito diferentes: vídeo $vDur, áudio $aDur", kotlin.math.abs(vDur - aDur) < 300_000)
        }

        // Cancelar devolve "cancelado".
        val r = MilionNative.render(wav.absolutePath, File(ctx.cacheDir, "c.wav").absolutePath, 2, "", false, false,
            FloatArray(5), 0f, -14f) { p -> p < 0.1f }
        assertEquals("cancelado", r)
    }

    @Test fun appAbreNaCamera() {
        ActivityScenario.launch(MainActivity::class.java).use { s ->
            Thread.sleep(3000)
            assertEquals(Lifecycle.State.RESUMED, s.state)
        }
    }
}
