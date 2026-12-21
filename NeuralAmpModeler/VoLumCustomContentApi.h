#pragma once

// VoLum 1.2.0 custom-content session API (F5-F8).
//
// This header is a thin *projection bridge* over the real backend
// (VoLumContentStore.h): the UI keeps calling the same index-based
// volum::custom::* functions, but reads project the live registry and writes
// mutate it (id-backed) and persist via the process-global ContentStore.
// (It was once named VoLumCustomContentMock.h, from when it held an in-memory
// mock; it is production code now, not a test mock.)
//
//   - Getters (MockCustomAmps, MockIRLibrary, ...) rebuild a cached projection
//     of the registry each call and return a reference to it. Callers read them
//     immediately (never hold across a mutation), so the rebuild-per-call cache
//     is safe.
//   - Mutators (Add*/Update*/Remove*/Rename*/Delete*/*Preset) edit the registry
//     through stable opaque ids and call Save(). In unit tests the global store
//     has an empty base dir, so Save() is a no-op and the real user content
//     directory is never touched.
//
// The pure manifest model + (speaker x channel) helpers live in
// VoLumCustomModel.h (included here and by the store). Preset banks are keyed by
// FactoryOwnerKey(ampIdx) so the int-keyed shell API maps onto the registry's
// string-keyed banks.

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "VoLumContentStore.h"
#include "VoLumCustomModel.h"

namespace volum
{
namespace custom
{

// Convenience accessor for the process-global content store.
inline content::ContentStore& Store()
{
  return content::GlobalContentStore();
}

// A demo custom amp used as a test fixture for the validation/coverage helpers
// (SaveDisabledReason, AmpSlots, etc.): a partial-rig NAM with DIRECT + two named
// cabs, sparse channel coverage, and one deliberately unassigned file.
inline CustomAmp MockDemoCustomAmp()
{
  CustomAmp a;
  a.id = "demo-plexi";
  a.name = "My Plexi A/B";
  a.art = 0;
  a.cabNames = {"G65", "V30", "CB3"};
  a.files = {
    {"AMP-Plexi-direct-1.nam", kDirectSlot, 1},
    {"AMP-Plexi-direct-2.nam", kDirectSlot, 2},
    {"G65-Plexi-Ch1.nam", 0, 1},
    {"V30-Plexi-Ch3.nam", 1, 3},
    {"dump-take7.nam", kUnassignedSlot, 0}, // needs assignment
  };
  return a;
}

// ---------------------------------------------------------------------------
// Custom amps (F6) - projected from the registry
// ---------------------------------------------------------------------------

inline std::vector<std::string>& MockCustomAmps()
{
  static std::vector<std::string> v;
  v.clear();
  for (const auto& a : Store().reg().amps)
    v.push_back(a.name);
  return v;
}

inline std::vector<int>& MockCustomAmpArts()
{
  static std::vector<int> v;
  v.clear();
  for (const auto& a : Store().reg().amps)
    v.push_back(a.art);
  return v;
}

inline std::vector<std::array<std::string, kNumCabSlots>>& MockCustomAmpCabs()
{
  static std::vector<std::array<std::string, kNumCabSlots>> v;
  v.clear();
  for (const auto& a : Store().reg().amps)
    v.push_back(a.cabNames);
  return v;
}

inline std::vector<std::vector<CustomNamFile>>& MockCustomAmpFiles()
{
  static std::vector<std::vector<CustomNamFile>> v;
  v.clear();
  for (const auto& a : Store().reg().amps)
    v.push_back(a.files);
  return v;
}

inline int CustomAmpArt(int idx)
{
  const auto& amps = Store().reg().amps;
  return (idx >= 0 && idx < (int)amps.size()) ? amps[(size_t)idx].art : 0;
}

// Stable opaque id for a custom amp index ("" when out of range). Used to bridge
// the index-based UI to the id-keyed registry (scenes, support refs, presets).
inline std::string CustomAmpIdAt(int idx)
{
  const auto& amps = Store().reg().amps;
  return (idx >= 0 && idx < (int)amps.size()) ? amps[(size_t)idx].id : std::string();
}

// Index of a custom amp by id (-1 when not found).
inline int CustomAmpIndexById(const std::string& id)
{
  if (id.empty())
    return -1;
  const auto& amps = Store().reg().amps;
  for (int i = 0; i < (int)amps.size(); ++i)
    if (amps[(size_t)i].id == id)
      return i;
  return -1;
}

// Row of the focused amp after another writer may have reordered or removed rows:
// the same row while it still names the amp, its new row when it moved, and -1
// when the amp is gone (never a neighbour's row).
inline int ReanchoredAmpIdx(const std::string& focusedId, int curIdx)
{
  if (focusedId.empty() || curIdx < 0 || CustomAmpIdAt(curIdx) == focusedId)
    return curIdx;
  return CustomAmpIndexById(focusedId);
}

// Id a save may write the focused amp's scene under. Scenes are keyed by id, so a
// focused amp that merely moved rows (another amp deleted or reordered) still saves
// under its own id at once; only an id that is gone yields empty, so a stale row can
// never reach a neighbour.
inline std::string SceneIdForFocusedAmp(const std::string& focusedId)
{
  return CustomAmpIndexById(focusedId) >= 0 ? focusedId : std::string();
}

inline CustomAmp CustomAmpAt(int idx)
{
  const auto& amps = Store().reg().amps;
  if (idx < 0 || idx >= (int)amps.size())
    return CustomAmp{};
  return amps[(size_t)idx];
}

// Add a custom amp from a full builder draft, de-duplicating the display name and
// minting a stable id. Returns its index.
inline int AddCustomAmp(const CustomAmp& amp)
{
  auto& reg = Store().reg();
  CustomAmp a = amp;
  NormalizeAmpCabNames(a);
  const std::string base = a.name.empty() ? "New custom amp" : a.name;
  std::string unique = base;
  int suffix = 2;
  auto clashes = [&](const std::string& n) {
    for (const auto& e : reg.amps)
      if (e.name == n)
        return true;
    return false;
  };
  while (clashes(unique))
    unique = base + " " + std::to_string(suffix++);
  a.name = unique;
  a.art = ((a.art % kNumCustomArts) + kNumCustomArts) % kNumCustomArts;
  if (a.id.empty())
    a.id = content::MintId(reg, "amp");
  reg.amps.push_back(std::move(a));
  if (!Store().Save())
  {
    reg.amps.pop_back();
    return -1;
  }
  return (int)reg.amps.size() - 1;
}

// Update an existing custom amp in place (preserving its id), keeping the display
// name unique against the *other* amps. Returns the index, or -1 if out of range.
inline int UpdateCustomAmp(int idx, const CustomAmp& amp)
{
  auto& reg = Store().reg();
  if (idx < 0 || idx >= (int)reg.amps.size())
    return -1;
  CustomAmp a = amp;
  a.id = reg.amps[(size_t)idx].id; // identity is immutable across edits
  NormalizeAmpCabNames(a);
  const std::string base = a.name.empty() ? "New custom amp" : a.name;
  std::string unique = base;
  int suffix = 2;
  auto clashesWithOther = [&](const std::string& n) {
    for (int i = 0; i < (int)reg.amps.size(); ++i)
      if (i != idx && reg.amps[(size_t)i].name == n)
        return true;
    return false;
  };
  while (clashesWithOther(unique))
    unique = base + " " + std::to_string(suffix++);
  a.name = unique;
  // Preserve non-negative future art IDs across unrelated edits (e.g. renames);
  // draw boundaries normalize via positive modulo kNumCustomArts.
  if (a.art < 0)
    a.art = ((a.art % kNumCustomArts) + kNumCustomArts) % kNumCustomArts;
  CustomAmp previous = reg.amps[(size_t)idx];
  for (const auto& oldFile : previous.files)
  {
    if (oldFile.storedPath.empty())
      continue;
    bool kept = false;
    for (const auto& keptFile : a.files)
    {
      if (keptFile.storedPath == oldFile.storedPath)
        kept = true;
    }
    if (!kept)
      Store().QueueStoredFileDelete(oldFile.storedPath);
  }
  reg.amps[(size_t)idx] = std::move(a);
  if (!Store().Save())
  {
    reg.amps[(size_t)idx] = std::move(previous);
    return -1;
  }
  return idx;
}

// Convenience overload (name + art only) used by light callers/tests.
inline int AddCustomAmp(const std::string& name, int art = 0)
{
  CustomAmp a;
  a.name = name;
  a.art = art;
  return AddCustomAmp(a);
}

inline void RemoveCustomAmp(int idx)
{
  auto& reg = Store().reg();
  if (idx < 0 || idx >= (int)reg.amps.size())
    return;
  Store().RemoveCustomAmp(reg.amps[(size_t)idx].id);
  Store().Save();
}

// ---------------------------------------------------------------------------
// IR library (F7) - projected from the registry
// ---------------------------------------------------------------------------

inline std::vector<std::string>& MockIRLibrary()
{
  static std::vector<std::string> v;
  v.clear();
  for (const auto& ir : Store().reg().irs)
    v.push_back(ir.name);
  return v;
}

inline std::vector<std::string>& MockIRFiles()
{
  static std::vector<std::string> v;
  v.clear();
  for (const auto& ir : Store().reg().irs)
    v.push_back(ir.file);
  return v;
}

inline std::string IRFileAt(int idx)
{
  const auto& irs = Store().reg().irs;
  return (idx >= 0 && idx < (int)irs.size()) ? irs[(size_t)idx].file : std::string();
}

inline std::string IRIdAt(int idx)
{
  const auto& irs = Store().reg().irs;
  return (idx >= 0 && idx < (int)irs.size()) ? irs[(size_t)idx].id : std::string();
}

inline int IRIndexById(const std::string& id)
{
  if (id.empty())
    return -1;
  const auto& irs = Store().reg().irs;
  for (int i = 0; i < (int)irs.size(); ++i)
    if (irs[(size_t)i].id == id)
      return i;
  return -1;
}

// Append a custom IR to the global library. `file` is the stored registry-
// relative path (the plugin copies the source in first); in tests it is just a
// filename. Returns its index.
// Returns -1 when the library could not be written, matching AddCustomAmp: an
// entry that exists only in memory would look imported until the next restart.
inline int AddIR(const std::string& name, const std::string& file = "")
{
  auto& reg = Store().reg();
  content::IRItem it;
  it.id = content::MintId(reg, "ir");
  it.name = name.empty() ? "Imported IR" : name;
  it.file = file;
  reg.irs.push_back(std::move(it));
  if (!Store().Save())
  {
    reg.irs.pop_back();
    return -1;
  }
  return (int)reg.irs.size() - 1;
}

inline void RenameIR(int idx, const std::string& name)
{
  auto& irs = Store().reg().irs;
  if (idx >= 0 && idx < (int)irs.size() && !name.empty())
  {
    irs[(size_t)idx].name = name;
    Store().Save();
  }
}

inline void DeleteIR(int idx)
{
  auto& irs = Store().reg().irs;
  if (idx >= 0 && idx < (int)irs.size())
  {
    Store().RemoveIR(irs[(size_t)idx].id);
    Store().Save();
  }
}

// Per-IR shaping (VoLum 1.2.1): trim + low/high cut that follow the IR in the
// library (applied on whichever lane loads it).
struct IRShaping
{
  double trimDb = 0.0;
  double lowCutHz = 0.0; // 0 = off
  double highCutHz = 0.0; // 0 = off
  bool calibrated = false;
};

inline IRShaping IRShapingAt(int idx)
{
  const auto& irs = Store().reg().irs;
  if (idx < 0 || idx >= (int)irs.size())
    return {};
  const auto& it = irs[(size_t)idx];
  return {it.trimDb, it.lowCutHz, it.highCutHz, it.trimCalibrated};
}

inline IRShaping IRShapingById(const std::string& id)
{
  return IRShapingAt(IRIndexById(id));
}

// Persist edited shaping for the IR at `idx` (clamped to the library ranges). Marks
// the entry calibrated so the auto-normalize migration never overwrites a user edit.
inline void SetIRShaping(int idx, double trimDb, double lowCutHz, double highCutHz)
{
  auto& irs = Store().reg().irs;
  if (idx < 0 || idx >= (int)irs.size())
    return;
  irs[(size_t)idx].trimDb = content::ClampIrTrimDb(trimDb);
  irs[(size_t)idx].lowCutHz = content::ClampIrLowCutHz(lowCutHz);
  irs[(size_t)idx].highCutHz = content::ClampIrHighCutHz(highCutHz);
  irs[(size_t)idx].trimCalibrated = true;
  Store().Save();
}

// ---------------------------------------------------------------------------
// Imported pedal captures (F8) - projected from the registry
// ---------------------------------------------------------------------------

inline std::vector<std::string>& MockCustomPedals()
{
  static std::vector<std::string> v;
  v.clear();
  for (const auto& p : Store().reg().pedals)
    v.push_back(p.name);
  return v;
}

inline std::vector<std::string>& MockPedalFiles()
{
  static std::vector<std::string> v;
  v.clear();
  for (const auto& p : Store().reg().pedals)
    v.push_back(p.file);
  return v;
}

inline std::string PedalFileAt(int idx)
{
  const auto& peds = Store().reg().pedals;
  return (idx >= 0 && idx < (int)peds.size()) ? peds[(size_t)idx].file : std::string();
}

// Stable PRE-capture index assigned to an imported pedal (0 when out of range).
inline int PedalLegacyIndexAt(int idx)
{
  const auto& peds = Store().reg().pedals;
  return (idx >= 0 && idx < (int)peds.size()) ? peds[(size_t)idx].legacyIndex : 0;
}

inline std::string PedalIdAt(int idx)
{
  const auto& peds = Store().reg().pedals;
  return (idx >= 0 && idx < (int)peds.size()) ? peds[(size_t)idx].id : std::string();
}

inline int PedalIndexById(const std::string& id)
{
  if (id.empty())
    return -1;
  const auto& peds = Store().reg().pedals;
  for (int i = 0; i < (int)peds.size(); ++i)
    if (peds[(size_t)i].id == id)
      return i;
  return -1;
}

// The PRE-capture index a pedal library id owns, or -1. The inverse of the
// *ByLegacy lookups below: a PRE slot stores the index, while a delete or a Pack
// import speaks in library ids, so the two have to meet somewhere.
inline int PedalLegacyIndexById(const std::string& id)
{
  if (id.empty())
    return -1;
  for (const auto& p : Store().reg().pedals)
    if (p.id == id)
      return p.legacyIndex;
  return -1;
}

// Resolve an imported pedal by its stable PRE-capture legacy index (the value a
// scene/preset/param stores). Returns "" when no pedal owns that index.
inline std::string PedalNameByLegacy(int legacyIndex)
{
  for (const auto& p : Store().reg().pedals)
    if (p.legacyIndex == legacyIndex)
      return p.name;
  return {};
}

inline std::string PedalStoredPathByLegacy(int legacyIndex)
{
  for (const auto& p : Store().reg().pedals)
    if (p.legacyIndex == legacyIndex)
      return p.file;
  return {};
}

// True when the finite PRE-capture index pool is exhausted, so a caller can tell
// "no slots left" apart from "the library would not save" - the two reasons
// AddPedal returns -1, which used to be reported to the user as the first one.
inline bool PedalSlotsFull()
{
  return Store().reg().nextPedalIndex > content::kCustomPedalIndexMax;
}

// Appends an imported pedal and returns its list index, or -1 when the finite
// PRE-capture index pool (kCustomPedalIndexBase..kCustomPedalIndexMax) is
// exhausted, or when the library could not be written. We refuse rather than
// clamp to kCustomPedalIndexMax, which would alias the new pedal's captures onto
// an existing one. Callers must handle -1.
inline int AddPedal(const std::string& name, const std::string& file = "", const std::string& group = "")
{
  auto& reg = Store().reg();
  if (reg.nextPedalIndex > content::kCustomPedalIndexMax)
    return -1;
  content::PedalItem it;
  it.id = content::MintId(reg, "pedal");
  it.name = name.empty() ? "Imported pedal" : name;
  it.group = group;
  it.file = file;
  it.legacyIndex = reg.nextPedalIndex;
  const int prevNextIndex = reg.nextPedalIndex;
  reg.nextPedalIndex = it.legacyIndex + 1;
  reg.pedals.push_back(std::move(it));
  // Same contract as AddIR: an import that cannot be persisted did not happen.
  // The index is rolled back too, or every failed import would burn one of the 64
  // capture slots for the lifetime of the library.
  if (!Store().Save())
  {
    reg.pedals.pop_back();
    reg.nextPedalIndex = prevNextIndex;
    return -1;
  }
  return (int)reg.pedals.size() - 1;
}

inline void RenamePedal(int idx, const std::string& name)
{
  auto& peds = Store().reg().pedals;
  if (idx >= 0 && idx < (int)peds.size() && !name.empty())
  {
    peds[(size_t)idx].name = name;
    Store().Save();
  }
}

inline void DeletePedal(int idx)
{
  auto& peds = Store().reg().pedals;
  if (idx >= 0 && idx < (int)peds.size())
  {
    Store().RemovePedal(peds[(size_t)idx].id);
    Store().Save();
  }
}

// ---------------------------------------------------------------------------
// Per-amp named presets (F5) - projected from the registry's preset banks
// ---------------------------------------------------------------------------
//
// A preset bank is keyed by the *owning amp* (factory:<idx> or a custom amp id),
// not by the factory index the index-based UI passes around. Since every preset
// surface (header bar + Manage panel) only ever acts on the currently focused
// amp, the plugin publishes that amp's owner key here on each switch; the bridge
// reads it instead of deriving a factory key from the ampIdx argument (which is
// always the underlying factory slot, even while a custom amp is focused).
// 1.3.0: every preset operation below also exists in a `*ForOwner` form that takes
// the owner key explicitly. The ambient key is a convenience for the index-based
// legacy signatures and for tests, never the thing production code depends on:
// with two editors open, whichever one last switched amps owned the global, and an
// operation from the other one landed in the wrong amp's bank. Callers that know
// their own owner key - which every plugin instance does - pass it.
inline std::string& ActivePresetOwnerKey()
{
  static std::string key = content::FactoryOwnerKey(0);
  return key;
}
inline void SetActivePresetOwner(const std::string& key)
{
  ActivePresetOwnerKey() = key;
}

// The plugin installs these so registry preset ops capture/apply the *real* live
// VoLumAmpSettings (the bridge has no access to live params). Unset in unit tests
// (presets then carry default settings, which the round-trip tests still cover).
//
// The process-global pair is the last claimant: with two editors in one host it
// is whoever claimed most recently. Production save/overwrite/recall bind a
// PresetOpScope to `this` and look that instance up in PresetHooksByInstance
// instead, so a later claim cannot make one editor persist the other's scene.
using PresetSettingsCapture = std::function<VoLumAmpSettings()>;
using PresetSettingsApply = std::function<void(const VoLumAmpSettings&)>;
inline PresetSettingsCapture& PresetCaptureHook()
{
  static PresetSettingsCapture h;
  return h;
}
inline PresetSettingsApply& PresetApplyHook()
{
  static PresetSettingsApply h;
  return h;
}

// Address of the instance whose hooks are currently installed. The hooks are one
// process-global pair shared by every plugin instance in the host, so this records
// who last claimed them; a departing instance uses it to find out whether the
// globals still point at itself. Treated purely as an opaque token.
inline const void*& PresetHookOwner()
{
  static const void* owner = nullptr;
  return owner;
}

struct InstancePresetHooks
{
  PresetSettingsCapture capture;
  PresetSettingsApply apply;
};

inline std::map<const void*, InstancePresetHooks>& PresetHooksByInstance()
{
  static std::map<const void*, InstancePresetHooks> hooks;
  return hooks;
}

// The table is written from plugin construction and destruction, and a host may
// instantiate or tear down two instances on different threads - closing one
// window while another opens is enough. The old process-global pair was two
// pointer writes and survived that by luck; a concurrent map insert and erase
// is undefined behaviour. Held only while looking a hook up or copying it out,
// never while the hook runs, because the hook calls back into the editor.
inline std::mutex& PresetHooksMutex()
{
  static std::mutex m;
  return m;
}

// Nested per-thread bind of "the editor that started this preset op". Frame
// lives on the caller's stack; the thread-local top pointer is the nest.
struct PresetOpFrame
{
  const void* instance = nullptr;
  PresetOpFrame* prev = nullptr;
};

inline PresetOpFrame*& PresetOpStackTop()
{
  thread_local PresetOpFrame* top = nullptr;
  return top;
}

class PresetOpScope
{
public:
  explicit PresetOpScope(const void* instance)
  {
    mFrame.instance = instance;
    mFrame.prev = PresetOpStackTop();
    PresetOpStackTop() = &mFrame;
  }
  ~PresetOpScope() { PresetOpStackTop() = mFrame.prev; }
  PresetOpScope(const PresetOpScope&) = delete;
  PresetOpScope& operator=(const PresetOpScope&) = delete;

private:
  PresetOpFrame mFrame;
};

inline const void* CurrentPresetOpInstance()
{
  const PresetOpFrame* top = PresetOpStackTop();
  return top ? top->instance : nullptr;
}

inline void InstallInstancePresetHooks(const void* owner, PresetSettingsCapture capture, PresetSettingsApply apply)
{
  if (!owner)
    return;
  std::lock_guard<std::mutex> lock(PresetHooksMutex());
  auto& slot = PresetHooksByInstance()[owner];
  slot.capture = std::move(capture);
  slot.apply = std::move(apply);
  PresetCaptureHook() = slot.capture;
  PresetApplyHook() = slot.apply;
  PresetHookOwner() = owner;
}

enum class PresetHookResolve
{
  Use,
  Refuse
};

inline PresetHookResolve ResolvePresetCapture(PresetSettingsCapture& out)
{
  std::lock_guard<std::mutex> lock(PresetHooksMutex());
  if (const void* instance = CurrentPresetOpInstance())
  {
    auto it = PresetHooksByInstance().find(instance);
    if (it == PresetHooksByInstance().end() || !it->second.capture)
      return PresetHookResolve::Refuse;
    out = it->second.capture; // copy: a later claim cannot steal this call
    return PresetHookResolve::Use;
  }
  // Unscoped while any editor has registered: refuse rather than capture the
  // last claimant's scene. Tests that never Install still use the global.
  if (!PresetHooksByInstance().empty())
    return PresetHookResolve::Refuse;
  out = PresetCaptureHook();
  return PresetHookResolve::Use;
}

inline PresetHookResolve ResolvePresetApply(PresetSettingsApply& out)
{
  std::lock_guard<std::mutex> lock(PresetHooksMutex());
  if (const void* instance = CurrentPresetOpInstance())
  {
    auto it = PresetHooksByInstance().find(instance);
    if (it == PresetHooksByInstance().end() || !it->second.apply)
      return PresetHookResolve::Refuse;
    out = it->second.apply;
    return PresetHookResolve::Use;
  }
  if (!PresetHooksByInstance().empty())
    return PresetHookResolve::Refuse;
  out = PresetApplyHook();
  return PresetHookResolve::Use;
}

// Drops this instance from the per-instance table always. The process-global
// pair is cleared only when it still points at owner, so a later claimant is
// left alone.
inline void ClearPresetHooksIfOwnedBy(const void* owner)
{
  std::lock_guard<std::mutex> lock(PresetHooksMutex());
  PresetHooksByInstance().erase(owner);
  if (PresetHookOwner() != owner)
    return;
  PresetCaptureHook() = nullptr;
  PresetApplyHook() = nullptr;
  PresetHookOwner() = nullptr;
}

inline std::vector<std::string> PresetsForOwner(const std::string& ownerKey)
{
  const auto& banks = Store().reg().presetBanks;
  auto it = banks.find(ownerKey);
  std::vector<std::string> names;
  if (it != banks.end())
    for (const auto& pr : it->second)
      names.push_back(pr.name);
  return names;
}

inline std::vector<std::string> MockPresetsForAmp(int /*ampIdx*/)
{
  return PresetsForOwner(ActivePresetOwnerKey());
}

inline int PresetIndexByIdForOwner(const std::string& ownerKey, const std::string& id)
{
  if (id.empty())
    return -1;
  const auto& banks = Store().reg().presetBanks;
  auto it = banks.find(ownerKey);
  if (it == banks.end())
    return -1;
  for (int i = 0; i < (int)it->second.size(); ++i)
    if (it->second[(size_t)i].id == id)
      return i;
  return -1;
}

// Capture the current live settings (via the plugin hook) into a new named
// preset, de-duplicating the display name. Returns its index in the bank, or
// -1 when a live editor is bound but this instance has no capture hook (refuse
// rather than persist another instance's scene).
inline int AddPresetForOwner(const std::string& ownerKey, const std::string& name)
{
  PresetSettingsCapture capture;
  if (ResolvePresetCapture(capture) == PresetHookResolve::Refuse)
    return -1;
  auto& reg = Store().reg();
  auto& bank = reg.presetBanks[ownerKey];
  const std::string fallback = name.empty() ? "Preset" : name;
  std::string unique = fallback;
  int suffix = 2;
  auto clashes = [&](const std::string& n) {
    for (const auto& pr : bank)
      if (NameMatchesCI(pr.name, n))
        return true;
    return false;
  };
  while (clashes(unique))
  {
    // The suffixed name must still fit the dialog's cap, or Ctrl+S could never
    // match it as the preset to update.
    const std::string tail = " " + std::to_string(suffix++);
    unique = ClampName(fallback, kMaxPresetNameLen - tail.size()) + tail;
  }
  content::Preset pr;
  pr.id = content::MintId(reg, "preset");
  pr.name = unique;
  if (capture)
    pr.settings = capture();
  const std::string id = pr.id;
  bank.push_back(std::move(pr));
  // Save() replaces the registry with the merge of disk and memory, so `bank`
  // dangles past this line and the merged bank may hold another writer's rows.
  Store().Save();
  return PresetIndexByIdForOwner(ownerKey, id);
}

inline int AddPreset(int /*ampIdx*/, const std::string& name)
{
  return AddPresetForOwner(ActivePresetOwnerKey(), name);
}

// Overwrite an existing preset's snapshot with the current live settings.
// Returns false when the op is bound to an instance that has no capture hook,
// so the caller does not treat a refused write as a successful overwrite.
inline bool OverwritePresetForOwner(const std::string& ownerKey, int idx)
{
  PresetSettingsCapture capture;
  if (ResolvePresetCapture(capture) == PresetHookResolve::Refuse)
    return false;
  auto& banks = Store().reg().presetBanks;
  auto it = banks.find(ownerKey);
  if (it == banks.end() || idx < 0 || idx >= (int)it->second.size())
    return true;
  if (capture)
    it->second[(size_t)idx].settings = capture();
  Store().Save();
  return true;
}

inline void OverwritePreset(int /*ampIdx*/, int idx)
{
  OverwritePresetForOwner(ActivePresetOwnerKey(), idx);
}

// Recall a preset: apply its stored snapshot to the live chain (via the plugin
// hook). No-op (other than selection) in unit tests where no hook is installed.
// Returns false when the op is bound to an instance that has no apply hook.
inline bool RecallPresetForOwner(const std::string& ownerKey, int idx)
{
  PresetSettingsApply apply;
  if (ResolvePresetApply(apply) == PresetHookResolve::Refuse)
    return false;
  auto& banks = Store().reg().presetBanks;
  auto it = banks.find(ownerKey);
  if (it == banks.end() || idx < 0 || idx >= (int)it->second.size())
    return true;
  if (apply)
    apply(it->second[(size_t)idx].settings);
  return true;
}

inline void RecallPreset(int /*ampIdx*/, int idx)
{
  RecallPresetForOwner(ActivePresetOwnerKey(), idx);
}

inline std::string PresetIdAtForOwner(const std::string& ownerKey, int idx)
{
  const auto& banks = Store().reg().presetBanks;
  auto it = banks.find(ownerKey);
  if (it == banks.end() || idx < 0 || idx >= (int)it->second.size())
    return {};
  return it->second[(size_t)idx].id;
}

inline std::string PresetIdAt(int idx)
{
  return PresetIdAtForOwner(ActivePresetOwnerKey(), idx);
}

inline int PresetIndexById(const std::string& id)
{
  return PresetIndexByIdForOwner(ActivePresetOwnerKey(), id);
}

inline void RenamePresetForOwner(const std::string& ownerKey, int idx, const std::string& name)
{
  auto& banks = Store().reg().presetBanks;
  auto it = banks.find(ownerKey);
  if (it == banks.end())
    return;
  auto& bank = it->second;
  if (idx >= 0 && idx < (int)bank.size() && !name.empty())
  {
    bank[(size_t)idx].name = name;
    Store().Save();
  }
}

inline void RenamePreset(int /*ampIdx*/, int idx, const std::string& name)
{
  RenamePresetForOwner(ActivePresetOwnerKey(), idx, name);
}

inline void DeletePresetForOwner(const std::string& ownerKey, int idx)
{
  auto& banks = Store().reg().presetBanks;
  auto it = banks.find(ownerKey);
  if (it == banks.end())
    return;
  auto& bank = it->second;
  if (idx >= 0 && idx < (int)bank.size())
  {
    bank.erase(bank.begin() + idx);
    if (bank.empty())
      banks.erase(it);
    Store().Save();
  }
}

inline void DeletePreset(int /*ampIdx*/, int idx)
{
  DeletePresetForOwner(ActivePresetOwnerKey(), idx);
}

// ---------------------------------------------------------------------------
// Name-uniqueness helpers (delegate to the pure NameExistsCI over projections)
// ---------------------------------------------------------------------------

inline bool IRNameExists(const std::string& name, int exceptIdx = -1)
{
  return NameExistsCI(MockIRLibrary(), name, exceptIdx);
}

inline bool PedalNameExists(const std::string& name, int exceptIdx = -1)
{
  return NameExistsCI(MockCustomPedals(), name, exceptIdx);
}

inline bool PresetNameExists(int ampIdx, const std::string& name, int exceptIdx = -1)
{
  return NameExistsCI(MockPresetsForAmp(ampIdx), name, exceptIdx);
}

} // namespace custom
} // namespace volum
