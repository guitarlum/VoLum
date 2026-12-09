package com.volum.core

import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

/**
 * Connects [VoLumStore] to an audio and platform backend.
 * The Android app wires the real native VoLum C++ DSP + AAudio backend; JVM unit
 * tests and deterministic UI fixture tests default to [FakeEngineBridge].
 */
interface EngineBridge {
    fun onStateChanged(previous: VoLumState, current: VoLumState, action: Action) {}
    fun handlePlatformAction(state: VoLumState, action: Action, dispatch: (Action) -> Unit): Boolean = false
    fun readTelemetry(state: VoLumState, timeMs: Long, energyOverride: Double?): Telemetry
}

/** Deterministic stand-in bridge used only by JVM unit tests and UI capture fixtures. */
object FakeEngineBridge : EngineBridge {
    override fun handlePlatformAction(state: VoLumState, action: Action, dispatch: (Action) -> Unit): Boolean {
        if (action is Action.PickFiles) {
            dispatch(Action.FilesPicked(action.kind, FakeEngine.answerPick(state, action.kind)))
            return true
        }
        return false
    }

    override fun readTelemetry(state: VoLumState, timeMs: Long, energyOverride: Double?): Telemetry =
        FakeEngine.telemetry(state, timeMs, energyOverride)
}

/**
 * The single source of truth the Signal Flow UI renders and dispatches to. Domain
 * state ([state]) changes only through [dispatch] or host hardware callbacks
 * ([updateFromHost]); per-frame engine telemetry ([telemetry]) is a separate flow
 * so meters and art do not recompose the whole UI.
 */
class VoLumStore(
    initial: VoLumState,
    energyOverride: Double? = null,
    private val bridge: EngineBridge = FakeEngineBridge,
) {
    private val _state = MutableStateFlow(initial)
    val state: StateFlow<VoLumState> = _state.asStateFlow()

    var energyOverride: Double? = energyOverride
        set(value) {
            field = value
            tick(_telemetry.value.timeMs)
        }

    private val _telemetry = MutableStateFlow(bridge.readTelemetry(initial, 0, energyOverride))
    val telemetry: StateFlow<Telemetry> = _telemetry.asStateFlow()

    val current: VoLumState get() = _state.value

    fun dispatch(action: Action) {
        val before = _state.value
        if (bridge.handlePlatformAction(before, action, ::dispatch)) {
            return
        }
        var after = before
        _state.update { s ->
            after = Reducer.reduce(s, action)
            after
        }
        bridge.onStateChanged(before, after, action)
        tick(_telemetry.value.timeMs)
    }

    /** Applies an external host/hardware update (audio/MIDI hot-plug, permission, SAF import). */
    fun updateFromHost(transform: (VoLumState) -> VoLumState) {
        _state.update(transform)
        tick(_telemetry.value.timeMs)
    }

    fun tick(timeMs: Long) {
        _telemetry.value = bridge.readTelemetry(_state.value, timeMs, energyOverride)
    }

    companion object {
        fun forScreen(screen: ScreenId, fixture: String = ScreenRegistry.spec(screen).fixture): VoLumStore {
            val f = Fixtures.spec(fixture)
            return VoLumStore(ScreenRegistry.place(f.build(), screen), f.energy)
        }
    }
}
