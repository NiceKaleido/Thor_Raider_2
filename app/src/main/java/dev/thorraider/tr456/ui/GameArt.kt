package dev.thorraider.tr456.ui

import android.graphics.Bitmap
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.unit.dp
import dev.thorraider.tr456.NativeBridge
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.max
import kotlin.random.Random

object GameArt {
    private val images = mutableStateMapOf<String, ImageBitmap>()
    private val loading = mutableSetOf<String>()

    fun get(relative: String, maxWidth: Int = 1024): ImageBitmap? {
        images[relative]?.let { return it }
        val dir = GameFonts.installDir
        if (dir.isEmpty() || !loading.add(relative)) return null
        Thread {
            val buffer = ByteBuffer.allocateDirect(maxWidth * maxWidth * 4).order(ByteOrder.nativeOrder())
            val dims = runCatching { NativeBridge.loadImage(File(dir, relative).absolutePath, maxWidth, buffer) }.getOrNull() ?: return@Thread
            val bmp = Bitmap.createBitmap(dims[0], dims[1], Bitmap.Config.ARGB_8888)
            buffer.rewind()
            bmp.copyPixelsFromBuffer(buffer)
            images[relative] = bmp.asImageBitmap()
        }.start()
        return null
    }
}

private fun meanderTile(s: Float): Path = Path().apply {
    val u = s / 8f
    moveTo(0f, 7 * u)
    lineTo(0f, u)
    lineTo(6 * u, u)
    lineTo(6 * u, 5 * u)
    lineTo(2 * u, 5 * u)
    lineTo(2 * u, 3 * u)
    lineTo(4 * u, 3 * u)
    moveTo(0f, 7 * u)
    lineTo(8 * u, 7 * u)
}

// Launcher: the diamond of the app icon as a lattice.
private fun diamondLattice(p: Path, tile: Float, w: Float, h: Float) {
    var y = -tile
    while (y < h + tile) {
        var x = -tile
        while (x < w + tile) {
            p.moveTo(x, y + tile / 2); p.lineTo(x + tile / 2, y); p.lineTo(x + tile, y + tile / 2); p.lineTo(x + tile / 2, y + tile); p.close()
            p.moveTo(x + tile / 2, y + tile * 0.32f); p.lineTo(x + tile * 0.68f, y + tile / 2); p.lineTo(x + tile / 2, y + tile * 0.68f); p.lineTo(x + tile * 0.32f, y + tile / 2); p.close()
            x += tile
        }
        y += tile
    }
}

// IV: friezes of stepped pyramids on a base line, a sun disc over every other one.
private fun pyramidBands(p: Path, tile: Float, w: Float, h: Float) {
    val step = tile / 8f
    var y = tile * 0.6f
    while (y < h + tile) {
        val base = y + tile
        p.moveTo(0f, base); p.lineTo(w, base)
        p.moveTo(0f, base + step); p.lineTo(w, base + step)
        var x = 0f
        var i = 0
        while (x < w + tile) {
            p.moveTo(x, base)
            for (k in 0 until 4) { p.lineTo(x + k * step, base - (k + 1) * step * 1.6f); p.lineTo(x + (k + 1) * step, base - (k + 1) * step * 1.6f) }
            for (k in 3 downTo 0) { p.lineTo(x + tile - (k + 1) * step, base - (k + 1) * step * 1.6f); p.lineTo(x + tile - k * step, base - k * step * 1.6f) }
            if (i % 2 == 0) p.addOval(androidx.compose.ui.geometry.Rect(Offset(x + tile / 2, base - tile * 1.0f), tile * 0.1f))
            x += tile * 1.25f
            i++
        }
        y += tile * 4.2f
    }
}

// A few forked lightning bolts, as on V's title screen.
private fun lightning(p: Path, tile: Float, w: Float, h: Float, rnd: Random) {
    val bolts = 2 + (w / (tile * 8)).toInt().coerceAtMost(3)
    repeat(bolts) { b ->
        var x = w * (b + 0.3f + rnd.nextFloat() * 0.4f) / bolts
        var y = -tile * 0.2f
        p.moveTo(x, y)
        val end = h * (0.45f + rnd.nextFloat() * 0.35f)
        while (y < end) {
            x += (rnd.nextFloat() - 0.5f) * tile * 0.9f
            y += tile * (0.25f + rnd.nextFloat() * 0.35f)
            p.lineTo(x, y)
            if (rnd.nextInt(5) == 0) {
                var fx = x
                var fy = y
                repeat(3 + rnd.nextInt(3)) {
                    fx += (rnd.nextFloat() - 0.2f) * tile * 0.6f * (if (b % 2 == 0) 1 else -1)
                    fy += tile * (0.2f + rnd.nextFloat() * 0.25f)
                    p.lineTo(fx, fy)
                }
                p.moveTo(x, y)
            }
        }
    }
}

// VI: the remaster's front-end frames, drawn as a blueprint: vertical bands of double rules, zigzag and hatched
// strips, rings with a hub on the rules, and a few arcs and diagonals.
private fun blueprint(p: Path, tile: Float, w: Float, h: Float, rnd: Random) {
    var x = tile * 0.3f
    var band = 0
    while (x < w + tile) {
        val bw = tile * (0.35f + rnd.nextFloat() * 1.1f)
        p.moveTo(x, 0f); p.lineTo(x, h)
        p.moveTo(x + bw, 0f); p.lineTo(x + bw, h)
        // Cycle through the band kinds (with a little jitter) so every screen shows all of them.
        when ((band++ + rnd.nextInt(2)) % 4) {
            0 -> { // zigzag strip
                var y = 0f
                val step = bw * 0.6f
                p.moveTo(x, 0f)
                var right = true
                while (y < h) {
                    y += step
                    p.lineTo(if (right) x + bw else x, y)
                    right = !right
                }
            }
            1 -> { // hatching
                var y = -bw
                while (y < h) {
                    p.moveTo(x, y + bw); p.lineTo(x + bw, y)
                    y += tile * 0.18f
                }
            }
            2 -> { // panels: horizontal rules at uneven heights
                var y = rnd.nextFloat() * tile
                while (y < h) {
                    p.moveTo(x, y); p.lineTo(x + bw, y)
                    y += tile * (0.6f + rnd.nextFloat() * 1.6f)
                }
            }
            else -> { // a ring with a hub, tied to the rule
                var y = tile * (0.5f + rnd.nextFloat() * 2f)
                while (y < h) {
                    val r = bw * 0.45f + tile * 0.1f
                    p.addOval(androidx.compose.ui.geometry.Rect(Offset(x + bw / 2, y), r))
                    p.addOval(androidx.compose.ui.geometry.Rect(Offset(x + bw / 2, y), r * 0.3f))
                    y += tile * (3f + rnd.nextFloat() * 3f)
                }
            }
        }
        // Now and then a long diagonal brace across the next gap.
        if (rnd.nextInt(3) == 0) {
            val y0 = rnd.nextFloat() * h
            p.moveTo(x + bw, y0); p.lineTo(x + bw + tile * 1.2f, y0 + tile * 1.6f)
        }
        x += bw + tile * (0.5f + rnd.nextFloat() * 1.5f)
    }
    // Large arcs rising from the bottom edge.
    repeat(3) {
        val cx = rnd.nextFloat() * w
        val r = tile * (2.5f + rnd.nextFloat() * 2.5f)
        p.addArc(androidx.compose.ui.geometry.Rect(Offset(cx, h + r * 0.35f), r), 180f, 180f)
    }
}

@Composable
fun GameBackdrop(modifier: Modifier = Modifier) {
    val game = ThemeState.activeGame
    val p = ThemeState.palette
    Box(
        modifier.fillMaxSize().drawWithCache {
            val tile = 44.dp.toPx()
            val line = 1.6.dp.toPx()
            // IV's pyramids stay faint (a frieze in the stone rather than a pattern on top of it).
            val motif = p.accent.copy(alpha = if (ThemeState.usingAppPalette) 0.30f else when (game) { 1 -> 0.16f; 3 -> 0.5f; else -> 0.30f })
            val motifDeep = Color.Black.copy(alpha = if (game == 1 && !ThemeState.usingAppPalette) 0.25f else 0.45f)
            val rnd = Random(game * 7919)
            val specks = List(1400) {
                Triple(Offset(rnd.nextFloat() * size.width, rnd.nextFloat() * size.height), 0.6f + rnd.nextFloat() * 2.2f, rnd.nextFloat())
            }
            val motifPath = Path()
            // V: only the storm's lightning, drawn with a glow.
            val bolts = Path()
            when (if (ThemeState.usingAppPalette) 0 else game) {
                0 -> diamondLattice(motifPath, tile, size.width, size.height)
                1 -> pyramidBands(motifPath, tile, size.width, size.height)
                2 -> lightning(bolts, tile * 1.4f, size.width, size.height, rnd)
                else -> blueprint(motifPath, tile, size.width, size.height, rnd)
            }
            val thin = if (game == 3) line * 0.8f else line
            onDrawBehind {
                drawRect(Brush.verticalGradient(listOf(p.stone, p.stoneDark)))
                for ((o, r, a) in specks) {
                    drawCircle(if (a > 0.5f) Color.Black.copy(alpha = a * 0.22f) else p.accentLight.copy(alpha = a * 0.06f), radius = r, center = o)
                }
                drawPath(bolts, Color(0xFF7FB4FF).copy(alpha = 0.16f), style = Stroke(width = line * 3.5f, join = StrokeJoin.Round))
                drawPath(bolts, Color(0xFFDCEBFF).copy(alpha = 0.26f), style = Stroke(width = line * 0.9f, join = StrokeJoin.Round))
                translate(thin, thin) {
                    drawPath(motifPath, motifDeep, style = Stroke(width = thin * 1.4f, cap = StrokeCap.Square, join = StrokeJoin.Miter))
                }
                drawPath(motifPath, motif, style = Stroke(width = thin, cap = StrokeCap.Square, join = StrokeJoin.Miter))
                drawRect(
                    Brush.radialGradient(
                        listOf(Color.Transparent, Color.Black.copy(alpha = 0.55f)),
                        center = Offset(size.width / 2, size.height / 2),
                        radius = max(size.width, size.height) * 0.72f,
                    ),
                )
            }
        },
    )
}
