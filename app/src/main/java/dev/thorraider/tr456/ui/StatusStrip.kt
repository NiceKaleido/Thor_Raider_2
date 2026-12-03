package dev.thorraider.tr456.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp

// Weapon names by the games' gun_type values (TR4 and TR5 lara.gun_type).
private val weaponNames = mapOf(
    4 to listOf("", "Pistols", "Revolver", "Uzis", "Shotgun", "Grenade gun", "Crossbow", "Flare", "Torch"),
    5 to listOf("", "Pistols", "Revolver", "Uzis", "Shotgun", "HK gun", "Grappling gun", "Flare", "Torch"),
)

private val stripHealth = listOf(Color(0xFFFF5A3C), Color(0xFFB41E14), Color(0xFF5C0A06))
private val stripAir = listOf(Color(0xFF8ED2FF), Color(0xFF2C78D2), Color(0xFF0E3470))

/**
 * IV-VI status strip: health, air while it is not full, and the weapon in
 * Lara's hands. TR4 and TR5 for now; TR6 runs on a different engine whose
 * Lara data is not mapped yet, so the strip stays hidden there.
 */
@Composable
fun StatusStrip(modifier: Modifier = Modifier) {
    LaunchedEffect(Unit) { StatusState.poll() }
    val s = StatusState.status ?: return
    if (!s.inLevel || s.game !in 4..5) return
    val weapon = weaponNames[s.game]?.getOrNull(s.gunType).orEmpty()
    Row(modifier.fillMaxWidth().padding(horizontal = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(
            weapon.ifEmpty { "Unarmed" },
            style = Classic.body,
            modifier = Modifier.width(120.dp).alpha(if (weapon.isEmpty()) 0.5f else 1f),
        )
        Column(Modifier.weight(1f).padding(start = 8.dp, end = 4.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            GameBar(s.health, 1000, stripHealth, Modifier.fillMaxWidth())
            if (s.air in 0 until s.airMax) GameBar(s.air, s.airMax, stripAir, Modifier.fillMaxWidth())
        }
    }
}
