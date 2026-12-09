package com.volum.app

import androidx.compose.ui.semantics.SemanticsProperties
import androidx.compose.ui.semantics.getOrNull
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.performClick
import androidx.test.ext.junit.runners.AndroidJUnit4
import com.volum.core.Action
import com.volum.core.Cab
import com.volum.core.Catalog
import com.volum.core.Param
import com.volum.core.PostBlock
import com.volum.core.PreBlock
import com.volum.core.Reducer
import com.volum.core.ScreenId
import com.volum.core.Section
import com.volum.core.View
import com.volum.core.VoLumStore
import com.volum.harness.HarnessActivity
import com.volum.harness.tests.SessionHost
import com.volum.harness.tests.hasFeatureId
import com.volum.harness.tests.isVisible
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith

/**
 * Desktop-parity UI regression suite covering every BUILD block and PLAY:
 * - Pitch Transpose CHARACTER hides retired DROP (INSTANT / POLY only).
 * - Delay hides PING-PONG in REVERSE mode (shown in DIGITAL / ANALOG).
 * - PRE / POST padlocks and store-to-amp arrows live in the top chain strip
 *   (accessible from PRE, AMP, and POST; never duplicated inside block editors).
 * - Dual Amp toggle chip stays rendered in Dual Amp mode so Dual Amp can be turned off.
 * - Custom amp cab row disables No Cab and empty cab slots when the channel has no capture.
 * - PLAY disables empty NAM 1 / NAM 2 stomps and renders both MAIN + SUPPORT art in Dual Amp.
 */
@RunWith(AndroidJUnit4::class)
class DesktopParityUiTest {
    @get:Rule
    val rule = createAndroidComposeRule<HarnessActivity>()

    private fun countNodes(id: String): Int =
        rule.onAllNodes(hasFeatureId(id)).fetchSemanticsNodes(atLeastOneRootRequired = false).size

    private fun node(id: String) =
        rule.onAllNodes(hasFeatureId(id)).fetchSemanticsNodes(atLeastOneRootRequired = false).first()

    @Test
    fun pitchTransposeHidesRetiredDropOption() {
        val host = SessionHost(rule)
        host.start(VoLumStore.forScreen(ScreenId.BUILD_PRE, "pre_pitch_transpose"))

        assertEquals(
            "Transpose CHARACTER picker must not show retired DROP option",
            0,
            rule.onAllNodesWithText("DROP", ignoreCase = true).fetchSemanticsNodes(atLeastOneRootRequired = false).size,
        )
        assertEquals(1, countNodes("pre.pitch.char.instant"))
        assertEquals(1, countNodes("pre.pitch.char.poly"))

        rule.onNode(hasFeatureId("pre.pitch.char.poly")).performClick()
        rule.waitForIdle()
        assertEquals(2.0, host.store.current.param(Param.PITCH_CHAR), 1e-6)

        rule.onNode(hasFeatureId("pre.pitch.char.instant")).performClick()
        rule.waitForIdle()
        assertEquals(1.0, host.store.current.param(Param.PITCH_CHAR), 1e-6)
    }

    @Test
    fun delayHidesPingPongInReverseModeOnly() {
        val host = SessionHost(rule)
        host.start(VoLumStore.forScreen(ScreenId.BUILD_POST, "post_delay"))
        assertEquals("Digital delay must show PING-PONG", 1, countNodes("post.delay.pingpong"))
        assertEquals("Digital delay must show TEMPO SYNC", 1, countNodes("post.delay.sync"))

        host.reset(VoLumStore.forScreen(ScreenId.BUILD_POST, "post_delay_analog"))
        assertEquals("Analog delay must show PING-PONG", 1, countNodes("post.delay.pingpong"))

        host.reset(VoLumStore.forScreen(ScreenId.BUILD_POST, "post_delay_reverse"))
        assertEquals("Reverse delay must hide PING-PONG", 0, countNodes("post.delay.pingpong"))
        assertEquals("Reverse delay must keep TEMPO SYNC", 1, countNodes("post.delay.sync"))
    }

    @Test
    fun sectionPadlocksLiveInChainStripNotBlockEditorAndWorkFromAmp() {
        val host = SessionHost(rule)
        host.start(VoLumStore.forScreen(ScreenId.BUILD_PRE, "pre_pitch"))

        assertEquals("Exactly one PRE padlock must exist on BUILD", 1, countNodes("pre.lock"))
        assertEquals("Exactly one POST padlock must exist on BUILD", 1, countNodes("post.lock"))

        val pitchCardBounds = node("pre.card.pitch").boundsInRoot
        val preLockBounds = node("pre.lock").boundsInRoot
        val postLockBounds = node("post.lock").boundsInRoot
        assertTrue(
            "PRE padlock (bottom=${preLockBounds.bottom}) must sit in the top chain strip (<= ${pitchCardBounds.bottom + 8f}), not inside the Octaver editor",
            preLockBounds.bottom <= pitchCardBounds.bottom + 8f,
        )
        assertTrue(
            "POST padlock (bottom=${postLockBounds.bottom}) must sit in the top chain strip (<= ${pitchCardBounds.bottom + 8f})",
            postLockBounds.bottom <= pitchCardBounds.bottom + 8f,
        )

        // Both padlocks must also be accessible directly from BUILD -> AMP (just like desktop quiet blocks).
        host.reset(VoLumStore.forScreen(ScreenId.BUILD_AMP, "default"))
        assertEquals("PRE padlock must be visible from BUILD AMP", 1, countNodes("pre.lock"))
        assertEquals("POST padlock must be visible from BUILD AMP", 1, countNodes("post.lock"))
        assertNull(host.store.current.locks.pre)
        rule.onNode(hasFeatureId("pre.lock")).performClick()
        rule.waitForIdle()
        assertNotNull("Tapping PRE padlock from AMP must lock PRE", host.store.current.locks.pre)

        assertNull(host.store.current.locks.post)
        rule.onNode(hasFeatureId("post.lock")).performClick()
        rule.waitForIdle()
        assertNotNull("Tapping POST padlock from AMP must lock POST", host.store.current.locks.post)

        // Store-to-amp arrows also live in the chain strip when locked & dirty.
        host.reset(VoLumStore.forScreen(ScreenId.BUILD_PRE, "pre_locked_differs"))
        val preStoreBounds = node("pre.store").boundsInRoot
        val preCardBounds = node("pre.card.pitch").boundsInRoot
        assertTrue(
            "PRE store button must sit in the top chain strip",
            preStoreBounds.bottom <= preCardBounds.bottom + 8f,
        )
        rule.onNode(hasFeatureId("pre.store")).performClick()
        rule.waitForIdle()
        assertFalse(Reducer.lockDiffers(host.store.current, Section.PRE))
    }

    @Test
    fun dualAmpChipStaysVisibleInDualModeAndTurnsDualAmpOff() {
        val host = SessionHost(rule)
        host.start(VoLumStore.forScreen(ScreenId.BUILD_AMP, "dual_amp"))

        assertTrue("Fixture must start with Dual Amp ON", host.store.current.dual)
        assertEquals("Dual Amp chip must remain visible when Dual Amp is ON", 1, countNodes("dual.toggle"))
        assertTrue("Dual Amp chip must be visible", node("dual.toggle").isVisible())

        rule.onNode(hasFeatureId("dual.toggle")).performClick()
        rule.waitForIdle()
        assertFalse("Clicking Dual Amp chip while ON must turn Dual Amp OFF", host.store.current.dual)
    }

    @Test
    fun customAmpCabRowDisablesUnavailableNoCabAndEmptySlots() {
        val host = SessionHost(rule)
        host.start(VoLumStore.forScreen(ScreenId.BUILD_AMP, "custom_amp_no_direct"))

        // Channel 2 on Monomyth Skeleton Key has only G12 (slot 1); no DIRECT (No Cab), G65, or V30.
        assertEquals(Cab.G12, host.store.current.rig.cab)
        assertNotNull(
            "No Cab must be disabled on a channel without a DIRECT capture",
            node("amp.cab.none").config.getOrNull(SemanticsProperties.Disabled),
        )
        assertNotNull(
            "Empty custom cab slot G65 must be disabled",
            node("amp.cab.g65").config.getOrNull(SemanticsProperties.Disabled),
        )
        assertNotNull(
            "Empty custom cab slot V30 must be disabled",
            node("amp.cab.v30").config.getOrNull(SemanticsProperties.Disabled),
        )
        assertNull(
            "Captured custom cab slot G12 must stay enabled",
            node("amp.cab.g12").config.getOrNull(SemanticsProperties.Disabled),
        )

        // Dispatching SelectCab for an unavailable slot must also be refused by the reducer.
        host.store.dispatch(Action.SelectCab(Cab.NONE))
        assertEquals(Cab.G12, host.store.current.rig.cab)
        host.store.dispatch(Action.SelectCab(Cab.V30))
        assertEquals(Cab.G12, host.store.current.rig.cab)

        // Stepping from ch 1 (where V30 exists) back to ch 2 (only G12) must snap cab off V30 to G12.
        host.store.dispatch(Action.SelectChannel(0))
        host.store.dispatch(Action.SelectCab(Cab.V30))
        rule.waitForIdle()
        assertEquals(Cab.V30, host.store.current.rig.cab)
        host.store.dispatch(Action.SelectChannel(1))
        rule.waitForIdle()
        assertEquals("Stepping to channel 2 must snap unavailable V30 to G12", Cab.G12, host.store.current.rig.cab)
        assertNotNull(
            "Disabled V30 slot must not remain selected on channel 2",
            node("amp.cab.v30").config.getOrNull(SemanticsProperties.Disabled),
        )
        assertEquals(false, node("amp.cab.v30").config.getOrNull(SemanticsProperties.Selected))
        assertEquals(true, node("amp.cab.g12").config.getOrNull(SemanticsProperties.Selected))
    }

    @Test
    fun playDisablesEmptyNamStompsAndShowsDualAmpStage() {
        val host = SessionHost(rule)

        // SLO Crunch has NAM 1 = Klon (filled) and NAM 2 = Empty (0).
        val sloPlay = VoLumStore.forScreen(ScreenId.PLAY, "default").also { s ->
            val slo = Catalog.factoryPresets.first { it.name == "SLO Crunch" }
            s.dispatch(Action.LoadPreset(slo.id))
            s.dispatch(Action.SetView(View.PLAY))
        }
        host.start(sloPlay)

        assertNull(
            "Filled NAM 1 stomp must stay enabled in PLAY",
            node("play.stomp.nam1").config.getOrNull(SemanticsProperties.Disabled),
        )
        assertNotNull(
            "Empty NAM 2 stomp must be disabled in PLAY",
            node("play.stomp.nam2").config.getOrNull(SemanticsProperties.Disabled),
        )
        val nam2Before = host.store.current.on(Param.NAM2_ON)
        rule.onNode(hasFeatureId("play.stomp.nam2")).performClick()
        rule.waitForIdle()
        assertEquals("Tapping empty NAM 2 stomp must not toggle it", nam2Before, host.store.current.on(Param.NAM2_ON))

        // Dual Amp on PLAY must show both MAIN and SUPPORT panels side by side.
        val dualPlay = VoLumStore.forScreen(ScreenId.BUILD_AMP, "dual_amp").also { s ->
            s.dispatch(Action.SetView(View.PLAY))
        }
        host.reset(dualPlay)
        assertEquals(
            "PLAY stage in Dual Amp must label MAIN panel",
            1,
            rule.onAllNodesWithText("MAIN - THC Sunset").fetchSemanticsNodes(atLeastOneRootRequired = false).size,
        )
        assertEquals(
            "PLAY stage in Dual Amp must label SUPPORT panel",
            1,
            rule.onAllNodesWithText("SUPPORT - Soldano SLO100").fetchSemanticsNodes(atLeastOneRootRequired = false).size,
        )
    }
}
