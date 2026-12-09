package com.volum.app

import android.content.pm.PackageManager
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.performClick
import androidx.test.ext.junit.runners.AndroidJUnit4
import com.volum.core.Action
import com.volum.core.Cab
import com.volum.core.ConfirmKind
import com.volum.core.CustomIds
import com.volum.core.NamePurpose
import com.volum.core.Overlay
import com.volum.core.Param
import com.volum.core.PickKind
import com.volum.core.PickedFile
import com.volum.core.Section
import com.volum.core.View
import com.volum.harness.FeatureIdsKey
import com.volum.harness.tests.hasFeatureId
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith

/**
 * End-to-end instrumented tests against the REAL promoted Signal Flow MainActivity
 * wired to the real VoLum C++ DSP engine and Android AAudio host (never FakeEngine).
 */
@RunWith(AndroidJUnit4::class)
class RealEngineAndLeftoversE2ETest {
    @get:Rule
    val rule = createAndroidComposeRule<MainActivity>()

    @Test
    fun realEngineRunsAudioProcessesNamAndDrivesBuildAndPlay() {
        val activity = rule.activity
        val store = activity.store

        // 0. Production APK must not ship the shootout FakeEngine-backed CaptureActivity.
        @Suppress("DEPRECATION")
        val pkgInfo = activity.packageManager.getPackageInfo(activity.packageName, PackageManager.GET_ACTIVITIES)
        val activities = pkgInfo.activities?.map { it.name }.orEmpty()
        assertFalse(
            "Production APK must not export FakeEngine-backed CaptureActivity: $activities",
            activities.any { it.endsWith(".CaptureActivity") },
        )

        // 1. Feed a phase-continuous 220 Hz test guitar signal into the live AAudio callback
        // and let background extraction + the REAL async loader thread load the active rig.
        rule.runOnIdle {
            activity.backend.setTestInputTone(220.0, 0.25)
        }
        rule.waitUntil(timeoutMillis = 25_000) {
            store.tick(0)
            val t = store.telemetry.value
            t.realEngine &&
                t.audioRunning &&
                t.framesProcessed > 1024 &&
                t.loadedModelName.endsWith(".nam") &&
                t.outDb > -60.0 &&
                t.energy > 0.05
        }

        val initialTel = store.telemetry.value
        assertTrue("App must run on the real native engine", initialTel.realEngine)
        assertTrue("AAudio host must be running", initialTel.audioRunning)
        assertTrue("AAudio callback must advance frames", initialTel.framesProcessed > 1024)
        assertTrue("Real bundled .nam rig must be loaded", initialTel.loadedModelName.endsWith(".nam"))
        assertTrue("Real NAM rig output (${initialTel.outDb} dBFS) must be audible", initialTel.outDb > -60.0)
        assertTrue("Real telemetry energy (${initialTel.energy}) must respond to live audio", initialTel.energy > 0.05)

        // 2. Drive PLAY -> next sound -> toggle stomp -> verify real async loader switches .nam capture.
        val firstModel = initialTel.loadedModelName
        rule.onNode(hasFeatureId("play.sound.next")).performClick()
        rule.waitForIdle()
        rule.waitUntil(timeoutMillis = 25_000) {
            store.tick(0)
            val m = store.telemetry.value.loadedModelName
            m.endsWith(".nam") && m != firstModel
        }
        val secondModel = store.telemetry.value.loadedModelName
        assertNotEquals("Switching to another amp's sound must load a different .nam capture", firstModel, secondModel)

        val delayBefore = store.current.on(Param.DELAY_ON)
        rule.onNode(hasFeatureId("play.stomp.delay")).performClick()
        rule.waitForIdle()
        assertNotEquals("PLAY stomp must toggle Delay", delayBefore, store.current.on(Param.DELAY_ON))

        // 3. Drive BUILD -> PRE -> AMP -> POST surfaces.
        rule.onNode(hasFeatureId("nav.view.build")).performClick()
        rule.waitForIdle()
        assertEquals(View.BUILD, store.current.ui.view)

        rule.onNode(hasFeatureId("nav.section.pre")).performClick()
        rule.waitForIdle()
        assertEquals(Section.PRE, store.current.ui.section)
        assertEquals(
            "Octaver editor on SLO Crunch must not show NAM 1 capture menu",
            0,
            rule.onAllNodes(hasFeatureId("pre.nam1.capture")).fetchSemanticsNodes(atLeastOneRootRequired = false).size,
        )
        assertEquals(
            "Octaver editor on SLO Crunch must not show NAM 2 capture menu",
            0,
            rule.onAllNodes(hasFeatureId("pre.nam2.capture")).fetchSemanticsNodes(atLeastOneRootRequired = false).size,
        )
        assertEquals(
            "PRE padlock must stay visible on Octaver",
            1,
            rule.onAllNodes(hasFeatureId("pre.lock")).fetchSemanticsNodes(atLeastOneRootRequired = false).size,
        )
        rule.onNode(hasFeatureId("pre.card.nam1")).performClick()
        rule.waitForIdle()
        assertEquals(
            "NAM 1 editor must show only NAM 1 capture menu",
            1,
            rule.onAllNodes(hasFeatureId("pre.nam1.capture")).fetchSemanticsNodes(atLeastOneRootRequired = false).size,
        )
        assertEquals(
            "NAM 1 editor must not show NAM 2 capture menu",
            0,
            rule.onAllNodes(hasFeatureId("pre.nam2.capture")).fetchSemanticsNodes(atLeastOneRootRequired = false).size,
        )

        rule.onNode(hasFeatureId("nav.section.post")).performClick()
        rule.waitForIdle()
        assertEquals(Section.POST, store.current.ui.section)

        rule.onNode(hasFeatureId("nav.section.amp")).performClick()
        rule.waitForIdle()
        assertEquals(Section.AMP, store.current.ui.section)

        // 4. Verify TalkBack / semantics traversal order in BUILD Editor is natural Left -> Right.
        val allNodes = rule.onAllNodes(hasFeatureId("amp.hero").or(hasFeatureId("amp.channel")))
            .fetchSemanticsNodes(atLeastOneRootRequired = true)
        val heroIdx = allNodes.indexOfFirst { "amp.hero" in it.config[FeatureIdsKey] }
        val chanIdx = allNodes.indexOfFirst { "amp.channel" in it.config[FeatureIdsKey] }
        assertTrue("amp.hero and amp.channel must both be visible on BUILD AMP", heroIdx >= 0 && chanIdx >= 0)
        assertTrue(
            "Left-pane amp.hero (index=$heroIdx) must precede right-pane amp.channel (index=$chanIdx) for TalkBack LTR order",
            heroIdx < chanIdx,
        )
        assertTrue(
            "amp.hero must sit to the left of amp.channel visually too",
            allNodes[heroIdx].boundsInRoot.left < allNodes[chanIdx].boundsInRoot.left,
        )

        // 5. Verify MIDI-clear confirmation dialog on Settings -> MIDI tab (cancel preserves, accept clears).
        rule.onNode(hasFeatureId("nav.settings.open")).performClick()
        rule.waitForIdle()
        rule.onNode(hasFeatureId("settings.tab.midi")).performClick()
        rule.waitForIdle()
        assertTrue(0 in store.current.library.sounds)

        rule.onAllNodes(hasFeatureId("midi.slot.clear"))[0].performClick()
        rule.waitForIdle()
        assertEquals(ConfirmKind.CLEAR_SOUND, store.current.ui.confirm?.kind)
        assertTrue("Program 000 must still exist until confirmed", 0 in store.current.library.sounds)

        rule.onNode(hasFeatureId("dialog.confirm.cancel")).performClick()
        rule.waitForIdle()
        assertNull(store.current.ui.confirm)
        assertTrue("Cancel must keep program 000 intact", 0 in store.current.library.sounds)

        rule.onAllNodes(hasFeatureId("midi.slot.clear"))[0].performClick()
        rule.waitForIdle()
        rule.onNode(hasFeatureId("dialog.confirm.accept")).performClick()
        rule.waitForIdle()
        assertNull(store.current.ui.confirm)
        assertFalse("Accepting confirmation must clear program 000", 0 in store.current.library.sounds)

        // 6. Close Settings, open Tuner, feed 110 Hz (A2) through live AAudio callback, verify real YIN tuner & mute.
        rule.onNode(hasFeatureId("settings.close")).performClick()
        rule.waitForIdle()
        rule.runOnIdle { activity.backend.setTestInputTone(110.0, 0.25) }
        rule.onNode(hasFeatureId("nav.tuner.open")).performClick()
        rule.waitForIdle()

        rule.waitUntil(timeoutMillis = 10_000) {
            store.tick(0)
            val t = store.telemetry.value
            t.muted && t.tunerNote == "A" && t.tunerOctave == 2
        }
        val tunerTel = store.telemetry.value
        assertTrue("Tuner open must mute output", tunerTel.muted)
        assertEquals("Real YIN tuner must detect A2", "A", tunerTel.tunerNote)
        assertEquals("Real YIN tuner must detect octave 2", 2, tunerTel.tunerOctave)
        assertNotNull(rule.onAllNodesWithText("A").fetchSemanticsNodes().firstOrNull())

        // 7. Verify P0 #4 (custom IR ID resolution) and P1 #9 (fake-host actions do not inject fake BLE/updates).
        rule.runOnIdle {
            val irFile = File(activity.backend.resolver.customDir, "E2E_CustomCab.wav").apply {
                parentFile?.mkdirs()
                writeBytes(ByteArray(64) { 1 })
            }
            val irId = CustomIds.irId(irFile.name, 64)
            activity.backend.resolver.registerCustomIr(irId, irFile)
            store.dispatch(Action.FilesPicked(PickKind.IR_FILES, listOf(PickedFile(irFile.name, 64, valid = true))))
            store.dispatch(Action.SelectIr(irId))
            val resolved = activity.backend.resolver.resolve(store.current)
            assertEquals("Selected custom IR must resolve to the exact on-disk WAV path", irFile.absolutePath, resolved.mainIr)
            assertEquals(Cab.CUSTOM_IR, store.current.rig.cab)

            store.dispatch(Action.ScanBleMidi)
            assertFalse("Production ScanBleMidi must not inject FakeEngine FS-1 BLE", store.current.audio.midiDevices.any { it.name == "FS-1 BLE" })
            store.dispatch(Action.CheckUpdatesNow)
            assertNull("Production CheckUpdatesNow must not inject fake 1.4.0 update", store.current.update.available)

            // 8. Save a user preset & flush persistence before recreating Activity (P0 #5).
            store.dispatch(Action.SetParam(Param.TREBLE, 7.7))
            store.dispatch(Action.Open(Overlay.NameDialog(NamePurpose.SAVE_PRESET, "Persisted E2E Preset")))
            store.dispatch(Action.CommitName)
            activity.backend.setTestInputTone(0.0, 0.0)
        }
        rule.waitForIdle()

        // Recreate Activity and verify saved user preset & rig params survived!
        rule.activityRule.scenario.recreate()
        rule.waitForIdle()
        val recreatedStore = rule.activity.store
        assertTrue(
            "Saved user preset must persist across Activity recreation",
            recreatedStore.current.library.presets.any { !it.factory && it.name == "Persisted E2E Preset" },
        )
        assertEquals(7.7, recreatedStore.current.param(Param.TREBLE), 1e-6)
    }
}
