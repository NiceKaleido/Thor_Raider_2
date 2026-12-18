package dev.thorraider.tr456.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import dev.thorraider.tr456.AppState
import dev.thorraider.tr456.NativeBridge
import dev.thorraider.tr456.Screenshots
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** One photo-mode option as the game keeps it (see thor::PhotoOption). */
class PhotoOption(val index: Int, val textId: Int, val type: Int, val value: Int, val step: Int, val min: Int, val max: Int) {
    val slider get() = type == 0 || type == 1
    val checkbox get() = type == 6
}

// The photo menu's options by id (TR4 and TR5 share the menu, VI has its own with some of the same ids). Ids not
// listed (the camera sequence page and the buttons) are left to the game's own menu.
private val PHOTO_LABELS = mapOf(
    0 to "Roll", 1 to "Field of view",
    2 to "Vignette", 3 to "Vignette intensity", 219 to "Brightness", 6 to "Colour filter", 7 to "Filter intensity",
    8 to "Blur", 9 to "Noise", 10 to "Target lines", 11 to "Target colour",
    17 to "Animate",
    12 to "Light", 163 to "On", 14 to "Colour", 15 to "Intensity", 16 to "Falloff",
    24 to "Pose", 25 to "Face", 26 to "Outfit", 27 to "Weapon", 123 to "Sunglasses", 124 to "Classic braid",
    251 to "Golden pistols",
)
private val GROUPS = listOf(
    "Camera" to listOf(0, 1),
    "Effects" to listOf(2, 3, 219, 6, 7, 17),
    "Lights" to listOf(12, 163, 14, 15, 16),
    "Lara" to listOf(24, 25, 26, 27, 123, 124, 251),
)
private val GROUPS_VI = listOf(
    "Camera" to listOf(0, 1),
    "Effects" to listOf(6, 7, 8, 9, 10, 11),
    "Lara" to listOf(24, 25, 26, 27, 12),
)
// The camera sequence page (records 16-23) repeats roll and field of view.
private const val SEQUENCE_PAGE = 2

/**
 * Photo tab: enters and leaves the game's own photo mode, mirrors its settings on the lower screen and takes
 * screenshots of the upper screen. The camera itself is moved with the sticks, as in the game.
 */
@Composable
fun PhotoPanel() {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var active by remember { mutableStateOf(false) }
    var options by remember { mutableStateOf<List<PhotoOption>>(emptyList()) }
    var message by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf(false) }
    var unlocks by remember { mutableStateOf(0) }
    LaunchedEffect(Unit) {
        while (true) {
            if (AppState.inGame) {
                active = runCatching { NativeBridge.photoActive() }.getOrDefault(false)
                val v = if (active) runCatching { NativeBridge.photoOptions() }.getOrNull() ?: IntArray(0) else IntArray(0)
                if (active) unlocks = runCatching { NativeBridge.photoOutfitUnlocks() }.getOrDefault(0)
                options = (0 until v.size / 7).map { i -> PhotoOption(v[i * 7], v[i * 7 + 1], v[i * 7 + 2], v[i * 7 + 3], v[i * 7 + 4], v[i * 7 + 5], v[i * 7 + 6]) }
            } else {
                active = false
                options = emptyList()
            }
            delay(150)
        }
    }

    Column(verticalArrangement = Arrangement.spacedBy(10.dp), modifier = Modifier.padding(4.dp)) {
        if (!AppState.inGame) {
            GameText("Not in a level", height = 16.dp, fallback = Classic.body)
            return@Column
        }
        FlowRow(horizontalArrangement = Arrangement.spacedBy(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            GameButton(if (active) "Exit photo mode" else "Photo mode", textHeight = 15.dp) {
                Feedback.tick()
                NativeBridge.photoMode(!active)
            }
            GameButton("Screenshot", textHeight = 15.dp, enabled = !busy) {
                Feedback.tick()
                busy = true
                message = ""
                scope.launch {
                    NativeBridge.requestScreenshot()
                    var shot: IntArray? = null
                    repeat(40) {
                        if (shot == null) {
                            delay(50)
                            shot = runCatching { NativeBridge.takeScreenshot() }.getOrNull()
                        }
                    }
                    val s = shot
                    message = if (s == null || s.size < 2) "The screenshot could not be taken." else {
                        val name = withContext(Dispatchers.IO) {
                            Screenshots.save(context, s.copyOfRange(2, s.size), s[0], s[1], ThemeState.runningGame)
                        }
                        if (name != null) "Saved $name in ${Screenshots.FOLDER}" else "The screenshot could not be saved."
                    }
                    busy = false
                }
            }
        }
        if (message.isNotEmpty()) InfoText(message)
        if (!active) {
            InfoText("Photo mode freezes the game and frees the camera: move it with the sticks, set it up here, then take the screenshot. Lara has to be standing in normal play (no cutscene, fixed camera or menu).")
            return@Column
        }
        for ((title, ids) in if (ThemeState.runningGame == 3) GROUPS_VI else GROUPS) {
            val list = ids.mapNotNull { id ->
                options.firstOrNull { it.textId == id && it.index / 8 != SEQUENCE_PAGE && (it.slider || it.checkbox || it.type == 2 || it.type == 3) }
            }.filter { it.textId != 251 || goldenPistolsUnlocked(unlocks) }
            if (list.isEmpty()) continue
            SectionTitle(title)
            for (o in list) PhotoOptionRow(o)
        }
    }
}

// Golden pistols can only be chosen once unlocked (bit 29 of the game's unlock flags).
private fun goldenPistolsUnlocked(flags: Int) = flags and (1 shl 29) != 0

private fun valueText(o: PhotoOption, v: Int): String = when {
    o.textId == 219 && v == 0 -> "Default"
    o.textId == 0 || o.textId == 1 -> "$v°"
    o.textId == 12 && ThemeState.runningGame != 3 -> "${v + 1}"
    else -> v.toString()
}

@Composable
private fun PhotoOptionRow(o: PhotoOption) {
    val label = PHOTO_LABELS[o.textId] ?: "Option ${o.index + 1}"
    if (o.checkbox) {
        SwitchRow(label, o.value != 0) { on ->
            Feedback.tick()
            NativeBridge.photoSet(o.index, if (on) 1 else 0)
        }
    } else if (o.slider && o.textId != 12) {
        // Local value while dragging; the game's value is shown again once it has caught up.
        var dragging by remember(o.index) { mutableStateOf<Float?>(null) }
        Column {
            Row(verticalAlignment = Alignment.CenterVertically) {
                GameText(label, height = 13.dp, fallback = Classic.body, modifier = Modifier.weight(1f))
                GameText(valueText(o, dragging?.toInt() ?: o.value), height = 13.dp, fallback = Classic.body)
            }
            Slider(
                value = dragging ?: o.value.toFloat(),
                onValueChange = { v ->
                    val step = o.step.coerceAtLeast(1)
                    val snapped = (Math.round((v - o.min) / step.toFloat()) * step + o.min).toFloat()
                    dragging = snapped
                    NativeBridge.photoSet(o.index, snapped.toInt())
                },
                onValueChangeFinished = { dragging = null },
                valueRange = o.min.toFloat()..o.max.toFloat(),
                colors = SliderDefaults.colors(thumbColor = Classic.torch, activeTrackColor = Classic.bronze, inactiveTrackColor = Classic.stoneDark),
            )
        }
    } else {
        val count = o.max - o.min + 1
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            GameText(label, height = 13.dp, fallback = Classic.body, modifier = Modifier.weight(1f))
            GameButton("<", textHeight = 14.dp, enabled = o.value > o.min) {
                Feedback.tick()
                NativeBridge.photoSet(o.index, o.value - 1)
            }
            // VI's light is a level (-5 to 10), not a choice from a list.
            val shown = if (ThemeState.runningGame == 3 && o.textId == 12) o.value.toString() else "${o.value - o.min + 1} / $count"
            GameText(shown, height = 13.dp, fallback = Classic.body, modifier = Modifier.width(64.dp))
            GameButton(">", textHeight = 14.dp, enabled = o.value < o.max) {
                Feedback.tick()
                NativeBridge.photoSet(o.index, o.value + 1)
            }
        }
    }
}
