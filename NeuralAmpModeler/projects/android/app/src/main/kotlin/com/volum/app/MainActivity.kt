package com.volum.app

import android.Manifest
import android.app.Application
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.provider.OpenableColumns
import android.provider.Settings
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import com.volum.core.Action
import com.volum.core.AudioDevicePolicy
import com.volum.core.AudioState
import com.volum.core.Catalog
import com.volum.core.CustomIds
import com.volum.core.Library
import com.volum.core.PackCodec
import com.volum.core.PickKind
import com.volum.core.PickedFile
import com.volum.core.VoLumState
import com.volum.core.VoLumStore
import com.volum.harness.CandidateHost
import com.volum.harness.CandidateUi
import com.volum.harness.EngineClock
import com.volum.ui.a.CandidateA
import java.io.File

class VoLumApplication : Application(), CandidateHost {
    override val candidate: CandidateUi = CandidateA
}

/**
 * Main VoLum Android launcher activity: runs the promoted Signal Flow UI on top
 * of the real native VoLum C++ DSP engine and Android AAudio/MIDI/SAF stack.
 */
class MainActivity : ComponentActivity() {
    internal lateinit var backend: RealVoLumBackend
        private set
    internal lateinit var store: VoLumStore
        private set

    private var pendingPickKind: PickKind? = null

    private val micPermissionLauncher =
        registerForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
            val canAskAgain = shouldShowRequestPermissionRationale(Manifest.permission.RECORD_AUDIO)
            backend.onPermissionResult(granted, canAskAgain)
        }

    private val openFilesLauncher =
        registerForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { uris ->
            val kind = pendingPickKind ?: return@registerForActivityResult
            pendingPickKind = null
            if (uris.isEmpty()) return@registerForActivityResult
            val existingPedals = store.current.library.pedals
            backend.ioExecutor.execute {
                val imported = importUris(kind, uris, existingPedals)
                runOnUiThread {
                    if (!isDestroyed) {
                        store.dispatch(Action.FilesPicked(kind, imported))
                    }
                }
            }
        }

    private val createPackLauncher =
        registerForActivityResult(ActivityResultContracts.CreateDocument("application/json")) { uri ->
            if (uri == null) return@registerForActivityResult
            val stateSnapshot = store.current
            backend.ioExecutor.execute {
                val fileName = CustomIds.sanitizeImportFileName(resolveDisplayName(uri), "VoLum-backup.volumpack")
                val ok = runCatching {
                    val payload = PackCodec.encodePack(stateSnapshot)
                    contentResolver.openOutputStream(uri)?.use { out ->
                        out.write(payload.toByteArray(Charsets.UTF_8))
                    } != null
                }.getOrDefault(false)
                runOnUiThread {
                    if (!isDestroyed) backend.onPackSaved(fileName, ok)
                }
            }
        }

    private val openPackLauncher =
        registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
            if (uri == null) return@registerForActivityResult
            backend.ioExecutor.execute {
                val fileName = CustomIds.sanitizeImportFileName(resolveDisplayName(uri), "pack.volumpack")
                val json = runCatching {
                    contentResolver.openInputStream(uri)?.use { input ->
                        val maxBytes = 4 * 1024 * 1024 // 4 MiB safety cap
                        val buf = ByteArray(8192)
                        val out = java.io.ByteArrayOutputStream()
                        var total = 0
                        while (true) {
                            val n = input.read(buf)
                            if (n <= 0) break
                            total += n
                            if (total > maxBytes) return@use ""
                            out.write(buf, 0, n)
                        }
                        out.toString(Charsets.UTF_8.name())
                    }
                }.getOrNull().orEmpty()
                runOnUiThread {
                    if (!isDestroyed) backend.onPackOpened(fileName, json)
                }
            }
        }

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        pendingPickKind = savedInstanceState?.getString(KEY_PENDING_PICK_KIND)
            ?.let { name -> PickKind.entries.firstOrNull { it.name == name } }

        WindowCompat.getInsetsController(window, window.decorView).apply {
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            hide(WindowInsetsCompat.Type.systemBars())
        }

        backend = RealVoLumBackend(
            context = applicationContext,
            onRequestPermission = { micPermissionLauncher.launch(Manifest.permission.RECORD_AUDIO) },
            onOpenAppSettings = {
                val intent = Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", packageName, null))
                startActivity(intent)
            },
            onPickFiles = { kind ->
                pendingPickKind = kind
                openFilesLauncher.launch(arrayOf("*/*"))
            },
            onCreatePack = {
                createPackLauncher.launch("VoLum-backup.volumpack")
            },
            onOpenPack = {
                openPackLauncher.launch(arrayOf("*/*"))
            },
            onOpenLink = { url ->
                runCatching { startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url))) }
            },
            onShareLog = { text ->
                val share = Intent(Intent.ACTION_SEND).apply {
                    type = "text/plain"
                    putExtra(Intent.EXTRA_SUBJECT, "VoLum Android Diagnostics")
                    putExtra(Intent.EXTRA_TEXT, text)
                }
                runCatching { startActivity(Intent.createChooser(share, "Share VoLum diagnostics")) }
            },
        )

        val restored = backend.loadPersistedState(initialAppState())
        store = VoLumStore(restored, energyOverride = null, bridge = backend)
        backend.attach(store)

        val testFreq = intent.getFloatExtra(EXTRA_TEST_TONE_HZ, 0f).toDouble()
        val testAmp = intent.getFloatExtra(EXTRA_TEST_TONE_AMP, 0f).toDouble()
        if (testFreq > 0.0 && testAmp > 0.0) {
            backend.setTestInputTone(testFreq, testAmp)
        }

        val candidate = (application as CandidateHost).candidate
        setContent {
            val state by store.state.collectAsState()
            BackHandler(enabled = state.ui.overlays.isNotEmpty() || state.ui.confirm != null) {
                store.dispatch(Action.Back)
            }
            EngineClock(store)
            candidate.App(store)
        }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        pendingPickKind?.let { outState.putString(KEY_PENDING_PICK_KIND, it.name) }
    }

    override fun onResume() {
        super.onResume()
        backend.onResume()
    }

    override fun onPause() {
        backend.onPause()
        super.onPause()
    }

    override fun onDestroy() {
        backend.close()
        super.onDestroy()
    }

    private fun initialAppState(): VoLumState {
        val startingPreset = Catalog.factoryPresets.first { it.id == Catalog.startingSounds.getValue(0).presetId }
        val rigs = Catalog.amps.associate { it.id to Catalog.defaultRig(it) } + (startingPreset.ampId to startingPreset.rig.copy(presetId = startingPreset.id))
        val initialPerm = AudioDevicePolicy.resolvePermission(backend.hasMicPermission(), backend.isMicDeniedPermanent())
        return VoLumState(
            library = Library(
                amps = Catalog.amps,
                presets = Catalog.factoryPresets,
                pedals = Catalog.pedals,
                sounds = Catalog.startingSounds,
                live = 0,
            ),
            ampId = startingPreset.ampId,
            rigs = rigs,
            audio = AudioState(
                bufferFrames = 256,
                permission = initialPerm,
            ),
        )
    }

    private fun uniqueFileIn(dir: File, fileName: String): File {
        dir.mkdirs()
        var candidate = File(dir, fileName)
        if (!candidate.exists()) return candidate
        val stem = fileName.substringBeforeLast('.', fileName)
        val ext = fileName.substringAfterLast('.', "")
        var n = 2
        while (candidate.exists()) {
            val next = if (ext.isEmpty()) "${stem}_$n" else "${stem}_$n.$ext"
            candidate = File(dir, next)
            n++
        }
        return candidate
    }

    private fun importUris(kind: PickKind, uris: List<Uri>, existingPedals: List<com.volum.core.Pedal>): List<PickedFile> {
        val copied = mutableListOf<CustomIds.CopiedImportFile>()
        for (uri in uris) {
            val sanitized = CustomIds.sanitizeImportFileName(resolveDisplayName(uri), "imported-${System.currentTimeMillis()}")
            val expectedExtValid = when (kind) {
                PickKind.NAM_AMP_FILES, PickKind.PEDAL_FILES -> sanitized.endsWith(".nam", ignoreCase = true)
                PickKind.IR_FILES -> sanitized.endsWith(".wav", ignoreCase = true)
                else -> true
            }
            if (!expectedExtValid) {
                copied += CustomIds.CopiedImportFile(sanitized, "", 0, valid = false)
                continue
            }

            val dest = uniqueFileIn(backend.resolver.customDir, sanitized)
            val bytes = runCatching {
                contentResolver.openInputStream(uri)?.use { input ->
                    dest.outputStream().use { output -> input.copyTo(output).toInt() }
                } ?: 0
            }.getOrDefault(0)

            if (bytes <= 0) {
                runCatching { dest.delete() }
                copied += CustomIds.CopiedImportFile(sanitized, "", 0, valid = false)
                continue
            }

            copied += CustomIds.CopiedImportFile(dest.name, dest.absolutePath, bytes, valid = true)
        }

        val plan = CustomIds.planImportedFiles(kind, copied, existingPedals)
        plan.ampFilePaths.forEach { (name, path) -> backend.resolver.registerCustomFile(name, File(path)) }
        plan.irPaths.forEach { (irId, path) -> backend.resolver.registerCustomIr(irId, File(path)) }
        plan.pedalPaths.forEach { (idx, path) -> backend.resolver.registerCustomPedal(idx, File(path)) }
        return plan.pickedFiles
    }

    private fun resolveDisplayName(uri: Uri): String? {
        contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
            if (c.moveToFirst()) return c.getString(0)
        }
        return uri.lastPathSegment
    }

    companion object {
        const val EXTRA_TEST_TONE_HZ = "test_tone_hz"
        const val EXTRA_TEST_TONE_AMP = "test_tone_amp"
        private const val KEY_PENDING_PICK_KIND = "volum_pending_pick_kind"
    }
}
