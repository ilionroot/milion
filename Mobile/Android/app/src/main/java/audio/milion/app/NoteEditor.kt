package audio.milion.app

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.gestures.detectVerticalDragGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material.icons.filled.KeyboardArrowUp
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.ZoomIn
import androidx.compose.material.icons.filled.ZoomOut
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import kotlin.math.abs
import kotlin.math.ceil
import kotlin.math.floor
import kotlin.math.roundToInt

private val traceColor = Color(0xFF59D17F)
private val blackKeys = setOf(1, 3, 6, 8, 10)

/**
 * Afinar à mão, como a aba Afinação do plugin: cada nota cantada vira um bloco; arraste para cima ou
 * para baixo para mudar a nota (de semitom em semitom). A linha verde é o que foi cantado; o bloco
 * laranja é para onde a nota vai. A prévia (o vídeo) toca com as mudanças na hora.
 */
@Composable
fun NoteEditorScreen(vm: MixViewModel, onClose: () -> Unit) {
    BackHandler(onBack = onClose)
    var selected by remember { mutableIntStateOf(-1) }
    var playMs by remember { mutableLongStateOf(0L) }
    var playing by remember { mutableStateOf(false) }
    var pxPerSecDp by remember { mutableFloatStateOf(140f) }
    LaunchedEffect(Unit) {
        while (true) {
            playMs = vm.player.currentPosition
            playing = vm.player.isPlaying
            delay(40)
        }
    }
    val notes = vm.notes
    val key = vm.keyInUse()
    val scale = vm.scaleInUse()

    Column(Modifier.fillMaxSize().background(MilionColors.bg).statusBarsPadding().navigationBarsPadding()) {
        Row(Modifier.fillMaxWidth().padding(horizontal = 4.dp, vertical = 2.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onClose) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Voltar", tint = MilionColors.text) }
            Text("AFINAR À MÃO", color = MilionColors.accent, fontWeight = FontWeight.Bold, letterSpacing = 2.sp, fontSize = 15.sp)
            Spacer(Modifier.weight(1f))
            IconButton(onClick = { pxPerSecDp = (pxPerSecDp / 1.5f).coerceAtLeast(40f) }) { Icon(Icons.Filled.ZoomOut, "Afastar", tint = MilionColors.text) }
            IconButton(onClick = { pxPerSecDp = (pxPerSecDp * 1.5f).coerceAtMost(600f) }) { Icon(Icons.Filled.ZoomIn, "Aproximar", tint = MilionColors.text) }
            TextButton(onClick = vm::undoNotes, enabled = vm.canUndo) { Text("Desfazer") }
        }
        // O que está selecionado (ou como usar).
        val info = notes.getOrNull(selected)?.let { n ->
            val sung = n.detected
            val cents = ((sung - Math.round(sung)) * 100).roundToInt()
            val sungTxt = noteName(Math.round(sung)) + (if (cents == 0) "" else (if (cents > 0) " +$cents" else " $cents") + "c")
            if (!n.enabled) "Nota desligada (fica como foi cantada: $sungTxt)"
            else if (n.target == Math.round(sung)) "${noteName(n.target)} • cantada: $sungTxt"
            else "Indo para ${noteName(n.target)} • cantada: $sungTxt"
        } ?: "Toque numa nota para ouvir e escolher; arraste para cima ou para baixo para trocar a nota."
        Text(info, color = if (selected >= 0) MilionColors.accent else MilionColors.dim, fontSize = 13.sp,
             modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp))
        val keyTxt = if (key >= 0) "Tom: ${NOTE_NAMES[key]} ${SCALE_NAMES.getOrElse(scale) { "" }.lowercase()}" else "Tom: não identificado"
        Text(keyTxt, color = MilionColors.dim, fontSize = 11.sp, modifier = Modifier.padding(horizontal = 16.dp))

        if (notes.isEmpty()) {
            Box(Modifier.weight(1f).fillMaxWidth(), contentAlignment = Alignment.Center) {
                Text(if (vm.notesLoading) "Lendo as notas da voz..." else "Nenhuma nota cantada encontrada.", color = MilionColors.dim)
            }
        } else {
            Roll(vm, Modifier.weight(1f).fillMaxWidth(), selected, { selected = it }, playMs, playing, pxPerSecDp, key, scale)
        }

        Row(Modifier.fillMaxWidth().padding(horizontal = 8.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            IconButton(onClick = { if (vm.player.isPlaying) vm.player.pause() else vm.player.play() }) {
                Icon(if (playing) Icons.Filled.Pause else Icons.Filled.PlayArrow, if (playing) "Pausar" else "Tocar", tint = MilionColors.text)
            }
            val sel = notes.getOrNull(selected)
            if (sel != null) {
                IconButton(onClick = { vm.setNoteTarget(selected, sel.target + 1, true) }) { Icon(Icons.Filled.KeyboardArrowUp, "Meio tom acima", tint = MilionColors.text) }
                IconButton(onClick = { vm.setNoteTarget(selected, sel.target - 1, true) }) { Icon(Icons.Filled.KeyboardArrowDown, "Meio tom abaixo", tint = MilionColors.text) }
                OutlinedButton(onClick = { vm.toggleNote(selected) }) { Text(if (sel.enabled) "Desligar nota" else "Ligar nota") }
            } else {
                OutlinedButton(onClick = vm::snapNotesToScale, enabled = key >= 0) { Text("Encaixar no tom") }
                OutlinedButton(onClick = vm::resetNotes) { Text("Voltar ao automático") }
            }
        }
    }
}

@Composable
private fun Roll(
    vm: MixViewModel, modifier: Modifier, selected: Int, onSelect: (Int) -> Unit,
    playMs: Long, playing: Boolean, pxPerSecDp: Float, key: Int, scale: Int
) {
    val notes = vm.notes
    val trace = vm.trace
    val density = LocalDensity.current
    val measurer = rememberTextMeasurer()
    // Faixa de notas: tudo o que foi cantado e os alvos, com folga.
    var lo = Int.MAX_VALUE; var hi = Int.MIN_VALUE
    for (n in notes) {
        lo = minOf(lo, floor(n.detected).toInt(), n.target); hi = maxOf(hi, ceil(n.detected).toInt(), n.target)
    }
    lo -= 3; hi += 3
    if (hi - lo < 14) { val extra = 14 - (hi - lo); lo -= extra / 2; hi += extra - extra / 2 }
    val duration = maxOf(notes.maxOf { it.end }, if (trace.size >= 2) trace[trace.size - 2] else 0f) + 1f
    val pps = with(density) { pxPerSecDp.dp.toPx() }
    val widthDp = (duration * pxPerSecDp).dp
    val scroll = rememberScrollState()
    val keyColW = 56.dp
    val mask = if (key >= 0) SCALE_MASKS.getOrElse(scale) { SCALE_MASKS[0] } else 0

    BoxWithConstraints(modifier) {
        val heightPx = constraints.maxHeight.toFloat()
        val viewportPx = constraints.maxWidth.toFloat() - with(density) { keyColW.toPx() }
        val rows = hi - lo + 1
        val rowH = heightPx / rows
        fun yOf(midi: Float) = (hi + 0.5f - midi) * rowH

        // Acompanha o vídeo enquanto toca.
        LaunchedEffect(playMs, playing) {
            if (!playing) return@LaunchedEffect
            val x = playMs / 1000f * pps
            if (x < scroll.value || x > scroll.value + viewportPx * 0.85f)
                scroll.scrollTo((x - viewportPx * 0.15f).toInt().coerceAtLeast(0))
        }

        Row(Modifier.fillMaxSize()) {
            // Teclado com o nome de cada nota.
            Canvas(Modifier.width(keyColW).fillMaxHeight().background(MilionColors.panel)) {
                for (m in lo..hi) {
                    val top = (hi - m) * rowH
                    val black = (m % 12) in blackKeys
                    drawRect(if (black) Color(0xFF1E1C1B) else Color(0xFF2B2826), Offset(0f, top), Size(size.width, rowH - 1f))
                    if (rowH >= 14f) {
                        val inScale = mask != 0 && (mask shr (((m - key) % 12 + 12) % 12)) and 1 == 1
                        val label = measurer.measure(noteName(m), TextStyle(color = if (inScale) MilionColors.text else MilionColors.dim,
                            fontSize = (minOf(rowH * 0.45f, 36f) / density.density).sp))
                        drawText(label, topLeft = Offset(6f, top + (rowH - label.size.height) / 2))
                    }
                }
            }
            val currentNotes by rememberUpdatedState(notes.toList())
            val current = rememberUpdatedState(Triple(lo, hi, rowH))
            Box(Modifier.weight(1f).fillMaxHeight().horizontalScroll(scroll)) {
                Canvas(
                    Modifier.width(widthDp).fillMaxHeight()
                        .pointerInput(pps) {
                            detectTapGestures { pos ->
                                val (_, h, rh) = current.value
                                val t = pos.x / pps
                                val hit = hitNote(currentNotes, t, pos.y, h, rh)
                                onSelect(hit)
                                val at = if (hit >= 0) currentNotes[hit].start - 0.4f else t
                                vm.player.seekTo((at * 1000).toLong().coerceAtLeast(0))
                            }
                        }
                        .pointerInput(pps) {
                            var index = -1; var startTarget = 0; var acc = 0f; var first = true
                            detectVerticalDragGestures(
                                onDragStart = { pos ->
                                    val (_, h, rh) = current.value
                                    index = hitNote(currentNotes, pos.x / pps, pos.y, h, rh)
                                    if (index >= 0) { onSelect(index); startTarget = currentNotes[index].target }
                                    acc = 0f; first = true
                                },
                                onVerticalDrag = { change, dy ->
                                    if (index >= 0) {
                                        change.consume()
                                        acc += dy
                                        val target = startTarget - (acc / current.value.third).roundToInt()
                                        if (target != currentNotes.getOrNull(index)?.target) {
                                            vm.setNoteTarget(index, target, first)
                                            first = false
                                        }
                                    }
                                },
                                onDragEnd = { index = -1 },
                                onDragCancel = { index = -1 }
                            )
                        }
                ) {
                    // Linhas das notas (as do tom mais claras).
                    for (m in lo..hi) {
                        val top = (hi - m) * rowH
                        val inScale = mask != 0 && (mask shr (((m - key) % 12 + 12) % 12)) and 1 == 1
                        val black = (m % 12) in blackKeys
                        val c = when {
                            inScale -> Color(0xFF221F1D)
                            black -> Color(0xFF121110)
                            else -> Color(0xFF181615)
                        }
                        drawRect(c, Offset(0f, top), Size(size.width, rowH))
                        drawLine(Color(0xFF2A2725), Offset(0f, top), Offset(size.width, top), 1f)
                    }
                    // Segundos.
                    var s = 0
                    while (s * pps < size.width) {
                        drawLine(Color(0xFF34302D), Offset(s * pps, 0f), Offset(s * pps, size.height), if (s % 5 == 0) 2f else 1f)
                        s++
                    }
                    // Notas: contorno onde foi cantada, bloco cheio para onde vai.
                    notes.forEachIndexed { i, n ->
                        val x0 = n.start * pps; val w = (n.end - n.start) * pps
                        val sel = i == selected
                        drawRoundRect(Color(0x66FFFFFF), Offset(x0, yOf(n.detected) - rowH / 2), Size(w, rowH),
                            CornerRadius(6f, 6f), style = Stroke(1.5f))
                        val fill = when {
                            !n.enabled -> Color(0xFF55504C)
                            sel -> Color(0xFFFF8A55)
                            else -> MilionColors.accent.copy(alpha = 0.85f)
                        }
                        val top = yOf(n.target.toFloat()) - rowH / 2 + 2f
                        drawRoundRect(fill, Offset(x0, top), Size(w, rowH - 4f), CornerRadius(8f, 8f))
                        if (sel) drawRoundRect(Color.White, Offset(x0, top), Size(w, rowH - 4f), CornerRadius(8f, 8f), style = Stroke(2.5f))
                        if (w > 40f && rowH >= 16f) {
                            val label = measurer.measure(noteName(n.target), TextStyle(color = Color.Black,
                                fontSize = (minOf(rowH * 0.42f, 34f) / density.density).sp, fontWeight = FontWeight.SemiBold))
                            if (label.size.width < w - 8f)
                                drawText(label, topLeft = Offset(x0 + 6f, top + (rowH - 4f - label.size.height) / 2))
                        }
                    }
                    // Curva cantada.
                    val path = Path()
                    var open = false; var lastT = -1f
                    var i = 0
                    while (i + 1 < trace.size) {
                        val t = trace[i]; val m = trace[i + 1]
                        if (m < 0 || t - lastT > 0.05f) open = false
                        if (m >= 0) {
                            val p = Offset(t * pps, yOf(m))
                            if (open) path.lineTo(p.x, p.y) else path.moveTo(p.x, p.y)
                            open = true
                        }
                        lastT = t
                        i += 2
                    }
                    drawPath(path, traceColor, style = Stroke(2.5f))
                    // Onde o vídeo está.
                    val px = playMs / 1000f * pps
                    drawLine(Color.White, Offset(px, 0f), Offset(px, size.height), 2f)
                }
            }
        }
    }
}

/** Índice da nota no ponto tocado (tempo t, altura y), ou -1. Aceita perto do alvo ou de onde foi cantada. */
private fun hitNote(notes: List<EditNote>, t: Float, y: Float, hi: Int, rowH: Float): Int {
    val midi = hi + 0.5f - y / rowH
    var best = -1; var bestD = Float.MAX_VALUE
    notes.forEachIndexed { i, n ->
        if (t < n.start - 0.05f || t > n.end + 0.05f) return@forEachIndexed
        val d = minOf(abs(midi - n.target), abs(midi - n.detected))
        if (d < 1.6f && d < bestD) { bestD = d; best = i }
    }
    return best
}
