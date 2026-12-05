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
import com.volum.core.Catalog
import com.volum.core.Library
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
            val imported = importUris(kind, uris)
            store.dispatch(Action.FilesPicked(kind, imported))
        }

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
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

        store = VoLumStore(initialAppState(), energyOverride = null, bridge = backend)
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
        )
    }

    private fun sanitizeFileName(raw: String?): String {
        val leaf = raw?.substringAfterLast('/')?.substringAfterLast('\\')?.trim().orEmpty()
        val safe = leaf.replace(Regex("[^A-Za-z0-9._ -]"), "_").trim('.')
        return safe.ifEmpty { "imported-${System.currentTimeMillis()}" }
    }

    private fun uniqueFileIn(dir: File, fileName: String): File {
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

    private fun importUris(kind: PickKind, uris: List<Uri>): List<PickedFile> {
        val out = mutableListOf<PickedFile>()
        val nextPedalIdx = (store.current.library.pedals.filter { it.custom }.maxOfOrNull { it.index } ?: 63) + 1
        var pedalCursor = nextPedalIdx
        for (uri in uris) {
            val name = sanitizeFileName(resolveDisplayName(uri))
            val dest = uniqueFileIn(backend.resolver.customDir, name)
            val bytes = runCatching {
                contentResolver.openInputStream(uri)?.use { input ->
                    dest.outputStream().use { output -> input.copyTo(output).toInt() }
                } ?: 0
            }.getOrDefault(0)
            if (bytes > 0) {
                when (kind) {
                    PickKind.NAM_AMP_FILES -> backend.resolver.registerCustomFile(name, dest)
                    PickKind.IR_FILES -> backend.resolver.registerCustomIr("ir:${dest.nameWithoutExtension}", dest)
                    PickKind.PEDAL_FILES -> {
                        if (pedalCursor <= 127) {
                            backend.resolver.registerCustomPedal(pedalCursor++, dest)
                        }
                    }
                    PickKind.PACK_OPEN, PickKind.PACK_SAVE -> Unit
                }
            }
            val valid = when (kind) {
                PickKind.NAM_AMP_FILES, PickKind.PEDAL_FILES -> name.endsWith(".nam", ignoreCase = true) && bytes > 0
                PickKind.IR_FILES -> name.endsWith(".wav", ignoreCase = true) && bytes > 0
                else -> bytes > 0
            }
            out += PickedFile(name = name, bytes = bytes, valid = valid)
        }
        return out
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
    }
}
