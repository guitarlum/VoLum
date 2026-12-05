package com.volum.ui.a

import androidx.compose.ui.graphics.Color
import com.volum.design.theme.VoLumColors
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow

class SignalFlowLeftoversTest {
    private fun linear(c: Float): Double =
        if (c <= 0.03928f) c / 12.92 else ((c + 0.055) / 1.055).pow(2.4)

    private fun luminance(color: Color): Double =
        0.2126 * linear(color.red) + 0.7152 * linear(color.green) + 0.7220 * linear(color.blue)

    private fun contrastRatio(fg: Color, bg: Color): Double {
        val l1 = luminance(fg)
        val l2 = luminance(bg)
        return (max(l1, l2) + 0.05) / (min(l1, l2) + 0.05)
    }

    @Test
    fun helperCopyMeetsHighContrastOnDarkSurfaces() {
        val onBg = contrastRatio(HintCopyColor, VoLumColors.Bg)
        val onSidebar = contrastRatio(HintCopyColor, VoLumColors.SidebarBg)
        val onHero = contrastRatio(HintCopyColor, VoLumColors.HeroBg)
        val oldDimOnBg = contrastRatio(VoLumColors.CreamDim, VoLumColors.Bg)
        assertTrue("HintCopyColor contrast on Bg ($onBg) must be >= 10.0 (WCAG AAA)", onBg >= 10.0)
        assertTrue("HintCopyColor contrast on SidebarBg ($onSidebar) must be >= 10.0", onSidebar >= 10.0)
        assertTrue("HintCopyColor contrast on HeroBg ($onHero) must be >= 10.0", onHero >= 10.0)
        assertTrue("HintCopyColor ($onBg) must be significantly brighter than old CreamDim ($oldDimOnBg)", onBg > oldDimOnBg + 4.0)
    }
}
