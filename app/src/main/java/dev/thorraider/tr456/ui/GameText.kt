package dev.thorraider.tr456.ui

import android.graphics.Bitmap
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.width
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.withTransform
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import dev.thorraider.tr456.NativeBridge
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.roundToInt

/** A glyph's box on the sheet; [top] is its first row of ink. */
class GlyphRect(val x: Int, val y: Int, val w: Int, val h: Int, val baseline: Int, val top: Int)

/** A glyph placed on a line, in font units from the line's left and top; [flip] mirrors it (the grave accent). */
class PlacedGlyph(val g: GlyphRect, val x: Float, val y: Float, val flip: Boolean)

class GameLine(val glyphs: List<PlacedGlyph>, val width: Float)

class GameFont(val image: ImageBitmap, val glyphs: Map<Char, GlyphRect>) {
    private val text = glyphs.filterKeys { it < '\uE000' && it !in '\u0300'..'\u036F' }.values
    val capHeight: Int = glyphs['H']?.baseline ?: text.first().baseline
    val ascent: Int = text.maxOf { it.baseline }
    val descent: Int = text.maxOf { it.h - it.baseline }
    val spaceWidth: Int = ((glyphs['n']?.w ?: text.first().w) * 0.6f).roundToInt()
    val pixelated: Boolean = image.width <= 512
    val spacing: Float = capHeight * 0.06f

    /**
     * Places [text] on one line. Letters the sheet lacks are built the game's way, from the base letter and the
     * sheet's loose accents (the grave is the acute mirrored); unknown characters leave a space.
     */
    fun layout(text: String): GameLine {
        val out = ArrayList<PlacedGlyph>(text.length)
        var x = 0f
        for (c in text) {
            glyphs[c]?.let {
                out.add(PlacedGlyph(it, x, (ascent - it.baseline).toFloat(), false))
                x += it.w + spacing
                continue
            }
            val parts = java.text.Normalizer.normalize(c.toString(), java.text.Normalizer.Form.NFD)
            var base = FALLBACK[parts[0]] ?: parts[0]
            val marks = parts.substring(1)
            if (base == 'i' && marks.isNotEmpty() && '\u0131' in glyphs) base = '\u0131'
            val g = glyphs[base]
            if (g == null) {
                x += spaceWidth
                continue
            }
            val y = (ascent - g.baseline).toFloat()
            out.add(PlacedGlyph(g, x, y, false))
            var inkTop = y + g.top
            for (m in marks) {
                val grave = m == '\u0300' && m !in glyphs
                val a = glyphs[if (grave) '\u0301' else m] ?: continue
                val ay = inkTop - capHeight * 0.08f - a.h
                out.add(PlacedGlyph(a, x + (g.w - a.w) / 2f, ay, grave))
                inkTop = ay
            }
            x += g.w + spacing
        }
        return GameLine(out, x)
    }

    private companion object {
        /** Letters with a mark the sheet cannot set: drawn without it rather than left out. */
        val FALLBACK = mapOf('Ł' to 'L', 'ł' to 'l', 'Đ' to 'Ð', 'Ŀ' to 'L', 'ŀ' to 'l')
    }
}

object GameFonts {
    private val fonts = mutableStateMapOf<Int, GameFont>()
    private val loading = java.util.Collections.synchronizedSet(mutableSetOf<Int>())
    private val failures = java.util.concurrent.ConcurrentHashMap<Int, Long>()
    var installDir: String = ""

    /** Forgets the loaded fonts (they are read again from the game files on next use). */
    fun reset() {
        fonts.clear()
        failures.clear()
        loading.clear()
    }

    fun get(game: Int): GameFont? {
        // VI draws its text with the handwriting sheet (FONT0) in classic graphics too (checked against the
        // game's menus in both modes), so VI always uses it; its packed FONT0_OG atlas is not the game's text font.
        val classic = ThemeState.classic && game != 3
        val key = game * 2 + if (classic) 1 else 0
        // A download fills the font files piece by piece: until it is done, the fallback typeface is used.
        if (dev.thorraider.tr456.steam.GameDownload.running) return null
        fonts[key]?.let { return it }
        val now = android.os.SystemClock.elapsedRealtime()
        if (installDir.isEmpty() || now - (failures[key] ?: 0L) < 5000L || !loading.add(key)) return fonts[game * 2]
        Thread {
            val loaded = load(game, classic)
            if (loaded != null) {
                fonts[key] = loaded
            } else {
                failures[key] = android.os.SystemClock.elapsedRealtime()
                loading.remove(key)
            }
        }.start()
        return fonts[game * 2]
    }

    private fun load(game: Int, classic: Boolean): GameFont? {
        run {
            val path = File(installDir, "${game + 3}/TEX/" + (if (classic) "FONT0_OG.DDS" else "FONT0.DDS")).absolutePath
            val buffer = ByteBuffer.allocateDirect(1024 * 1024 * 4).order(ByteOrder.nativeOrder())
            val table = runCatching { NativeBridge.loadFont(path, buffer) }.getOrNull() ?: return null
            val w = table[0]
            val h = table[1]
            val n = table[2]
            if (w * h * 4 > buffer.capacity()) return null
            val bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
            buffer.rewind()
            bitmap.copyPixelsFromBuffer(buffer)
            val glyphs = HashMap<Char, GlyphRect>()
            for (i in 0 until n) {
                val o = 3 + i * 7
                glyphs[table[o].toChar()] = GlyphRect(table[o + 1], table[o + 2], table[o + 3], table[o + 4], table[o + 5], table[o + 6])
            }
            return if (glyphs.isNotEmpty()) GameFont(bitmap.asImageBitmap(), glyphs) else null
        }
    }
}

@Composable
/** Draws [text] with the game's own font. [ink] recolours the glyphs in one solid colour (for labels on parchment). */
fun GameText(text: String, height: Dp, fallback: TextStyle, modifier: Modifier = Modifier, ink: androidx.compose.ui.graphics.Color? = null) {
    val font = GameFonts.get(ThemeState.activeGame)
    if (font == null) {
        Text(text, style = if (ink != null) fallback.copy(color = ink) else fallback, modifier = modifier)
        return
    }
    val density = LocalDensity.current
    val targetPx = with(density) { height.toPx() }
    val scale = targetPx / font.capHeight
    val line = font.layout(text)
    val widthUnits = line.width
    val lineUnits = (font.ascent + font.descent).toFloat()
    val widthDp = with(density) { (widthUnits * scale).toDp() }
    val heightDp = with(density) { (lineUnits * scale).toDp() }
    val tint = ThemeState.palette.fontTint
    val layered = if (tint != null || ink != null) Modifier.graphicsLayer(compositingStrategy = androidx.compose.ui.graphics.CompositingStrategy.Offscreen) else Modifier
    Canvas(modifier.width(widthDp).height(heightDp).then(layered)) {
        for (p in line.glyphs) {
            val g = p.g
            val left = (p.x * scale).roundToInt()
            val width = (g.w * scale).roundToInt().coerceAtLeast(1)
            val draw = {
                drawImage(
                    image = font.image,
                    srcOffset = IntOffset(g.x, g.y),
                    srcSize = IntSize(g.w, g.h),
                    dstOffset = IntOffset(left, (p.y * scale).roundToInt()),
                    dstSize = IntSize(width, (g.h * scale).roundToInt().coerceAtLeast(1)),
                    filterQuality = if (font.pixelated) androidx.compose.ui.graphics.FilterQuality.None else androidx.compose.ui.graphics.FilterQuality.Low,
                )
            }
            if (p.flip) {
                withTransform({ this.scale(-1f, 1f, pivot = androidx.compose.ui.geometry.Offset(left + width / 2f, 0f)) }) { draw() }
            } else draw()
        }
        if (ink != null) {
            drawRect(ink, blendMode = androidx.compose.ui.graphics.BlendMode.SrcIn)
        } else if (tint != null) {
            val top = font.ascent - font.capHeight
            drawRect(
                Brush.verticalGradient(tint, startY = top * scale, endY = font.ascent * scale),
                blendMode = androidx.compose.ui.graphics.BlendMode.Modulate,
            )
        }
    }
}


/**
 * Multi-line text in the game's font: wraps at word boundaries to the available width (and at '\n').
 * Falls back to [fallback] while the font is not loaded.
 */
@Composable
fun GameParagraph(
    text: String,
    height: Dp,
    fallback: TextStyle,
    modifier: Modifier = Modifier,
    ink: androidx.compose.ui.graphics.Color? = null,
    maxLines: Int = Int.MAX_VALUE,
) {
    val font = GameFonts.get(ThemeState.activeGame)
    if (font == null) {
        Text(
            text, style = if (ink != null) fallback.copy(color = ink) else fallback, modifier = modifier,
            maxLines = maxLines, overflow = androidx.compose.ui.text.style.TextOverflow.Ellipsis,
        )
        return
    }
    androidx.compose.foundation.layout.BoxWithConstraints(modifier) {
        val density = LocalDensity.current
        val scale = with(density) { height.toPx() } / font.capHeight
        fun widthOf(s: String): Float = font.layout(s).width * scale
        val maxPx = if (constraints.hasBoundedWidth) constraints.maxWidth.toFloat() else Float.MAX_VALUE
        val lines = ArrayList<String>()
        for (para in text.split('\n')) {
            var line = ""
            for (word in para.split(' ')) {
                val candidate = if (line.isEmpty()) word else "$line $word"
                if (line.isNotEmpty() && widthOf(candidate) > maxPx) {
                    lines.add(line)
                    line = word
                } else line = candidate
            }
            lines.add(line)
        }
        // Over the limit: the last shown line ends in "..." (words dropped until it fits).
        if (lines.size > maxLines && maxLines > 0) {
            val words = lines[maxLines - 1].split(' ').toMutableList()
            while (words.size > 1 && widthOf(words.joinToString(" ") + "...") > maxPx) words.removeAt(words.size - 1)
            while (lines.size > maxLines) lines.removeAt(lines.size - 1)
            lines[maxLines - 1] = words.joinToString(" ").trimEnd('.', ',', ' ') + "..."
        }
        androidx.compose.foundation.layout.Column(verticalArrangement = androidx.compose.foundation.layout.Arrangement.spacedBy(height * 0.3f)) {
            for (l in lines) GameText(l, height, fallback, ink = ink)
        }
    }
}
