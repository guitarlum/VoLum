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
import com.volum.core.AppStateCodec
import com.volum.core.AtomicStateFile
import com.volum.core.AudioDevice
import com.volum.core.AudioDevicePolicy
import com.volum.core.Banner
import com.volum.core.BannerKind
import com.volum.core.EngineBridge
import com.volum.core.InterfaceStatus
import com.volum.core.MidiByteStreamFramer
import com.volum.core.MidiDevice
import com.volum.core.Overlay
import com.volum.core.PackCodec
import com.volum.core.Param
import com.volum.core.Permission
import com.volum.core.PickKind
import com.volum.core.PickedFile
import com.volum.core.Telemetry
import com.volum.core.VoLumState
import com.volum.core.VoLumStore
import com.volum.engine.VoLumNativeSession
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong

/**
 * Production Android backend wiring Signal Flow to:
 * - the real C++ VoLum DSP engine (`:engine`, NAM Core + AudioDSPTools + VoLum PRE/POST/Tuner/Metronome),
 * - Android AAudio full-duplex audio (`AAudioHost`) + safe USB hot-plug policy (`AudioDevicePolicy`),
 * - Android `MidiManager` USB/BLE MIDI input with full stateful byte-stream framing (`MidiByteStreamFramer`),
 * - Non-blocking background rig extraction, JSON state persistence, and real Pack export/import,
 * - Android runtime `RECORD_AUDIO` permission & Storage Access Framework file pickers.
 */
class RealVoLumBackend(
    private val context: Context,
    private val onRequestPermission: () -> Unit,
    private val onOpenAppSettings: () -> Unit,
    private val onPickFiles: (PickKind) -> Unit,
    private val onCreatePack: () -> Unit,
    private val onOpenPack: () -> Unit,
    private val onOpenLink: (String) -> Unit,
    private val onShareLog: (String) -> Unit,
) : EngineBridge, AutoCloseable {

    val resolver = RigAssetResolver(context)
    val ioExecutor = Executors.newSingleThreadExecutor { r -> Thread(r, "volum-io").apply { isDaemon = true } }

    private val audioManager = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    private val midiManager = context.getSystemService(Context.MIDI_SERVICE) as? MidiManager
    private val mainHandler = Handler(Looper.getMainLooper())
    private val prefs = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
    private val stateStore = AtomicStateFile(File(context.filesDir, STATE_FILE_NAME))

    // Never extract 77 MB of rigs synchronously on the main thread in init.
    private val session: VoLumNativeSession = VoLumNativeSession(resolver.rigsRoot.absolutePath)
    private var storeRef: VoLumStore? = null
    private var lastResolvedPaths: RigAssetResolver.ResolvedRigPaths? = null
    private var lastLite: Boolean = false
    private var activeMidiPort: MidiOutputPort? = null
    private var activeMidiDevice: android.media.midi.MidiDevice? = null
    private val midiConnectGen = AtomicLong(0L)
    private val closed = AtomicBoolean(false)

    private var disconnectHandled: Boolean = false
    private var lastMainLoadFailCount: Long = 0L
    private var pendingDecodedPack: PackCodec.DecodedPack? = null
    private val persistRunnable = Runnable { persistStateAsync() }

    private val audioDeviceCallback = object : AudioDeviceCallback() {
        override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>?) {
            refreshHardwareDevices(isInitialAttach = false, forceRestart = false)
        }

        override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>?) {
            refreshHardwareDevices(isInitialAttach = false, forceRestart = false)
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

    fun hasMicPermission(): Boolean =
        ContextCompat.checkSelfPermission(context, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED

    fun isMicDeniedPermanent(): Boolean = prefs.getBoolean(KEY_MIC_DENIED_PERM, false)

    fun loadPersistedState(base: VoLumState): VoLumState {
        val decoded = stateStore.readWithBackupFallback { json ->
            AppStateCodec.decode(json, base, fileExists = { File(it).isFile })
        } ?: return base
        resolver.restoreCustomPaths(decoded.second)
        return decoded.first
    }

    fun attach(store: VoLumStore) {
        storeRef = store
        refreshHardwareDevices(isInitialAttach = true, forceRestart = false)
        refreshMidiDevices()
        syncAllToNative(store.current)

        audioManager.registerAudioDeviceCallback(audioDeviceCallback, mainHandler)
        midiManager?.registerDeviceCallback(midiDeviceCallback, mainHandler)

        // Extract bundled rigs off the main thread on cold install or app upgrade.
        val startingAmp = store.current.amp
        ioExecutor.execute {
            if (closed.get()) return@execute
            if (!resolver.isExtracted()) {
                runCatching { resolver.extractPriorityAmp(startingAmp) }
                mainHandler.post {
                    if (!closed.get()) {
                        lastResolvedPaths = null
                        storeRef?.current?.let { syncAllToNative(it) }
                    }
                }
                runCatching { resolver.ensureExtracted() }
                mainHandler.post {
                    if (!closed.get()) {
                        lastResolvedPaths = null
                        storeRef?.current?.let { syncAllToNative(it) }
                    }
                }
            }
        }
    }

    fun onResume() {
        val store = storeRef ?: return
        val granted = hasMicPermission()
        if (granted && isMicDeniedPermanent()) {
            prefs.edit().putBoolean(KEY_MIC_DENIED_PERM, false).apply()
        }
        val expectedPerm = AudioDevicePolicy.resolvePermission(granted, isMicDeniedPermanent())
        if (store.current.audio.permission != expectedPerm) {
            store.updateFromHost { s -> s.copy(audio = s.audio.copy(permission = expectedPerm)) }
        }
        val tel = session.readTelemetry()
        if (!tel.audioRunning && store.current.audio.status != InterfaceStatus.UNPLUGGED) {
            disconnectHandled = false
            startAudioForState(store.current)
        }
    }

    fun onPause() {
        mainHandler.removeCallbacks(persistRunnable)
        flushPersistSync()
        session.stopAudio()
    }

    fun onPermissionResult(granted: Boolean, canAskAgain: Boolean) {
        val store = storeRef ?: return
        val permDeniedPermanent = !granted && !canAskAgain
        prefs.edit().putBoolean(KEY_MIC_DENIED_PERM, permDeniedPermanent).apply()
        val perm = AudioDevicePolicy.resolvePermission(granted, permDeniedPermanent)
        store.updateFromHost { s -> s.copy(audio = s.audio.copy(permission = perm)) }
        if (store.current.audio.status != InterfaceStatus.UNPLUGGED) {
            startAudioForState(store.current)
        }
    }

    fun onPackOpened(fileName: String, json: String) {
        val store = storeRef ?: return
        val (preview, decoded) = PackCodec.previewPack(store.current, fileName, json)
        pendingDecodedPack = decoded
        store.updateFromHost { s ->
            val withBanner = if (preview.damaged) {
                s.copy(ui = s.ui.copy(banner = Banner(BannerKind.ERROR, "This Pack is damaged. Nothing was changed.")))
            } else {
                s
            }
            val stack = withBanner.ui.overlays
            val nextOverlays = if (stack.lastOrNull() is Overlay.PackImport) stack.dropLast(1) + Overlay.PackImport else stack + Overlay.PackImport
            withBanner.copy(packImport = preview, ui = withBanner.ui.copy(overlays = nextOverlays))
        }
    }

    fun onPackSaved(fileName: String, ok: Boolean) {
        val store = storeRef ?: return
        if (ok) {
            store.dispatch(Action.FilesPicked(PickKind.PACK_SAVE, listOf(PickedFile(fileName, bytes = 1, valid = true))))
        } else {
            store.updateFromHost { s ->
                s.copy(ui = s.ui.copy(banner = Banner(BannerKind.ERROR, "Could not save Pack file.")))
            }
        }
    }

    fun setTestInputTone(freqHz: Double, amplitude: Double) {
        session.setTestInputTone(freqHz, amplitude)
    }

    fun schedulePersist() {
        mainHandler.removeCallbacks(persistRunnable)
        mainHandler.postDelayed(persistRunnable, 250L)
    }

    private fun persistStateAsync() {
        val snap = storeRef?.current ?: return
        val paths = resolver.exportCustomPaths()
        val gen = stateStore.nextGeneration()
        ioExecutor.execute {
            writeStateAtomically(gen, snap, paths)
        }
    }

    fun flushPersistSync() {
        val snap = storeRef?.current ?: return
        val paths = resolver.exportCustomPaths()
        val gen = stateStore.nextGeneration()
        writeStateAtomically(gen, snap, paths)
    }

    private fun writeStateAtomically(gen: Long, state: VoLumState, paths: com.volum.core.CustomFilePaths) {
        runCatching {
            val encoded = AppStateCodec.encode(state, paths)
            stateStore.write(gen, encoded)
        }.onFailure { err ->
            Log.w(TAG, "Failed to persist VoLum state: ${err.message}")
        }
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
                when (action.kind) {
                    PickKind.PACK_SAVE -> onCreatePack()
                    PickKind.PACK_OPEN -> onOpenPack()
                    else -> onPickFiles(action.kind)
                }
                true
            }
            is Action.ConfirmImport -> {
                val pack = pendingDecodedPack ?: return false
                pendingDecodedPack = null
                storeRef?.updateFromHost { s -> PackCodec.applyImport(s, pack) }
                storeRef?.current?.let { syncAllToNative(it) }
                schedulePersist()
                true
            }
            is Action.ScanBleMidi -> {
                refreshMidiDevices()
                val hasBle = storeRef?.current?.audio?.midiDevices?.any { it.ble } == true
                if (!hasBle) {
                    storeRef?.updateFromHost { s ->
                        s.copy(
                            audio = s.audio.copy(bleScanning = false),
                            ui = s.ui.copy(banner = Banner(BannerKind.INFO, "Pair your Bluetooth MIDI controller in Android Bluetooth settings, then tap Scan Bluetooth again.")),
                        )
                    }
                }
                true
            }
            is Action.CheckUpdatesNow -> {
                storeRef?.updateFromHost { s ->
                    s.copy(
                        update = s.update.copy(checks = s.update.checks + 1, available = null),
                        ui = s.ui.copy(banner = Banner(BannerKind.INFO, "VoLum Android is up to date.")),
                    )
                }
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
                    appendLine("Loaded NAM: ${tel.loadedMainModel} (loaded=${tel.mainModelLoaded}, failures=${tel.mainLoadFailCount})")
                }
                onShareLog(report)
                true
            }
            is Action.RescanAudio, is Action.ReconnectInterface -> {
                disconnectHandled = false
                refreshHardwareDevices(isInitialAttach = false, forceRestart = true)
                true
            }
            is Action.UseBuiltinInput -> {
                disconnectHandled = false
                val inputs = enumerateInputs()
                val outputs = enumerateOutputs()
                val builtinIn = inputs.firstOrNull { !it.usb } ?: inputs.firstOrNull()
                val builtinOut = outputs.firstOrNull { !it.usb } ?: outputs.firstOrNull()
                storeRef?.updateFromHost { s ->
                    s.copy(
                        audio = s.audio.copy(
                            inputs = inputs,
                            outputs = outputs,
                            inputId = builtinIn?.id,
                            outputId = builtinOut?.id,
                            inputChannel = 0,
                            status = InterfaceStatus.OK,
                        ),
                    )
                }
                storeRef?.current?.let { startAudioForState(it) }
                schedulePersist()
                true
            }
            else -> false
        }
    }

    override fun onStateChanged(previous: VoLumState, current: VoLumState, action: Action) {
        syncAllToNative(current)

        val audioChanged = previous.audio.inputId != current.audio.inputId ||
            previous.audio.outputId != current.audio.outputId ||
            previous.audio.sampleRate != current.audio.sampleRate ||
            previous.audio.bufferFrames != current.audio.bufferFrames ||
            previous.audio.inputChannel != current.audio.inputChannel ||
            previous.audio.permission != current.audio.permission
        if (audioChanged && current.audio.status != InterfaceStatus.UNPLUGGED) {
            disconnectHandled = false
            startAudioForState(current)
        }

        if (previous.audio.midiDeviceId != current.audio.midiDeviceId) {
            connectMidiDevice(current.audio.midiDeviceId)
        }

        if (shouldPersistAfter(previous, current)) {
            schedulePersist()
        }
    }

    private fun shouldPersistAfter(prev: VoLumState, curr: VoLumState): Boolean =
        prev.ampId != curr.ampId ||
            prev.rigs != curr.rigs ||
            prev.library != curr.library ||
            prev.signal != curr.signal ||
            prev.midi != curr.midi ||
            prev.metronome.bpm != curr.metronome.bpm ||
            prev.metronome.volume != curr.metronome.volume ||
            prev.metronome.sig != curr.metronome.sig ||
            prev.audio.inputId != curr.audio.inputId ||
            prev.audio.outputId != curr.audio.outputId ||
            prev.audio.inputChannel != curr.audio.inputChannel ||
            prev.audio.sampleRate != curr.audio.sampleRate ||
            prev.audio.bufferFrames != curr.audio.bufferFrames ||
            prev.audio.midiDeviceId != curr.audio.midiDeviceId ||
            prev.update.auto != curr.update.auto

    override fun readTelemetry(state: VoLumState, timeMs: Long, energyOverride: Double?): Telemetry {
        val nt = session.readTelemetry()
        if (nt.disconnected && !disconnectHandled && state.audio.status == InterfaceStatus.OK) {
            disconnectHandled = true
            val activeIn = state.audio.inputs.firstOrNull { it.id == state.audio.inputId }
            val activeOut = state.audio.outputs.firstOrNull { it.id == state.audio.outputId }
            val usingExternal = activeIn?.external == true || activeOut?.external == true
            mainHandler.post {
                if (!closed.get()) {
                    session.stopAudio()
                    if (usingExternal) {
                        storeRef?.updateFromHost { s -> s.copy(audio = s.audio.copy(status = InterfaceStatus.UNPLUGGED)) }
                    } else {
                        // Built-in audio stream error (e.g. audio server restart): attempt clean recovery.
                        storeRef?.current?.let { startAudioForState(it) }
                        disconnectHandled = false
                    }
                }
            }
        }
        if (nt.mainLoadFailCount > lastMainLoadFailCount) {
            lastMainLoadFailCount = nt.mainLoadFailCount
            mainHandler.post {
                if (!closed.get()) {
                    storeRef?.updateFromHost { s ->
                        s.copy(ui = s.ui.copy(banner = Banner(BannerKind.ERROR, "Could not load capture. The previous amp keeps playing.")))
                    }
                }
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
            actualSampleRate = nt.sampleRate,
            xrunCount = nt.xrunCount,
        )
    }

    private fun syncAllToNative(state: VoLumState) {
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
        if (resolved != lastResolvedPaths || state.signal.lite != lastLite) {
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
            )
        }
    }

    private fun startAudioForState(state: VoLumState) {
        val hasMicPerm = hasMicPermission()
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

    private fun refreshHardwareDevices(isInitialAttach: Boolean, forceRestart: Boolean) {
        val store = storeRef ?: return
        val inputs = enumerateInputs()
        val outputs = enumerateOutputs()
        val hasMicPerm = hasMicPermission()
        val deniedPerm = isMicDeniedPermanent()
        val result = AudioDevicePolicy.reconcile(
            current = store.current.audio,
            inputs = inputs,
            outputs = outputs,
            hasMicPermission = hasMicPerm,
            deniedPermanent = deniedPerm,
            isInitialAttach = isInitialAttach,
            forceRestart = forceRestart,
        )
        store.updateFromHost { s -> s.copy(audio = result.nextAudio) }
        when {
            result.shouldStopAudio -> session.stopAudio()
            result.shouldStartAudio -> startAudioForState(store.current)
        }
    }

    private fun enumerateInputs(): List<AudioDevice> {
        val infos = audioManager.getDevices(AudioManager.GET_DEVICES_INPUTS)
        val mapped = infos
            .filter { it.type != AudioDeviceInfo.TYPE_TELEPHONY }
            .map { info ->
                val usb = isUsbDevice(info.type)
                val external = info.type != AudioDeviceInfo.TYPE_BUILTIN_MIC
                val label = buildDeviceLabel(info, isInput = true)
                val chans = info.channelCounts.maxOrNull()?.coerceAtLeast(1) ?: 1
                AudioDevice(info.id.toString(), label, usb = usb, channels = chans, external = external)
            }
            .sortedWith(compareByDescending<AudioDevice> { it.usb }.thenByDescending { it.external })
        return mapped.ifEmpty { listOf(AudioDevice("0", "Phone microphone", usb = false, channels = 1, external = false)) }
    }

    private fun enumerateOutputs(): List<AudioDevice> {
        val infos = audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
        // Exclude phone earpiece & telephony endpoints so guitar output never falls back to the earpiece.
        val mapped = infos
            .filter { it.type != AudioDeviceInfo.TYPE_BUILTIN_EARPIECE && it.type != AudioDeviceInfo.TYPE_TELEPHONY }
            .map { info ->
                val usb = isUsbDevice(info.type)
                val external = info.type != AudioDeviceInfo.TYPE_BUILTIN_SPEAKER
                val label = buildDeviceLabel(info, isInput = false)
                val chans = info.channelCounts.maxOrNull()?.coerceAtLeast(2) ?: 2
                AudioDevice(info.id.toString(), label, usb = usb, channels = chans, external = external)
            }
            .sortedWith(compareByDescending<AudioDevice> { it.usb }.thenByDescending { it.external })
        return mapped.ifEmpty { listOf(AudioDevice("0", "Phone speaker", usb = false, channels = 2, external = false)) }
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
            AudioDeviceInfo.TYPE_WIRED_HEADSET, AudioDeviceInfo.TYPE_WIRED_HEADPHONES -> "Wired headphones"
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
        val prevId = store.current.audio.midiDeviceId
        store.updateFromHost { s ->
            val keep = mapped.any { it.id == s.audio.midiDeviceId }
            val lost = s.audio.midiDeviceId != null && !keep
            s.copy(
                audio = s.audio.copy(
                    midiDevices = mapped,
                    midiDeviceId = if (keep) s.audio.midiDeviceId else mapped.firstOrNull()?.id,
                    midiLost = lost && mapped.isEmpty(),
                ),
            )
        }
        val nextId = store.current.audio.midiDeviceId
        if (nextId != prevId || (nextId != null && activeMidiDevice == null)) {
            connectMidiDevice(nextId)
        }
    }

    private fun connectMidiDevice(deviceId: String?) {
        val gen = midiConnectGen.incrementAndGet()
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
            // Guard against stale async openDevice callback after a reconnect or close().
            if (closed.get() || midiConnectGen.get() != gen) {
                runCatching { device.close() }
                return@openDevice
            }
            activeMidiDevice = device
            val port = device.openOutputPort(0)
            activeMidiPort = port
            // Dedicated framer per connection + generation check prevents cross-connection races.
            val connFramer = MidiByteStreamFramer()
            port?.connect(object : MidiReceiver() {
                override fun onSend(msg: ByteArray, offset: Int, count: Int, timestamp: Long) {
                    if (closed.get() || midiConnectGen.get() != gen) return
                    val events = synchronized(connFramer) { connFramer.feed(msg, offset, count) }
                    if (events.isNotEmpty()) {
                        mainHandler.post {
                            if (!closed.get() && midiConnectGen.get() == gen) {
                                events.forEach { ev -> storeRef?.dispatch(Action.Midi(ev)) }
                            }
                        }
                    }
                }
            })
        }, mainHandler)
    }

    private fun closeMidiPort() {
        runCatching { activeMidiPort?.close() }
        runCatching { activeMidiDevice?.close() }
        activeMidiPort = null
        activeMidiDevice = null
    }

    override fun close() {
        if (!closed.compareAndSet(false, true)) return
        midiConnectGen.incrementAndGet()
        mainHandler.removeCallbacks(persistRunnable)
        flushPersistSync()
        runCatching { audioManager.unregisterAudioDeviceCallback(audioDeviceCallback) }
        runCatching { midiManager?.unregisterDeviceCallback(midiDeviceCallback) }
        closeMidiPort()
        session.close()
        ioExecutor.shutdown()
    }

    companion object {
        private const val TAG = "RealVoLumBackend"
        private const val PREFS_NAME = "volum_android_prefs"
        private const val KEY_MIC_DENIED_PERM = "mic_denied_permanent"
        private const val STATE_FILE_NAME = "volum-state.json"

        /**
         * All [Action] classes whose [com.volum.core.Reducer] branch reads `s.host` or `FakeEngine`
         * and must therefore be intercepted in production by [RealVoLumBackend.handlePlatformAction].
         */
        val INTERCEPTED_FAKE_HOST_ACTIONS = setOf(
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
    }
}
