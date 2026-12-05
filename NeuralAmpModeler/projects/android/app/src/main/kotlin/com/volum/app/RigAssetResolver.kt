package com.volum.app

import android.content.Context
import android.content.res.AssetManager
import com.volum.core.Amp
import com.volum.core.Cab
import com.volum.core.Catalog
import com.volum.core.CustomFilePaths
import com.volum.core.VoLumState
import java.io.File
import java.util.concurrent.ConcurrentHashMap

/**
 * Extracts bundled `VoLumRigs/` from APK assets into app-private storage so
 * C++ `nam::get_dsp(std::filesystem::path)` can load real `.nam` captures and
 * resolves Signal Flow rig selections to exact on-disk `.nam` / `.wav` files.
 */
class RigAssetResolver(private val context: Context) {
    val rigsRoot: File = File(context.filesDir, "VoLumRigs")
    val customDir: File = File(context.filesDir, "VoLumCustom")

    private val ampFolders = listOf(
        "Ampete One",
        "Bad Cat mini Cat",
        "Brunetti XL 2",
        "Diezel Herbert Mk1",
        "Fryette Deliverance 120",
        "H&K TriAmp Mk2",
        "Lichtlaerm Prometheus",
        "Marshall 2204 1982",
        "Marshall JMP 2203 1976",
        "Marshall JVM 210H OD1",
        "Orange OD120 1975",
        "Orange ORS100 1972",
        "Sebago Texas Flood",
        "Soldano SLO100",
        "THC Sunset",
    )

    // Matches `Catalog.pedals` indices 1..9 to `rigs/PrePedals/*.nam`.
    private val prePedalFiles = mapOf(
        1 to "FX-PettyJohn-Nuke-1.nam",
        2 to "FX-JHS-Bender-1.nam",
        3 to "FX-PettyJohn-Myth-1.nam",
        4 to "FX-PettyJohn-Mash-1.nam",
        5 to "FX-OriginEffects-Revival-1.nam",
        6 to "FX-Minotaur-Klon-1.nam",
        7 to "FX-OriginEffects-Halcyon-1.nam",
        8 to "FX-OriginEffects-Halcyon-2.nam",
        9 to "FX-Beetronics-Fatbee-1.nam",
    )

    private val customIrPaths = ConcurrentHashMap<String, String>()
    private val customPedalPaths = ConcurrentHashMap<Int, String>()
    private val customAmpFilePaths = ConcurrentHashMap<String, String>()
    private val folderFilesCache = ConcurrentHashMap<String, List<File>>()

    private fun currentVersionStamp(): String = runCatching {
        context.packageManager.getPackageInfo(context.packageName, 0).let { "${it.versionName}:${it.longVersionCode}" }
    }.getOrDefault("v1")

    fun isExtracted(): Boolean {
        val stamp = File(rigsRoot, ".extracted_version")
        return stamp.isFile && runCatching { stamp.readText().trim() == currentVersionStamp() }.getOrDefault(false)
    }

    /** Extracts only the active amp's folder + PrePedals first so audio comes up fast on cold install. */
    fun extractPriorityAmp(amp: Amp?) {
        rigsRoot.mkdirs()
        customDir.mkdirs()
        val ampIdx = if (amp != null && !amp.custom) Catalog.amps.indexOfFirst { it.id == amp.id } else 0
        if (ampIdx in ampFolders.indices) {
            val folderName = ampFolders[ampIdx]
            copyAssetTree(context.assets, "VoLumRigs/$folderName", File(rigsRoot, folderName))
            folderFilesCache.remove(File(rigsRoot, folderName).absolutePath)
        }
        copyAssetTree(context.assets, "VoLumRigs/PrePedals", File(rigsRoot, "PrePedals"))
    }

    /** Full asset extraction — always invoke from a background IO thread, never the main thread. */
    fun ensureExtracted(): File {
        rigsRoot.mkdirs()
        customDir.mkdirs()
        val versionStamp = currentVersionStamp()
        val stamp = File(rigsRoot, ".extracted_version")
        if (stamp.isFile && runCatching { stamp.readText().trim() == versionStamp }.getOrDefault(false)) {
            return rigsRoot
        }
        copyAssetTree(context.assets, "VoLumRigs", rigsRoot)
        folderFilesCache.clear()
        stamp.writeText(versionStamp)
        return rigsRoot
    }

    fun registerCustomFile(name: String, file: File) {
        customAmpFilePaths[name] = file.absolutePath
    }

    fun registerCustomIr(irId: String, file: File) {
        customIrPaths[irId] = file.absolutePath
    }

    fun registerCustomPedal(index: Int, file: File) {
        customPedalPaths[index] = file.absolutePath
    }

    fun exportCustomPaths(): CustomFilePaths = CustomFilePaths(
        irPaths = customIrPaths.toMap(),
        pedalPaths = customPedalPaths.toMap(),
        ampFilePaths = customAmpFilePaths.toMap(),
    )

    fun restoreCustomPaths(paths: CustomFilePaths) {
        customIrPaths.clear()
        customIrPaths.putAll(paths.irPaths)
        customPedalPaths.clear()
        customPedalPaths.putAll(paths.pedalPaths)
        customAmpFilePaths.clear()
        customAmpFilePaths.putAll(paths.ampFilePaths)
    }

    data class ResolvedRigPaths(
        val mainNam: String,
        val mainIr: String,
        val supportNam: String,
        val supportIr: String,
        val preNam1: String,
        val preNam2: String,
    )

    fun resolve(state: VoLumState): ResolvedRigPaths {
        val mainNam = resolveAmpNam(state.amp, state.rig.cab, state.rig.channel)
        val mainIr = if (state.rig.cab == Cab.CUSTOM_IR) state.rig.irId?.let { customIrPaths[it] }.orEmpty() else ""

        val supAmp = if (state.dual) state.library.amp(state.rig.support.ampId) else null
        val supNam = if (supAmp != null) resolveAmpNam(supAmp, state.rig.support.cab, state.rig.support.channel) else ""
        val supIr = if (supAmp != null && state.rig.support.cab == Cab.CUSTOM_IR) {
            state.rig.support.irId?.let { customIrPaths[it] }.orEmpty()
        } else {
            ""
        }

        val pre1Idx = state.param(com.volum.core.Param.NAM1_CAPTURE).toInt()
        val pre2Idx = state.param(com.volum.core.Param.NAM2_CAPTURE).toInt()
        val pre1 = if (state.on(com.volum.core.Param.NAM1_ON)) resolvePrePedal(pre1Idx) else ""
        val pre2 = if (state.on(com.volum.core.Param.NAM2_ON)) resolvePrePedal(pre2Idx) else ""

        return ResolvedRigPaths(mainNam, mainIr, supNam, supIr, pre1, pre2)
    }

    fun resolveAmpNam(amp: Amp?, cab: Cab, channelIndex: Int): String {
        if (amp == null) return ""
        if (amp.custom) {
            val cabSlot = when (cab) {
                Cab.NONE, Cab.CUSTOM_IR -> 0
                Cab.G12 -> 1
                Cab.G65 -> 2
                Cab.V30 -> 3
            }
            val match = amp.files.firstOrNull { it.cabSlot == cabSlot && it.channel == channelIndex + 1 }
                ?: amp.files.firstOrNull { it.channel == channelIndex + 1 }
                ?: amp.files.firstOrNull()
            return match?.let { customAmpFilePaths[it.name] }.orEmpty()
        }
        val ampIdx = Catalog.amps.indexOfFirst { it.id == amp.id }
        if (ampIdx !in ampFolders.indices) return ""
        val folder = File(rigsRoot, ampFolders[ampIdx])
        if (!folder.isDirectory) return ""

        val prefix = when (cab) {
            Cab.NONE, Cab.CUSTOM_IR -> "AMP"
            Cab.G12 -> "G12"
            Cab.G65 -> "G65"
            Cab.V30 -> "V30"
        }
        val allFiles = folderFilesCache.computeIfAbsent(folder.absolutePath) {
            folder.listFiles()
                ?.filter { it.isFile && it.extension.equals("nam", ignoreCase = true) }
                ?.sortedBy { it.name }
                .orEmpty()
        }
        if (allFiles.isEmpty()) {
            // Do not cache empty folder while background extraction may still be in progress.
            folderFilesCache.remove(folder.absolutePath)
            return ""
        }
        val prefixFiles = allFiles.filter { it.name.startsWith("$prefix-") }
        if (prefixFiles.isNotEmpty()) {
            return prefixFiles[channelIndex.coerceIn(0, prefixFiles.lastIndex)].absolutePath
        }
        return allFiles.getOrNull(channelIndex.coerceIn(0, (allFiles.size - 1).coerceAtLeast(0)))?.absolutePath.orEmpty()
    }

    fun resolvePrePedal(captureIndex: Int): String {
        if (captureIndex <= 0) return ""
        customPedalPaths[captureIndex]?.let { return it }
        val fileName = prePedalFiles[captureIndex] ?: return ""
        val file = File(File(rigsRoot, "PrePedals"), fileName)
        return if (file.isFile) file.absolutePath else ""
    }

    private fun copyAssetTree(assets: AssetManager, assetPath: String, destDir: File) {
        val entries = assets.list(assetPath) ?: return
        if (entries.isEmpty()) {
            destDir.parentFile?.mkdirs()
            val tmp = File(destDir.parentFile, "${destDir.name}.tmp")
            assets.open(assetPath).use { input ->
                tmp.outputStream().use { output -> input.copyTo(output) }
            }
            if (!tmp.renameTo(destDir)) {
                tmp.copyTo(destDir, overwrite = true)
                tmp.delete()
            }
            return
        }
        destDir.mkdirs()
        for (entry in entries) {
            copyAssetTree(assets, "$assetPath/$entry", File(destDir, entry))
        }
    }
}
