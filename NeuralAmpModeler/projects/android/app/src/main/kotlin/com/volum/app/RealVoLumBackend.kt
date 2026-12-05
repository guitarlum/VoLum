package com.volum.app

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.media.midi.MidiDeviceInfo
import android.media.midi.MidiManager
import android.media.midi.MidiOutputPort
import android.media.midi.MidiReceiver
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import androidx.core.content.ContextCompat
import com.volum.core.Action
import com.volum.core.AudioDevice
import com.volum.core.EngineBridge
import com.volum.core.InterfaceStatus
import com.volum.core.MidiDevice
import com.volum.core.MidiEvent
import com.volum.core.Param
import com.volum.core.Permission
import com.volum.core.PickKind
import com.volum.core.Telemetry
import com.volum.core.VoLumState
import com.volum.core.VoLumStore
import com.volum.engine.VoLumNativeSession
import java.io.File

/**
 * Production Android backend wiring Signal Flow to:
 * - the real C++ VoLum DSP engine (`:engine`, NAM Core + AudioDSPTools + VoLum PRE/POST/Tuner/Metronome),
 * - Android AAudio full-duplex audio (`AAudioHost`) + `AudioManager` device enumeration & hot-plug,
 * - Android `MidiManager` USB/BLE MIDI input,
 * - Android runtime `RECORD_AUDIO` permission & Storage Access Framework file pickers.
 */
class RealVoLumBackend(
    private val context: Context,
    private val onRequestPermission: () -> Unit,
    private val onOpenAppSettings: () -> Unit,
    private val onPickFiles: (PickKind) -> Unit,
    private val onOpenLink: (String) -> Unit,
    private val onShareLog: (String) -> Unit,
) : EngineBridge, AutoCloseable {

    val resolver = RigAssetResolver(context)
    private val audioManager = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    private val midiManager = context.getSystemService(Context.MIDI_SERVICE) as? MidiManager
    private val mainHandler = Handler(Looper.getMainLooper())

    private val session: VoLumNativeSession
    private var storeRef: VoLumStore? = null
    private var lastResolvedPaths: RigAssetResolver.ResolvedRigPaths? = null
    private var lastLite: Boolean = false
    private var activeMidiPort: MidiOutputPort? = null
    private var activeMidiDevice: android.media.midi.MidiDevice? = null

    private val audioDeviceCallback = object : AudioDeviceCallback() {
        override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>?) {
            refreshHardwareDevices(restartAudio = true)
        }

        override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>?) {
            refreshHardwareDevices(restartAudio = true)
        }
    }

    private val midiDeviceCallback = object : MidiManager.DeviceCallback() {
        override fun onDeviceAdded(device: MidiDeviceInfo?) {
            refreshMidiDevices()
        }

        override fun onDeviceRemoved(device: MidiDeviceInfo?) {
            refreshMidiDevices()
        }
    }

    init {
        val rigsDir = resolver.ensureExtracted()
        session = VoLumNativeSession(rigsDir.absolutePath)
    }

    fun attach(store: VoLumStore) {
        storeRef = store
        refreshHardwareDevices(restartAudio = false)
        refreshMidiDevices()
        // Start AAudio before requesting the initial rig load so models/IRs prepare for the real stream rate & burst.
        startAudioForState(store.current)
        syncAllToNative(store.current, immediateLoad = false)
        audioManager.registerAudioDeviceCallback(audioDeviceCallback, mainHandler)
        midiManager?.registerDeviceCallback(midiDeviceCallback, mainHandler)
    }

    fun onResume() {
        val store = storeRef ?: return
        refreshPermissionState(store)
        if (!session.readTelemetry().audioRunning) {
            startAudioForState(store.current)
        }
    }

    fun onPause() {
        session.stopAudio()
    }

    fun onPermissionResult(granted: Boolean, canAskAgain: Boolean) {
        val store = storeRef ?: return
        val perm = when {
            granted -> Permission.GRANTED
            canAskAgain -> Permission.DENIED
            else -> Permission.DENIED_PERMANENT
        }
        store.updateFromHost { s -> s.copy(audio = s.audio.copy(permission = perm)) }
        startAudioForState(store.current)
    }

    fun setTestInputTone(freqHz: Double, amplitude: Double) {
        session.setTestInputTone(freqHz, amplitude)
    }

    fun processOffline(inMono: FloatArray, outLeft: FloatArray, outRight: FloatArray) {
        session.processOffline(inMono, outLeft, outRight)
    }

    fun syncRigImmediateForTest() {
        val store = storeRef ?: return
        syncAllToNative(store.current, immediateLoad = true)
    }

    override fun handlePlatformAction(state: VoLumState, action: Action, dispatch: (Action) -> Unit): Boolean {
        return when (action) {
            is Action.RequestMicPermission -> {
                onRequestPermission()
                true
            }
            is Action.OpenAppSettings -> {
                onOpenAppSettings()
                true
            }
            is Action.PickFiles -> {
                onPickFiles(action.kind)
                true
            }
            is Action.OpenLink -> {
                onOpenLink(action.url)
                true
            }
            is Action.ShareLog -> {
                val tel = session.readTelemetry()
                val report = buildString {
                    appendLine("VoLum Android Diagnostics")
                    appendLine("Audio running: ${tel.audioRunning} (input=${tel.inputOpen}, xruns=${tel.xrunCount})")
                    appendLine("Sample rate: ${tel.sampleRate} Hz, burst: ${tel.framesPerBurst} frames")
                    appendLine("Frames processed: ${tel.framesProcessed}")
                    appendLine("Loaded NAM: ${tel.loadedMainModel}")
                }
                onShareLog(report)
                true
            }
            is Action.RescanAudio, is Action.ReconnectInterface -> {
                refreshHardwareDevices(restartAudio = true)
                true
            }
            is Action.UseBuiltinInput -> {
                val builtin = enumerateInputs().firstOrNull { !it.usb } ?: enumerateInputs().firstOrNull()
                storeRef?.updateFromHost { s ->
                    s.copy(audio = s.audio.copy(inputId = builtin?.id, status = InterfaceStatus.OK))
                }
                storeRef?.current?.let { startAudioForState(it) }
                true
            }
            else -> false
        }
    }

    override fun onStateChanged(previous: VoLumState, current: VoLumState, action: Action) {
        syncAllToNative(current, immediateLoad = false)

        val audioChanged = previous.audio.inputId != current.audio.inputId ||
            previous.audio.outputId != current.audio.outputId ||
            previous.audio.sampleRate != current.audio.sampleRate ||
            previous.audio.bufferFrames != current.audio.bufferFrames ||
            previous.audio.inputChannel != current.audio.inputChannel ||
            previous.audio.permission != current.audio.permission
        if (audioChanged) {
            startAudioForState(current)
        }

        if (previous.audio.midiDeviceId != current.audio.midiDeviceId) {
            connectMidiDevice(current.audio.midiDeviceId)
        }
    }

    override fun readTelemetry(state: VoLumState, timeMs: Long, energyOverride: Double?): Telemetry {
        val nt = session.readTelemetry()
        if (nt.disconnected && state.audio.status == InterfaceStatus.OK) {
            mainHandler.post {
                storeRef?.updateFromHost { s -> s.copy(audio = s.audio.copy(status = InterfaceStatus.UNPLUGGED)) }
            }
        }
        val inDb = if (nt.inDb <= -119.0) Double.NEGATIVE_INFINITY else nt.inDb
        val outDb = if (nt.outLeftDb <= -119.0) Double.NEGATIVE_INFINITY else nt.outLeftDb
        val outRightDb = if (nt.outRightDb <= -119.0) Double.NEGATIVE_INFINITY else nt.outRightDb
        return Telemetry(
            timeMs = timeMs,
            inDb = inDb,
            outDb = outDb,
            outRightDb = outRightDb,
            energy = energyOverride?.coerceIn(0.0, 1.0) ?: nt.energy,
            pickAgeMs = nt.pickAgeMs,
            tunerNote = if (nt.tunerValid) nt.tunerNote else "-",
            tunerOctave = if (nt.tunerValid) nt.tunerOctave else 0,
            tunerHz = nt.tunerHz,
            tunerCents = nt.tunerCents,
            beat = nt.beat,
            beatPhase = nt.beatPhase,
            muted = nt.muted,
            realEngine = true,
            audioRunning = nt.audioRunning,
            framesProcessed = nt.framesProcessed,
            loadedModelName = nt.loadedMainModel,
        )
    }

    private fun syncAllToNative(state: VoLumState, immediateLoad: Boolean) {
        val params = DoubleArray(Param.entries.size) { i -> state.param(Param.entries[i]) }
        val mainIr = state.library.ir(state.rig.irId)
        val supIr = state.library.ir(state.rig.support.irId)
        val irShaping = doubleArrayOf(
            mainIr?.levelDb ?: 0.0,
            mainIr?.lowCutHz ?: 0.0,
            mainIr?.highCutHz ?: 0.0,
            supIr?.levelDb ?: 0.0,
            supIr?.lowCutHz ?: 0.0,
            supIr?.highCutHz ?: 0.0,
        )
        session.syncParams(
            params = params,
            irShaping = irShaping,
            mainIrEnabled = state.rig.cab == com.volum.core.Cab.CUSTOM_IR,
            supportIrEnabled = state.rig.support.cab == com.volum.core.Cab.CUSTOM_IR,
            outputMode = state.signal.outputMode,
            calibrateInput = state.signal.calibrate,
            calibrationDbu = state.signal.calibrationDbu,
            tunerOpen = state.tunerOpen,
            lite = state.signal.lite,
            metroOn = state.metronome.on,
            metroBpm = state.metronome.bpm,
            metroVolume = state.metronome.volume,
            metroTimeSig = state.metronome.sig.ordinal,
            inputMuted = false,
        )

        val resolved = resolver.resolve(state)
        if (immediateLoad || resolved != lastResolvedPaths || state.signal.lite != lastLite) {
            lastResolvedPaths = resolved
            lastLite = state.signal.lite
            session.loadRig(
                mainNam = resolved.mainNam,
                mainIr = resolved.mainIr,
                supportNam = resolved.supportNam,
                supportIr = resolved.supportIr,
                preNam1 = resolved.preNam1,
                preNam2 = resolved.preNam2,
                lite = state.signal.lite,
                immediate = immediateLoad,
            )
        }
    }

    private fun startAudioForState(state: VoLumState) {
        val hasMicPerm = ContextCompat.checkSelfPermission(context, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED
        val inId = state.audio.inputId?.toIntOrNull() ?: 0
        val outId = state.audio.outputId?.toIntOrNull() ?: 0
        val started = session.startAudio(
            inputDeviceId = inId,
            outputDeviceId = outId,
            sampleRate = state.audio.sampleRate,
            bufferFrames = state.audio.bufferFrames,
            enableInput = hasMicPerm,
            inputChannelIndex = state.audio.inputChannel,
        )
        Log.i(TAG, "AAudio start=$started rate=${state.audio.sampleRate} buf=${state.audio.bufferFrames} micPerm=$hasMicPerm")
    }

    private fun refreshPermissionState(store: VoLumStore) {
        val granted = ContextCompat.checkSelfPermission(context, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED
        if (granted && store.current.audio.permission != Permission.GRANTED) {
            store.updateFromHost { s -> s.copy(audio = s.audio.copy(permission = Permission.GRANTED)) }
        }
    }

    private fun refreshHardwareDevices(restartAudio: Boolean) {
        val store = storeRef ?: return
        val inputs = enumerateInputs()
        val outputs = enumerateOutputs()
        val hasMicPerm = ContextCompat.checkSelfPermission(context, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED
        store.updateFromHost { s ->
            val currentInValid = inputs.any { it.id == s.audio.inputId }
            val currentOutValid = outputs.any { it.id == s.audio.outputId }
            val preferredIn = if (currentInValid) s.audio.inputId else (inputs.firstOrNull { it.usb } ?: inputs.firstOrNull())?.id
            val preferredOut = if (currentOutValid) s.audio.outputId else (outputs.firstOrNull { it.usb } ?: outputs.firstOrNull())?.id
            s.copy(
                audio = s.audio.copy(
                    inputs = inputs,
                    outputs = outputs,
                    inputId = preferredIn,
                    outputId = preferredOut,
                    permission = if (hasMicPerm) Permission.GRANTED else s.audio.permission,
                    status = InterfaceStatus.OK,
                ),
            )
        }
        if (restartAudio) {
            startAudioForState(store.current)
        }
    }

    private fun enumerateInputs(): List<AudioDevice> {
        val infos = audioManager.getDevices(AudioManager.GET_DEVICES_INPUTS)
        val mapped = infos.map { info ->
            val usb = isUsbDevice(info.type)
            val label = buildDeviceLabel(info, isInput = true)
            val chans = info.channelCounts.maxOrNull()?.coerceAtLeast(1) ?: 1
            AudioDevice(info.id.toString(), label, usb = usb, channels = chans)
        }.sortedByDescending { it.usb }
        return mapped.ifEmpty { listOf(AudioDevice("0", "Phone microphone", usb = false, channels = 1)) }
    }

    private fun enumerateOutputs(): List<AudioDevice> {
        val infos = audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
        val mapped = infos.map { info ->
            val usb = isUsbDevice(info.type)
            val label = buildDeviceLabel(info, isInput = false)
            val chans = info.channelCounts.maxOrNull()?.coerceAtLeast(2) ?: 2
            AudioDevice(info.id.toString(), label, usb = usb, channels = chans)
        }.sortedByDescending { it.usb }
        return mapped.ifEmpty { listOf(AudioDevice("0", "Phone speaker", usb = false, channels = 2)) }
    }

    private fun isUsbDevice(type: Int): Boolean =
        type == AudioDeviceInfo.TYPE_USB_DEVICE ||
            type == AudioDeviceInfo.TYPE_USB_HEADSET ||
            type == AudioDeviceInfo.TYPE_USB_ACCESSORY

    private fun buildDeviceLabel(info: AudioDeviceInfo, isInput: Boolean): String {
        val product = info.productName?.toString()?.trim().orEmpty()
        val fallback = when (info.type) {
            AudioDeviceInfo.TYPE_BUILTIN_MIC -> "Phone microphone"
            AudioDeviceInfo.TYPE_BUILTIN_SPEAKER -> "Phone speaker"
            AudioDeviceInfo.TYPE_WIRED_HEADSET, AudioDeviceInfo.TYPE_WIRED_HEADPHONES -> "Wired headset"
            AudioDeviceInfo.TYPE_USB_DEVICE, AudioDeviceInfo.TYPE_USB_HEADSET -> "USB audio interface"
            else -> if (isInput) "Audio input" else "Audio output"
        }
        return if (product.isNotEmpty() && !product.equals("Android", ignoreCase = true)) "$product ($fallback)" else fallback
    }

    private fun refreshMidiDevices() {
        val store = storeRef ?: return
        val mm = midiManager ?: return
        val infos: Collection<MidiDeviceInfo> = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            mm.getDevicesForTransport(MidiManager.TRANSPORT_MIDI_BYTE_STREAM)
        } else {
            @Suppress("DEPRECATION")
            mm.devices.toList()
        }
        val mapped = infos.filter { it.outputPortCount > 0 }.map { info ->
            val name = info.properties.getString(MidiDeviceInfo.PROPERTY_NAME) ?: "MIDI controller ${info.id}"
            val ble = info.type == MidiDeviceInfo.TYPE_BLUETOOTH
            MidiDevice(info.id.toString(), name, ble = ble)
        }
        store.updateFromHost { s ->
            val keep = mapped.any { it.id == s.audio.midiDeviceId }
            s.copy(audio = s.audio.copy(midiDevices = mapped, midiDeviceId = if (keep) s.audio.midiDeviceId else mapped.firstOrNull()?.id))
        }
        store.current.audio.midiDeviceId?.let { connectMidiDevice(it) }
    }

    private fun connectMidiDevice(deviceId: String?) {
        closeMidiPort()
        val id = deviceId?.toIntOrNull() ?: return
        val mm = midiManager ?: return
        val infos: Collection<MidiDeviceInfo> = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            mm.getDevicesForTransport(MidiManager.TRANSPORT_MIDI_BYTE_STREAM)
        } else {
            @Suppress("DEPRECATION")
            mm.devices.toList()
        }
        val info = infos.firstOrNull { it.id == id } ?: return
        mm.openDevice(info, { device ->
            if (device == null) return@openDevice
            activeMidiDevice = device
            val port = device.openOutputPort(0)
            activeMidiPort = port
            port?.connect(object : MidiReceiver() {
                override fun onSend(msg: ByteArray, offset: Int, count: Int, timestamp: Long) {
                    parseMidiBytes(msg, offset, count)
                }
            })
        }, mainHandler)
    }

    private fun parseMidiBytes(msg: ByteArray, offset: Int, count: Int) {
        if (count < 2) return
        val status = msg[offset].toInt() and 0xFF
        val type = status and 0xF0
        val channel = (status and 0x0F) + 1
        val data1 = msg[offset + 1].toInt() and 0x7F
        val event: MidiEvent? = when (type) {
            0xC0 -> MidiEvent.ProgramChange(channel, data1)
            0xB0 -> if (count >= 3) MidiEvent.ControlChange(channel, data1, msg[offset + 2].toInt() and 0x7F) else null
            else -> null
        }
        if (event != null) {
            mainHandler.post { storeRef?.dispatch(Action.Midi(event)) }
        }
    }

    private fun closeMidiPort() {
        runCatching { activeMidiPort?.close() }
        runCatching { activeMidiDevice?.close() }
        activeMidiPort = null
        activeMidiDevice = null
    }

    override fun close() {
        runCatching { audioManager.unregisterAudioDeviceCallback(audioDeviceCallback) }
        runCatching { midiManager?.unregisterDeviceCallback(midiDeviceCallback) }
        closeMidiPort()
        session.close()
    }

    companion object {
        private const val TAG = "RealVoLumBackend"
    }
}
