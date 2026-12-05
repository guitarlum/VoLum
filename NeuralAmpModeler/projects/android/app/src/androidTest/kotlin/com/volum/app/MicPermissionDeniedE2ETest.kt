package com.volum.app

import android.Manifest
import android.content.pm.PackageManager
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.performClick
import androidx.core.content.ContextCompat
import androidx.test.ext.junit.runners.AndroidJUnit4
import com.volum.core.Permission
import com.volum.harness.tests.hasFeatureId
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assume.assumeTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith

/**
 * Runs on a fresh install WITHOUT `pm grant RECORD_AUDIO` (P0 #1 regression test):
 * verifies the app never falsely claims [Permission.GRANTED] when mic permission is missing,
 * surfaces the "Fix input" CTA on PLAY, and exposes the "Allow microphone" action (`audio.permission.grant`).
 */
@RunWith(AndroidJUnit4::class)
class MicPermissionDeniedE2ETest {
    @get:Rule
    val rule = createAndroidComposeRule<MainActivity>()

    @Test
    fun freshInstallWithoutMicGrantShowsPermissionRecovery() {
        val activity = rule.activity
        val hasPerm = ContextCompat.checkSelfPermission(activity, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED
        assumeTrue("Test requires RECORD_AUDIO to be ungranted before launch", !hasPerm)

        assertFalse("Mic permission must be ungranted", hasPerm)
        assertEquals(
            "App state must report Permission.DENIED (never GRANTED) when RECORD_AUDIO is missing",
            Permission.DENIED,
            activity.store.current.audio.permission,
        )

        // PLAY shows both the "Fix input" CTA and the header "NO MIC" status pill; tapping opens AudioStatus
        // with the "Allow microphone" action (`audio.permission.grant`).
        rule.onNode(hasFeatureId("audio.input.indicator")).assertExists()
        rule.onAllNodes(hasFeatureId("nav.audio_status.open"))[0].performClick()
        rule.waitForIdle()
        rule.onNode(hasFeatureId("audio.permission.grant")).assertExists()
    }
}
