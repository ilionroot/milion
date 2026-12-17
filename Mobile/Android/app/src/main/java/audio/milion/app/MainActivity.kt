package audio.milion.app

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

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        CrashReport.install(this)
        MilionNative.init(this)
        val lastCrash = CrashReport.takeLast(this)
        enableEdgeToEdge()
        // Vídeo compartilhado de outro app (ex.: a galeria) para mixar.
        val shared: Uri? = if (intent?.action == android.content.Intent.ACTION_SEND)
            @Suppress("DEPRECATION") intent.getParcelableExtra(android.content.Intent.EXTRA_STREAM) else null
        setContent {
            MilionTheme {
                val vm: MixViewModel = viewModel()
                var crash by rememberSaveable { mutableStateOf(lastCrash) }
                crash?.let { CrashDialog(it, onClose = { crash = null }) }
                var current by rememberSaveable { mutableStateOf(shared?.toString()) }
                Box(Modifier.fillMaxSize().background(MilionColors.bg)) {
                    val uri = current?.let(Uri::parse)
                    if (uri == null) {
                        CameraScreen(onVideo = { current = it.toString() })
                    } else {
                        LaunchedEffect(uri) { vm.open(uri) }
                        BackHandler { current = null }
                        MixScreen(vm, onBack = { current = null })
                    }
                }
            }
        }
    }
}
