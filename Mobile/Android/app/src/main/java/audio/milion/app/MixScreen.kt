@file:OptIn(androidx.media3.common.util.UnstableApi::class)

package audio.milion.app

import android.Manifest
import android.content.pm.PackageManager
import android.os.Build
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.content.ContextCompat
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
import androidx.compose.ui.platform.LocalLifecycleOwner
import androidx.compose.ui.platform.LocalView
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.media3.ui.PlayerView
import kotlin.math.roundToInt

/** Tela de mixagem: o vídeo toca em loop com o som passando pelo Milion; os ajustes mudam na hora. */
@Composable
fun MixScreen(vm: MixViewModel, onBack: () -> Unit) {
    // Editor de notas (afinar à mão) por cima da tela de mixagem.
    var editing by remember { mutableStateOf(false) }
    if (editing && vm.separated) {
        NoteEditorScreen(vm, onClose = { editing = false })
        return
    }
    val context = LocalContext.current
    val phase = vm.phase
    val working = phase is Phase.Working

    // App em segundo plano: pausa o vídeo.
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    DisposableEffect(lifecycle) {
        val obs = LifecycleEventObserver { _, e -> if (e == Lifecycle.Event.ON_STOP) vm.player.pause() }
        lifecycle.addObserver(obs)
        onDispose { lifecycle.removeObserver(obs); vm.player.pause() }
    }

    // Separando ou salvando (pode levar minutos): a tela não apaga.
    val view = LocalView.current
    val busy = vm.sepTask != null || working
    DisposableEffect(busy) {
        view.keepScreenOn = busy
        onDispose { view.keepScreenOn = false }
    }

    vm.message?.let { msg ->
        LaunchedEffect(msg) { kotlinx.coroutines.delay(2500); vm.message = null }
    }

    Column(Modifier.fillMaxSize().background(MilionColors.bg).statusBarsPadding().navigationBarsPadding()) {
        Row(Modifier.fillMaxWidth().padding(horizontal = 4.dp, vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onBack) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Voltar para a câmera", tint = MilionColors.text) }
            Text("MILION", color = MilionColors.accent, fontWeight = FontWeight.Bold, letterSpacing = 3.sp, fontSize = 16.sp)
            Spacer(Modifier.weight(1f))
            Segmented(listOf("Original", "Milion"), if (vm.bypass) 0 else 1) { vm.toggleBypass(it == 0) }
            Spacer(Modifier.size(8.dp))
        }

        AndroidView(
            factory = { PlayerView(it).apply { player = vm.player; useController = true; setShowNextButton(false); setShowPreviousButton(false) } },
            modifier = Modifier.fillMaxWidth().aspectRatio(16f / 10f).background(Color.Black)
        )
        vm.preparing?.let {
            LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
            Text(it, color = MilionColors.dim, fontSize = 12.sp, modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp))
        }

        Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(16.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            Hint("O som muda na hora enquanto o vídeo toca. Use Original / Milion lá em cima para comparar.")
            Label("O QUE TEM NO VÍDEO")
            Segmented(Mode.entries.map { it.label }, vm.mode.index, Modifier.fillMaxWidth()) { vm.chooseMode(Mode.of(it)) }
            if (vm.mode == Mode.Both) {
                // Android 13+: pede para mostrar a notificação da separação (dá para sair do app).
                val notify = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { }
                SeparateCard(vm, onTurnOn = {
                    if (Build.VERSION.SDK_INT >= 33 && ContextCompat.checkSelfPermission(context, Manifest.permission.POST_NOTIFICATIONS)
                        != PackageManager.PERMISSION_GRANTED) notify.launch(Manifest.permission.POST_NOTIFICATIONS)
                })
            }
            if (vm.separated) {
                Label("OUVIR NA PRÉVIA")
                Segmented(listOf("Tudo", "Só a voz", "Só o violão"), vm.listen, Modifier.fillMaxWidth()) { vm.chooseListen(it) }
            }

            if (vm.separated) {
                val voices = remember { presetsFor(Mode.Voice.index) }
                val guitars = remember { presetsFor(Mode.Guitar.index) }
                PresetPicker("PRESET DA VOZ", voices, vm.voicePreset, grouped = true, onPick = vm::chooseVoicePreset)
                PresetPicker("PRESET DO VIOLÃO", guitars, vm.guitarPreset, grouped = false, onPick = vm::chooseGuitarPreset)
                BalanceSlider(vm.voiceDb, vm::changeVoiceDb)
            } else {
                val list = remember(vm.mode) { vm.presets() }
                PresetPicker("PRESET", list, vm.preset, grouped = vm.mode == Mode.Voice, onPick = vm::choosePreset)
            }

            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("Analisar a gravação", color = MilionColors.text)
                    Hint("Acerta filtro, ressonâncias, chiado do S, compressão e ruído para este vídeo.")
                }
                Switch(vm.analyse, vm::changeAnalyse)
            }
            if (vm.separated) {
                TuningSection(vm, onOpenEditor = { editing = true })
            } else if (vm.mode == Mode.Voice) {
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

            if (phase is Phase.Working) {
                Text(phase.stage + "...", color = MilionColors.text)
                LinearProgressIndicator(progress = { phase.progress }, modifier = Modifier.fillMaxWidth())
                OutlinedButton(onClick = vm::cancel, modifier = Modifier.fillMaxWidth()) { Text("Cancelar") }
            } else {
                Label("SALVAR")
                if (vm.separated)
                    Segmented(listOf("Tudo", "Só a voz", "Só o violão"), vm.saveWhat, Modifier.fillMaxWidth()) { vm.chooseSaveWhat(it) }
                Segmented(listOf("Com o vídeo", "Só o áudio (WAV)"), if (vm.saveVideo) 0 else 1, Modifier.fillMaxWidth()) { vm.chooseSaveVideo(it == 0) }
                Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    Button(onClick = { vm.export() }, enabled = !working, modifier = Modifier.weight(1f).height(52.dp)) {
                        Text(if (vm.savedUri != null) "Salvo ✓" else if (vm.saveVideo) "Salvar na galeria" else "Salvar o áudio", fontWeight = FontWeight.Bold)
                    }
                    OutlinedButton(onClick = { vm.export { uri -> context.startActivity(vm.shareIntent(uri)) } },
                                   enabled = !working, modifier = Modifier.weight(1f).height(52.dp)) {
                        Text("Compartilhar")
                    }
                }
                Hint(if (vm.saveVideo) "Salvar gera o vídeo final com esses ajustes e o volume no padrão das redes (vai para Filmes/Milion)."
                     else "Salva só o som em WAV (sem perda), no volume das redes, em Música/Milion. Bom para levar para o computador.")
            }
            if (phase is Phase.Failed) Text(phase.message, color = Color(0xFFFF8A80))
            if (vm.summary.isNotBlank()) Hint(vm.summary)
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
private fun PresetPicker(title: String, list: List<PresetInfo>, selected: String, grouped: Boolean, onPick: (String) -> Unit) {
    val current = list.firstOrNull { it.name == selected } ?: list.firstOrNull()
    var open by remember { mutableStateOf(false) }
    Column {
        Label(title)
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
                    if (grouped && p.category != lastCategory) {
                        lastCategory = p.category
                        Text(p.category.uppercase(), color = MilionColors.accent, fontSize = 11.sp, letterSpacing = 1.sp,
                             modifier = Modifier.padding(start = 12.dp, top = 10.dp, bottom = 2.dp))
                    }
                    DropdownMenuItem(text = { Text(p.name) }, onClick = { onPick(p.name); open = false })
                }
            }
        }
        current?.description?.takeIf { it.isNotBlank() }?.let { Spacer(Modifier.size(4.dp)); Hint(it) }
    }
}

/** Afinação da voz separada: automática (tom, escala, velocidade, humanizar) ou à mão (editor de notas). */
@Composable
private fun TuningSection(vm: MixViewModel, onOpenEditor: () -> Unit) {
    Column(
        Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(MilionColors.panel)
            .border(1.dp, MilionColors.edge, RoundedCornerShape(12.dp)).padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("Afinar a voz", color = MilionColors.text, fontWeight = FontWeight.SemiBold)
                Hint("Só a voz é afinada; o violão fica como você tocou.")
            }
            Switch(vm.tune, vm::changeTune)
        }
        if (!vm.tune) return@Column
        Segmented(listOf("Automática", "À mão"), if (vm.tuneManual) 1 else 0, Modifier.fillMaxWidth()) { vm.changeTuneManual(it == 1) }

        val detected = if (vm.detectedKey >= 0)
            " (${NOTE_NAMES[vm.detectedKey]} ${SCALE_NAMES.getOrElse(vm.detectedScale) { "" }.lowercase()})" else ""
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            ChoicePicker("TOM", listOf("Automático$detected") + NOTE_NAMES, vm.pitchKey + 1, Modifier.weight(1f)) { vm.choosePitchKey(it - 1) }
            ChoicePicker("ESCALA", listOf("Automática") + SCALE_NAMES, vm.pitchScale + 1, Modifier.weight(1f)) { vm.choosePitchScale(it - 1) }
        }
        if (!vm.tuneManual) {
            Hint("Cada nota vai para a nota mais perto do tom. O tom automático é o que o app achou na sua voz.")
            ValueSlider("Velocidade da correção", vm.pitchSpeed, 0f, 200f, "na hora (efeito robô)", "suave",
                        "${vm.pitchSpeed.roundToInt()} ms", vm::changePitchSpeed)
            ValueSlider("Humanizar", vm.pitchHumanize, 0f, 100f, "exato", "natural",
                        "${vm.pitchHumanize.roundToInt()}%", vm::changePitchHumanize)
        } else {
            Hint("Veja cada nota que você cantou e arraste para a nota certa, como na aba Afinação do plugin. O vídeo toca com as mudanças.")
            when {
                vm.notesLoading -> Text("Lendo as notas da voz...", color = MilionColors.dim, fontSize = 13.sp)
                else -> Button(onClick = onOpenEditor, enabled = vm.notes.isNotEmpty(), modifier = Modifier.fillMaxWidth().height(48.dp)) {
                    Text(if (vm.notes.isEmpty()) "Nenhuma nota encontrada" else "Abrir editor de notas (${vm.notes.size} notas)", fontWeight = FontWeight.Bold)
                }
            }
        }
    }
}

@Composable
private fun ChoicePicker(title: String, options: List<String>, selected: Int, modifier: Modifier = Modifier, onPick: (Int) -> Unit) {
    var open by remember { mutableStateOf(false) }
    Column(modifier) {
        Label(title)
        Spacer(Modifier.size(6.dp))
        Box {
            Row(
                Modifier.fillMaxWidth().clip(RoundedCornerShape(10.dp)).background(MilionColors.bg)
                    .border(1.dp, MilionColors.edge, RoundedCornerShape(10.dp)).clickable { open = true }.padding(10.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(options.getOrElse(selected) { options[0] }, color = MilionColors.text, fontSize = 14.sp,
                     modifier = Modifier.weight(1f), maxLines = 1, overflow = TextOverflow.Ellipsis)
                Icon(Icons.Filled.ArrowDropDown, null, tint = MilionColors.dim)
            }
            DropdownMenu(expanded = open, onDismissRequest = { open = false }) {
                options.forEachIndexed { i, o -> DropdownMenuItem(text = { Text(o) }, onClick = { onPick(i); open = false }) }
            }
        }
    }
}

@Composable
private fun ValueSlider(label: String, value: Float, min: Float, max: Float, left: String, right: String, shown: String, onChange: (Float) -> Unit) {
    Column {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(label, color = MilionColors.text, modifier = Modifier.weight(1f))
            Text(shown, color = MilionColors.accent, fontSize = 13.sp)
        }
        Slider(value = value, onValueChange = { onChange(it.roundToInt().toFloat()) }, valueRange = min..max)
        Row {
            Text(left, color = MilionColors.dim, fontSize = 11.sp, modifier = Modifier.weight(1f))
            Text(right, color = MilionColors.dim, fontSize = 11.sp)
        }
    }
}

/** Separar voz e violão com a IA (só no modo Voz e violão). */
@Composable
private fun SeparateCard(vm: MixViewModel, onTurnOn: () -> Unit) {
    Column(
        Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(MilionColors.panel)
            .border(1.dp, if (vm.separated) MilionColors.accent else MilionColors.edge, RoundedCornerShape(12.dp)).padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("Separar voz e violão (IA)", color = MilionColors.text, fontWeight = FontWeight.SemiBold)
                Hint(if (vm.separated) "Separados ✓ Cada um com o seu preset, e a voz pode ser afinada."
                     else "A IA tira a voz do violão. Aí a voz pode ser afinada e cada um ganha o seu som.")
            }
            Switch(vm.separate, { on -> if (on) onTurnOn(); vm.changeSeparate(on) })
        }
        val task = vm.sepTask
        if (task != null) {
            Text(task.stage + "...", color = MilionColors.text, fontSize = 13.sp)
            LinearProgressIndicator(progress = { task.progress }, modifier = Modifier.fillMaxWidth())
            val pct = "${(task.progress * 100).roundToInt()}%"
            Hint(task.secondsLeft?.let { "$pct, faltam ${timeLeftText(it)}. " } .orEmpty() +
                 (if (task.secondsLeft == null) "$pct. " else "") +
                 "Pode sair do app ou apagar a tela: continua separando e avisa quando terminar.")
            OutlinedButton(onClick = vm::cancelSeparation, modifier = Modifier.fillMaxWidth()) { Text("Cancelar") }
        } else if (!vm.separate) {
            Hint("Sem separar, a afinação fica desligada (puxaria as notas do violão). Na primeira vez o app baixa a IA (320 MB, melhor no Wi-Fi); separar leva alguns minutos e continua mesmo se você sair do app.")
        }
        vm.sepError?.let {
            Text(it, color = Color(0xFFFF8A80), fontSize = 13.sp)
            if (vm.separate) TextButton(onClick = vm::startSeparation) { Text("Tentar de novo") }
        }
    }
}


@Composable
private fun BalanceSlider(value: Float, onChange: (Float) -> Unit) {
    Column {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text("Voz x violão", color = MilionColors.text, modifier = Modifier.weight(1f))
            Text(if (value == 0f) "equilibrado" else (if (value > 0) "+" else "") + value.roundToInt() + " dB",
                 color = if (value != 0f) MilionColors.accent else MilionColors.dim, fontSize = 13.sp)
        }
        Slider(value = value, onValueChange = { onChange(it.roundToInt().toFloat()) }, valueRange = -6f..6f)
        Row {
            Text("violão na frente", color = MilionColors.dim, fontSize = 11.sp, modifier = Modifier.weight(1f))
            Text("voz na frente", color = MilionColors.dim, fontSize = 11.sp)
        }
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
