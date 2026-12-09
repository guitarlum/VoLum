package com.volum.ui.a

import androidx.compose.ui.graphics.Color
import com.volum.core.Action
import com.volum.core.Amp
import com.volum.core.AmpFile
import com.volum.core.Cab
import com.volum.core.Catalog
import com.volum.core.Fixtures
import com.volum.core.Param
import com.volum.core.PreBlock
import com.volum.core.Reducer
import com.volum.design.theme.VoLumColors
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow

class SignalFlowLeftoversTest {
    private fun linear(c: Float): Double =
        if (c <= 0.03928f) c / 12.92 else ((c + 0.055) / 1.055).pow(2.4)

    private fun luminance(color: Color): Double =
        0.2126 * linear(color.red) + 0.7152 * linear(color.green) + 0.0722 * linear(color.blue)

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
        assertTrue("HintCopyColor contrast on Bg ($onBg) must be >= 7.0 (WCAG AAA)", onBg >= 7.0)
        assertTrue("HintCopyColor contrast on SidebarBg ($onSidebar) must be >= 7.0 (WCAG AAA)", onSidebar >= 7.0)
        assertTrue("HintCopyColor contrast on HeroBg ($onHero) must be >= 7.0 (WCAG AAA)", onHero >= 7.0)
        assertTrue("HintCopyColor ($onBg) must be significantly brighter than old CreamDim ($oldDimOnBg)", onBg > oldDimOnBg + 4.0)
    }

    @Test
    fun preCaptureSlotShowsOnlyOnMatchingNamBlock() {
        assertNull("Pitch (Transpose / Octaver) must not show a PRE NAM capture menu", preCaptureSlotFor(PreBlock.PITCH))
        assertNull("Comp must not show a PRE NAM capture menu", preCaptureSlotFor(PreBlock.COMP))
        assertEquals("NAM 1 editor must show only slot 1 capture menu", 1, preCaptureSlotFor(PreBlock.NAM1))
        assertEquals("NAM 2 editor must show only slot 2 capture menu", 2, preCaptureSlotFor(PreBlock.NAM2))
    }

    @Test
    fun transposeCharExcludesRetiredDropAndMapsLegacyZeroToInstant() {
        assertEquals(listOf("INSTANT" to 1.0, "POLY" to 2.0), TransposeCharOptions)
        assertEquals("Legacy DROP (0) displays as INSTANT (index 0)", 0, transposeCharSelectedIndex(0.0))
        assertEquals("INSTANT (1) selects index 0", 0, transposeCharSelectedIndex(1.0))
        assertEquals("POLY (2) selects index 1", 1, transposeCharSelectedIndex(2.0))
    }

    @Test
    fun delayPingPongHidesInReverseModeOnly() {
        assertTrue("Digital delay shows Ping-Pong", showDelayPingPong(0.0))
        assertTrue("Analog delay shows Ping-Pong", showDelayPingPong(1.0))
        assertFalse("Reverse delay hides Ping-Pong", showDelayPingPong(2.0))
    }

    @Test
    fun customAmpCabAvailabilityAndPlayStompAvailabilityMatchDesktop() {
        val noDirect = Fixtures.build("custom_amp_no_direct")
        assertFalse(Reducer.cabSlotAvailable(noDirect.amp, noDirect.rig.channel, Cab.NONE))
        assertTrue(Reducer.cabSlotAvailable(noDirect.amp, noDirect.rig.channel, Cab.G12))
        assertFalse(Reducer.cabSlotAvailable(noDirect.amp, noDirect.rig.channel, Cab.G65))
        assertFalse(Reducer.cabSlotAvailable(noDirect.amp, noDirect.rig.channel, Cab.V30))
        assertFalse(Reducer.cabSlotAvailable(noDirect.amp, noDirect.rig.channel, Cab.CUSTOM_IR))

        val base = Fixtures.build("default")
        assertTrue(playStompAvailable(PreBlock.PITCH, base))
        assertTrue(playStompAvailable(PreBlock.COMP, base))
        assertTrue(playStompAvailable(PreBlock.NAM1, base))
        assertTrue(playStompAvailable(PreBlock.NAM2, base))
        val emptyNam2 = base.copy(rigs = base.rigs + (base.ampId to base.rig.copy(params = base.rig.params + (Param.NAM2_CAPTURE to 0.0))))
        assertFalse("Empty NAM 2 slot must be unavailable in PLAY", playStompAvailable(PreBlock.NAM2, emptyNam2))

        assertEquals("OCT", preCardLabel(PreBlock.PITCH, Fixtures.build("pre_pitch")))
        assertEquals("PITCH", preCardLabel(PreBlock.PITCH, Fixtures.build("pre_pitch_transpose")))
        assertEquals("PITCH", stompLabel(PreBlock.PITCH, Fixtures.build("pre_pitch")))
    }

    @Test
    fun cabSelectionSnapsOffUnavailableSlotsOnChannelAndAmpChange() {
        val cabOnlyCustom = Amp(
            id = "cab_only_custom",
            name = "Cab Only Custom",
            channels = 2,
            custom = true,
            noCabChannels = emptySet(),
            files = listOf(
                AmpFile("ch1-v30.nam", cabSlot = 3, channel = 1),
                AmpFile("ch2-g12.nam", cabSlot = 1, channel = 2),
            ),
        )
        // defaultRig on a cab-only custom amp must snap to its first available real cab (never disabled Cab.NONE).
        assertEquals(Cab.V30, Catalog.defaultRig(cabOnlyCustom).cab)

        val base = Fixtures.build("custom_amp_no_direct")
        val withCabOnly = base.copy(library = base.library.copy(amps = base.library.amps + cabOnlyCustom))

        // Main channel step: Skeleton Key ch 1 has V30; stepping to ch 2 (only G12) must snap to G12.
        val skCh1V30 = Reducer.reduce(Reducer.reduce(base, Action.SelectChannel(0)), Action.SelectCab(Cab.V30))
        assertEquals(Cab.V30, skCh1V30.rig.cab)
        val skCh2 = Reducer.reduce(skCh1V30, Action.SelectChannel(1))
        assertEquals("Main channel step must snap unavailable V30 to G12", Cab.G12, skCh2.rig.cab)

        // Support amp switch & support channel step must also snap unavailable cab slots.
        val supSelected = Reducer.reduce(withCabOnly, Action.SelectSupportAmp(cabOnlyCustom.id))
        assertEquals("SelectSupportAmp must snap to cab-only amp's available V30", Cab.V30, supSelected.rig.support.cab)
        val supCh2 = Reducer.reduce(supSelected, Action.SelectSupportChannel(1))
        assertEquals("SelectSupportChannel must snap unavailable V30 to G12", Cab.G12, supCh2.rig.support.cab)
    }
}
