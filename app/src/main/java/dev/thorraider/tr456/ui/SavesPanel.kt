package dev.thorraider.tr456.ui

import android.content.Context
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.thorraider.tr456.AppState
import dev.thorraider.tr456.NativeBridge
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext

private const val SLOT_COUNT = 32

data class SaveSlot(val slot: Int, val used: Boolean, val number: Int, val level: Int, val timer: Int, val levelName: String) {
    val time: String
        get() {
            val s = timer / 30
            return "%d:%02d:%02d".format(s / 3600, s / 60 % 60, s % 60)
        }

    val title: String get() = levelName.ifEmpty { "Level $level" }

    companion object {
        fun parse(row: String): SaveSlot? {
            val p = row.split('|', limit = 6)
            if (p.size < 6) return null
            return SaveSlot(p[0].toInt(), p[1] == "1", p[2].toInt(), p[3].toInt(), p[4].toInt(), p[5])
        }
    }
}

private enum class Pending { NONE, LOAD, OVERWRITE }

private fun prefs(context: Context) = context.getSharedPreferences("saves", Context.MODE_PRIVATE)

@Composable
fun SavesPanel() {
    val context = LocalContext.current
    val game = ThemeState.activeGame
    val status = StatusState.status
    val inLevel = AppState.inGame && status?.inLevel == true && status.health > 0
    // IV-V: in a level through the game's quick load; on the title screen and after Lara died through the game's
    // own load list. VI: in a level only; its slot 0 is the game's own quick slot, the numbered slots start at 1.
    val vi = ThemeState.runningGame == 3
    val canLoad = AppState.inGame && (status?.game in 4..5 || (vi && status?.game == 6 && status.inLevel))
    var storedQuick by remember(game) { mutableIntStateOf(prefs(context).getInt("quickSlot$game", SLOT_COUNT - 1)) }
    val quickSlot = if (vi) 0 else storedQuick
    fun slotLabel(slot: Int) = if (vi) (if (slot == 0) "quick slot" else "slot $slot") else "slot ${slot + 1}"
    var slots by remember { mutableStateOf<List<SaveSlot>>(emptyList()) }
    var selected by remember { mutableStateOf<Int?>(null) }
    var pending by remember { mutableStateOf(Pending.NONE) }
    var message by remember { mutableStateOf("") }
    var refresh by remember { mutableIntStateOf(0) }

    LaunchedEffect(game, refresh) {
        while (true) {
            if (AppState.inGame) {
                slots = withContext(Dispatchers.IO) { runCatching { NativeBridge.saveSlots(game).mapNotNull(SaveSlot::parse) }.getOrDefault(emptyList()) }
            }
            delay(2500)
        }
    }
    LaunchedEffect(message) {
        if (message.isNotEmpty()) {
            delay(2500)
            message = ""
        }
    }

    fun save(slot: Int) {
        Feedback.choose()
        NativeBridge.quickSave(slot)
        message = "Saved to ${slotLabel(slot)}"
        pending = Pending.NONE
        refresh++
    }

    fun load(slot: Int) {
        Feedback.choose()
        NativeBridge.quickLoad(slot)
        message = "Loading ${slotLabel(slot)}"
        pending = Pending.NONE
    }

    val quick = slots.firstOrNull { it.slot == quickSlot }
    val shape = RoundedCornerShape(8.dp)

    Column(verticalArrangement = Arrangement.spacedBy(12.dp), modifier = Modifier.padding(4.dp)) {
        Column(
            Modifier.fillMaxWidth().background(Color.Black.copy(alpha = 0.35f), shape).border(1.dp, Classic.bronze, shape).padding(12.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                    GameText(if (vi) "Quick slot" else "Quick slot ${quickSlot + 1}", height = 17.dp, fallback = Classic.heading)
                    GameParagraph(if (quick?.used == true) "${quick.title}   ${quick.time}" else "Empty", height = 11.dp, fallback = Classic.small)
                }
                if (message.isNotEmpty()) GameText(message, height = 14.dp, fallback = Classic.body)
            }
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                GameButton("Quick save", Modifier.weight(1f), enabled = inLevel) { save(quickSlot) }
                GameButton("Quick load", Modifier.weight(1f), enabled = canLoad && quick?.used == true) { load(quickSlot) }
            }
        }

        SectionTitle("Save slots")
        Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
            // VI: the game's list starts at the file's second slot.
            slots.filter { !vi || it.slot > 0 }.forEach { s ->
                val isSel = selected == s.slot
                Column(
                    Modifier.fillMaxWidth()
                        .background(Color.Black.copy(alpha = if (isSel) 0.45f else 0.2f), RoundedCornerShape(6.dp))
                        .border(if (isSel) 2.dp else 0.dp, if (isSel) Classic.torch else Color.Transparent, RoundedCornerShape(6.dp))
                        .clickable {
                            Feedback.tick()
                            pending = Pending.NONE
                            selected = if (isSel) null else s.slot
                        }
                        .padding(horizontal = 10.dp, vertical = 7.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        GameParagraph("${if (vi) s.slot else s.slot + 1}", height = 13.dp, fallback = Classic.body.copy(color = Classic.muted), modifier = Modifier.width(34.dp))
                        if (s.used) {
                            GameText(s.title, height = 14.dp, fallback = Classic.body, modifier = Modifier.weight(1f))
                            GameParagraph(s.time, height = 11.dp, fallback = Classic.small)
                        } else {
                            GameParagraph("Empty", height = 11.dp, fallback = Classic.small, modifier = Modifier.weight(1f))
                        }
                        Box(Modifier.width(64.dp), contentAlignment = Alignment.CenterEnd) {
                            if (s.slot == quickSlot) GameParagraph("QUICK", height = 11.dp, fallback = Classic.small.copy(color = Classic.torch, fontSize = 11.sp))
                        }
                    }
                    if (isSel) {
                        when (pending) {
                            Pending.NONE -> FlowRow(horizontalArrangement = Arrangement.spacedBy(10.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                                if (s.used) GameButton("Load", enabled = canLoad, textHeight = 15.dp) { if (inLevel) pending = Pending.LOAD else load(s.slot) }
                                GameButton("Save here", enabled = inLevel, textHeight = 15.dp) { if (s.used) pending = Pending.OVERWRITE else save(s.slot) }
                                if (s.slot != quickSlot && !vi) {
                                    GameButton("Make quick slot", textHeight = 15.dp) {
                                        Feedback.tick()
                                        storedQuick = s.slot
                                        prefs(context).edit().putInt("quickSlot$game", s.slot).apply()
                                    }
                                }
                            }
                            else -> Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                                GameParagraph(
                                    if (pending == Pending.LOAD) "Load this save? Unsaved progress is lost." else "Overwrite this save?",
                                    height = 11.dp,
                                    fallback = Classic.small.copy(color = Classic.parchment),
                                    modifier = Modifier.weight(1f),
                                )
                                GameButton(if (pending == Pending.LOAD) "Load" else "Overwrite", textHeight = 15.dp) {
                                    if (pending == Pending.LOAD) load(s.slot) else save(s.slot)
                                }
                                GameButton("Cancel", textHeight = 15.dp) {
                                    Feedback.tick()
                                    pending = Pending.NONE
                                }
                            }
                        }
                    }
                }
            }
        }

    }
}
