package com.volum.app

import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.performClick
import androidx.test.ext.junit.runners.AndroidJUnit4
import com.volum.core.Action
import com.volum.core.Catalog
import com.volum.core.Overlay
import com.volum.core.Param
import com.volum.core.PostBlock
import com.volum.core.PreBlock
import com.volum.core.ScreenId
import com.volum.core.VoLumStore
import com.volum.harness.HarnessActivity
import com.volum.harness.tests.SessionHost
import com.volum.harness.tests.hasFeatureId
import com.volum.harness.tests.isVisible
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith

/**
 * Verifies PRE editor capture menus only appear on their matching NAM block:
 * - Pitch (Octaver & Transpose) and Comp show neither NAM capture menu.
 * - NAM 1 shows only the NAM 1 capture menu; NAM 2 shows only the NAM 2 capture menu.
 * - Both capture menus still open their picker and update the slot's capture.
 * - The PRE padlock, POST padlock, and the 4 PRE chain cards above the editor stay present.
 */
@RunWith(AndroidJUnit4::class)
class PreEditorCaptureMenusTest {
    @get:Rule
    val rule = createAndroidComposeRule<HarnessActivity>()

    private fun countNodes(id: String): Int =
        rule.onAllNodes(hasFeatureId(id)).fetchSemanticsNodes(atLeastOneRootRequired = false).size

    private fun assertVisible(id: String, context: String) {
        val nodes = rule.onAllNodes(hasFeatureId(id)).fetchSemanticsNodes(atLeastOneRootRequired = false)
        assertTrue("Expected visible '$id' on $context", nodes.any { it.isVisible() })
    }

    private fun assertPreChainCardsVisible(context: String) {
        listOf("pre.card.pitch", "pre.card.comp", "pre.card.nam1", "pre.card.nam2").forEach { id ->
            assertVisible(id, context)
        }
    }

    @Test
    fun octaverTransposeAndCompHideNamCaptureMenusWhileNamEditorsShowOwnSlot() {
        val host = SessionHost(rule)

        // 1. Octaver on SLO Crunch (reproduces the exact reported state: SLO Crunch + Pitch Octaver).
        val sloStore = VoLumStore.forScreen(ScreenId.BUILD_PRE, "pre_pitch").also { s ->
            val sloCrunch = Catalog.factoryPresets.first { it.name == "SLO Crunch" }
            s.dispatch(Action.LoadPreset(sloCrunch.id))
            s.dispatch(Action.FocusPre(PreBlock.PITCH))
            s.dispatch(Action.SetParam(Param.PITCH_MODE, 1.0))
        }
        host.start(sloStore)
        assertEquals(1.0, host.store.current.param(Param.PITCH_MODE), 1e-6)
        assertEquals("Octaver must not show NAM 1 capture menu", 0, countNodes("pre.nam1.capture"))
        assertEquals("Octaver must not show NAM 2 capture menu", 0, countNodes("pre.nam2.capture"))
        assertVisible("pre.lock", "Octaver")
        assertPreChainCardsVisible("Octaver")

        // 2. Transpose mode on Pitch.
        host.reset(VoLumStore.forScreen(ScreenId.BUILD_PRE, "pre_pitch_transpose"))
        assertEquals(0.0, host.store.current.param(Param.PITCH_MODE), 1e-6)
        assertEquals("Transpose must not show NAM 1 capture menu", 0, countNodes("pre.nam1.capture"))
        assertEquals("Transpose must not show NAM 2 capture menu", 0, countNodes("pre.nam2.capture"))
        assertVisible("pre.lock", "Transpose")
        assertPreChainCardsVisible("Transpose")

        // 3. Comp block.
        host.reset(VoLumStore.forScreen(ScreenId.BUILD_PRE, "pre_comp"))
        assertEquals(PreBlock.COMP, host.store.current.ui.preFocus)
        assertEquals("Comp must not show NAM 1 capture menu", 0, countNodes("pre.nam1.capture"))
        assertEquals("Comp must not show NAM 2 capture menu", 0, countNodes("pre.nam2.capture"))
        assertVisible("pre.lock", "Comp")
        assertPreChainCardsVisible("Comp")

        // 4. NAM 1 editor: only NAM 1 capture menu, and it can pick a capture.
        host.reset(VoLumStore.forScreen(ScreenId.BUILD_PRE, "pre_nam1"))
        assertEquals(PreBlock.NAM1, host.store.current.ui.preFocus)
        assertEquals("NAM 1 editor must show NAM 1 capture menu", 1, countNodes("pre.nam1.capture"))
        assertEquals("NAM 1 editor must not show NAM 2 capture menu", 0, countNodes("pre.nam2.capture"))
        assertVisible("pre.nam1.capture", "NAM 1")
        assertVisible("pre.lock", "NAM 1")
        assertPreChainCardsVisible("NAM 1")

        val nam1Before = host.store.current.param(Param.NAM1_CAPTURE)
        rule.onNode(hasFeatureId("pre.nam1.capture")).performClick()
        rule.waitForIdle()
        assertEquals(Overlay.CaptureMenu(1), host.store.current.ui.top)
        // Pick a different bundled capture (index 0 is Klon=6, index 1 is PettyJohn Myth=3).
        val targetNam1 = if (nam1Before == 6.0) 1 else 0
        rule.onAllNodes(hasFeatureId("pre.capture.select"))[targetNam1].performClick()
        rule.waitForIdle()
        assertNotEquals("Picking a capture in NAM 1 menu must update NAM1_CAPTURE", nam1Before, host.store.current.param(Param.NAM1_CAPTURE), 1e-6)

        // 5. NAM 2 editor: only NAM 2 capture menu, and it can pick a capture.
        host.reset(VoLumStore.forScreen(ScreenId.BUILD_PRE, "pre_nam2"))
        assertEquals(PreBlock.NAM2, host.store.current.ui.preFocus)
        assertEquals("NAM 2 editor must show NAM 2 capture menu", 1, countNodes("pre.nam2.capture"))
        assertEquals("NAM 2 editor must not show NAM 1 capture menu", 0, countNodes("pre.nam1.capture"))
        assertVisible("pre.nam2.capture", "NAM 2")
        assertVisible("pre.lock", "NAM 2")
        assertPreChainCardsVisible("NAM 2")

        val nam2Before = host.store.current.param(Param.NAM2_CAPTURE)
        rule.onNode(hasFeatureId("pre.nam2.capture")).performClick()
        rule.waitForIdle()
        assertEquals(Overlay.CaptureMenu(2), host.store.current.ui.top)
        val targetNam2 = if (nam2Before == 6.0) 1 else 0
        rule.onAllNodes(hasFeatureId("pre.capture.select"))[targetNam2].performClick()
        rule.waitForIdle()
        assertNotEquals("Picking a capture in NAM 2 menu must update NAM2_CAPTURE", nam2Before, host.store.current.param(Param.NAM2_CAPTURE), 1e-6)

        // 6. POST padlock stays intact.
        host.reset(VoLumStore.forScreen(ScreenId.BUILD_POST, "post_delay"))
        assertEquals(PostBlock.DELAY, host.store.current.ui.postFocus)
        assertVisible("post.lock", "POST Delay")
    }
}
