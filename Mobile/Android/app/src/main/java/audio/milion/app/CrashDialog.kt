package audio.milion.app

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/** Aviso na abertura quando o app fechou sozinho da última vez, com os detalhes para copiar. */
@Composable
fun CrashDialog(details: String, onClose: () -> Unit) {
    val clipboard = LocalClipboardManager.current
    AlertDialog(
        onDismissRequest = onClose,
        title = { Text("O app fechou sozinho") },
        text = {
            Column(Modifier.heightIn(max = 360.dp).verticalScroll(rememberScrollState())) {
                Text("Copie os detalhes e mande para o suporte; com eles dá para achar o problema.")
                Text(details, fontSize = 11.sp, color = MilionColors.dim)
            }
        },
        confirmButton = {
            TextButton(onClick = { clipboard.setText(AnnotatedString(details)); onClose() }) { Text("Copiar detalhes") }
        },
        dismissButton = { TextButton(onClick = onClose) { Text("Fechar") } }
    )
}
