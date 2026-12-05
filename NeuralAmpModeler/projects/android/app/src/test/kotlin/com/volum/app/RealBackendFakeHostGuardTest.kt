package com.volum.app

import com.volum.core.Action
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Verifies every Action whose Reducer branch relies on `FakeHostConfig` or `FakeEngine`
 * is explicitly intercepted in production by [RealVoLumBackend].
 */
class RealBackendFakeHostGuardTest {
    @Test
    fun everyFakeHostReducerActionIsInterceptedInProduction() {
        val requiredInterceptions = setOf(
            Action.RequestMicPermission::class,
            Action.OpenAppSettings::class,
            Action.RescanAudio::class,
            Action.ReconnectInterface::class,
            Action.UseBuiltinInput::class,
            Action.ScanBleMidi::class,
            Action.CheckUpdatesNow::class,
            Action.PickFiles::class,
            Action.OpenLink::class,
            Action.ShareLog::class,
        )
        for (cls in requiredInterceptions) {
            assertTrue(
                "Action ${cls.simpleName} must be intercepted by RealVoLumBackend instead of falling through to FakeHostConfig",
                cls in RealVoLumBackend.INTERCEPTED_FAKE_HOST_ACTIONS,
            )
        }
    }
}
