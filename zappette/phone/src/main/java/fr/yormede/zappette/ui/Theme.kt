package fr.yormede.zappette.ui

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color

private val light = lightColorScheme(
    primary = Color(0xFF8A5100), onPrimary = Color.White, primaryContainer = Color(0xFFFFDDB8), onPrimaryContainer = Color(0xFF2C1600),
    secondary = Color(0xFF5A6068), secondaryContainer = Color(0xFFFFE6CC), onSecondaryContainer = Color(0xFF2C1600),
    background = Color(0xFFFAFAFA), onBackground = Color(0xFF16191D), surface = Color(0xFFFAFAFA), onSurface = Color(0xFF16191D),
    surfaceVariant = Color(0xFFEDEEF0), onSurfaceVariant = Color(0xFF4A5058), surfaceContainer = Color(0xFFF0F1F3),
    surfaceContainerHigh = Color(0xFFFFFFFF), surfaceContainerHighest = Color(0xFFE8EAED), outline = Color(0xFF7A8088), outlineVariant = Color(0xFFD5D8DC),
)
private val dark = darkColorScheme(
    primary = Color(0xFFFFB454), onPrimary = Color(0xFF2C1600), primaryContainer = Color(0xFF6A3D00), onPrimaryContainer = Color(0xFFFFDDB8),
    secondary = Color(0xFFBCC3CB), secondaryContainer = Color(0xFF4A3520), onSecondaryContainer = Color(0xFFFFDDB8),
    background = Color(0xFF101418), onBackground = Color(0xFFE6E9ED), surface = Color(0xFF101418), onSurface = Color(0xFFE6E9ED),
    surfaceVariant = Color(0xFF262C33), onSurfaceVariant = Color(0xFFB8BFC7), surfaceContainer = Color(0xFF181D22),
    surfaceContainerHigh = Color(0xFF1F252B), surfaceContainerHighest = Color(0xFF2A3138), outline = Color(0xFF858C94), outlineVariant = Color(0xFF363D45),
)

@Composable
fun ZappetteTheme(content: @Composable () -> Unit) =
    MaterialTheme(colorScheme = if (isSystemInDarkTheme()) dark else light, content = content)
