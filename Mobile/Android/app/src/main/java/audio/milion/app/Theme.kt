package audio.milion.app

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color

/** Mesmas cores do plugin: grafite, painéis escuros e laranja brasa de destaque. */
object MilionColors {
    val bg = Color(0xFF0F0E0D)
    val panel = Color(0xFF171514)
    val edge = Color(0xFF2A2725)
    val text = Color(0xFFECE7E2)
    val dim = Color(0xFF9A928B)
    val accent = Color(0xFFFF6A2B)
}

@Composable
fun MilionTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = darkColorScheme(
            primary = MilionColors.accent,
            onPrimary = Color.Black,
            secondary = MilionColors.accent,
            background = MilionColors.bg,
            onBackground = MilionColors.text,
            surface = MilionColors.panel,
            onSurface = MilionColors.text,
            surfaceVariant = MilionColors.edge,
            onSurfaceVariant = MilionColors.dim,
            outline = MilionColors.edge,
        ),
        content = content
    )
}
