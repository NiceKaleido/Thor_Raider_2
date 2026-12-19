package dev.thorraider.tr456.ui

import androidx.compose.animation.animateContentSize
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.thorraider.tr456.AppState
import dev.thorraider.tr456.NativeBridge
import kotlinx.coroutines.delay

enum class InvCategory(val label: String) { WEAPONS("Weapons"), KEYS("Key items"), OTHER("Other") }

data class InvItem(
    val ring: Int,
    val objectId: Int,
    val qty: Int,
    val name: String,
    val model: String,
    val ringPitch: Int = 0,
    val itemPitch: Int = 0,
    val itemYaw: Int = 0,
    /** The game's own (localised) name, empty when the level gives the item none. */
    val gameTitle: String = "",
    /** IV/V: the ring's rotation for the item (radians around Y, X, Z), null when the game gives none. */
    val rotation: FloatArray? = null,
    /** IV/V weapons with several ammo types: each type's count (-1 unlimited) and game name, and the chosen one. */
    val ammo: List<Pair<Int, String>> = emptyList(),
    val ammoChosen: Int = -1,
    /** IV/V: the game's object number of the item (its classic model in the level file). */
    val objectNumber: Int = 0,
    /** VI: the game's description of the item. */
    val description: String = "",
) {
    val base: String get() = name.removeSuffix("_ITEM")
    /** Lara's gun type for this item (0: not a gun). Weapons are told apart by inventory id: TR5 shows its grappling
     *  gun with an ammo object. */
    // VI: a weapon's type is its object number (what the game reports as equipped).
    val gunTypeId: Int get() = if (ring != 0) 0 else if (name == "VI_WEAPON") objectId else gunIds[ThemeState.runningGame]?.get(objectId) ?: 0
    val gunName: String? get() = base.takeIf { gunTypeId > 0 }
    val isAmmo: Boolean get() = gunTypeId == 0 && base.contains("_AMMO")

    val category: InvCategory
        get() = when {
            ring == 1 -> InvCategory.KEYS
            // VI: ring 0 holds weapons, their add-ons and ammo, ring 2 what heals.
            ThemeState.runningGame == 3 -> if (ring == 0) InvCategory.WEAPONS else InvCategory.OTHER
            gunName != null || isAmmo -> InvCategory.WEAPONS
            else -> InvCategory.OTHER
        }

    fun gunType(game: Int): Int = gunTypeId

    val isMedi: Boolean get() = base == "SMALLMEDI" || base == "BIGMEDI" || name == "VI_HEALTH"
    val isStatsItem: Boolean get() = false

    /** IV/V: lit (flares) or looked through (binoculars) from the lower screen, as from the game's inventory. */
    val isTool: Boolean get() = ThemeState.runningGame in 1..2 && (base == "FLARE_INV" || base == "BINOCULARS")

    /** IV/V: handed to Lara as the game's inventory does; a keyhole or puzzle hole takes it while she stands at it. */
    val isKeyItem: Boolean
        get() = ThemeState.runningGame in 1..2 && ring == 1 && !name.contains("_COMBO") &&
            (Regex("^(KEY|PUZZLE|PICKUP|QUEST)_ITEM").containsMatchIn(name) || base == "CROWBAR" || base.startsWith("WATERSKIN"))

    val usable: Boolean get() = ((ring == 0 || name == "VI_HEALTH") && (gunName != null || isMedi || isTool)) || isKeyItem

    fun title(game: Int): String {
        if (gameTitle.isNotBlank()) return gameTitle.trim()
        Regex("^(KEY|PUZZLE|PICKUP|QUEST)_ITEM(\\d+)(_COMBO(\\d))?").find(name)?.let { m ->
            val kind = when (m.groupValues[1]) {
                "KEY" -> "Key"
                "PUZZLE" -> "Puzzle item"
                "PICKUP" -> "Pickup"
                else -> "Quest item"
            }
            val piece = m.groupValues[4].takeIf { it.isNotEmpty() }?.let { " (piece $it)" } ?: ""
            return "$kind ${m.groupValues[2]}$piece"
        }
        return when {
            base.startsWith("WATERSKIN1") -> "Small Waterskin"
            base.startsWith("WATERSKIN2") -> "Large Waterskin"
            base.startsWith("EXAMINE") -> "Item"
            else -> base.lowercase().split('_').joinToString(" ") { w -> w.replaceFirstChar { it.uppercase() } }
        }
    }

    companion object {
        // Inventory id -> Lara's gun type (1 pistols, 2 revolver, 3 uzis, 4 shotgun, 5 grenade gun / HK,
        // 6 crossbow / grappling gun), keyed by ThemeState.runningGame (1 = IV, 2 = V).
        private val gunIds = mapOf(
            1 to mapOf(1 to 1, 3 to 2, 4 to 2, 0 to 3, 2 to 4, 7 to 5, 5 to 6, 6 to 6),
            2 to mapOf(1 to 1, 3 to 2, 4 to 2, 0 to 3, 2 to 4, 7 to 5, 5 to 6, 6 to 6, 0x5b to 6),
        )

        fun parse(row: String): InvItem? {
            val p = row.split('|')
            if (p.size < 5) return null
            return InvItem(
                p[0].toIntOrNull() ?: return null, p[1].toIntOrNull() ?: return null, p[2].toIntOrNull() ?: 0, p[3], p[4],
                p.getOrNull(5)?.toIntOrNull() ?: 0, p.getOrNull(6)?.toIntOrNull() ?: 0, p.getOrNull(7)?.toIntOrNull() ?: 0,
                p.getOrNull(8) ?: "",
                if (p.size >= 12) FloatArray(6) {
                    if (it < 3) (p[9 + it].toIntOrNull() ?: 0) * (Math.PI / 32768.0).toFloat() else (p.getOrNull(11 + it)?.toIntOrNull() ?: 0) / 10000f
                } else null,
                p.getOrNull(12)?.split(';')?.drop(1)?.map { a -> (a.substringBefore('~').toIntOrNull() ?: 0) to a.substringAfter('~', "") } ?: emptyList(),
                p.getOrNull(12)?.substringBefore(';')?.toIntOrNull() ?: -1,
                p.getOrNull(13)?.toIntOrNull() ?: 0,
                if (p.size == 10) p[9] else "",
            )
        }
    }
}

object InventoryState {
    var items by mutableStateOf<List<InvItem>>(emptyList())
    var levelFile by mutableStateOf("")

    private var levelSince = 0L

    suspend fun poll() {
        while (true) {
            val inLevel = AppState.inGame && StatusState.status?.inLevel == true
            val now = System.currentTimeMillis()
            if (!inLevel) levelSince = 0L else if (levelSince == 0L) levelSince = now
            val settled = inLevel && now - levelSince > SETTLE_MS
            items = if (settled) runCatching { NativeBridge.inventory().mapNotNull(InvItem::parse) }.getOrDefault(emptyList()) else emptyList()
            if (settled) runCatching { NativeBridge.levelFile(ThemeState.runningGame + 3) }.getOrNull()?.let { if (it != levelFile) levelFile = it }
            delay(300)
        }
    }

    private const val SETTLE_MS = 1500L

    fun weapon(game: Int, gunType: Int): InvItem? = items.firstOrNull { it.gunType(game) == gunType && gunType > 0 }

    fun drawOrHolster(game: Int, status: LaraStatus) {
        val item = weapon(game, status.gunType) ?: return
        Feedback.choose()
        if (status.gunStatus == GUN_READY) NativeBridge.holster() else NativeBridge.useItem(item.objectId)
    }

    fun use(item: InvItem, game: Int, status: LaraStatus) {
        val type = item.gunType(game)
        if (type > 0 && type == status.gunType) {
            drawOrHolster(game, status)
            return
        }
        Feedback.choose()
        NativeBridge.useItem(item.objectId)
    }

    const val GUN_READY = 4
}

fun actionLabel(item: InvItem, game: Int, status: LaraStatus): String {
    val type = item.gunType(game)
    return when {
        type > 0 && type == status.gunType -> if (status.gunStatus == InventoryState.GUN_READY) "Holster" else "Draw"
        type > 0 -> "Equip"
        else -> "Use"
    }
}

@Composable
fun InventoryPanel() {
    var category by remember { mutableStateOf(InvCategory.WEAPONS) }
    var selected by remember { mutableStateOf<Int?>(null) }
    val items = InventoryState.items.filterNot { it.isStatsItem }
    val game = ThemeState.activeGame
    val status = StatusState.status

    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(22.dp, Alignment.CenterHorizontally)) {
            InvCategory.entries.forEach { c ->
                Column(
                    Modifier.clickable {
                        if (category != c) Feedback.tick()
                        category = c
                        selected = null
                    }.alpha(if (c == category) 1f else 0.5f),
                    horizontalAlignment = Alignment.CenterHorizontally,
                ) {
                    GameText(c.label, height = 15.dp, fallback = Classic.heading.copy(fontSize = 15.sp))
                    Box(Modifier.padding(top = 3.dp).width(26.dp).height(2.dp).background(if (c == category) Classic.torch else Color.Transparent))
                }
            }
        }

        if (!AppState.inGame || status == null || !status.inLevel) {
            GameText("Not in a level", height = 16.dp, fallback = Classic.body, modifier = Modifier.padding(8.dp))
            return@Column
        }
        if (ThemeState.runningGame !in 1..3) {
            InfoText("The inventory for this game is not supported on the lower screen yet.")
            return@Column
        }

        val shown = items.filter { it.category == category }
        if (shown.isEmpty()) GameText("Nothing here", height = 15.dp, fallback = Classic.body, modifier = Modifier.padding(8.dp))
        FlowRow(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            shown.forEach { item ->
                ItemCard(item, game, status, item.objectId == selected) {
                    Feedback.tick()
                    selected = if (selected == item.objectId) null else item.objectId
                }
            }
        }
    }
}

fun countText(item: InvItem, game: Int, status: LaraStatus): String? {
    val type = item.gunType(game)
    if (type > 0) {
        val a = status.ammo.getOrNull(type) ?: return null
        return if (a < 0) "\u221e" else a.toString()
    }
    return if (item.qty > 1) item.qty.toString() else null
}

@Composable
private fun ItemCard(item: InvItem, game: Int, status: LaraStatus, expanded: Boolean, onClick: () -> Unit) {
    val equipped = item.gunType(game).let { it > 0 && it == status.gunType }
    val shape = RoundedCornerShape(6.dp)
    val frame = Modifier
        .background(Color.Black.copy(alpha = if (expanded) 0.45f else 0.25f), shape)
        .border(if (expanded || equipped) 2.dp else 1.dp, if (expanded) Classic.torch else if (equipped) Classic.bronzeLight else Classic.bronze.copy(alpha = 0.5f), shape)
        .animateContentSize()
    if (!expanded) {
        if (ThemeState.runningGame == 3 && item.model.isEmpty()) {
            // VI items without a model in the inventory's map file: a name tile with the count.
            Box(frame.width(132.dp).height(64.dp).clickable(onClick = onClick).padding(8.dp)) {
                GameParagraph(item.title(game), height = 11.dp, fallback = Classic.small.copy(color = Classic.parchment, fontSize = 12.sp), modifier = Modifier.align(Alignment.TopStart), maxLines = 2)
                countText(item, game, status)?.let {
                    GameParagraph(it, height = 13.dp, fallback = Classic.body.copy(fontSize = 14.sp, color = Classic.parchment), modifier = Modifier.align(Alignment.BottomEnd))
                }
            }
            return
        }
        Column(frame.width(90.dp).clickable(onClick = onClick).padding(6.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            Box(Modifier.size(66.dp), contentAlignment = Alignment.Center) {
                val view = modelView(item)
                modelKey(game, item.objectId, item.model, aligned = item.gunName == null, objectNumber = item.objectNumber)?.let { RotatingModel(it, 66.dp, spin = false, yaw0 = view.yaw, pitch = view.pitch, objectPitch = view.objectPitch, rot = view.rot) }
                countText(item, game, status)?.let {
                    GameParagraph(it, height = 13.dp, fallback = Classic.body.copy(fontSize = 14.sp, color = Classic.parchment), modifier = Modifier.align(Alignment.BottomEnd))
                }
            }
            GameParagraph(item.title(game), height = 10.dp, fallback = Classic.small.copy(color = Classic.parchment, fontSize = 12.sp), maxLines = 2)
        }
        return
    }
    Row(
        frame.widthIn(min = 90.dp, max = 340.dp).clickable(onClick = onClick).padding(8.dp),
        verticalAlignment = Alignment.Top,
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        val view = modelView(item)
        modelKey(game, item.objectId, item.model, aligned = item.gunName == null, objectNumber = item.objectNumber)?.let { RotatingModel(it, 80.dp, yaw0 = view.yaw, pitch = view.pitch, objectPitch = view.objectPitch, rot = view.rot) }
        Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
            GameParagraph(item.title(game), height = 19.dp, fallback = Classic.heading)
            countText(item, game, status)?.let { GameParagraph(if (item.gunType(game) > 0) "Ammo $it" else "Quantity $it", height = 11.dp, fallback = Classic.small) }
            when {
                item.usable -> GameButton(actionLabel(item, game, status), enabled = status.health > 0) { InventoryState.use(item, game, status) }
                else -> {}
            }
            if (item.ammo.count { it.first != 0 } > 1) {
                GameParagraph("Ammo", height = 11.dp, fallback = Classic.small)
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    item.ammo.forEachIndexed { k, (count, name) ->
                        if (count == 0) return@forEachIndexed
                        // "Shotgun Wideshot Ammo" -> "Wideshot": the words the weapon's name and "Ammo" already say go.
                        val known = (item.title(game).split(' ') + "Ammo").map { it.lowercase() }.toSet()
                        val short = name.split(' ').filter { it.lowercase() !in known }.joinToString(" ")
                        val label = short.ifBlank { name.ifBlank { "Type ${k + 1}" } }.let { if (count > 0) "$it ($count)" else it }
                        val chosen = k == item.ammoChosen
                        GameButton(
                            label,
                            if (chosen) Modifier.border(2.dp, Classic.torch, androidx.compose.foundation.shape.CutCornerShape(7.dp)) else Modifier,
                            textHeight = 12.dp,
                        ) {
                            Feedback.tick()
                            NativeBridge.chooseAmmo(item.objectId, k)
                        }
                    }
                }
            }
            if (item.description.isNotBlank()) {
                // VI: long descriptions (faxes, letters with codes) fold to three lines; "More" shows all.
                var full by remember(item.objectId) { mutableStateOf(false) }
                GameParagraph(item.description, height = 11.dp, fallback = Classic.small, maxLines = if (full) Int.MAX_VALUE else 3)
                if (item.description.length > 90) {
                    GameButton(if (full) "Less" else "More", textHeight = 12.dp) {
                        Feedback.tick()
                        full = !full
                    }
                }
            }
            when {
                item.category == InvCategory.KEYS && ThemeState.runningGame != 3 -> GameParagraph("Use it from the game's inventory at the lock or slot", height = 11.dp, fallback = Classic.small)
                else -> {}
            }
        }
    }
}
