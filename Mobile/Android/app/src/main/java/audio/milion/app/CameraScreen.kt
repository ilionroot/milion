package audio.milion.app

import android.Manifest
import android.annotation.SuppressLint
import android.content.pm.PackageManager
import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.camera.core.CameraSelector
import androidx.camera.core.Preview
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.video.FallbackStrategy
import androidx.camera.video.FileOutputOptions
import androidx.camera.video.Quality
import androidx.camera.video.QualitySelector
import androidx.camera.video.Recorder
import androidx.camera.video.Recording
import androidx.camera.video.VideoCapture
import androidx.camera.video.VideoRecordEvent
import androidx.camera.view.PreviewView
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Cameraswitch
import androidx.compose.material.icons.filled.FolderOpen
import androidx.compose.material.icons.filled.VideoLibrary
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalLifecycleOwner
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.content.ContextCompat
import kotlinx.coroutines.delay
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

private val needed = arrayOf(Manifest.permission.CAMERA, Manifest.permission.RECORD_AUDIO)

/** Tela de gravação: câmera, botão de gravar, virar a câmera e abrir um vídeo da galeria. */
@SuppressLint("MissingPermission")
@Composable
fun CameraScreen(onVideo: (Uri) -> Unit, onProjects: () -> Unit = {}, onOpenProject: (String) -> Unit = {}) {
    val context = LocalContext.current
    val lifecycle = LocalLifecycleOwner.current
    fun granted() = needed.all { ContextCompat.checkSelfPermission(context, it) == PackageManager.PERMISSION_GRANTED }
    var hasPermission by remember { mutableStateOf(granted()) }
    val askPermission = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { hasPermission = granted() }
    val pickVideo = rememberLauncherForActivityResult(ActivityResultContracts.PickVisualMedia()) { uri -> if (uri != null) onVideo(uri) }
    LaunchedEffect(Unit) { if (!hasPermission) askPermission.launch(needed) }

    var front by remember { mutableStateOf(true) }
    var recording by remember { mutableStateOf<Recording?>(null) }
    var startedAt by remember { mutableLongStateOf(0L) }
    var elapsed by remember { mutableLongStateOf(0L) }
    var error by remember { mutableStateOf<String?>(null) }
    val previewView = remember { PreviewView(context).apply { scaleType = PreviewView.ScaleType.FILL_CENTER } }
    val recorder = remember {
        Recorder.Builder()
            .setQualitySelector(QualitySelector.from(Quality.FHD, FallbackStrategy.lowerQualityOrHigherThan(Quality.HD)))
            .build()
    }
    val videoCapture = remember { VideoCapture.withOutput(recorder) }

    if (hasPermission) {
        DisposableEffect(front) {
            val future = ProcessCameraProvider.getInstance(context)
            future.addListener({
                val provider = future.get()
                val preview = Preview.Builder().build().also { it.setSurfaceProvider(previewView.surfaceProvider) }
                val selector = if (front) CameraSelector.DEFAULT_FRONT_CAMERA else CameraSelector.DEFAULT_BACK_CAMERA
                try {
                    provider.unbindAll()
                    provider.bindToLifecycle(lifecycle, selector, preview, videoCapture)
                } catch (e: Exception) {
                    error = "Não consegui abrir a câmera: ${e.message}"
                }
            }, ContextCompat.getMainExecutor(context))
            onDispose { runCatching { future.get().unbindAll() } }
        }
    }

    LaunchedEffect(recording) {
        while (recording != null) { elapsed = System.currentTimeMillis() - startedAt; delay(250) }
    }

    fun toggleRecording() {
        recording?.let { it.stop(); recording = null; return }
        val dir = File(context.filesDir, "gravacoes").apply { mkdirs() }
        val name = "gravacao-" + SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(Date()) + ".mp4"
        val file = File(dir, name)
        startedAt = System.currentTimeMillis(); elapsed = 0
        recording = videoCapture.output
            .prepareRecording(context, FileOutputOptions.Builder(file).build())
            .withAudioEnabled()
            .start(ContextCompat.getMainExecutor(context)) { event ->
                if (event is VideoRecordEvent.Finalize) {
                    recording = null
                    // Alguns erros (ex.: pouco espaço) ainda deixam um vídeo válido gravado até ali.
                    if (file.exists() && file.length() > 0) onVideo(Uri.fromFile(file))
                    else error = "A gravação falhou (código ${event.error})."
                }
            }
    }

    Box(Modifier.fillMaxSize().background(Color.Black)) {
        if (hasPermission) {
            AndroidView({ previewView }, Modifier.fillMaxSize())
        } else {
            Column(Modifier.align(Alignment.Center).padding(32.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                Text("O Milion precisa da câmera e do microfone para gravar o vídeo.", textAlign = TextAlign.Center, color = MilionColors.text)
                Spacer(Modifier.size(16.dp))
                Button(onClick = { askPermission.launch(needed) }) { Text("Permitir") }
                Spacer(Modifier.size(8.dp))
                Button(onClick = { pickVideo.launch(PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.VideoOnly)) }) {
                    Text("Abrir um vídeo da galeria")
                }
            }
        }

        // Topo: nome e tempo de gravação.
        Row(Modifier.fillMaxWidth().statusBarsPadding().padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
            Text("MILION", color = MilionColors.accent, fontWeight = FontWeight.Bold, fontSize = 18.sp, letterSpacing = 3.sp)
            Spacer(Modifier.weight(1f))
            if (recording != null) {
                Box(Modifier.size(10.dp).clip(CircleShape).background(Color.Red))
                Spacer(Modifier.size(6.dp))
                Text("%d:%02d".format(elapsed / 60000, (elapsed / 1000) % 60), color = Color.White, fontSize = 16.sp)
            } else {
                // Os vídeos já abertos, com tudo o que foi feito neles.
                Row(
                    Modifier.clip(RoundedCornerShape(20.dp)).background(Color(0x99000000)).clickable { onProjects() }
                        .padding(horizontal = 12.dp, vertical = 8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Icon(Icons.Filled.FolderOpen, null, tint = Color.White, modifier = Modifier.size(20.dp))
                    Spacer(Modifier.size(6.dp))
                    Text("Projetos", color = Color.White, fontSize = 15.sp)
                }
            }
        }

        // Separação rodando em segundo plano: um toque volta para ela.
        val task = Separator.task
        val sepProject = Separator.projectId
        if (task != null && sepProject != null && recording == null) {
            Row(
                Modifier.align(Alignment.TopCenter).statusBarsPadding().padding(top = 64.dp, start = 16.dp, end = 16.dp).fillMaxWidth()
                    .clip(RoundedCornerShape(12.dp)).background(Color(0xCC171514)).clickable { onOpenProject(sepProject) }
                    .padding(12.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Column(Modifier.weight(1f)) {
                    Text(task.stage, color = Color.White, fontSize = 14.sp, maxLines = 1)
                    Text("${(task.progress * 100).toInt()}%" + (task.secondsLeft?.let { ", faltam ${timeLeftText(it)}" } ?: ""),
                         color = MilionColors.dim, fontSize = 12.sp)
                }
                Text("Abrir", color = MilionColors.accent, fontWeight = FontWeight.Bold)
            }
        }

        // Base: galeria, gravar, virar a câmera.
        Row(
            Modifier.align(Alignment.BottomCenter).fillMaxWidth().navigationBarsPadding().padding(bottom = 28.dp),
            horizontalArrangement = Arrangement.SpaceEvenly, verticalAlignment = Alignment.CenterVertically
        ) {
            IconButton(onClick = { pickVideo.launch(PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.VideoOnly)) },
                       enabled = recording == null) {
                Icon(Icons.Filled.VideoLibrary, "Abrir vídeo da galeria", tint = Color.White, modifier = Modifier.size(30.dp))
            }
            Box(
                Modifier.size(78.dp).clip(CircleShape).border(4.dp, Color.White, CircleShape)
                    .clickable(enabled = hasPermission) { toggleRecording() },
                contentAlignment = Alignment.Center
            ) {
                if (recording == null) Box(Modifier.size(60.dp).clip(CircleShape).background(MilionColors.accent))
                else Box(Modifier.size(30.dp).clip(RoundedCornerShape(6.dp)).background(Color.Red))
            }
            IconButton(onClick = { front = !front }, enabled = recording == null) {
                Icon(Icons.Filled.Cameraswitch, "Virar a câmera", tint = Color.White, modifier = Modifier.size(30.dp))
            }
        }

        error?.let {
            Text(it, color = Color.White, modifier = Modifier.align(Alignment.Center).background(Color(0xCC000000)).padding(16.dp))
        }
    }
}
