package audio.milion.app

import android.content.Intent
import android.net.Uri
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.lifecycle.viewmodel.compose.viewModel
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

class MainActivity : ComponentActivity() {
    companion object {
        /** Abrir direto neste projeto (a notificação da separação usa). */
        const val EXTRA_PROJECT = "projeto"
    }

    /** Projeto pedido por fora (notificação) com o app já aberto. */
    private var requested by mutableStateOf<String?>(null)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        CrashReport.install(this)
        MilionNative.init(this)
        val lastCrash = CrashReport.takeLast(this)
        enableEdgeToEdge()
        // Vídeo compartilhado de outro app (ex.: a galeria) para mixar.
        val shared: Uri? = if (intent?.action == Intent.ACTION_SEND)
            @Suppress("DEPRECATION") intent.getParcelableExtra(Intent.EXTRA_STREAM) else null
        // Abrindo de novo (pela notificação ou pelo ícone) com uma separação rodando: volta nela.
        val startProject = if (savedInstanceState == null)
            intent?.getStringExtra(EXTRA_PROJECT) ?: Separator.projectId?.takeIf { Separator.isRunning && shared == null }
        else null
        setContent {
            MilionTheme {
                val vm: MixViewModel = viewModel()
                var crash by rememberSaveable { mutableStateOf(lastCrash) }
                crash?.let { CrashDialog(it, onClose = { crash = null }) }
                if (crash == null) AskFileAccessOnce()
                var current by rememberSaveable { mutableStateOf(startProject) }
                var showProjects by rememberSaveable { mutableStateOf(false) }
                LaunchedEffect(Unit) {
                    if (shared != null && savedInstanceState == null && current == null) current = Projects.create(this@MainActivity, shared).id
                }
                // Acesso aos arquivos dado: leva os projetos de dentro do app para a pasta Milion.
                val access = rememberFileAccess()
                LaunchedEffect(access) {
                    if (access) {
                        val n = withContext(Dispatchers.IO) { Storage.migrate(this@MainActivity, setOfNotNull(current)) }
                        if (n > 0) Storage.version++
                    }
                }
                LaunchedEffect(requested) { requested?.let { current = it; showProjects = false; requested = null } }
                Box(Modifier.fillMaxSize().background(MilionColors.bg)) {
                    val id = current
                    when {
                        id != null -> {
                            LaunchedEffect(id) { if (!vm.openProject(id)) current = null }
                            BackHandler { current = null }
                            MixScreen(vm, onBack = { current = null })
                        }
                        showProjects -> {
                            BackHandler { showProjects = false }
                            ProjectsScreen(onOpen = { current = it; showProjects = false }, onClose = { showProjects = false })
                        }
                        else -> CameraScreen(
                            onVideo = { current = Projects.create(this@MainActivity, it).id },
                            onProjects = { showProjects = true },
                            onOpenProject = { current = it },
                        )
                    }
                }
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        intent.getStringExtra(EXTRA_PROJECT)?.let { requested = it }
    }
}
