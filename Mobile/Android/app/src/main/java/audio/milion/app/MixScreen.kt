package audio.milion.app

import android.net.Uri
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.ArrowDropDown
import androidx.compose.material3.Button
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Slider
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.media3.common.MediaItem
import androidx.media3.common.Player
import androidx.media3.exoplayer.ExoPlayer
import androidx.media3.ui.PlayerView
import kotlin.math.roundToInt

/** Tela de mixagem: vídeo (antes/depois), modo, preset, macros e salvar. */
@Composable
fun MixScreen(vm: MixViewModel, onBack: () -> Unit) {
    val context = LocalContext.current
    val phase = vm.phase
    val done = phase as? Phase.Done
    var showMixed by remember { mutableStateOf(true) }

    // Player: toca o original ou o mixado, no mesmo ponto do vídeo.
    val player = remember { ExoPlayer.Builder(context).build().apply { repeatMode = Player.REPEAT_MODE_ONE } }
    DisposableEffect(Unit) { onDispose { player.release() } }
    val source: Uri? = if (done != null && showMixed) Uri.fromFile(done.file) else vm.video
    LaunchedEffect(source) {
        if (source == null) return@LaunchedEffect
        val pos = player.currentPosition
        val wasPlaying = player.isPlaying || done != null
        player.setMediaItem(MediaItem.fromUri(source))
        player.prepare()
        if (pos > 0) player.seekTo(pos)
        player.playWhenReady = wasPlaying
    }

    vm.message?.let { msg ->
        LaunchedEffect(msg) { kotlinx.coroutines.delay(2500); vm.message = null }
    }

    Column(Modifier.fillMaxSize().background(MilionColors.bg).statusBarsPadding().navigationBarsPadding()) {
        Row(Modifier.fillMaxWidth().padding(horizontal = 4.dp, vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onBack) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Voltar para a câmera", tint = MilionColors.text) }
            Text("MILION", color = MilionColors.accent, fontWeight = FontWeight.Bold, letterSpacing = 3.sp, fontSize = 16.sp)
            Spacer(Modifier.weight(1f))
            if (done != null) {
                Segmented(listOf("Original", "Milion"), if (showMixed) 1 else 0) { showMixed = it == 1 }
                Spacer(Modifier.size(8.dp))
            }
        }

        AndroidView(
            factory = { PlayerView(it).apply { this.player = player; useController = true; setShowNextButton(false); setShowPreviousButton(false) } },
            modifier = Modifier.fillMaxWidth().aspectRatio(16f / 10f).background(Color.Black)
        )

        Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(16.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            Label("O QUE TEM NO VÍDEO")
            Segmented(Mode.entries.map { it.label }, vm.mode.index, Modifier.fillMaxWidth()) { vm.chooseMode(Mode.of(it)) }
            if (vm.mode == Mode.Both) Hint("Voz e violão no mesmo microfone. A afinação fica desligada (puxaria as notas do violão).")

            PresetPicker(vm)

            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("Analisar a gravação", color = MilionColors.text)
                    Hint("Acerta filtro, ressonâncias, chiado do S, compressão e ruído para este vídeo.")
                }
                Switch(vm.analyse, vm::changeAnalyse)
            }
            if (vm.mode == Mode.Voice) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text("Afinação automática", color = MilionColors.text)
                        Hint("Usa a afinação do preset. Desligue para a voz ficar como você cantou.")
                    }
                    Switch(vm.tune, vm::changeTune)
                }
            }

            Row(verticalAlignment = Alignment.CenterVertically) {
                Label("AJUSTES", Modifier.weight(1f))
                TextButton(onClick = vm::resetValues) { Text("Zerar") }
            }
            vm.macros().forEachIndexed { i, m -> MacroSlider(m, vm.values[i]) { vm.setValue(i, it) } }

            when (phase) {
                is Phase.Working -> {
                    Text(phase.stage + "...", color = MilionColors.text)
                    LinearProgressIndicator(progress = { phase.progress }, modifier = Modifier.fillMaxWidth())
                    OutlinedButton(onClick = vm::cancel, modifier = Modifier.fillMaxWidth()) { Text("Cancelar") }
                }
                else -> {
                    Button(onClick = { showMixed = true; vm.mix() }, modifier = Modifier.fillMaxWidth().height(52.dp)) {
                        Text(if (done == null) "Mixar" else if (vm.outdated) "Mixar de novo com os ajustes" else "Mixar de novo",
                             fontWeight = FontWeight.Bold)
                    }
                }
            }
            if (phase is Phase.Failed) Text(phase.message, color = Color(0xFFFF8A80))
            if (done != null && phase !is Phase.Working) {
                Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    OutlinedButton(onClick = { vm.save() }, modifier = Modifier.weight(1f)) {
                        Text(if (vm.savedUri != null) "Salvo ✓" else "Salvar na galeria")
                    }
                    OutlinedButton(onClick = { vm.save { uri -> context.startActivity(vm.shareIntent(uri)) } }, modifier = Modifier.weight(1f)) {
                        Text("Compartilhar")
                    }
                }
                if (done.summary.isNotBlank()) Hint(done.summary)
            }
            vm.message?.let { Text(it, color = MilionColors.accent) }
            Spacer(Modifier.height(24.dp))
        }
    }
}

@Composable
private fun Label(text: String, modifier: Modifier = Modifier) =
    Text(text, color = MilionColors.dim, fontSize = 11.sp, letterSpacing = 2.sp, fontWeight = FontWeight.SemiBold, modifier = modifier)

@Composable
private fun Hint(text: String) = Text(text, color = MilionColors.dim, fontSize = 12.sp, lineHeight = 16.sp)

@Composable
private fun Segmented(options: List<String>, selected: Int, modifier: Modifier = Modifier, onSelect: (Int) -> Unit) {
    Row(modifier.clip(RoundedCornerShape(10.dp)).border(1.dp, MilionColors.edge, RoundedCornerShape(10.dp)).background(MilionColors.panel)) {
        options.forEachIndexed { i, label ->
            val on = i == selected
            Box(
                Modifier.then(if (modifier == Modifier) Modifier else Modifier.weight(1f))
                    .background(if (on) MilionColors.accent else Color.Transparent)
                    .clickable { onSelect(i) }
                    .padding(horizontal = 12.dp, vertical = 9.dp),
                contentAlignment = Alignment.Center
            ) {
                Text(label, color = if (on) Color.Black else MilionColors.text, fontSize = 14.sp,
                     fontWeight = if (on) FontWeight.Bold else FontWeight.Normal, maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
        }
    }
}

@Composable
private fun PresetPicker(vm: MixViewModel) {
    val list = remember(vm.mode) { vm.presets() }
    val current = list.firstOrNull { it.name == vm.preset } ?: list.firstOrNull()
    var open by remember { mutableStateOf(false) }
    Column {
        Label("PRESET")
        Spacer(Modifier.size(6.dp))
        Box {
            Row(
                Modifier.fillMaxWidth().clip(RoundedCornerShape(10.dp)).background(MilionColors.panel)
                    .border(1.dp, MilionColors.edge, RoundedCornerShape(10.dp)).clickable { open = true }.padding(12.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(current?.name ?: "-", color = MilionColors.text, modifier = Modifier.weight(1f), maxLines = 1, overflow = TextOverflow.Ellipsis)
                Icon(Icons.Filled.ArrowDropDown, null, tint = MilionColors.dim)
            }
            DropdownMenu(expanded = open, onDismissRequest = { open = false }) {
                var lastCategory = ""
                list.forEach { p ->
                    if (vm.mode == Mode.Voice && p.category != lastCategory) {
                        lastCategory = p.category
                        Text(p.category.uppercase(), color = MilionColors.accent, fontSize = 11.sp, letterSpacing = 1.sp,
                             modifier = Modifier.padding(start = 12.dp, top = 10.dp, bottom = 2.dp))
                    }
                    DropdownMenuItem(text = { Text(p.name) }, onClick = { vm.choosePreset(p.name); open = false })
                }
            }
        }
        current?.description?.takeIf { it.isNotBlank() }?.let { Spacer(Modifier.size(4.dp)); Hint(it) }
    }
}

@Composable
private fun MacroSlider(m: Macro, value: Float, onChange: (Float) -> Unit) {
    Column {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(m.label, color = MilionColors.text, modifier = Modifier.weight(1f))
            Text(value.roundToInt().toString(), color = if (value != 0f) MilionColors.accent else MilionColors.dim, fontSize = 13.sp)
        }
        Slider(value = value, onValueChange = { onChange(it.roundToInt().toFloat()) }, valueRange = m.min..m.max)
        Row {
            Text(m.left, color = MilionColors.dim, fontSize = 11.sp, modifier = Modifier.weight(1f))
            Text(m.right, color = MilionColors.dim, fontSize = 11.sp)
        }
    }
}
