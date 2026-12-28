package audio.milion.app

import android.Manifest
import android.content.Context
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalLifecycleOwner
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver

const val STORAGE_TEXT = "Hoje os projetos ficam dentro do app e somem se você desinstalar. " +
    "Com o acesso aos arquivos, o Milion guarda projetos, faixas separadas, gravações e a IA na pasta " +
    "Milion do celular, e tudo volta ao instalar de novo."

/** Se o app tem acesso aos arquivos agora (atualiza ao voltar da tela de permissões do Android). */
@Composable
fun rememberFileAccess(): Boolean {
    val context = LocalContext.current
    var granted by remember { mutableStateOf(Storage.hasFileAccess(context)) }
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    DisposableEffect(lifecycle) {
        val obs = LifecycleEventObserver { _, e -> if (e == Lifecycle.Event.ON_RESUME) granted = Storage.hasFileAccess(context) }
        lifecycle.addObserver(obs)
        onDispose { lifecycle.removeObserver(obs) }
    }
    return granted
}

/** Pede o acesso aos arquivos: tela do Android (11+) ou a permissão de escrever (8 a 10). */
@Composable
fun rememberAskFileAccess(): () -> Unit {
    val context = LocalContext.current
    val legacy = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { }
    return {
        val i = Storage.accessIntent(context)
        if (i != null) try { context.startActivity(i) } catch (_: Exception) {
            context.startActivity(android.content.Intent(android.provider.Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION))
        }
        else legacy.launch(Manifest.permission.WRITE_EXTERNAL_STORAGE)
    }
}

/** Pergunta uma vez, ao abrir o app, se pode guardar os projetos fora do app. */
@Composable
fun AskFileAccessOnce() {
    val context = LocalContext.current
    val prefs = remember { context.getSharedPreferences("app", Context.MODE_PRIVATE) }
    var show by remember { mutableStateOf(!Storage.hasFileAccess(context) && !prefs.getBoolean("pediuArquivos", false)) }
    val ask = rememberAskFileAccess()
    if (!show) return
    fun done() { show = false; prefs.edit().putBoolean("pediuArquivos", true).apply() }
    AlertDialog(
        onDismissRequest = { done() },
        title = { Text("Guardar os projetos no celular?") },
        text = { Text("$STORAGE_TEXT\n\nNa tela seguinte, ligue \"Permitir acesso para gerenciar todos os arquivos\" e volte.") },
        confirmButton = { TextButton(onClick = { done(); ask() }) { Text("Permitir") } },
        dismissButton = { TextButton(onClick = { done() }) { Text("Agora não") } },
    )
}

/** Aviso na lista de projetos enquanto eles ainda ficam só dentro do app. */
@Composable
fun FileAccessCard() {
    val ask = rememberAskFileAccess()
    Column(
        Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(MilionColors.panel)
            .border(1.dp, MilionColors.accent, RoundedCornerShape(12.dp)).padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Text("Não perder os projetos ao desinstalar", color = MilionColors.text, fontWeight = FontWeight.SemiBold)
        Text(STORAGE_TEXT, color = MilionColors.dim, fontSize = 13.sp)
        Button(onClick = ask, modifier = Modifier.fillMaxWidth()) { Text("Permitir acesso aos arquivos") }
    }
}
