---
name: VoLum Codebase Review
overview: Comprehensive audit of VoLum identifying thread safety bugs, performance bottlenecks, maintainability issues, and dead code across the plugin's ~4000 lines of custom code.
todos:
  - id: fractal-cache
    content: "PRIORITY 1 (DONE): Cache fractal renders to offscreen bitmaps (ILayer); regenerate only on bounds/index change"
    status: completed
  - id: settings-persist
    content: "PRIORITY 1 (DONE): Fix settings persistence -- write JSON to %LOCALAPPDATA%\\VoLum instead of rigs root"
    status: completed
  - id: thread-mutex
    content: "Pre-release: Add std::mutex for mStagedModel + mVolumDspCache; join background thread in destructor"
    status: pending
  - id: null-safe-controls
    content: "Pre-release: Add null checks to GetControlWithTag->As chains"
    status: pending
  - id: layout-extract
    content: "Refinement: Extract mLayoutFunc into named helper methods (_LayoutVoLumSidebar, _LayoutVoLumKnobs, etc.)"
    status: pending
  - id: dedup-fractals
    content: "Refinement: Unify DrawMiniFractal and DrawGeometricArt into shared parameterized function"
    status: pending
  - id: dedup-amp-switch
    content: "Refinement: Extract amp-switch UX into single _SwitchToAmp method"
    status: pending
  - id: unserialization-fix
    content: "Refinement: Move Unserialization.cpp to proper build unit (remove #include hack)"
    status: pending
  - id: cleanup-misc
    content: "Refinement: C-style casts, dead code, static locals, IText hoisting, typos"
    status: pending
isProject: false
---

# VoLum Codebase Review

## Status Summary

Two critical user-facing bugs have been fixed and shipped:

- **Fractal performance** -- ILayer caching for list thumbnails and hero placeholder art. No more per-frame heap allocations or heavy math in Draw().
- **Settings persistence** -- JSON now writes to `%LOCALAPPDATA%\VoLum\volum-settings.json` (always writable). Loads legacy `rigs/volum-settings.json` if present. Destructor flushes params before save. Silent write failures now log to stderr.

The app is ready for early user feedback. Remaining items are grouped into **pre-release** (fix before wide distribution) and **refinement** (code quality, no user impact).

---

## COMPLETED: Fractal Computation Performance

### Fractal computation + heap allocation every Draw() frame

`VoLumAmpListControl::DrawMiniFractal` (VoLumControls.h:229-422) runs **per visible row per frame**, with `std::vector` allocation/growth inside `Draw()`. The hero placeholder `DrawGeometricArt` (lines 595-957) is even heavier (12000-point fern, Hilbert order 5, etc.).

At 60 FPS, this is thousands of draw calls and heap allocations per second for static, deterministic art.

**Fix:** Cache fractal output into offscreen bitmaps (IGraphics `ILayer` / render-to-texture), regenerate only when bounds or amp index change. Alternatively, pre-render to `IBitmap` on first draw and reuse.

**Scope:**
- `VoLumControls.h` -- `VoLumAmpListControl::DrawMiniFractal` (~200 lines, runs 14x per frame)
- `VoLumControls.h` -- `VoLumHeroImageControl::DrawGeometricArt` (~360 lines, runs 1x per frame when no bitmap)
- Both are deterministic for a given `(ampIdx, bounds)` -- perfect cache candidates

---

## PRE-RELEASE: Thread Safety (data races)

### 1. `mStagedModel` race between loader thread and audio thread

The VoLum background loader (`NeuralAmpModeler.cpp:822-894`, detached `std::thread`) writes `mStagedModel` via `std::move` (line 853). Meanwhile `_ApplyDSPStaging` on the **audio thread** (line 1117-1120) moves from the same `unique_ptr`. There is **no mutex** -- this is a C++ data race (undefined behavior).

The same `_StageModel` (line 1234-1264) can also write `mStagedModel` from the main thread during preset load, overlapping with the background thread.

**Fix:** Add a `std::mutex` around all writes/reads of `mStagedModel`. Lock in `_ApplyDSPStaging`, the background thread, and `_StageModel`.

### 2. `mVolumDspCache` unguarded concurrent access

`std::unordered_map` (`mVolumDspCache`) is written by the background thread (lines 827-830, 834-849, 877-883) and can be read/triggered from the main thread. `unordered_map` is **not thread-safe** for concurrent read+write.

**Fix:** Guard with the same mutex as `mStagedModel`, or a dedicated one.

### 3. Detached thread lifetime hazard

The worker thread captures `this` and `.detach()`s (line 822). If the plugin is destroyed while the thread runs, it's a **use-after-free**. The destructor (line 684-690) does not join or signal the thread.

**Fix:** Store the `std::thread` as a member, set a shutdown flag, and `join()` in the destructor.

---

## PRE-RELEASE: Null-safe control lookups

Multiple `GetControlWithTag(...)->As<T>()` calls without null-checking the intermediate result (e.g. lines 239-240, 915). A bad tag would crash. Low risk since tags are hard-coded, but worth hardening before wide release.

**Fix:** Add null checks, or use a helper like:
```cpp
template<typename T> T* SafeGetControl(IGraphics* g, int tag) {
  auto* c = g->GetControlWithTag(tag);
  return c ? c->As<T>() : nullptr;
}
```

---

## REFINEMENT: Code Quality and Maintainability

### 5. Monolithic layout lambda (~500 lines)

`mLayoutFunc` (NeuralAmpModeler.cpp:184-681) is a single lambda with all UI setup. The VoLum branch alone is ~335 lines.

**Fix:** Extract into named helper methods: `_LayoutVoLumSidebar()`, `_LayoutVoLumHero()`, `_LayoutVoLumKnobs()`, `_LayoutVoLumSettings()`, etc.

### 6. Duplicated fractal drawing code

The same 14 fractal algorithms appear in both `DrawMiniFractal` (list thumbnails) and `DrawGeometricArt` (hero placeholder), differing only in iteration depth and scale. ~800 lines total of near-duplicate math.

**Fix:** Unify into a shared `DrawFractal(g, rect, idx, detail_level)` free function or helper class.

### 7. Duplicated amp-switch UX logic

Amp switching logic (save current settings, restore target, refresh channels, trigger load, update hero/name) is duplicated between:
- Amp list callback (lines 229-248)
- Keyboard handler (lines 482-499)

**Fix:** Extract to a single `_SwitchToAmp(int ampIdx)` method.

### 8. `#include "Unserialization.cpp"` hack (line 1648-1649)

Including a `.cpp` in another `.cpp` couples translation units. This was flagged with a `// HACK` comment.

**Fix:** Add `Unserialization.cpp` to the build system (vcxproj) as a normal compilation unit. Forward-declare or share needed types via headers.

### 9. Null-unsafe control lookups

(Promoted to PRE-RELEASE section above.)

### 10. `_DeallocateIOPointers` dead code (lines 1135-1148)

After `delete[] mInputPointers; mInputPointers = nullptr;`, the subsequent `if (mInputPointers != nullptr) throw ...` can never execute. Same for output pointers.

**Fix:** Remove the dead checks, or restructure if the intent was to verify deallocation.

---

## Low: Cleanup and Minor Issues

### 11. C-style casts

Multiple `(type)expr` casts (lines 694-697, 1057, 1565, 1644-1645) should use `static_cast<type>(expr)` for type safety and grepability.

### 12. Dead data in catalog

- `kAmpeteFiles` in VoLumAmpeteCatalog.h appears unused outside its own header.
- `mAmpAbbrs` in `VoLumAmpListControl` is populated but never read in `Draw()` or elsewhere.

### 13. `static` locals in layout lambda (lines 218-223)

`static const char* ampNames[...]` is shared across plugin instances. Concurrent `mLayoutFunc` calls from multiple instances could race on the pointer array.

**Fix:** Use a non-static local or member.

### 14. macOS path gap in VoLumPaths.h

`FindRigsRootDirectory()` on non-Windows only checks CWD-relative `"rigs"` -- no walk-up from the binary like the Windows path does. Will matter when/if you ship a Mac build.

### 15. Minor naming/typo issues

- `NAM_SWTICH_HEIGHT` typo in NeuralAmpModelerControls.h (should be SWITCH).
- `kAmpCount` in catalog has no `static_assert(sizeof(kAmps)/sizeof(kAmps[0]) == kAmpCount)` to catch mismatch.

### 16. IText construction in Draw()

Many controls construct `IText` objects (with font lookup) every frame inside `Draw()`. These could be hoisted to member variables, initialized once.

### 17. Commented-out palette experiments in Colors.h

Multiple blocks of commented-out color definitions add noise. Safe to remove.
