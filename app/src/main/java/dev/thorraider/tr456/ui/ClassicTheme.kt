package dev.thorraider.tr456.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.CutCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlin.random.Random

data class Palette(
    val stoneDark: Color,
    val stone: Color,
    val accent: Color,
    val accentLight: Color,
    val accentDeep: Color,
    val highlight: Color,
    val text: Color,
    val muted: Color,
    val fontTint: List<Color>? = null,
)

object ThemeState {
    var choice by mutableIntStateOf(0)
    var runningGame by mutableIntStateOf(0)
    var classic by mutableStateOf(false)
    var preferredGame by mutableIntStateOf(1)

    val activeGame: Int
        get() = when {
            choice in 1..3 -> choice
            runningGame in 1..3 -> runningGame
            preferredGame in 1..3 -> preferredGame
            else -> 1
        }

    // Outside a game with the automatic theme, the launcher uses the app icon's colours:
    // night blue-slate, silver and turquoise.
    val usingAppPalette: Boolean get() = choice == 0 && runningGame == 0
    val palette: Palette get() = if (usingAppPalette) appPalette else palettes[activeGame - 1]

    private val appPalette = Palette(
        Color(0xFF0D1722), Color(0xFF1A2C3C), Color(0xFF8FA6B8), Color(0xFFC9D5DE),
        Color(0xFF2E4A63), Color(0xFF3CC6C0), Color(0xFFDDE6EC), Color(0xFF8496A6),
    )

    // Slots 1-3 are IV, V and VI. Colours sampled from each game's main menu and logo.
    private val palettes = listOf(
        // IV The Last Revelation: tomb sandstone, the logo's gold and flame orange.
        Palette(Color(0xFF1A130C), Color(0xFF3E2D1B), Color(0xFFB8894A), Color(0xFFE8C98A), Color(0xFF6B4A2B), Color(0xFFE0874A), Color(0xFFF0E4CC), Color(0xFFA89474)),
        // V Chronicles: weathered grave stone, ivy, gold lettering and a dusk sky.
        Palette(Color(0xFF17140F), Color(0xFF3A3528), Color(0xFFA58855), Color(0xFFE7C87A), Color(0xFF4F5A3A), Color(0xFFD77F37), Color(0xFFECE4D2), Color(0xFF9C9480)),
        // VI The Angel of Darkness: navy night, the silver logo and the menu's periwinkle.
        Palette(Color(0xFF05080F), Color(0xFF121C2D), Color(0xFF98928C), Color(0xFFDFDEDA), Color(0xFF323B52), Color(0xFF8C98E0), Color(0xFFE6E8EE), Color(0xFF8790A4)),
    )
}

object Classic {
    val stoneDark get() = ThemeState.palette.stoneDark
    val stone get() = ThemeState.palette.stone
    val bronze get() = ThemeState.palette.accent
    val bronzeLight get() = ThemeState.palette.accentLight
    val torch get() = ThemeState.palette.highlight
    val parchment get() = ThemeState.palette.text
    val muted get() = ThemeState.palette.muted

    val title get() = TextStyle(fontFamily = FontFamily.Serif, fontWeight = FontWeight.Bold, fontSize = 34.sp, letterSpacing = 4.sp, color = bronzeLight)
    val heading get() = TextStyle(fontFamily = FontFamily.Serif, fontWeight = FontWeight.SemiBold, fontSize = 20.sp, letterSpacing = 2.sp, color = bronzeLight)
    val body get() = TextStyle(fontFamily = FontFamily.Serif, fontSize = 16.sp, color = parchment)
    val small get() = TextStyle(fontFamily = FontFamily.Serif, fontSize = 13.sp, color = muted)
}

@Composable
fun ClassicTheme(content: @Composable () -> Unit) {
    val p = ThemeState.palette
    MaterialTheme(
        colorScheme = darkColorScheme(
            primary = p.accent,
            onPrimary = p.stoneDark,
            secondary = p.highlight,
            background = p.stoneDark,
            surface = p.stone,
            onSurface = p.text,
            onBackground = p.text,
            outline = p.accentDeep,
        ),
        content = content,
    )
}

fun Modifier.stoneBackground(seed: Int = 7): Modifier = this.drawBehind {
    val p = ThemeState.palette
    drawRect(Brush.verticalGradient(listOf(p.stone, p.stoneDark)))
    val rnd = Random(seed)
    repeat(900) {
        val x = rnd.nextFloat() * size.width
        val y = rnd.nextFloat() * size.height
        val a = rnd.nextFloat() * 0.08f
        drawCircle(if (rnd.nextBoolean()) Color.Black.copy(alpha = a) else Color.White.copy(alpha = a * 0.5f), radius = 1f + rnd.nextFloat() * 3f, center = Offset(x, y))
    }
    val rows = 9
    for (r in 1 until rows) {
        val y = size.height * r / rows
        drawLine(Color.Black.copy(alpha = 0.25f), Offset(0f, y), Offset(size.width, y), strokeWidth = 2f)
    }
}

@Composable
fun BronzePanel(modifier: Modifier = Modifier, content: @Composable BoxScope.() -> Unit) {
    val p = ThemeState.palette
    val shape = CutCornerShape(10.dp)
    Box(
        modifier
            .border(BorderStroke(2.dp, Brush.linearGradient(listOf(p.accentLight, p.accent, p.accentDeep))), shape)
            .background(Brush.verticalGradient(listOf(p.stone.copy(alpha = 0.62f), p.stoneDark.copy(alpha = 0.78f))), shape)
            .drawBehind {
                // A thin highlight line under the top edge, in the theme's highlight colour.
                val inset = 14.dp.toPx()
                drawLine(
                    Brush.horizontalGradient(listOf(Color.Transparent, p.highlight.copy(alpha = 0.55f), Color.Transparent)),
                    Offset(inset, 4.dp.toPx()), Offset(size.width - inset, 4.dp.toPx()), strokeWidth = 1.5.dp.toPx(),
                )
            }
            .padding(18.dp),
        content = content,
    )
}
