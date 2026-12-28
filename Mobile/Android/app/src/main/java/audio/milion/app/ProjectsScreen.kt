package audio.milion.app

import android.graphics.Bitmap
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Delete
import androidx.compose.material.icons.filled.Movie
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/** Os vídeos já abertos no app: tocar abre do jeito que estava; dá para apagar. */
@Composable
fun ProjectsScreen(onOpen: (String) -> Unit, onClose: () -> Unit) {
    val context = LocalContext.current
    var list by remember { mutableStateOf<List<Project>?>(null) }
    var reload by remember { mutableStateOf(0) }
    var toDelete by remember { mutableStateOf<Project?>(null) }
    val access = rememberFileAccess()
    LaunchedEffect(reload, Storage.version, access) { list = withContext(Dispatchers.IO) { Projects.list(context) } }

    Column(Modifier.fillMaxSize().background(MilionColors.bg).statusBarsPadding().navigationBarsPadding()) {
        Row(Modifier.fillMaxWidth().padding(4.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onClose) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Voltar para a câmera", tint = MilionColors.text) }
            Text("Projetos", color = MilionColors.text, fontWeight = FontWeight.SemiBold, fontSize = 18.sp)
        }
        val all = list
        if (!access) Column(Modifier.padding(horizontal = 16.dp)) { FileAccessCard() }
        else Text("Guardados na pasta Milion do celular: continuam lá se você desinstalar o app.",
                  color = MilionColors.dim, fontSize = 12.sp, modifier = Modifier.padding(horizontal = 16.dp))
        when {
            all == null -> LinearProgressIndicator(Modifier.fillMaxWidth())
            all.isEmpty() -> Text(
                "Nenhum projeto ainda. Grave ou abra um vídeo: ele fica guardado aqui com tudo o que você fizer nele.",
                color = MilionColors.dim, modifier = Modifier.padding(24.dp)
            )
            else -> LazyColumn(contentPadding = PaddingValues(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                items(all, key = { it.id }) { p -> ProjectRow(p, onOpen = { onOpen(p.id) }, onDelete = { toDelete = p }) }
            }
        }
    }

    toDelete?.let { p ->
        val own = Projects.isAppRecording(context, p)
        AlertDialog(
            onDismissRequest = { toDelete = null },
            title = { Text("Apagar \"${p.name}\"?") },
            text = {
                Text(
                    "Os ajustes, a separação e as notas deste projeto somem." +
                        if (own) " A gravação também é apagada (o que você já salvou na galeria continua lá)."
                        else " O vídeo na galeria continua lá."
                )
            },
            confirmButton = {
                TextButton(onClick = { Projects.delete(context, p); toDelete = null; reload++ }) { Text("Apagar") }
            },
            dismissButton = { TextButton(onClick = { toDelete = null }) { Text("Cancelar") } },
        )
    }
}

@Composable
private fun ProjectRow(p: Project, onOpen: () -> Unit, onDelete: () -> Unit) {
    val context = LocalContext.current
    var thumb by remember(p.id) { mutableStateOf<Bitmap?>(null) }
    var size by remember(p.id) { mutableStateOf(0L) }
    LaunchedEffect(p.id) {
        withContext(Dispatchers.IO) {
            size = Projects.sizeBytes(p)
            thumb = Projects.thumbnail(context, p)
        }
    }
    val task = Separator.task?.takeIf { Separator.projectId == p.id }
    Row(
        Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(MilionColors.panel)
            .border(1.dp, if (task != null) MilionColors.accent else MilionColors.edge, RoundedCornerShape(12.dp))
            .clickable(onClick = onOpen).padding(10.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Box(Modifier.size(64.dp).clip(RoundedCornerShape(8.dp)).background(MilionColors.edge), contentAlignment = Alignment.Center) {
            thumb?.let { Image(it.asImageBitmap(), null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize()) }
                ?: Icon(Icons.Filled.Movie, null, tint = MilionColors.dim)
        }
        Spacer(Modifier.size(12.dp))
        Column(Modifier.weight(1f)) {
            Text(p.name, color = MilionColors.text, fontWeight = FontWeight.SemiBold, maxLines = 1, overflow = TextOverflow.Ellipsis)
            val status = when {
                task != null -> "${task.stage} ${(task.progress * 100).toInt()}%"
                p.hasStems -> "Voz e violão separados"
                else -> p.modeLabel ?: "Novo"
            }
            Text(status, color = if (task != null) MilionColors.accent else MilionColors.dim, fontSize = 13.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text("Mexido em " + SimpleDateFormat("dd/MM 'às' HH:mm", Locale("pt", "BR")).format(Date(p.updated)) +
                 (if (size > 0) " · ${size / 1_000_000} MB" else ""), color = MilionColors.dim, fontSize = 12.sp)
        }
        IconButton(onClick = onDelete) { Icon(Icons.Filled.Delete, "Apagar projeto", tint = MilionColors.dim) }
    }
}
