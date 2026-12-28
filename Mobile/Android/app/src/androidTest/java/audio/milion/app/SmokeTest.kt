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
                floatArrayOf(10f, 0f, 20f, 0f, 10f), 30f, -14f,
                // Modo Voz: afinação à mão com uma nota (dó -> ré) no primeiro segundo.
                if (mode == 0) floatArrayOf(-1f, -1f, -1f, -1f, 1f) else FloatArray(5),
                if (mode == 0) floatArrayOf(0f, 1f, 60f, 62f, 1f, 2f) else FloatArray(0)) { p -> last = p; true }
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
            FloatArray(5), 0f, -14f, FloatArray(5), FloatArray(0)) { p -> p < 0.1f }
        assertEquals("cancelado", r)
    }

    // Como a pessoa faz: abre o vídeo, escolhe Voz e violão e liga a chave de separar.
    @Test fun ligarSeparacaoNaTela() {
        val assets = InstrumentationRegistry.getInstrumentation().context.assets
        val video = File(ctx.cacheDir, "teste-tela.mp4")
        assets.open("teste.mp4").use { input -> video.outputStream().use { input.copyTo(it) } }
        val model = File(ctx.cacheDir, "modelo-teste-tela.msep")
        assets.open("modelo-teste.msep").use { input -> model.outputStream().use { input.copyTo(it) } }
        ModelStore.testModel = model
        val inst = InstrumentationRegistry.getInstrumentation()
        try {
            ActivityScenario.launch(MainActivity::class.java).use {
                lateinit var vm: MixViewModel
                inst.runOnMainSync {
                    vm = MixViewModel(ctx.applicationContext as android.app.Application)
                    vm.open(Uri.fromFile(video))
                    vm.chooseMode(Mode.Both)
                    vm.changeSeparate(true)
                }
                val t0 = System.currentTimeMillis()
                var done = false
                while (!done && System.currentTimeMillis() - t0 < 120_000) {
                    Thread.sleep(250)
                    inst.runOnMainSync { done = vm.separated || vm.sepError != null }
                }
                var err: String? = null; var sep = false
                inst.runOnMainSync { err = vm.sepError; sep = vm.separated }
                assertEquals(null, err)
                assertTrue("separou", sep)
                // Ouvir e mexer na voz com as faixas separadas.
                inst.runOnMainSync { vm.chooseListen(1); vm.changeTuneManual(true); vm.chooseListen(0); vm.changeSeparate(false) }
                Thread.sleep(500)
                inst.runOnMainSync { vm.player.release() }
            }
        } finally {
            ModelStore.testModel = null
        }
    }

    // Separar pelo serviço em segundo plano (notificação + processador acordado), como no app.
    @Test fun separarPeloServicoEmSegundoPlano() {
        val assets = InstrumentationRegistry.getInstrumentation().context.assets
        val video = File(ctx.cacheDir, "teste-srv.mp4")
        assets.open("teste.mp4").use { input -> video.outputStream().use { input.copyTo(it) } }
        val model = File(ctx.cacheDir, "modelo-teste-srv.msep")
        assets.open("modelo-teste.msep").use { input -> model.outputStream().use { input.copyTo(it) } }
        val wav = File(ctx.cacheDir, "teste-srv.wav")
        extractAudioToWav(ctx, Uri.fromFile(video), wav) {}
        val voz = File(ctx.cacheDir, "srv-voz.wav")
        val violao = File(ctx.cacheDir, "srv-violao.wav")
        val key = File(ctx.cacheDir, "srv-chave.txt")
        ModelStore.testModel = model
        try {
            ActivityScenario.launch(MainActivity::class.java).use {
                val r = kotlinx.coroutines.runBlocking {
                    Separator.start(ctx, "teste", "teste.mp4", wav, voz, violao, key).await()
                }
                assertEquals(Separator.Result.Done, r)
                assertTrue(voz.length() > 48000 && violao.length() > 48000)
                assertEquals("teste", key.readText())
                Thread.sleep(1500) // o serviço fecha sozinho depois de avisar
            }
        } finally {
            ModelStore.testModel = null
        }
        // O aviso de "o app fechou sozinho" lê sem quebrar.
        CrashReport.takeLast(ctx)
    }

    @Test fun separarVozEViolaoEMixarCadaUm() {
        val assets = InstrumentationRegistry.getInstrumentation().context.assets
        val video = File(ctx.cacheDir, "teste-sep.mp4")
        assets.open("teste.mp4").use { input -> video.outputStream().use { input.copyTo(it) } }
        // Modelo minúsculo (o mesmo dos testes do C++): confere o caminho inteiro, não a qualidade.
        val model = File(ctx.cacheDir, "modelo-teste.msep")
        assets.open("modelo-teste.msep").use { input -> model.outputStream().use { input.copyTo(it) } }
        val wav = File(ctx.cacheDir, "teste-sep.wav")
        extractAudioToWav(ctx, Uri.fromFile(video), wav) {}
        val voz = File(ctx.cacheDir, "sep-voz.wav")
        val violao = File(ctx.cacheDir, "sep-violao.wav")
        var last = 0f
        val r = MilionNative.separate(model.absolutePath, wav.absolutePath, voz.absolutePath, violao.absolutePath) { p -> last = p; true }
        assertEquals("ok", r.substringBefore('\n'))
        assertEquals(1f, last, 0.001f)
        assertTrue(voz.length() > 48000 && violao.length() > 48000)

        val out = File(ctx.cacheDir, "sep-mix.wav")
        val m = MilionNative.renderStems(voz.absolutePath, violao.absolutePath, out.absolutePath, "", "", true, true,
            floatArrayOf(0f, 0f, 20f, 0f, 0f), 0f, 2f, -14f, floatArrayOf(9f, 1f, 30f, 40f, 0f), FloatArray(0), 0) { true }
        assertTrue(m, m.startsWith("ok"))
        assertTrue(out.length() > 48000 * 4)

        // Notas da voz para o editor e mixagem afinada à mão.
        val notas = MilionNative.voiceNotes(voz.absolutePath)
        assertTrue(notas.size >= 4)
        assertEquals(notas.size, 4 + notas[2].toInt() * 4 + notas[3].toInt() * 2)
        val manual = MilionNative.renderStems(voz.absolutePath, violao.absolutePath, out.absolutePath, "", "", false, true,
            FloatArray(5), 0f, 0f, -14f, floatArrayOf(-1f, -1f, 40f, 40f, 1f), floatArrayOf(0.5f, 1.5f, 57f, 59f, 1f, 2f), 1) { true }
        assertTrue(manual, manual.startsWith("ok"))

        // Prévia ao vivo pelas faixas.
        val h = MilionNative.liveCreate()
        try {
            assertTrue(MilionNative.liveLoadSource(h, wav.absolutePath))
            MilionNative.liveSetSettings(h, 2, "", false, true, FloatArray(5), 0f, true, "", "", 0f,
                floatArrayOf(-1f, -1f, 40f, 40f, 1f), floatArrayOf(0.5f, 1.5f, 57f, 59f, 1f, 2f))
            assertTrue(MilionNative.liveLoadStems(h, voz.absolutePath, violao.absolutePath))
            MilionNative.livePrepare(h, 48000, 8192)
            val inBuf = java.nio.ByteBuffer.allocateDirect(4096 * 4).order(java.nio.ByteOrder.nativeOrder())
            val outBuf = java.nio.ByteBuffer.allocateDirect(8192 * 4).order(java.nio.ByteOrder.nativeOrder())
            assertEquals(4096, MilionNative.liveProcess(h, inBuf, 4096, 2, outBuf, 8192))
            MilionNative.liveSetListen(h, 2)
            assertEquals(4096, MilionNative.liveProcess(h, inBuf, 4096, 2, outBuf, 8192))
        } finally {
            MilionNative.liveDestroy(h)
        }

        val c = MilionNative.separate(model.absolutePath, wav.absolutePath, voz.absolutePath, violao.absolutePath) { p -> p < 0.2f }
        assertEquals("cancelado", c)
        val bad = MilionNative.separate(File(ctx.cacheDir, "nao-existe.msep").absolutePath, wav.absolutePath, voz.absolutePath, violao.absolutePath) { true }
        assertTrue(bad, bad.startsWith("erro"))
    }

    @Test fun previaAoVivoTocaOVideo() {
        val video = File(ctx.cacheDir, "teste-previa.mp4")
        InstrumentationRegistry.getInstrumentation().context.assets.open("teste.mp4").use { input ->
            video.outputStream().use { input.copyTo(it) }
        }
        val inst = InstrumentationRegistry.getInstrumentation()
        lateinit var vm: MixViewModel
        inst.runOnMainSync {
            vm = MixViewModel(ctx.applicationContext as android.app.Application)
            vm.player.repeatMode = androidx.media3.common.Player.REPEAT_MODE_OFF // o vídeo de teste tem 4 s
            vm.open(Uri.fromFile(video))
        }
        Thread.sleep(2500)
        var position = 0L
        var error: Exception? = null
        inst.runOnMainSync {
            vm.chooseMode(Mode.Voice)
            vm.setValue(2, 50f) // Espaço ao vivo
            vm.toggleBypass(true); vm.toggleBypass(false)
            error = vm.player.playerError
        }
        Thread.sleep(1500)
        inst.runOnMainSync {
            if (error == null) error = vm.player.playerError
            position = if (vm.player.playbackState == androidx.media3.common.Player.STATE_ENDED) 4000 else vm.player.currentPosition
        }
        Thread.sleep(3000)
        assertEquals("erro no player: $error", null, error)
        assertTrue("o vídeo não andou ($position ms)", position > 500)
        assertTrue("a análise não terminou", vm.preparing == null)
        inst.runOnMainSync { vm.player.release() }
    }

    // Projeto: ajustes e áudio lido ficam guardados; abrir de novo volta como estava; apagar some.
    @Test fun projetoGuardaTudoEVolta() {
        val video = File(ctx.cacheDir, "teste-projeto.mp4")
        InstrumentationRegistry.getInstrumentation().context.assets.open("teste.mp4").use { input ->
            video.outputStream().use { input.copyTo(it) }
        }
        val inst = InstrumentationRegistry.getInstrumentation()
        val app = ctx.applicationContext as android.app.Application
        lateinit var vm: MixViewModel
        inst.runOnMainSync {
            vm = MixViewModel(app)
            vm.player.repeatMode = androidx.media3.common.Player.REPEAT_MODE_OFF
            vm.open(Uri.fromFile(video))
            vm.chooseMode(Mode.Voice)
            vm.setValue(2, 37f)
        }
        val t0 = System.currentTimeMillis()
        var ready = false
        while (!ready && System.currentTimeMillis() - t0 < 30_000) {
            Thread.sleep(250)
            inst.runOnMainSync { ready = vm.preparing == null && vm.project?.audioInfo?.exists() == true }
        }
        Thread.sleep(1000) // os ajustes são gravados logo depois de parar de mexer
        var id = ""
        inst.runOnMainSync { id = vm.project!!.id; vm.player.release() }
        assertTrue("o áudio lido não ficou no projeto", ready)

        val saved = Projects.load(ctx, id)!!
        assertEquals(Mode.Voice.index, saved.settings!!.getInt("mode"))
        assertTrue(Projects.list(ctx).any { it.id == id })

        // Outro "app aberto" (como depois de fechar): volta com os mesmos ajustes, sem ler o vídeo de novo.
        val wavTime = saved.sourceWav.lastModified()
        lateinit var vm2: MixViewModel
        inst.runOnMainSync {
            vm2 = MixViewModel(app)
            vm2.player.repeatMode = androidx.media3.common.Player.REPEAT_MODE_OFF
            assertTrue(vm2.openProject(id))
            assertEquals(Mode.Voice, vm2.mode)
            assertEquals(37f, vm2.values[2], 0.001f)
        }
        Thread.sleep(1500)
        inst.runOnMainSync { vm2.player.release() }
        assertEquals("leu o vídeo de novo", wavTime, saved.sourceWav.lastModified())

        Projects.delete(ctx, saved)
        assertTrue(Projects.list(ctx).none { it.id == id })
        inst.runOnMainSync { assertTrue(!MixViewModel(app).also { it.player.release() }.openProject(id)) }
    }

    // Botão Cancelar da notificação: para a separação, e o projeto não volta a separar sozinho.
    @Test fun cancelarSeparacaoPelaNotificacao() {
        val assets = InstrumentationRegistry.getInstrumentation().context.assets
        val video = File(ctx.cacheDir, "teste-cancelar.mp4")
        assets.open("teste.mp4").use { input -> video.outputStream().use { input.copyTo(it) } }
        val model = File(ctx.cacheDir, "modelo-teste-cancelar.msep")
        assets.open("modelo-teste.msep").use { input -> model.outputStream().use { input.copyTo(it) } }
        val p0 = Projects.create(ctx, Uri.fromFile(video))
        val p = Projects.saveSettings(p0, org.json.JSONObject().put("mode", 2).put("separate", true))
        // Áudio longo (o vídeo de teste repetido) para dar tempo de cancelar no meio.
        val short = File(ctx.cacheDir, "teste-cancelar.wav")
        extractAudioToWav(ctx, Uri.fromFile(video), short) {}
        loopWav(short, p.sourceWav, 60)
        ModelStore.testModel = model
        try { ActivityScenario.launch(MainActivity::class.java).use {
            val d = Separator.start(ctx, "chave", p.name, p.sourceWav, p.voiceWav, p.guitarWav, p.stemsKey, p.id)
            val t0 = System.currentTimeMillis()
            while ((Separator.task?.progress ?: 0f) <= 0f && System.currentTimeMillis() - t0 < 30_000) Thread.sleep(20)
            assertEquals(p.id, Separator.projectId)
            ctx.startService(android.content.Intent(ctx, SeparationService::class.java).setAction(SeparationService.ACTION_CANCEL))
            val r = kotlinx.coroutines.runBlocking { d.await() }
            assertEquals(Separator.Result.Cancelled, r)
            assertTrue("faixas gravadas mesmo cancelando", !p.hasStems)
            Thread.sleep(300)
            assertEquals(false, Projects.load(ctx, p.id)!!.settings!!.getBoolean("separate"))
        } } finally {
            ModelStore.testModel = null
            Projects.delete(ctx, p)
        }
    }

    /** Repete o áudio de um WAV (cabeçalho de 44 bytes) n vezes. */
    private fun loopWav(src: File, dst: File, n: Int) {
        val bytes = src.readBytes()
        val data = bytes.copyOfRange(44, bytes.size)
        val total = data.size.toLong() * n
        val h = java.nio.ByteBuffer.wrap(bytes.copyOfRange(0, 44)).order(java.nio.ByteOrder.LITTLE_ENDIAN)
        h.putInt(4, (36 + total).toInt()); h.putInt(40, total.toInt())
        dst.outputStream().buffered().use { o -> o.write(h.array()); repeat(n) { o.write(data) } }
    }

    // A notificação abre o app direto no projeto.
    @Test fun notificacaoAbreOProjeto() {
        val video = File(ctx.cacheDir, "teste-abrir.mp4")
        InstrumentationRegistry.getInstrumentation().context.assets.open("teste.mp4").use { input ->
            video.outputStream().use { input.copyTo(it) }
        }
        val p = Projects.create(ctx, Uri.fromFile(video))
        val intent = android.content.Intent(ctx, MainActivity::class.java).putExtra(MainActivity.EXTRA_PROJECT, p.id)
        try {
            ActivityScenario.launch<MainActivity>(intent).use { s ->
                Thread.sleep(3000)
                var opened: String? = null
                s.onActivity { a ->
                    val vm = androidx.lifecycle.ViewModelProvider(a)[MixViewModel::class.java]
                    opened = vm.project?.id
                }
                assertEquals(p.id, opened)
            }
        } finally {
            Projects.delete(ctx, p)
        }
    }

    private fun shell(cmd: String) {
        InstrumentationRegistry.getInstrumentation().uiAutomation.executeShellCommand(cmd).use { pfd ->
            java.io.FileInputStream(pfd.fileDescriptor).use { it.readBytes() }
        }
    }

    // Com acesso aos arquivos: projetos de dentro do app vão para a pasta Milion (fica se desinstalar),
    // com ajustes, faixas e a gravação; e o vídeo da galeria é achado de novo depois de reinstalar.
    @Test fun projetosVaoParaAPastaDoCelular() {
        val ctx = ctx
        val video = File(ctx.cacheDir, "teste-pasta.mp4")
        InstrumentationRegistry.getInstrumentation().context.assets.open("teste.mp4").use { input ->
            video.outputStream().use { input.copyTo(it) }
        }
        // 1) Sem acesso: projeto e gravação dentro do app.
        Storage.forceInternal = true
        val rec = File(Storage.recordings(ctx).apply { mkdirs() }, "gravacao-teste-pasta.mp4")
        video.copyTo(rec, overwrite = true)
        val p0 = Projects.create(ctx, Uri.fromFile(rec))
        val p = Projects.saveSettings(p0, org.json.JSONObject().put("mode", 2).put("separate", true))
        p.voiceWav.writeBytes(ByteArray(1000)); p.guitarWav.writeBytes(ByteArray(1000)); p.stemsKey.writeText("chave")
        assertTrue(p.dir.absolutePath.startsWith(ctx.filesDir.absolutePath))

        val root = File(android.os.Environment.getExternalStorageDirectory(), "MilionTeste-${System.currentTimeMillis()}")
        var galleryUri: Uri? = null
        try {
            // 2) Acesso dado: tudo vai para a pasta no armazenamento do celular.
            shell("appops set --uid ${ctx.packageName} MANAGE_EXTERNAL_STORAGE allow")
            Thread.sleep(500)
            assertTrue("sem acesso aos arquivos", Storage.hasFileAccess(ctx))
            Storage.externalOverride = root
            Storage.forceInternal = false
            assertTrue(Storage.isExternal(ctx))
            assertTrue(Storage.migrate(ctx) >= 1)
            assertTrue("pasta antiga ficou", !p.dir.exists())
            assertTrue("gravação antiga ficou", !rec.exists())
            val moved = Projects.load(ctx, p.id)!!
            assertTrue(moved.dir.absolutePath.startsWith(root.absolutePath))
            assertTrue(moved.hasStems)
            assertEquals(2, moved.settings!!.getInt("mode"))
            assertEquals(File(File(root, "Gravações"), rec.name).absolutePath, moved.video.path)
            assertTrue(Projects.videoAvailable(ctx, moved))
            assertTrue(File(root, ".nomedia").exists())
            assertTrue(Projects.list(ctx).any { it.id == p.id })
            // Projeto novo já nasce na pasta do celular.
            val novo = Projects.create(ctx, Uri.fromFile(video))
            assertTrue(novo.dir.absolutePath.startsWith(root.absolutePath))

            // 3) Vídeo da galeria cujo acesso se perdeu (como depois de reinstalar): é achado pelo nome e tamanho.
            val values = android.content.ContentValues().apply {
                put(android.provider.MediaStore.Video.Media.DISPLAY_NAME, "milion-teste-${System.currentTimeMillis()}.mp4")
                put(android.provider.MediaStore.Video.Media.MIME_TYPE, "video/mp4")
                put(android.provider.MediaStore.Video.Media.RELATIVE_PATH, "Movies/MilionTeste")
            }
            galleryUri = ctx.contentResolver.insert(android.provider.MediaStore.Video.Media.EXTERNAL_CONTENT_URI, values)!!
            ctx.contentResolver.openOutputStream(galleryUri)!!.use { o -> video.inputStream().use { it.copyTo(o) } }
            val g = Projects.create(ctx, galleryUri)
            assertTrue(g.videoName.isNotEmpty())
            val lost = Projects.withVideo(g, Uri.parse("content://media/picker/0/com.android.providers.media.photopicker/media/999999999"))
            assertTrue(!Projects.videoAvailable(ctx, lost))
            val found = Projects.relinkVideo(ctx, lost)
            assertEquals(galleryUri.lastPathSegment, found.video.lastPathSegment)
            assertTrue(Projects.videoAvailable(ctx, Projects.load(ctx, g.id)!!))
        } finally {
            galleryUri?.let { ctx.contentResolver.delete(it, null, null) }
            Storage.externalOverride = null
            Storage.forceInternal = false
            root.deleteRecursively()
            shell("appops set --uid ${ctx.packageName} MANAGE_EXTERNAL_STORAGE default")
        }
    }

    @Test fun appAbreNaCamera() {
        ActivityScenario.launch(MainActivity::class.java).use { s ->
            Thread.sleep(3000)
            assertEquals(Lifecycle.State.RESUMED, s.state)
        }
    }
}
