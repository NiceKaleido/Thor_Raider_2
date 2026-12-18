package dev.thorraider.tr456.ui

import android.graphics.Bitmap
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.clickable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.border
import androidx.compose.foundation.background
import androidx.compose.material3.Text
import androidx.compose.ui.unit.sp
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import dev.thorraider.tr456.AppState
import dev.thorraider.tr456.NativeBridge
import kotlinx.coroutines.delay
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.roundToInt

data class LaraStatus(
    val game: Int,
    val inLevel: Boolean,
    val health: Int,
    val air: Int,
    val airMax: Int,
    val sprint: Int,
    val gunType: Int,
    val ammo: List<Int>,
    val gunStatus: Int,
    val modern: Int,
) {
    companion object {
        fun from(v: IntArray) = LaraStatus(v[0], v[1] != 0, v[2], v[3], v[4], v[5], v[6], (0..8).map { if (it == 0) -1 else v[6 + it] }, v.getOrElse(15) { 0 }, v.getOrElse(16) { -1 })
    }
}

object StatusState {
    var status by mutableStateOf<LaraStatus?>(null)
    private var lastWeapon = 1

    val shownWeapon: Int
        get() {
            val s = status ?: return lastWeapon
            if (s.gunType in 1..8 || (s.game == 6 && s.gunType > 0)) lastWeapon = s.gunType
            return lastWeapon
        }

    suspend fun poll() {
        while (true) {
            androidx.compose.runtime.withFrameNanos { }
            val next = if (AppState.inGame) runCatching { LaraStatus.from(NativeBridge.laraStatus()) }.getOrNull() else null
            if (next != status) status = next
            next?.modern?.let { if (it >= 0 && ThemeState.classic != (it == 0)) ThemeState.classic = it == 0 }
        }
    }
}

private val weaponModels = mapOf(
    1 to listOf("", "GUN", "MAGNUM", "UZI", "SHOTGUN"),
    2 to listOf("", "GUN", "MAGNUM", "UZI", "SHOTGUN", "M16", "ROCKET", "HARPOON"),
    3 to listOf("", "GUN", "MAGNUM", "UZI", "SHOTGUN", "M16", "ROCKET", "GRENADE", "HARPOON"),
)

fun weaponModelPath(game: Int, type: Int): String? {
    val name = weaponModels[game]?.getOrNull(type)?.takeIf { it.isNotEmpty() } ?: return null
    return "$game/ITEM/${name}_OPTION.TRM"
}

/** [rot]: IV/V item rotation (radians around Y, X, Z) as the game's ring applies it. */
class ModelView(val yaw: Float, val pitch: Float, val objectPitch: Float, val rot: FloatArray? = null)

private const val TR_ANGLE = (Math.PI / 32768.0).toFloat()

private const val PI = 3.1416f
private const val HALF_PI = 1.5708f

private val modernWeaponViews = mapOf(
    "GUN" to ModelView(3 * HALF_PI, 0.3f, PI),
    "1:GUN" to ModelView(PI, 0.3f, PI),
    "SHOTGUN" to ModelView(0f, 0.3f, PI),
    "MAGNUM" to ModelView(3 * HALF_PI, 0.3f, PI),
    "1:MAGNUM" to ModelView(PI, 0.3f, PI),
    "3:MAGNUM" to ModelView(3 * HALF_PI, 0.3f, -HALF_PI),
    "UZI" to ModelView(3 * HALF_PI, 0.3f, HALF_PI),
    "HARPOON" to ModelView(3 * HALF_PI, 0.3f, PI),
    "M16" to ModelView(3 * HALF_PI, 0.3f, PI),
    "3:M16" to ModelView(PI, 0.3f, HALF_PI),
    "ROCKET" to ModelView(0f, 0.3f, PI),
    "GRENADE" to ModelView(0f, 0.3f, PI),
)

fun medikitView(big: Boolean): ModelView = when {
    ThemeState.classic && big -> ModelView(PI, 0.2f, 0f)
    ThemeState.classic -> ModelView(PI, 0.3f, 1.2f)
    big -> ModelView(PI, 0.38f, 0f)
    else -> ModelView(0f, 0.9f, 0f)
}

fun modelView(item: InvItem?, modernYaw: Float = 0.6f, modernPitch: Float = 0.38f, modernFixed: Boolean = false): ModelView {
    // IV/V: the ring's own rotation for the item, seen slightly from above like the ring camera. The ring shows the
    // items at rest from the side facing yaw pi (medipack crosses, binocular lenses); an eighth turn of the ring's spin
    // past that shows every item from three quarters.
    item?.rotation?.let { return ModelView(PI + 0.785f, 0.3f, 0f, it) }
    // VI: the model comes turned as the game's inventory shows it, facing the viewer; seen a little from above.
    if (item != null && item.model.contains(".GMX#")) return ModelView(0.35f, 0.25f, 0f)
    val classic = ThemeState.classic
    if (item != null && !classic && !modernFixed) {
        val game = ThemeState.runningGame.takeIf { it in 1..3 } ?: ThemeState.activeGame
        (modernWeaponViews["$game:${item.base}"] ?: modernWeaponViews[item.base])?.let { return it }
    }
    // IV-VI report no ring angles (all zero): the default view below suits their models.
    if (item != null && (classic || !modernFixed) && (item.itemYaw != 0 || item.ringPitch != 0 || item.itemPitch != 0)) {
        return ModelView(Math.PI.toFloat() - item.itemYaw * TR_ANGLE, -item.ringPitch * TR_ANGLE, -item.itemPitch * TR_ANGLE)
    }
    return ModelView(modernYaw, modernPitch, 0f)
}

fun modelKey(game: Int, objectId: Int, modern: String?, aligned: Boolean = true, objectNumber: Int = 0): String? {
    val level = InventoryState.levelFile
    // IV and V: the classic models come from the level file (by the game's object number).
    val classicGame = when {
        level.endsWith(".TR4", ignoreCase = true) -> 4
        level.endsWith(".TRC", ignoreCase = true) -> 5
        else -> 0
    }
    if (classicGame != 0) {
        val key = "classic:$classicGame:$objectNumber:$level"
        if (ThemeState.classic && objectNumber > 0 && !Models.failed(key)) return key
        return modern?.takeIf { it.isNotEmpty() }
    }
    // The classic (level file) models and the alignment to them only exist for I-III levels.
    if (!level.endsWith(".PHD", ignoreCase = true) && !level.endsWith(".TR2", ignoreCase = true)) return modern?.takeIf { it.isNotEmpty() }
    if (ThemeState.classic) {
        val key = "classic:$game:$objectId:$level"
        if (level.isNotEmpty() && objectId > 0 && !Models.failed(key)) return key
    }
    val path = modern?.takeIf { it.isNotEmpty() } ?: return null
    if (aligned && level.isNotEmpty() && objectId > 0) {
        val key = "aligned:$game:$objectId:$level:$path"
        if (!Models.failed(key)) return key
    }
    return path
}

object Models {
    private val handles = mutableStateMapOf<String, Int>()

    fun failed(key: String): Boolean = handles[key] == -1
    private val loading = mutableSetOf<String>()

    fun handle(relative: String): Int? {
        handles[relative]?.let { return it.takeIf { h -> h >= 0 } }
        val dir = GameFonts.installDir
        if (dir.isEmpty() || !loading.add(relative)) return null
        Thread {
            handles[relative] = runCatching {
                if (relative.startsWith("classic:")) {
                    val p = relative.split(':', limit = 4)
                    NativeBridge.loadClassicModel(dir, p[1].toInt(), p[3], p[2].toInt())
                } else if (relative.startsWith("aligned:")) {
                    val p = relative.split(':', limit = 5)
                    val path = p[4]
                    NativeBridge.loadAlignedModel(File(dir, path).absolutePath, File(dir, "${path.substringBefore('/')}/TEX").absolutePath, dir, p[1].toInt(), p[3], p[2].toInt())
                } else {
                    val game = relative.substringBefore('/')
                    NativeBridge.loadModel(File(dir, relative).absolutePath, File(dir, "$game/TEX").absolutePath)
                }
            }.getOrDefault(-1)
        }.start()
        return null
    }
}

@Composable
fun RotatingModel(relative: String, size: Dp, modifier: Modifier = Modifier, dim: Boolean = false, spin: Boolean = true, yaw0: Float = 0.6f, pitch: Float = 0.38f, objectPitch: Float = 0f, rot: FloatArray? = null) {
    val handle = Models.handle(relative) ?: run {
        Box(modifier.size(size))
        return
    }
    val px = with(LocalDensity.current) { size.toPx().roundToInt().coerceIn(32, 384) }
    val buffer = remember(px) { ByteBuffer.allocateDirect(px * px * 4).order(ByteOrder.nativeOrder()) }
    val bitmap = remember(px) { Bitmap.createBitmap(px, px, Bitmap.Config.ARGB_8888) }
    var frame by remember { mutableIntStateOf(0) }
    LaunchedEffect(handle, px, spin, yaw0, pitch, objectPitch, rot?.contentHashCode()) {
        var yaw = yaw0
        while (true) {
            // The classic models already carry their frame rotation; the remastered ones get it here.
            val ownFrame = if (relative.startsWith("classic:")) 0f else 1f
            if (rot != null) NativeBridge.renderModelRotated(handle, yaw, pitch, rot[0], rot[1], rot[2], ownFrame * rot.getOrElse(3) { 0f }, ownFrame * rot.getOrElse(4) { 0f }, ownFrame * rot.getOrElse(5) { 0f }, px, buffer)
            else NativeBridge.renderModel(handle, yaw, pitch, objectPitch, px, buffer)
            buffer.rewind()
            bitmap.copyPixelsFromBuffer(buffer)
            frame++
            if (!spin) break
            yaw += 0.035f
            delay(33)
        }
    }
    val image = remember(frame, bitmap) { bitmap.asImageBitmap() }
    Image(image, contentDescription = null, modifier = modifier.size(size), alpha = if (dim) 0.45f else 1f)
}

@Composable
fun HudNumber(value: Int, height: Dp, modifier: Modifier = Modifier) {
    val font = GameFonts.get(ThemeState.activeGame)
    val digits = font?.let { f -> (0..9).mapNotNull { f.glyphs[(0xE000 + it).toChar()] }.takeIf { it.size == 10 } }
    if (font == null || digits == null) {
        // No HUD digits in the font (yet): plain numerals with a shadow, as the game's HUD.
        val px = with(LocalDensity.current) { height.toSp() }
        Text(value.toString(), modifier = modifier, style = Classic.body.copy(fontSize = px * 0.8f, fontWeight = androidx.compose.ui.text.font.FontWeight.Bold, color = Color.White, shadow = androidx.compose.ui.graphics.Shadow(Color.Black, Offset(2f, 2f), 3f)))
        return
    }
    val text = value.toString()
    val density = LocalDensity.current
    val cell = digits[0]
    val scale = with(density) { height.toPx() } / cell.h
    val advance = cell.w * 0.82f
    Canvas(modifier.width(with(density) { (text.length * advance * scale + cell.w * 0.2f * scale).toDp() }).height(height)) {
        var x = 0f
        for (c in text) {
            val g = digits[c - '0']
            drawImage(
                font.image,
                srcOffset = IntOffset(g.x, g.y),
                srcSize = IntSize(g.w, g.h),
                dstOffset = IntOffset(x.roundToInt(), 0),
                dstSize = IntSize((g.w * scale).roundToInt(), (g.h * scale).roundToInt()),
                filterQuality = if (ThemeState.classic) androidx.compose.ui.graphics.FilterQuality.None else androidx.compose.ui.graphics.FilterQuality.Low,
            )
            x += advance * scale
        }
    }
}

// TR1's bar colours (the remaster draws the bars the same in classic and modern graphics): bronze health and
// sea-green air, from the colour records the game passes to its bar routine.
private val healthColors = listOf(Color(0xFFB08540), Color(0xFFA47848))
private val poisonColors = listOf(Color(0xFF00FF00), Color(0xFF00C000), Color(0xFF008000))
private val airColors = listOf(Color(0xFF859A85), Color(0xFF5CA09C))
// TR3 sprint runs from red on the left to yellow on the right.
private val sprintColors = listOf(Color(0xFFF00000), Color(0xFFF0F000))

@Composable
fun GameBar(value: Int, max: Int, colors: List<Color>, modifier: Modifier = Modifier, horizontal: Boolean = false, tr2: List<Color>? = null, tr4: List<Color>? = null) {
    val target = (value.toFloat() / max.coerceAtLeast(1)).coerceIn(0f, 1f)
    val fraction by androidx.compose.animation.core.animateFloatAsState(target, androidx.compose.animation.core.tween(140), label = "bar")
    if (tr4 != null) {
        Canvas(modifier.height(14.dp)) { drawTr4Bar(fraction, tr4) }
        return
    }
    if (tr2 != null) {
        Canvas(modifier.height(14.dp)) { drawTr2Bar(fraction, tr2) }
        return
    }
    val frameLight = ThemeState.palette.accentLight
    val frameDeep = ThemeState.palette.accentDeep
    Canvas(modifier.height(14.dp)) {
        val b = 2.dp.toPx()
        drawRect(Color.Black.copy(alpha = 0.75f))
        drawRect(Brush.verticalGradient(listOf(frameLight, frameDeep)), size = Size(size.width, b))
        drawRect(Brush.verticalGradient(listOf(frameDeep, Color.Black)), topLeft = Offset(0f, size.height - b), size = Size(size.width, b))
        drawRect(frameDeep, size = Size(b, size.height))
        drawRect(frameDeep, topLeft = Offset(size.width - b, 0f), size = Size(b, size.height))
        if (fraction > 0f) {
            drawRect(
                if (horizontal) Brush.horizontalGradient(colors, startX = b, endX = size.width - b) else Brush.verticalGradient(colors),
                topLeft = Offset(b, b),
                size = Size((size.width - 2 * b) * fraction, size.height - 2 * b),
            )
            drawRect(Color.White.copy(alpha = 0.18f), topLeft = Offset(b, b), size = Size((size.width - 2 * b) * fraction, (size.height - 2 * b) * 0.35f))
        }
    }
}

// TR2's and TR3's bars as the remaster draws them (measured from the game at 1080p): a 2 px frame shading from dark teal
// (top-left, bottom-right) to light grey (top-right, bottom-left), a black border, and a fill whose colour runs
// across the full bar width with a bright band a third of the way down.
private val TR2_TEAL = Color(0xFF5D8383)
private val TR2_GREY = Color(0xFFA0A1A1)
val TR2_HEALTH = listOf(Color(0xFFDA2F20), Color(0xFF7A7D25), Color(0xFF71F44A))
val TR2_AIR = listOf(Color(0xFF419298), Color(0xFF419277), Color(0xFF409154), Color(0xFF419236))

private fun androidx.compose.ui.graphics.drawscope.DrawScope.drawTr2Bar(fraction: Float, hue: List<Color>) {
    val f = size.height / 31f
    val frame = 2f * f
    val black = 3f * f
    val w = size.width
    val h = size.height
    drawRect(Color.Black)
    drawRect(Brush.horizontalGradient(listOf(TR2_TEAL, TR2_GREY)), size = Size(w, frame))
    drawRect(Brush.horizontalGradient(listOf(TR2_GREY, TR2_TEAL)), topLeft = Offset(0f, h - frame), size = Size(w, frame))
    drawRect(Brush.verticalGradient(listOf(TR2_TEAL, TR2_GREY)), size = Size(frame, h))
    drawRect(Brush.verticalGradient(listOf(TR2_GREY, TR2_TEAL)), topLeft = Offset(w - frame, 0f), size = Size(frame, h))
    val x0 = frame + black
    val y0 = frame + black
    val fw = (w - 2 * x0) * fraction
    val fh = h - y0 - frame - 2f * f
    if (fw <= 0f) return
    drawRect(Brush.horizontalGradient(hue, startX = x0, endX = w - x0), topLeft = Offset(x0, y0), size = Size(fw, fh))
    drawRect(
        Brush.verticalGradient(
            0f to Color.Black.copy(alpha = 0.28f), 0.22f to Color.Transparent, 0.36f to Color.Transparent,
            0.5f to Color.Black.copy(alpha = 0.24f), 1f to Color.Black.copy(alpha = 0.51f),
            startY = y0, endY = y0 + fh,
        ),
        topLeft = Offset(x0, y0), size = Size(fw, fh),
    )
}

// TR4's and TR5's bars as the IV-VI remaster draws them (measured from TR4 at 720p): the same 3 px teal-to-grey
// frame and black border as TR2/TR3, and a fill running across the full bar width, shaded symmetrically: darkest
// (47%) at the top and bottom edge, full brightness in the middle fifth.
val TR4_HEALTH = listOf(Color(0xFF7E0000), Color(0xFF02F800))
// Air and sprint from the games' bar colour records (tomb4.dll / tomb5.dll): teal to green, red to yellow.
val TR4_AIR = listOf(Color(0xFF00929A), Color(0xFF009202))
val TR4_SPRINT = listOf(Color(0xFFF00000), Color(0xFFF0F000))
// VI's bars are one colour each, as the remaster draws them (tomb6.dll's HUD colours, BGR, doubled to full range):
// red health, light blue grip, orange air.
val TR6_HEALTH = listOf(Color(0xFFC0180A), Color(0xFFC0180A))
val TR6_AIR = listOf(Color(0xFFFEBE5E), Color(0xFFFEBE5E))
val TR6_GRIP = listOf(Color(0xFF5EBEFE), Color(0xFF5EBEFE))

private fun androidx.compose.ui.graphics.drawscope.DrawScope.drawTr4Bar(fraction: Float, hue: List<Color>) {
    val f = size.height / 27f
    val frame = 3f * f
    val black = 3f * f
    val w = size.width
    val h = size.height
    drawRect(Color.Black)
    drawRect(Brush.horizontalGradient(listOf(TR2_TEAL, TR2_GREY)), size = Size(w, frame))
    drawRect(Brush.horizontalGradient(listOf(TR2_GREY, TR2_TEAL)), topLeft = Offset(0f, h - frame), size = Size(w, frame))
    drawRect(Brush.verticalGradient(listOf(TR2_TEAL, TR2_GREY)), size = Size(frame, h))
    drawRect(Brush.verticalGradient(listOf(TR2_GREY, TR2_TEAL)), topLeft = Offset(w - frame, 0f), size = Size(frame, h))
    val x0 = frame + black
    val y0 = frame + black
    val fw = (w - 2 * x0) * fraction
    val fh = h - 2 * y0
    if (fw <= 0f) return
    drawRect(Brush.horizontalGradient(hue, startX = x0, endX = w - x0), topLeft = Offset(x0, y0), size = Size(fw, fh))
    drawRect(
        Brush.verticalGradient(
            0f to Color.Black.copy(alpha = 0.53f), 0.4f to Color.Black.copy(alpha = 0.24f), 0.43f to Color.Transparent,
            0.57f to Color.Transparent, 0.6f to Color.Black.copy(alpha = 0.24f), 1f to Color.Black.copy(alpha = 0.53f),
            startY = y0, endY = y0 + fh,
        ),
        topLeft = Offset(x0, y0), size = Size(fw, fh),
    )
}

@Composable
fun HudStrip(modifier: Modifier = Modifier) {
    LaunchedEffect(Unit) { StatusState.poll() }
    val s = StatusState.status ?: return
    if (!s.inLevel) return
    val weapon = StatusState.shownWeapon
    val game = s.game
    Row(modifier.fillMaxWidth().padding(horizontal = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        Row(
            Modifier.clickable(enabled = game != 6 && InventoryState.weapon(game, s.gunType) != null) { InventoryState.drawOrHolster(game, s) },
            verticalAlignment = Alignment.CenterVertically,
        ) {
            val gun = InventoryState.weapon(game, weapon)
            // IV-VI: the gun's own inventory model; I-III: the ring's *_OPTION model.
            val path = if (game >= 4) gun?.model else weaponModelPath(game, weapon)
            val view = modelView(gun)
            if (gun != null) modelKey(game, gun.objectId, path, aligned = false, objectNumber = gun.objectNumber)?.let {
                RotatingModel(it, 68.dp, dim = game != 6 && s.gunType !in 1..8, yaw0 = view.yaw, pitch = view.pitch, objectPitch = view.objectPitch, rot = view.rot)
            }
            if (game == 6) {
                // VI: the equipped weapon (VI keeps it ready) with the clips left and the rounds in the clip, as the
                // game's HUD shows them ("29/12").
                if (gun != null && s.ammo[2] >= 0) HudNumber(s.ammo[2], 24.dp, Modifier.padding(start = 2.dp))
                if (gun != null && s.ammo[1] >= 0) HudNumber(s.ammo[1], 16.dp, Modifier.padding(start = 6.dp))
            } else {
                val ammo = s.ammo.getOrElse(weapon) { -1 }
                if (gun != null && weapon != 1 && ammo >= 0) HudNumber(ammo, 24.dp, Modifier.padding(start = 2.dp))
            }
        }
        Column(Modifier.weight(1f).padding(start = 12.dp, end = 4.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            val iv = game >= 4
            GameBar(s.health, 1000, healthColors, Modifier.fillMaxWidth(), tr2 = if (game in 2..3) TR2_HEALTH else null, tr4 = if (game == 6) TR6_HEALTH else if (iv) TR4_HEALTH else null)
            if (s.air in 0 until s.airMax) GameBar(s.air, s.airMax, airColors, Modifier.fillMaxWidth(), tr2 = if (game in 2..3) TR2_AIR else null, tr4 = if (game == 6) TR6_AIR else if (iv) TR4_AIR else null)
            if (s.sprint in 0 until 120) GameBar(s.sprint, 120, sprintColors, Modifier.fillMaxWidth(), horizontal = true, tr2 = if (game in 2..3) sprintColors else null, tr4 = if (game == 6) TR6_GRIP else if (iv) TR4_SPRINT else null)
        }
        val medis = InventoryState.items.filter { it.isMedi && it.model.isNotEmpty() }
        // VI has seven kinds of health items: the three that heal most, the antidote left out (by their object in
        // INVENT.GMX: large health pack, small medipack, pills, bandages, chocolate).
        val shownMedis = if (game == 6) {
            val order = listOf(9, 13, 12, 8, 10)
            medis.mapNotNull { m -> order.indexOf(m.model.substringAfter(".GMX#").substringBefore('@').toIntOrNull() ?: -1).takeIf { it >= 0 }?.let { it to m } }
                .sortedBy { it.first }.take(3).map { it.second }
        } else medis.sortedBy { it.base.length }
        shownMedis.forEach { medi ->
            val big = medi.base == "BIGMEDI"
            val mediView = if (medi.rotation != null || game == 6) modelView(medi) else medikitView(big)
            Box(
                Modifier.padding(start = 10.dp)
                    .size(64.dp)
                    .clickable(enabled = s.health in 1 until 1000) { InventoryState.use(medi, game, s) },
                contentAlignment = Alignment.Center,
            ) {
                modelKey(game, medi.objectId, medi.model, aligned = false, objectNumber = medi.objectNumber)?.let { key ->
                    RotatingModel(key, 58.dp, spin = false, yaw0 = mediView.yaw, pitch = mediView.pitch, objectPitch = mediView.objectPitch, rot = mediView.rot)
                }
                // The count in the game's own HUD digits (classic or modern, following the graphics mode).
                HudNumber(medi.qty, 20.dp, Modifier.align(Alignment.BottomEnd))
            }
        }
    }
}
