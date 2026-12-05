package com.volum.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class AndroidQaFixesTest {
    private val phoneMic = AudioDevice("1", "Phone microphone", usb = false, channels = 1, external = false)
    private val phoneSpk = AudioDevice("2", "Phone speaker", usb = false, channels = 2, external = false)
    private val usbIn = AudioDevice("10", "Scarlett Solo (USB audio interface)", usb = true, channels = 2, external = true)
    private val usbOut = AudioDevice("11", "Scarlett Solo (USB audio interface)", usb = true, channels = 2, external = true)
    private val irigIn = AudioDevice("20", "Wired headset", usb = false, channels = 1, external = true)
    private val irigOut = AudioDevice("21", "Wired headphones", usb = false, channels = 2, external = true)

    @Test
    fun audioPolicyReportsDeniedWhenMicPermissionMissing() {
        val initial = AudioState(permission = Permission.GRANTED)
        val res = AudioDevicePolicy.reconcile(
            current = initial,
            inputs = listOf(phoneMic),
            outputs = listOf(phoneSpk),
            hasMicPermission = false,
            deniedPermanent = false,
            isInitialAttach = true,
        )
        assertEquals("Missing RECORD_AUDIO must never stay GRANTED", Permission.DENIED, res.nextAudio.permission)

        val permDenied = AudioDevicePolicy.reconcile(
            current = res.nextAudio,
            inputs = listOf(phoneMic),
            outputs = listOf(phoneSpk),
            hasMicPermission = false,
            deniedPermanent = true,
            isInitialAttach = false,
        )
        assertEquals(Permission.DENIED_PERMANENT, permDenied.nextAudio.permission)
    }

    @Test
    fun usbUnplugMutesInsteadOfSwitchingToPhoneMicAndSpeaker() {
        val attached = AudioDevicePolicy.reconcile(
            current = AudioState(),
            inputs = listOf(usbIn, phoneMic),
            outputs = listOf(usbOut, phoneSpk),
            hasMicPermission = true,
            deniedPermanent = false,
            isInitialAttach = true,
        )
        assertEquals(usbIn.id, attached.nextAudio.inputId)
        assertEquals(usbOut.id, attached.nextAudio.outputId)
        assertEquals(InterfaceStatus.OK, attached.nextAudio.status)
        assertTrue(attached.shouldStartAudio)

        // Android fires an identical device callback right after registering: must not restart audio.
        val noop = AudioDevicePolicy.reconcile(
            current = attached.nextAudio,
            inputs = listOf(usbIn, phoneMic),
            outputs = listOf(usbOut, phoneSpk),
            hasMicPermission = true,
            deniedPermanent = false,
            isInitialAttach = false,
        )
        assertFalse("No-op callback must not restart audio", noop.shouldStartAudio)
        assertFalse(noop.shouldStopAudio)

        // Unplug USB: must stop audio and set UNPLUGGED instead of falling back to phone mic+speaker.
        val unplugged = AudioDevicePolicy.reconcile(
            current = attached.nextAudio,
            inputs = listOf(phoneMic),
            outputs = listOf(phoneSpk),
            hasMicPermission = true,
            deniedPermanent = false,
            isInitialAttach = false,
        )
        assertEquals(InterfaceStatus.UNPLUGGED, unplugged.nextAudio.status)
        assertTrue("Unplugging USB must stop audio to prevent speaker feedback", unplugged.shouldStopAudio)
        assertFalse("Unplugging USB must NOT restart on phone mic/speaker", unplugged.shouldStartAudio)
        assertEquals("USB device selection is remembered while unplugged", usbIn.id, unplugged.nextAudio.inputId)

        // Replug USB: automatically resumes on the USB interface.
        val replugged = AudioDevicePolicy.reconcile(
            current = unplugged.nextAudio,
            inputs = listOf(usbIn, phoneMic),
            outputs = listOf(usbOut, phoneSpk),
            hasMicPermission = true,
            deniedPermanent = false,
            isInitialAttach = false,
        )
        assertEquals(InterfaceStatus.OK, replugged.nextAudio.status)
        assertEquals(usbIn.id, replugged.nextAudio.inputId)
        assertEquals(usbOut.id, replugged.nextAudio.outputId)
        assertTrue("Replugging USB must restart audio automatically", replugged.shouldStartAudio)
        assertFalse(replugged.shouldStopAudio)
    }

    @Test
    fun wiredHeadsetIrigUnplugMutesAndReplugResumes() {
        val attached = AudioDevicePolicy.reconcile(
            current = AudioState(),
            inputs = listOf(irigIn, phoneMic),
            outputs = listOf(irigOut, phoneSpk),
            hasMicPermission = true,
            deniedPermanent = false,
            isInitialAttach = true,
        )
        assertEquals(irigIn.id, attached.nextAudio.inputId)
        assertEquals(irigOut.id, attached.nextAudio.outputId)
        assertEquals(InterfaceStatus.OK, attached.nextAudio.status)

        val unplugged = AudioDevicePolicy.reconcile(
            current = attached.nextAudio,
            inputs = listOf(phoneMic),
            outputs = listOf(phoneSpk),
            hasMicPermission = true,
            deniedPermanent = false,
            isInitialAttach = false,
        )
        assertEquals("Unplugging wired headset/iRig must transition to UNPLUGGED", InterfaceStatus.UNPLUGGED, unplugged.nextAudio.status)
        assertTrue("Unplugging wired headset/iRig must stop audio to prevent speaker feedback", unplugged.shouldStopAudio)
        assertFalse("Unplugging wired headset/iRig must NOT switch to phone mic+speaker", unplugged.shouldStartAudio)

        val replugged = AudioDevicePolicy.reconcile(
            current = unplugged.nextAudio,
            inputs = listOf(irigIn, phoneMic),
            outputs = listOf(irigOut, phoneSpk),
            hasMicPermission = true,
            deniedPermanent = false,
            isInitialAttach = false,
        )
        assertEquals(InterfaceStatus.OK, replugged.nextAudio.status)
        assertEquals(irigIn.id, replugged.nextAudio.inputId)
        assertEquals(irigOut.id, replugged.nextAudio.outputId)
        assertTrue("Replugging wired headset/iRig must auto-resume", replugged.shouldStartAudio)
    }

    @Test
    fun midiFramerHandlesMultiMessageRealtimeSplitRunningStatusAndSysEx() {
        val framer = MidiByteStreamFramer()

        // Bank Select CC0 + CC32 + Program Change 5 packed into one onSend packet.
        val multi = byteArrayOf(0xB0.toByte(), 0x00, 0x00, 0xB0.toByte(), 0x20, 0x00, 0xC0.toByte(), 0x05)
        assertEquals(
            listOf(
                MidiEvent.ControlChange(1, 0, 0),
                MidiEvent.ControlChange(1, 32, 0),
                MidiEvent.ProgramChange(1, 5),
            ),
            framer.feed(multi),
        )

        // Leading clock (0xF8) + interleaved active sensing (0xFE) must not drop PC 5.
        framer.reset()
        val realtime = byteArrayOf(0xF8.toByte(), 0xC0.toByte(), 0xFE.toByte(), 0x05)
        assertEquals(listOf(MidiEvent.ProgramChange(1, 5)), framer.feed(realtime))

        // Message split across two onSend packets: [C0] then [05].
        framer.reset()
        assertEquals(emptyList<MidiEvent>(), framer.feed(byteArrayOf(0xC0.toByte())))
        assertEquals(listOf(MidiEvent.ProgramChange(1, 5)), framer.feed(byteArrayOf(0x05)))

        // Running status: [C0 05 06] -> PC 5 then PC 6.
        framer.reset()
        assertEquals(
            listOf(MidiEvent.ProgramChange(1, 5), MidiEvent.ProgramChange(1, 6)),
            framer.feed(byteArrayOf(0xC0.toByte(), 0x05, 0x06)),
        )

        // SysEx bytes (even containing 0xC0-like data or terminated properly) must not emit false PCs,
        // and the PC immediately after 0xF7 must still parse cleanly.
        framer.reset()
        val sysex = byteArrayOf(0xF0.toByte(), 0x7E, 0x01, 0x02, 0xF7.toByte(), 0xC2.toByte(), 0x09)
        assertEquals(listOf(MidiEvent.ProgramChange(3, 9)), framer.feed(sysex))
    }

    @Test
    fun customIrIdMatchesReducerAndInvalidPedalsDoNotDriftIndices() {
        val store = VoLumStore(
            VoLumState(
                library = Library(
                    amps = Catalog.amps,
                    presets = Catalog.factoryPresets,
                    pedals = Catalog.pedals,
                    sounds = Catalog.startingSounds,
                    live = 0,
                ),
                ampId = Catalog.ampId(0),
                rigs = Catalog.amps.associate { it.id to Catalog.defaultRig(it) },
            ),
        )
        // Exercise the exact production CustomIds.planImportedFiles mapper used by MainActivity.importUris.
        val irPlan = CustomIds.planImportedFiles(
            kind = PickKind.IR_FILES,
            copied = listOf(CustomIds.CopiedImportFile("Mesa_V30.wav", "/data/VoLumCustom/Mesa_V30.wav", 96_000, valid = true)),
            existingPedals = store.current.library.pedals,
        )
        store.dispatch(Action.FilesPicked(PickKind.IR_FILES, irPlan.pickedFiles))
        val addedIr = store.current.library.irs.single()
        store.dispatch(Action.SelectIr(addedIr.id))
        assertEquals(Cab.CUSTOM_IR, store.current.rig.cab)
        assertEquals(
            "Production import plan key must match Reducer IR id so resolver finds the WAV",
            "/data/VoLumCustom/Mesa_V30.wav",
            irPlan.irPaths[store.current.rig.irId],
        )

        // Mixed invalid + valid pedal batch via production mapper: valid pedal index matches Reducer.
        val pedalPlan = CustomIds.planImportedFiles(
            kind = PickKind.PEDAL_FILES,
            copied = listOf(
                CustomIds.CopiedImportFile("notes.txt", "", 0, valid = false),
                CustomIds.CopiedImportFile("CustomDrive.nam", "/data/VoLumCustom/CustomDrive.nam", 120_000, valid = true),
            ),
            existingPedals = store.current.library.pedals,
        )
        store.dispatch(Action.FilesPicked(PickKind.PEDAL_FILES, pedalPlan.pickedFiles))
        val addedPedal = store.current.library.pedals.firstOrNull { it.custom && it.name == "CustomDrive" }
        assertNotNull(addedPedal)
        assertEquals("/data/VoLumCustom/CustomDrive.nam", pedalPlan.pedalPaths[addedPedal!!.index])

        // Failed PACK_SAVE with no valid files must not crash Reducer.
        store.dispatch(Action.FilesPicked(PickKind.PACK_SAVE, listOf(PickedFile("bad.volumpack", 0, valid = false))))
        assertNotNull(store.current.ui.banner)
    }

    @Test
    fun atomicStateFilePreventsStaleOverwriteCorruptionAndFallsBackToBackup() {
        val dir = java.nio.file.Files.createTempDirectory("volum-atomic-state-test").toFile()
        try {
            val file = java.io.File(dir, "volum-state.json")
            val store = AtomicStateFile(file)
            val g1 = store.nextGeneration()
            val g2 = store.nextGeneration()

            assertTrue(store.write(g2, """{"version":1,"ampId":"newer"}"""))
            assertFalse("Stale generation must be rejected", store.write(g1, """{"version":1,"ampId":"older"}"""))
            assertEquals("""{"version":1,"ampId":"newer"}""", file.readText())

            // Write a newer snapshot (so .bak now holds "newer"), then corrupt primary file -> falls back to .bak!
            val g3 = store.nextGeneration()
            assertTrue(store.write(g3, """{"version":1,"ampId":"newest"}"""))
            file.writeText("{corrupted!!!")
            val recovered = store.readWithBackupFallback { text ->
                runCatching { (MiniJson.parse(text) as? Map<*, *>)?.get("ampId") as? String }.getOrNull()
            }
            assertEquals("Corrupt primary file must fall back to .bak", "newer", recovered)

            // Concurrent multi-thread writes must leave valid JSON on disk.
            val threads = (1..6).map { t ->
                Thread {
                    repeat(30) { i ->
                        val g = store.nextGeneration()
                        store.write(g, """{"version":1,"ampId":"t${t}_$i"}""")
                    }
                }
            }
            threads.forEach { it.start() }
            threads.forEach { it.join() }
            val finalParsed = store.readWithBackupFallback { text ->
                runCatching { (MiniJson.parse(text) as? Map<*, *>)?.get("ampId") as? String }.getOrNull()
            }
            assertNotNull("Concurrent writes must never corrupt JSON", finalParsed)
        } finally {
            dir.deleteRecursively()
        }
    }

    @Test
    fun statePersistenceRoundTripsUserPresetsCustomContentAndSettings() {
        val base = VoLumState(
            library = Library(
                amps = Catalog.amps,
                presets = Catalog.factoryPresets,
                pedals = Catalog.pedals,
                sounds = Catalog.startingSounds,
                live = 0,
            ),
            ampId = Catalog.ampId(0),
            rigs = Catalog.amps.associate { it.id to Catalog.defaultRig(it) },
        )
        val store = VoLumStore(base)
        store.dispatch(Action.SetParam(Param.TREBLE, 8.2))
        store.dispatch(Action.SetParam(Param.DELAY_ON, 1.0))
        store.dispatch(Action.Open(Overlay.NameDialog(NamePurpose.SAVE_PRESET, "Lead Stage")))
        store.dispatch(Action.CommitName)
        store.dispatch(Action.SetSampleRate(44100))
        store.dispatch(Action.SetBuffer(256))
        store.dispatch(Action.SetMidiChannel(4))
        store.dispatch(Action.SetOutputMode(0))
        store.dispatch(Action.FilesPicked(PickKind.IR_FILES, listOf(PickedFile("Cab.wav", 48_000, valid = true))))
        val irId = CustomIds.irId("Cab.wav", 48_000)

        val paths = CustomFilePaths(
            irPaths = mapOf(irId to "/data/VoLumCustom/Cab.wav"),
            pedalPaths = mapOf(64 to "/data/VoLumCustom/Drive.nam"),
            ampFilePaths = mapOf("DI-MyAmp-1.nam" to "/data/VoLumCustom/DI-MyAmp-1.nam"),
        )
        val json = AppStateCodec.encode(store.current, paths)

        val restoredPair = AppStateCodec.decode(json, base, fileExists = { it != "/data/VoLumCustom/Drive.nam" })
        assertNotNull(restoredPair)
        val (restored, restoredPaths) = restoredPair!!

        assertTrue("Saved user preset must survive round-trip", restored.library.presets.any { !it.factory && it.name == "Lead Stage" })
        assertEquals(8.2, restored.param(Param.TREBLE), 1e-6)
        assertTrue(restored.on(Param.DELAY_ON))
        assertEquals(44100, restored.audio.sampleRate)
        assertEquals(256, restored.audio.bufferFrames)
        assertEquals(4, restored.midi.channel)
        assertEquals(0, restored.signal.outputMode)
        assertEquals("/data/VoLumCustom/Cab.wav", restoredPaths.irPaths[irId])
        assertNull("Missing file on disk must be pruned on restore", restoredPaths.pedalPaths[64])
        assertNull("Corrupted JSON must fail cleanly without throwing", AppStateCodec.decode("{bad json", base))
    }

    @Test
    fun packCodecExportsPreviewsAndImportsRealPresetData() {
        val base = VoLumState(
            library = Library(
                amps = Catalog.amps,
                presets = Catalog.factoryPresets,
                pedals = Catalog.pedals,
                sounds = Catalog.startingSounds,
                live = 0,
            ),
            ampId = Catalog.ampId(0),
            rigs = Catalog.amps.associate { it.id to Catalog.defaultRig(it) },
        )
        val src = VoLumStore(base)
        src.dispatch(Action.SetParam(Param.BASS, 9.1))
        src.dispatch(Action.SetParam(Param.REVERB_ON, 1.0))
        src.dispatch(Action.Open(Overlay.NameDialog(NamePurpose.SAVE_PRESET, "Gig Rhythm")))
        src.dispatch(Action.CommitName)
        src.dispatch(Action.SetMidiChannel(7))

        val packJson = PackCodec.encodePack(src.current)
        val (damaged, badDecoded) = PackCodec.previewPack(base, "broken.volumpack", "not json")
        assertTrue(damaged.damaged)
        assertNull(badDecoded)

        val (preview, decoded) = PackCodec.previewPack(base, "gig.volumpack", packJson)
        assertFalse(preview.damaged)
        assertNotNull(decoded)
        assertEquals(1, preview.rows.size)
        assertEquals("Gig Rhythm", preview.rows.first().name)
        assertEquals(PackOutcome.ADD, preview.rows.first().outcome)

        val readyToImport = base.copy(packImport = preview.copy(restoreMachine = true))
        val imported = PackCodec.applyImport(readyToImport, decoded!!)
        val importedPreset = imported.library.presets.firstOrNull { it.name == "Gig Rhythm" }
        assertNotNull("Imported preset must exist", importedPreset)
        assertEquals("Imported preset must preserve real Bass param", 9.1, importedPreset!!.rig.params[Param.BASS]!!, 1e-6)
        assertEquals(1.0, importedPreset.rig.params[Param.REVERB_ON]!!, 1e-6)
        assertEquals("restoreMachine must restore MIDI channel", 7, imported.midi.channel)

        // Factory preset ID collision in a Pack must be skipped, never marked REPLACE.
        val factoryId = Catalog.factoryPresets.first().id
        val factoryAmpId = Catalog.factoryPresets.first().ampId
        val collidingJson = """{"format":"volum-pack-v1","everything":false,"presets":[{"id":"$factoryId","ampId":"$factoryAmpId","name":"Fake Factory","rig":{"channel":0,"cab":"G12","params":{}}}]}"""
        val (collidePreview, _) = PackCodec.previewPack(base, "collide.volumpack", collidingJson)
        assertEquals(PackOutcome.SKIP, collidePreview.rows.single().outcome)
    }
}
