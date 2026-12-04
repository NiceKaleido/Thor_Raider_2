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
        y += tile * 2.8f
    }
}

// V: rows of gothic lancet arches with a small rose window in each.
private fun gothicArches(p: Path, tile: Float, w: Float, h: Float) {
    var y = 0f
    var row = 0
    while (y < h + tile) {
        var x = if (row % 2 == 0) 0f else -tile / 2
        while (x < w + tile) {
            p.moveTo(x, y + tile * 1.4f)
            p.lineTo(x, y + tile * 0.55f)
            p.quadraticTo(x, y + tile * 0.12f, x + tile / 2, y)
            p.quadraticTo(x + tile, y + tile * 0.12f, x + tile, y + tile * 0.55f)
            p.lineTo(x + tile, y + tile * 1.4f)
            p.addOval(androidx.compose.ui.geometry.Rect(Offset(x + tile / 2, y + tile * 0.48f), tile * 0.14f))
            p.moveTo(x + tile / 2, y + tile * 0.7f); p.lineTo(x + tile / 2, y + tile * 1.4f)
            x += tile
        }
        y += tile * 1.9f
        row++
    }
}

// VI: scattered clockwork gears and rings, after the game's main menu.
private fun clockwork(p: Path, tile: Float, w: Float, h: Float, rnd: Random) {
    val cell = tile * 2.6f
    var y = 0f
    var row = 0
    while (y < h + cell) {
        var x = if (row % 2 == 0) 0f else cell / 2
        while (x < w + cell) {
            val cx = x + (rnd.nextFloat() - 0.5f) * tile * 0.6f
            val cy = y + (rnd.nextFloat() - 0.5f) * tile * 0.6f
            val r = tile * (0.55f + rnd.nextFloat() * 0.45f)
            p.addOval(androidx.compose.ui.geometry.Rect(Offset(cx, cy), r))
            p.addOval(androidx.compose.ui.geometry.Rect(Offset(cx, cy), r * 0.38f))
            val teeth = 10 + rnd.nextInt(6)
            for (t in 0 until teeth) {
                val a = (t * 2 * Math.PI / teeth).toFloat()
                val c = kotlin.math.cos(a); val sn = kotlin.math.sin(a)
                p.moveTo(cx + c * r, cy + sn * r); p.lineTo(cx + c * (r + tile * 0.16f), cy + sn * (r + tile * 0.16f))
            }
            for (t in 0 until 4) {
                val a = (t * Math.PI / 2 + rnd.nextFloat()).toFloat()
                p.moveTo(cx + kotlin.math.cos(a) * r * 0.38f, cy + kotlin.math.sin(a) * r * 0.38f)
                p.lineTo(cx + kotlin.math.cos(a) * r, cy + kotlin.math.sin(a) * r)
            }
            x += cell
        }
        y += cell * 0.9f
        row++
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
            val motif = p.accent.copy(alpha = 0.30f)
            val motifDeep = Color.Black.copy(alpha = 0.45f)
            val rnd = Random(game * 7919)
            val specks = List(1400) {
                Triple(Offset(rnd.nextFloat() * size.width, rnd.nextFloat() * size.height), 0.6f + rnd.nextFloat() * 2.2f, rnd.nextFloat())
            }
            val motifPath = Path()
            when (if (ThemeState.usingAppPalette) 0 else game) {
                0 -> diamondLattice(motifPath, tile, size.width, size.height)
                1 -> pyramidBands(motifPath, tile, size.width, size.height)
                2 -> gothicArches(motifPath, tile, size.width, size.height)
                else -> clockwork(motifPath, tile, size.width, size.height, rnd)
            }
            onDrawBehind {
                drawRect(Brush.verticalGradient(listOf(p.stone, p.stoneDark)))
                for ((o, r, a) in specks) {
                    drawCircle(if (a > 0.5f) Color.Black.copy(alpha = a * 0.22f) else p.accentLight.copy(alpha = a * 0.06f), radius = r, center = o)
                }
                translate(line, line) {
                    drawPath(motifPath, motifDeep, style = Stroke(width = line * 1.4f, cap = StrokeCap.Square, join = StrokeJoin.Miter))
                }
                drawPath(motifPath, motif, style = Stroke(width = line, cap = StrokeCap.Square, join = StrokeJoin.Miter))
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
