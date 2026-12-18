package dev.thorraider.tr456.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import dev.thorraider.tr456.AppState
import dev.thorraider.tr456.NativeBridge
import kotlinx.coroutines.delay

private const val FRAMES_PER_SECOND = 30
// TR4 and TR5 print distance / 419 metres.
private const val UNITS_PER_METRE = 419

@Composable
fun StatsPanel() {
    var stats by remember { mutableStateOf<IntArray?>(null) }
    LaunchedEffect(Unit) {
        while (true) {
            stats = if (AppState.inGame) runCatching { NativeBridge.levelStats() }.getOrNull()?.takeIf { it[0] == 1 } else null
            delay(500)
        }
    }
    val s = stats
    Column(verticalArrangement = Arrangement.spacedBy(12.dp), modifier = Modifier.padding(6.dp)) {
        if (s == null) {
            GameText("Not in a level", height = 16.dp, fallback = Classic.body)
            return@Column
        }
        if (ThemeState.runningGame == 3) {
            // VI: the game's totals, as its statistics screen lists them (see readStatsVI for the fields).
            val seconds = s[1] / FRAMES_PER_SECOND
            StatRow("Time taken", "%02d:%02d:%02d".format(seconds / 3600, seconds / 60 % 60, seconds % 60))
            StatRow("Distance travelled", "${s[4] / UNITS_PER_METRE}m")
            StatRow("Ammo used / Hits", "${s[2]} / ${s[3]}")
            StatRow("Health restored", s[7].toString())
            StatRow("Pickups", "${s[9]} / ${s[10]}")
            if (s[13] >= 0) StatRow("Health items found", "${s[6]} / ${s[13]}")
            StatRow("Chocobars found", "${s[11]} / ${s[12]}")
            StatRow("Kills", s[5].toString())
            return@Column
        }
        // Same rows and order as the game's own statistics screen (Sunglasses > Statistics).
        val seconds = s[1] / FRAMES_PER_SECOND
        StatRow("Time taken", "%02d:%02d:%02d".format(seconds / 3600, seconds / 60 % 60, seconds % 60))
        StatRow("Distance travelled", "${s[4] / UNITS_PER_METRE}m")
        StatRow("Ammo used", s[2].toString())
        StatRow("Health packs used", (s[7] / 2).toString())
        if (s.size > 13) {
            if (s[9] >= 0) StatRow("Pickups", "${s[9]}/${s[10]}")
            StatRow("Kills", s[5].toString())
            StatRow("Secrets found", "${s[6]}/${s[13]}")
            if (s[11] >= 0) StatRow("Vessels broken", "${s[11]}/${s[12]}")
        }
    }
}

@Composable
private fun StatRow(label: String, value: String) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        GameText(label, height = 17.dp, fallback = Classic.body, modifier = Modifier.weight(1f))
        GameText(value, height = 17.dp, fallback = Classic.body)
    }
}
