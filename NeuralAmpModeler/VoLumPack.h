#pragma once

// `.volumpack`: what is in a Pack, and what happens on conflict.
//
// One format, two jobs. **Everything** is a backup of this machine's library plus
// its machine settings and MIDI slot assignments. **Share** is a subset of library
// items and their files - no settings, no MIDI map - so a Pack you send someone
// cannot quietly reconfigure their rig.
//
// The version in the manifest is a *contract*, not the app version. An older VoLum
// refuses a newer contract by name ("needs VoLum 1.3.0") instead of guessing; a
// newer VoLum reads an older contract, and unknown keys are ignored, so a Pack
// exported by a later build imports here as long as the contract matches.
//
// Everything below is pure or takes an explicit ContentStore. The picker, the
// preview chrome and the verb radio live in VoLumPackOverlay.h; keeping the rules
// out of the control is what makes the permutations testable.
//
// Tests: tests/test_volum_pack.cpp.

#include <algorithm>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "VoLumContentStore.h"
#include "VoLumMachineSettingsFile.h"
#include "VoLumPackArchive.h"
#include "VoLumUserSettingsIO.h"

namespace volum::pack
{

// Bump only when a Pack written by this build cannot be read correctly by the
// previous contract's reader. Adding an ignorable key is not a bump.
inline constexpr int kContractVersion = 1;
// The first VoLum that writes kContractVersion. Quoted verbatim in the refusal, so
// the user is told which version to get rather than that something went wrong.
inline constexpr const char* kContractFirstApp = "1.3.0";

inline constexpr const char* kManifestEntry = "manifest.json";
inline constexpr const char* kLibraryEntry = "library.json";
inline constexpr const char* kSettingsEntry = "settings.json";
inline constexpr const char* kPayloadPrefix = "payload/";

enum class Job
{
  Share, // library items + files only
  Everything // + machine settings + MIDI sound map
};

// What happens to a library id that is already here. Factory amps are shipped and
// cannot be deleted, so no verb touches them.
enum class ImportVerb
{
  Overwrite, // Pack wins; local-only items stay
  Add, // keep mine; local-only items stay
  Reset // Pack wins; local-only items are deleted
};

inline const char* JobName(Job job)
{
  return job == Job::Everything ? "everything" : "share";
}

// ---------------------------------------------------------------------------
// Export
// ---------------------------------------------------------------------------

struct ExportSelection
{
  bool everything = true;
  std::vector<std::string> ampIds; // custom amps the user ticked
  std::vector<std::string> presetIds; // named presets the user ticked
};

// Sounds and Amps with every box off are not an export. Everything is a backup
// even when the custom library is empty.
inline bool ExportSelectionHasCargo(const ExportSelection& sel)
{
  return sel.everything || !sel.ampIds.empty() || !sel.presetIds.empty();
}

struct ExportPlan
{
  Job job = Job::Everything;
  std::vector<std::string> ampIds;
  std::vector<std::string> irIds;
  std::vector<std::string> pedalIds;
  std::vector<std::string> presetIds;
  // Bank-scoped (ownerKey, presetId) pairs recorded by BuildExportPlan so
  // PackRegistrySubset serializes each preset from its actual bank even if two
  // banks share a preset id.
  std::vector<std::pair<std::string, std::string>> plannedBankPresets;
  // Items the selection dragged in. The export preview lists these under "also
  // including" and must not let them be unchecked: a Pack whose presets reference
  // an IR it does not carry imports as a rig full of holes.
  std::vector<std::string> alsoIncluding; // display strings
  bool includeSettings = false;
  bool includeMidiSoundMap = false;

  // Settings and the MIDI map are real cargo. An Everything backup of a
  // factory-only library has empty item lists and must still be able to leave
  // the machine; treating those flags as "nothing" was refusing that write.
  bool Empty() const
  {
    return ampIds.empty() && irIds.empty() && pedalIds.empty() && presetIds.empty() && !includeSettings
           && !includeMidiSoundMap;
  }
};

namespace detail
{
inline const custom::CustomAmp* FindAmp(const content::Registry& r, const std::string& id)
{
  for (const auto& a : r.amps)
    if (a.id == id)
      return &a;
  return nullptr;
}

inline const content::IRItem* FindIr(const content::Registry& r, const std::string& id)
{
  for (const auto& ir : r.irs)
    if (ir.id == id)
      return &ir;
  return nullptr;
}

inline const content::PedalItem* FindPedal(const content::Registry& r, const std::string& id)
{
  for (const auto& p : r.pedals)
    if (p.id == id)
      return &p;
  return nullptr;
}

inline const content::PedalItem* FindPedalByCapture(const content::Registry& r, int capture)
{
  if (capture < content::kCustomPedalIndexBase)
    return nullptr; // factory capture: shipped, never packed
  for (const auto& p : r.pedals)
    if (p.legacyIndex == capture)
      return &p;
  return nullptr;
}

// ownerKey + index of a preset id, or false.
inline bool FindPreset(const content::Registry& r, const std::string& id, std::string& ownerKey, size_t& at)
{
  for (const auto& bank : r.presetBanks)
    for (size_t i = 0; i < bank.second.size(); ++i)
      if (bank.second[i].id == id)
      {
        ownerKey = bank.first;
        at = i;
        return true;
      }
  return false;
}

inline bool Has(const std::vector<std::string>& v, const std::string& s)
{
  return std::find(v.begin(), v.end(), s) != v.end();
}

inline void AddUnique(std::vector<std::string>& v, const std::string& s)
{
  if (!s.empty() && std::find(v.begin(), v.end(), s) == v.end())
    v.push_back(s);
}

struct PresetRef
{
  const std::string* ownerKey = nullptr;
  const content::Preset* preset = nullptr;
};

struct BankPresetKey
{
  std::string_view owner;
  std::string_view id;
  bool operator==(const BankPresetKey& o) const { return owner == o.owner && id == o.id; }
};

struct BankPresetKeyHash
{
  size_t operator()(const BankPresetKey& k) const noexcept
  {
    const size_t h1 = std::hash<std::string_view>{}(k.owner);
    const size_t h2 = std::hash<std::string_view>{}(k.id);
    return h1 ^ (h2 + 0x9e3779b97f4a7c15ull + (h1 << 6) + (h1 >> 2));
  }
};

// Temporary O(1) lookup index over an immutable Registry. String views borrow
// directly from the Registry's strings, so the Registry must outlive this index
// without mutating its vectors or maps.
struct RegistryIndex
{
  std::unordered_map<std::string_view, size_t> ampIndex;
  std::unordered_map<std::string_view, const content::IRItem*> irById;
  std::unordered_map<std::string_view, const content::PedalItem*> pedalById;
  std::unordered_map<int, const content::PedalItem*> pedalByCapture;
  std::unordered_map<std::string_view, PresetRef> presetById;
  std::unordered_map<BankPresetKey, const content::Preset*, BankPresetKeyHash> presetByBankAndId;

  explicit RegistryIndex(const content::Registry& r)
  {
    ampIndex.reserve(r.amps.size());
    for (size_t i = 0; i < r.amps.size(); ++i)
      ampIndex.try_emplace(r.amps[i].id, i);

    irById.reserve(r.irs.size());
    for (const auto& ir : r.irs)
      irById.try_emplace(ir.id, &ir);

    pedalById.reserve(r.pedals.size());
    pedalByCapture.reserve(r.pedals.size());
    for (const auto& p : r.pedals)
    {
      pedalById.try_emplace(p.id, &p);
      if (p.legacyIndex >= content::kCustomPedalIndexBase)
        pedalByCapture.try_emplace(p.legacyIndex, &p);
    }

    size_t totalPresets = 0;
    for (const auto& bank : r.presetBanks)
      totalPresets += bank.second.size();
    presetById.reserve(totalPresets);
    presetByBankAndId.reserve(totalPresets);
    for (const auto& bank : r.presetBanks)
      for (const auto& pr : bank.second)
      {
        presetById.try_emplace(pr.id, PresetRef{&bank.first, &pr});
        presetByBankAndId.try_emplace(BankPresetKey{bank.first, pr.id}, &pr);
      }
  }

  const custom::CustomAmp* FindAmp(const content::Registry& r, std::string_view id) const
  {
    const auto it = ampIndex.find(id);
    return it == ampIndex.end() ? nullptr : &r.amps[it->second];
  }

  const content::IRItem* FindIr(std::string_view id) const
  {
    const auto it = irById.find(id);
    return it == irById.end() ? nullptr : it->second;
  }

  const content::PedalItem* FindPedal(std::string_view id) const
  {
    const auto it = pedalById.find(id);
    return it == pedalById.end() ? nullptr : it->second;
  }

  const content::PedalItem* FindPedalByCapture(int capture) const
  {
    if (capture < content::kCustomPedalIndexBase)
      return nullptr;
    const auto it = pedalByCapture.find(capture);
    return it == pedalByCapture.end() ? nullptr : it->second;
  }

  const PresetRef* FindPreset(std::string_view id) const
  {
    const auto it = presetById.find(id);
    return it == presetById.end() ? nullptr : &it->second;
  }

  const content::Preset* FindPresetInBank(std::string_view ownerKey, std::string_view id) const
  {
    const auto it = presetByBankAndId.find(BankPresetKey{ownerKey, id});
    return it == presetByBankAndId.end() ? nullptr : it->second;
  }
};

inline std::string OwnerDisplayNameIndexed(const content::Registry& r, const RegistryIndex& idx,
                                           const std::string& ownerKey)
{
  const int fidx = FactoryAmpIndexFromId(ownerKey);
  if (fidx >= 0 && fidx < kAmpCount && content::FactoryOwnerKey(fidx) == ownerKey)
    return kAmps[fidx].displayName;
  if (const auto* amp = idx.FindAmp(r, ownerKey))
    return amp->name;
  return ownerKey.empty() ? "(unknown amp)" : ownerKey;
}

inline std::string PresetWithAmpLabelFromOwner(const std::string& presetName, const std::string& ownerLabel)
{
  return "Preset \"" + presetName + "\"  \xC2\xB7  " + ownerLabel;
}
} // namespace detail

// The name a player sees for a preset-bank owner: a factory amp's display name,
// or a custom amp's library name. A missing owner still prints the key so a hole
// is a named row, not a nameless one.
inline std::string OwnerDisplayName(const content::Registry& r, const std::string& ownerKey)
{
  const int idx = FactoryAmpIndexFromId(ownerKey);
  if (idx >= 0 && idx < kAmpCount && content::FactoryOwnerKey(idx) == ownerKey)
    return kAmps[idx].displayName;
  if (const auto* amp = detail::FindAmp(r, ownerKey))
    return amp->name;
  return ownerKey.empty() ? "(unknown amp)" : ownerKey;
}

inline std::string PresetWithAmpLabel(const content::Registry& r, const std::string& presetName,
                                      const std::string& ownerKey)
{
  return "Preset \"" + presetName + "\"  \xC2\xB7  " + OwnerDisplayName(r, ownerKey);
}

// One row in the Sounds export tick list. PLAY assignments come first, sorted by
// program number; everything else follows in bank iteration order.
struct ExportSoundRow
{
  std::string presetId;
  std::string name;
  std::string ownerKey;
  std::string ownerLabel;
  int pc = -1; // MIDI program, or -1 when not in the PLAY map
};

inline std::vector<ExportSoundRow> BuildExportSoundRows(const content::Registry& reg)
{
  std::unordered_map<std::string_view, const custom::CustomAmp*> ampById;
  ampById.reserve(reg.amps.size());
  for (const auto& a : reg.amps)
    ampById.try_emplace(a.id, &a);

  std::unordered_map<std::string_view, std::unordered_map<std::string_view, int>> pcByAmpAndPreset;
  for (const auto& slot : reg.midiSoundMap)
    pcByAmpAndPreset[slot.second.ampId].try_emplace(slot.second.presetId, slot.first);

  std::vector<ExportSoundRow> play;
  std::vector<ExportSoundRow> rest;
  for (const auto& bank : reg.presetBanks)
  {
    std::string ownerLabel;
    const int fidx = FactoryAmpIndexFromId(bank.first);
    if (fidx >= 0 && fidx < kAmpCount && content::FactoryOwnerKey(fidx) == bank.first)
      ownerLabel = kAmps[fidx].displayName;
    else if (const auto ampIt = ampById.find(bank.first); ampIt != ampById.end())
      ownerLabel = ampIt->second->name;
    else
      ownerLabel = bank.first.empty() ? "(unknown amp)" : bank.first;

    const auto pcBankIt = pcByAmpAndPreset.find(bank.first);
    for (const auto& pr : bank.second)
    {
      ExportSoundRow row;
      row.presetId = pr.id;
      row.name = pr.name;
      row.ownerKey = bank.first;
      row.ownerLabel = ownerLabel;
      row.pc = -1;
      if (pcBankIt != pcByAmpAndPreset.end())
      {
        const auto pcIt = pcBankIt->second.find(pr.id);
        if (pcIt != pcBankIt->second.end())
          row.pc = pcIt->second;
      }
      (row.pc >= 0 ? play : rest).push_back(std::move(row));
    }
  }
  std::stable_sort(
    play.begin(), play.end(), [](const ExportSoundRow& a, const ExportSoundRow& b) { return a.pc < b.pc; });
  play.insert(play.end(), rest.begin(), rest.end());
  return play;
}

// Resolve a selection into the full set of items a Pack has to carry.
//
// Selecting a custom amp takes its preset bank with it - that is what "export this
// amp" means to the person clicking it - and every capture, IR and pedal those
// presets and amps reference. A preset on a *factory* amp pulls in its custom IR
// and pedal but no amp entry: the factory capture is shipped, so packing it would
// be shipping VoLum's own content back to VoLum. A preset on a *custom* amp pulls
// the owner the same way `supportCustomId` does: those captures are not shipped,
// and a Sound without them is an unplayable orphan.
inline ExportPlan BuildExportPlan(const content::Registry& r, const ExportSelection& sel)
{
  using namespace detail;
  ExportPlan plan;
  plan.job = sel.everything ? Job::Everything : Job::Share;
  plan.includeSettings = sel.everything;
  plan.includeMidiSoundMap = sel.everything;

  if (sel.everything)
  {
    plan.ampIds.reserve(r.amps.size());
    for (const auto& a : r.amps)
      plan.ampIds.push_back(a.id);
    plan.irIds.reserve(r.irs.size());
    for (const auto& ir : r.irs)
      plan.irIds.push_back(ir.id);
    plan.pedalIds.reserve(r.pedals.size());
    for (const auto& p : r.pedals)
      plan.pedalIds.push_back(p.id);
    size_t totalPresets = 0;
    for (const auto& bank : r.presetBanks)
      totalPresets += bank.second.size();
    plan.presetIds.reserve(totalPresets);
    plan.plannedBankPresets.reserve(totalPresets);
    for (const auto& bank : r.presetBanks)
      for (const auto& pr : bank.second)
      {
        plan.presetIds.push_back(pr.id);
        plan.plannedBankPresets.emplace_back(bank.first, pr.id);
      }
    return plan;
  }

  const RegistryIndex idx(r);
  std::unordered_set<std::string_view> seenAmps;
  std::unordered_set<std::string_view> seenIrs;
  std::unordered_set<std::string_view> seenPedals;
  std::unordered_set<std::string_view> seenPresets;
  std::unordered_set<BankPresetKey, BankPresetKeyHash> seenBankPresets;
  seenAmps.reserve(r.amps.size());
  seenIrs.reserve(r.irs.size());
  seenPedals.reserve(r.pedals.size());
  seenPresets.reserve(idx.presetById.size());
  seenBankPresets.reserve(idx.presetByBankAndId.size());

  for (const auto& id : sel.ampIds)
    if (const auto* amp = idx.FindAmp(r, id))
      if (!amp->id.empty() && seenAmps.insert(amp->id).second)
        plan.ampIds.push_back(amp->id);
  for (const auto& id : sel.presetIds)
  {
    const auto* ref = idx.FindPreset(id);
    if (!ref)
      continue;
    if (!ref->preset->id.empty() && seenPresets.insert(ref->preset->id).second)
      plan.presetIds.push_back(ref->preset->id);
    if (!ref->preset->id.empty() && seenBankPresets.insert({*ref->ownerKey, ref->preset->id}).second)
      plan.plannedBankPresets.emplace_back(*ref->ownerKey, ref->preset->id);
    // Factory owners are not in r.amps; FindAmp misses them on purpose.
    if (const auto* amp = idx.FindAmp(r, *ref->ownerKey))
      if (seenAmps.insert(amp->id).second)
      {
        plan.ampIds.push_back(amp->id);
        plan.alsoIncluding.push_back("Custom amp \"" + amp->name + "\"");
      }
  }

  // A selected amp brings its own bank. Track concrete preset pointers so duplicate
  // preset ids across banks still pull every expanded bank's own settings.
  std::vector<const content::Preset*> queuedPresets;
  queuedPresets.reserve(plan.presetIds.size());
  for (const auto& id : plan.presetIds)
    if (const auto* ref = idx.FindPreset(id))
      queuedPresets.push_back(ref->preset);

  const size_t initialAmpCount = plan.ampIds.size();
  for (size_t a = 0; a < initialAmpCount; ++a)
  {
    const auto& ampId = plan.ampIds[a];
    const auto bank = r.presetBanks.find(ampId);
    if (bank == r.presetBanks.end())
      continue;
    const std::string ownerLabel = OwnerDisplayNameIndexed(r, idx, ampId);
    for (const auto& pr : bank->second)
    {
      if (seenPresets.insert(pr.id).second)
      {
        plan.presetIds.push_back(pr.id);
        plan.alsoIncluding.push_back(PresetWithAmpLabelFromOwner(pr.name, ownerLabel));
      }
      if (seenBankPresets.insert({bank->first, pr.id}).second)
        plan.plannedBankPresets.emplace_back(bank->first, pr.id);
      queuedPresets.push_back(&pr);
    }
  }

  // Closure over the settings every selected preset carries, plus the support
  // partner a selected amp's presets point at.
  auto pullSettings = [&](const VoLumAmpSettings& s) {
    for (const std::string* irId : {&s.activeIrId, &s.supportActiveIrId})
      if (const auto* ir = idx.FindIr(*irId))
        if (seenIrs.insert(ir->id).second)
        {
          plan.irIds.push_back(ir->id);
          plan.alsoIncluding.push_back("IR \"" + ir->name + "\"");
        }
    for (int capture : {s.preNam1Capture, s.preNam2Capture})
      if (const auto* p = idx.FindPedalByCapture(capture))
        if (seenPedals.insert(p->id).second)
        {
          plan.pedalIds.push_back(p->id);
          plan.alsoIncluding.push_back("Pedal \"" + p->name + "\"");
        }
    if (const auto* amp = idx.FindAmp(r, s.supportCustomId))
      if (seenAmps.insert(amp->id).second)
      {
        plan.ampIds.push_back(amp->id);
        plan.alsoIncluding.push_back("Custom amp \"" + amp->name + "\"");
      }
  };

  for (const content::Preset* pr : queuedPresets)
    pullSettings(pr->settings);

  // Indexed, not range-for: pullSettings can append to plan.ampIds, whose bank may
  // in turn add presets, and a partner amp's own requirements have to be pulled in
  // too. Growing while iterating is the point.
  for (size_t i = initialAmpCount; i < plan.ampIds.size(); ++i)
  {
    const auto bank = r.presetBanks.find(plan.ampIds[i]);
    if (bank == r.presetBanks.end())
      continue;
    const std::string ownerLabel = OwnerDisplayNameIndexed(r, idx, plan.ampIds[i]);
    for (const auto& pr : bank->second)
    {
      if (seenPresets.insert(pr.id).second)
      {
        plan.presetIds.push_back(pr.id);
        plan.alsoIncluding.push_back(PresetWithAmpLabelFromOwner(pr.name, ownerLabel));
      }
      if (seenBankPresets.insert({bank->first, pr.id}).second)
        plan.plannedBankPresets.emplace_back(bank->first, pr.id);
      pullSettings(pr.settings);
    }
  }
  return plan;
}

// The library fragment a Pack carries: exactly the planned items, nothing else.
inline content::Registry PackRegistrySubset(const content::Registry& r, const ExportPlan& plan)
{
  using namespace detail;
  const RegistryIndex idx(r);
  content::Registry out;
  out.amps.reserve(plan.ampIds.size());
  for (const auto& id : plan.ampIds)
    if (const auto* a = idx.FindAmp(r, id))
      out.amps.push_back(*a);
  out.irs.reserve(plan.irIds.size());
  for (const auto& id : plan.irIds)
    if (const auto* ir = idx.FindIr(id))
      out.irs.push_back(*ir);
  out.pedals.reserve(plan.pedalIds.size());
  for (const auto& id : plan.pedalIds)
    if (const auto* p = idx.FindPedal(id))
      out.pedals.push_back(*p);
  if (!plan.plannedBankPresets.empty())
  {
    for (const auto& bp : plan.plannedBankPresets)
      if (const auto* pr = idx.FindPresetInBank(bp.first, bp.second))
        out.presetBanks[bp.first].push_back(*pr);
  }
  else if (!plan.presetIds.empty())
  {
    std::unordered_set<std::string_view> wantedAmps(plan.ampIds.begin(), plan.ampIds.end());
    std::unordered_set<std::string_view> wantedPresets(plan.presetIds.begin(), plan.presetIds.end());
    for (const auto& bank : r.presetBanks)
    {
      const bool customOwner = idx.ampIndex.find(bank.first) != idx.ampIndex.end();
      if (customOwner && wantedAmps.find(bank.first) == wantedAmps.end())
        continue;
      for (const auto& pr : bank.second)
        if (wantedPresets.find(pr.id) != wantedPresets.end())
          out.presetBanks[bank.first].push_back(pr);
    }
  }
  out.nextPedalIndex = r.nextPedalIndex;
  // Only Everything carries the MIDI map: a shared Pack must not renumber somebody
  // else's footswitches.
  if (plan.includeMidiSoundMap)
    out.midiSoundMap = r.midiSoundMap;
  return out;
}

// Every registry-relative payload file the planned items need.
inline std::vector<std::string> PackPayloadFiles(const content::Registry& r, const ExportPlan& plan)
{
  using namespace detail;
  const RegistryIndex idx(r);
  std::vector<std::string> files;
  std::unordered_set<std::string_view> seen;
  auto addFile = [&](const std::string& rel) {
    if (!rel.empty() && seen.insert(rel).second)
      files.push_back(rel);
  };
  for (const auto& id : plan.ampIds)
    if (const auto* a = idx.FindAmp(r, id))
      for (const auto& f : a->files)
        if (custom::FileAssigned(f))
          addFile(f.storedPath);
  for (const auto& id : plan.irIds)
    if (const auto* ir = idx.FindIr(id))
      addFile(ir->file);
  for (const auto& id : plan.pedalIds)
    if (const auto* p = idx.FindPedal(id))
      addFile(p->file);
  return files;
}

inline nlohmann::json BuildManifest(const ExportPlan& plan, const std::vector<std::string>& files)
{
  nlohmann::json j;
  j["contractVersion"] = kContractVersion;
  j["job"] = JobName(plan.job);
  j["customAmps"] = plan.ampIds;
  j["irLibrary"] = plan.irIds;
  j["pedals"] = plan.pedalIds;
  j["presets"] = plan.presetIds;
  j["files"] = files;
  j["includesSettings"] = plan.includeSettings;
  j["includesMidiSoundMap"] = plan.includeMidiSoundMap;
  return j;
}

// Assemble the archive entries. `settingsJson` is the machine settings document,
// used only for an Everything Pack; pass "" from a plugin, which never has one.
inline std::vector<ArchiveEntry> BuildPackEntries(content::ContentStore& store, const ExportPlan& plan,
                                                  const std::string& settingsJson, std::string* error = nullptr)
{
  const auto& reg = store.reg();
  const auto files = PackPayloadFiles(reg, plan);

  std::vector<ArchiveEntry> entries;
  entries.reserve(3 + files.size());
  entries.push_back({kManifestEntry, BuildManifest(plan, files).dump(2)});
  entries.push_back({kLibraryEntry, content::RegistryToJson(PackRegistrySubset(reg, plan)).dump(2)});
  if (plan.includeSettings && !settingsJson.empty())
    entries.push_back({kSettingsEntry, settingsJson});
  if (entries.size() + files.size() > kMaxArchiveEntries)
  {
    if (error)
      *error = "Pack exceeds the 1 GiB / 4,096 files limit.";
    return {};
  }
  uint64_t totalBytes = 0;
  for (const auto& entry : entries)
    totalBytes += static_cast<uint64_t>(entry.data.size());

  for (const auto& rel : files)
  {
    const auto abs = store.ResolveStored(rel);
    std::error_code sizeEc;
    const auto fileBytes = std::filesystem::file_size(abs, sizeEc);
    if (!sizeEc && (fileBytes > kMaxArchiveUncompressedBytes || totalBytes > kMaxArchiveUncompressedBytes - fileBytes))
    {
      if (error)
        *error = "Pack exceeds the 1 GiB / 4,096 files limit.";
      return {};
    }
    std::string data;
    if (abs.empty() || !ReadWholeFile(abs, data))
    {
      // A missing capture means the Pack would import as a broken amp. Refuse now,
      // where we can name the file, rather than at import on someone else's machine.
      if (error)
        *error = "Could not read \"" + rel + "\" from your library.";
      return {};
    }
    totalBytes += static_cast<uint64_t>(data.size());
    entries.push_back({std::string(kPayloadPrefix) + rel, std::move(data)});
  }
  return entries;
}

inline bool WritePack(content::ContentStore& store, const ExportPlan& plan, const std::string& settingsJson,
                      const std::filesystem::path& outPath, std::string* error = nullptr,
                      const ArchiveWriteTestHooks* testHooks = nullptr)
{
  if (plan.Empty())
  {
    if (error)
      *error = "Nothing selected to export.";
    return false;
  }
  const auto entries = BuildPackEntries(store, plan, settingsJson, error);
  if (entries.empty())
    return false;
  std::string archiveError;
  if (!WriteArchiveToFile(outPath, entries, testHooks, &archiveError))
  {
    if (error)
      *error = archiveError.empty() ? "Could not write the Pack file." : archiveError + ".";
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Import: open + validate
// ---------------------------------------------------------------------------

struct PackContents
{
  bool ok = false;
  std::string error; // user-facing refusal (shown in the overlay)
  std::string detail; // archive/parse reason for the [pack] log line
  int contractVersion = 0;
  Job job = Job::Share;
  content::Registry library;
  std::map<std::string, std::string> files; // registry-relative path -> bytes
  std::string settingsJson; // "" when the Pack carries none
  bool includesMidiSoundMap = false;
  // Set by SubsetPack when only some of an Everything Pack's items were ticked.
  // The PLAY board in `library.midiSoundMap` is then the sender's whole board, and
  // ApplyPack may only take the switches that belong to the ticked items.
  bool midiSlotsPartial = false;
  // Library entries dropped on open because their capture file is not in the Pack,
  // worded for a row in the import preview.
  std::vector<std::string> skipped;

  explicit operator bool() const { return ok; }
};

// Map zip-layer failures to the Pack copy the overlay shows. A truncated .volumpack
// often loses its central directory and reports "no archive directory"; that is still
// a damaged Pack when the bytes look like a zip, not "not a Pack at all".
inline std::string UserFacingPackArchiveError(const std::string& archiveError, bool looksLikeZip)
{
  auto has = [&](const char* needle) { return archiveError.find(needle) != std::string::npos; };
  if (has("too many files") || has("too large"))
    return "This Pack exceeds the 1 GiB / 4,096 files limit.";
  if (has("truncated") || has("damaged") || has("corrupt") || has("checksum") || has("unsupported compression")
      || (looksLikeZip && !archiveError.empty()))
    return "This Pack is damaged.";
  return "This is not a VoLum Pack.";
}

namespace detail
{
// The manifest's file list is checked above, but the library names its own capture
// files, and nothing ties the two together: an entry whose capture the Pack does
// not carry would import as an amp or IR with nothing behind it, or quietly point
// at whatever local file happens to share that path. Such an entry is skipped and
// reported, and everything in the Pack that pointed at it is neutralised the way
// deleting the item does (RemoveCustomAmp / RemoveIR / RemovePedal): an amp takes
// its preset bank with it and is dropped as a SUPPORT partner, an IR is cleared
// from the presets that used it, a pedal's PRE slots go back to EMPTY - by capture
// index, so the Pack's number can never land on a different local pedal - and PLAY
// switches on a skipped amp are not imported. What was neutralised is listed on
// the entry's own "Skip" line.
inline std::string PlaySlotLabel(int slot)
{
  return (slot >= 0 && slot < 10 ? "0" : "") + std::to_string(slot);
}

inline std::string NeutralisedSuffix(size_t presets, const char* what, const std::vector<int>& slots)
{
  std::string s;
  if (presets > 0)
    s += std::string(what) + " in " + std::to_string(presets) + (presets == 1 ? " preset" : " presets");
  if (!slots.empty())
  {
    if (!s.empty())
      s += "; ";
    s += std::string(slots.size() == 1 ? "PLAY switch " : "PLAY switches ");
    for (size_t i = 0; i < slots.size(); ++i)
      s += (i ? ", " : "") + PlaySlotLabel(slots[i]);
    s += " not imported";
  }
  return s.empty() ? s : " (" + s + ")";
}

inline void DropEntriesWithoutPayload(PackContents& pack)
{
  auto& r = pack.library;
  auto carried = [&pack](const std::string& rel) { return !rel.empty() && pack.files.count(rel) > 0; };
  constexpr const char* kWhy = " - its file is not in the Pack";

  for (auto it = r.amps.begin(); it != r.amps.end();)
  {
    bool missing = false;
    for (const auto& f : it->files)
      if (custom::FileAssigned(f) && !carried(f.storedPath))
        missing = true;
    if (!missing)
    {
      ++it;
      continue;
    }
    const std::string id = it->id;
    const std::string name = it->name;
    r.presetBanks.erase(id);
    size_t presets = 0;
    for (auto& bank : r.presetBanks)
      for (auto& pr : bank.second)
        if (content::DropSupportPartner(pr.settings, id))
          ++presets;
    std::vector<int> slots;
    for (auto slot = r.midiSoundMap.begin(); slot != r.midiSoundMap.end();)
    {
      if (slot->second.ampId == id)
      {
        slots.push_back(slot->first);
        slot = r.midiSoundMap.erase(slot);
      }
      else
        ++slot;
    }
    pack.skipped.push_back("Custom amp \"" + name + "\"" + kWhy
                           + NeutralisedSuffix(presets, "SUPPORT switched off", slots));
    it = r.amps.erase(it);
  }
  for (auto it = r.irs.begin(); it != r.irs.end();)
  {
    if (carried(it->file))
    {
      ++it;
      continue;
    }
    size_t presets = 0;
    for (auto& bank : r.presetBanks)
      for (auto& pr : bank.second)
      {
        bool used = false;
        for (std::string* ref : {&pr.settings.activeIrId, &pr.settings.supportActiveIrId})
          if (*ref == it->id)
          {
            ref->clear();
            used = true;
          }
        presets += used ? 1 : 0;
      }
    pack.skipped.push_back("IR \"" + it->name + "\"" + kWhy + NeutralisedSuffix(presets, "baked cab restored", {}));
    it = r.irs.erase(it);
  }
  for (auto it = r.pedals.begin(); it != r.pedals.end();)
  {
    if (carried(it->file))
    {
      ++it;
      continue;
    }
    size_t presets = 0;
    if (it->legacyIndex > 0)
      for (auto& bank : r.presetBanks)
        for (auto& pr : bank.second)
        {
          bool used = false;
          for (int* capture : {&pr.settings.preNam1Capture, &pr.settings.preNam2Capture})
            if (*capture == it->legacyIndex)
            {
              *capture = 0;
              used = true;
            }
          presets += used ? 1 : 0;
        }
    pack.skipped.push_back("Pedal \"" + it->name + "\"" + kWhy + NeutralisedSuffix(presets, "PRE slot emptied", {}));
    it = r.pedals.erase(it);
  }
}
} // namespace detail

namespace detail
{
template <typename ArchiveRef>
inline PackContents ReadPackFromArchiveImpl(ArchiveRef&& archive, bool looksLikeZip)
{
  constexpr bool kMovePayload =
    !std::is_lvalue_reference_v<ArchiveRef> && !std::is_const_v<std::remove_reference_t<ArchiveRef>>;
  PackContents out;
  if (!archive)
  {
    out.detail = archive.error;
    out.error = UserFacingPackArchiveError(archive.error, looksLikeZip);
    return out;
  }

  std::unordered_map<std::string_view, size_t> entryByName;
  entryByName.reserve(archive.entries.size());
  for (size_t i = 0; i < archive.entries.size(); ++i)
    entryByName.try_emplace(archive.entries[i].name, i);

  auto findEntry = [&](std::string_view name) -> const std::string* {
    const auto it = entryByName.find(name);
    return it == entryByName.end() ? nullptr : &archive.entries[it->second].data;
  };

  const std::string* manifestText = findEntry(kManifestEntry);
  const std::string* libraryText = findEntry(kLibraryEntry);
  if (!manifestText || !libraryText)
  {
    out.error = "This is not a VoLum Pack.";
    return out;
  }

  nlohmann::json manifest;
  nlohmann::json library;
  try
  {
    manifest = nlohmann::json::parse(*manifestText);
    library = nlohmann::json::parse(*libraryText);
  }
  catch (...)
  {
    out.error = "This Pack is damaged.";
    return out;
  }
  if (!manifest.is_object() || !library.is_object())
  {
    out.error = "This Pack is damaged.";
    return out;
  }

  try
  {
    auto wrongType = [](const nlohmann::json& object, const char* key, auto predicate) {
      return object.contains(key) && !predicate(object.at(key));
    };
    if (wrongType(manifest, "contractVersion", [](const auto& v) { return v.is_number_integer(); })
        || wrongType(manifest, "job", [](const auto& v) { return v.is_string(); })
        || wrongType(manifest, "files", [](const auto& v) { return v.is_array(); })
        || wrongType(manifest, "includesSettings", [](const auto& v) { return v.is_boolean(); })
        || wrongType(manifest, "includesMidiSoundMap", [](const auto& v) { return v.is_boolean(); })
        || wrongType(library, "schemaVersion", [](const auto& v) { return v.is_number_integer(); })
        || wrongType(library, "customAmps", [](const auto& v) { return v.is_array(); })
        || wrongType(library, "irLibrary", [](const auto& v) { return v.is_array(); })
        || wrongType(library, "customPedals", [](const auto& v) { return v.is_array(); })
        || wrongType(library, "presetBanks", [](const auto& v) { return v.is_object(); })
        || wrongType(library, "midiSoundMap", [](const auto& v) { return v.is_array(); }))
    {
      out.error = "This Pack is damaged.";
      return out;
    }

    out.contractVersion = manifest.value("contractVersion", 0);
    if (out.contractVersion <= 0)
    {
      out.error = "This is not a VoLum Pack.";
      return out;
    }
    if (out.contractVersion > kContractVersion)
    {
      // Refuse by name. Guessing at a format we do not know would import a
      // half-understood library, which is worse than not importing.
      out.error = std::string("This Pack needs VoLum ") + kContractFirstApp + " or newer.";
      return out;
    }

    out.job = manifest.value("job", std::string("share")) == "everything" ? Job::Everything : Job::Share;
    bool healed = false;
    out.library = content::RegistryFromJson(library, &healed);

    // Every file the manifest promises has to be here. A truncated download that
    // still unzips would otherwise import amps whose captures are missing.
    if (manifest.contains("files"))
    {
      if (manifest["files"].size() > kMaxArchiveEntries)
      {
        out.error = "This Pack is damaged.";
        return out;
      }
      std::unordered_set<std::string> foldedFiles;
      foldedFiles.reserve(manifest["files"].size());
      for (const auto& f : manifest["files"])
      {
        if (!f.is_string())
        {
          out.error = "This Pack is damaged.";
          return out;
        }
        const std::string rel = f.get<std::string>();
        if (!foldedFiles.insert(detail::CaseFoldEntryName(rel)).second)
        {
          out.error = "This Pack contains file paths that differ only by case.";
          return out;
        }
        const auto entryIt = entryByName.find(std::string(kPayloadPrefix) + rel);
        if (entryIt == entryByName.end())
        {
          out.error = "This Pack is incomplete (missing \"" + rel + "\").";
          return out;
        }
        if (!content::IsSafeStoredRelPath(rel))
        {
          out.error = "This Pack contains an unsafe file path.";
          return out;
        }
        if constexpr (kMovePayload)
          out.files.emplace(rel, std::move(archive.entries[entryIt->second].data));
        else
          out.files.emplace(rel, archive.entries[entryIt->second].data);
      }
    }
    // A Share Pack must not carry settings or a MIDI map even if something wrote
    // them: the job in the manifest is the contract with the user, so enforce it
    // here rather than trusting the payload.
    if (out.job == Job::Everything)
    {
      if (const auto settingsIt = entryByName.find(kSettingsEntry); settingsIt != entryByName.end())
      {
        if constexpr (kMovePayload)
          out.settingsJson = std::move(archive.entries[settingsIt->second].data);
        else
          out.settingsJson = archive.entries[settingsIt->second].data;
      }
      // Presence is a promise, not a count. An Everything backup made while the
      // MIDI map is empty must still clear stale local assignments when restored.
      // Fall back to the old inference for a writer that omitted the manifest key.
      out.includesMidiSoundMap = manifest.value("includesMidiSoundMap", !out.library.midiSoundMap.empty());
    }
    else
    {
      out.library.midiSoundMap.clear();
    }
    detail::DropEntriesWithoutPayload(out); // after the board is settled: it prunes PLAY switches too
    out.library.legacyCustomScenes.clear(); // never travels: the rig belongs to the instance
  }
  catch (...)
  {
    out = PackContents{};
    out.error = "This Pack is damaged.";
    return out;
  }

  out.ok = true;
  return out;
}
} // namespace detail

inline PackContents ReadPackFromArchive(const ReadResult& archive, bool looksLikeZip = false)
{
  return detail::ReadPackFromArchiveImpl(archive, looksLikeZip);
}

inline PackContents ReadPackFromArchive(ReadResult&& archive, bool looksLikeZip = false)
{
  return detail::ReadPackFromArchiveImpl(std::move(archive), looksLikeZip);
}

inline PackContents OpenPack(const std::filesystem::path& path)
{
  std::error_code sizeEc;
  const auto size = std::filesystem::file_size(path, sizeEc);
  if (!sizeEc && size > kMaxArchiveFileBytes)
  {
    PackContents out;
    out.detail = "Pack file is too large";
    out.error = "This Pack is damaged.";
    return out;
  }
  std::string blob;
  if (!ReadWholeFile(path, blob))
  {
    PackContents out;
    out.detail = "could not read file";
    out.error = "This is not a VoLum Pack.";
    return out;
  }
  const bool looksLikeZip = blob.size() >= 2 && blob[0] == 'P' && blob[1] == 'K';
  return ReadPackFromArchive(ParseArchive(blob), looksLikeZip);
}

// ---------------------------------------------------------------------------
// Import: ticks
// ---------------------------------------------------------------------------
//
// A Pack is a fixed file, but importing all of it is not the only reasonable
// answer: one amp out of somebody's whole-library backup is a normal ask. So the
// preview is a tick list over what the archive carries, defaulting to everything,
// and the ticks are applied by narrowing the PackContents *before* ApplyPack. The
// `.volumpack` on disk is never rewritten and ApplyPack never learns about ticks.

inline size_t PresetCount(const content::Registry& r)
{
  size_t n = 0;
  for (const auto& bank : r.presetBanks)
    n += bank.second.size();
  return n;
}

// The import header: what kind of Pack this is and what is inside it. Presets are
// counted alongside amps, IRs and pedals because a Pack that is mostly presets
// otherwise reads as almost empty.
inline std::string PackSummaryLine(const PackContents& pack)
{
  auto count = [](size_t n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
  };
  return std::string(pack.job == Job::Everything ? "Everything Pack" : "Share Pack") + "  -  "
         + count(pack.library.amps.size(), "amp", "amps") + ", " + count(pack.library.irs.size(), "IR", "IRs") + ", "
         + count(pack.library.pedals.size(), "pedal", "pedals") + ", "
         + count(PresetCount(pack.library), "preset", "presets");
}

struct ImportTicks
{
  std::vector<std::string> ampIds;
  std::vector<std::string> irIds;
  std::vector<std::string> pedalIds;
  std::vector<std::string> presetIds;
  // Bank-scoped (ownerKey, presetId) pairs recorded by BuildExportPlan so
  // PackRegistrySubset serializes each preset from its actual bank even if two
  // banks share a preset id.
  std::vector<std::pair<std::string, std::string>> plannedBankPresets;

  bool HasAmp(const std::string& id) const { return detail::Has(ampIds, id); }
  bool HasIr(const std::string& id) const { return detail::Has(irIds, id); }
  bool HasPedal(const std::string& id) const { return detail::Has(pedalIds, id); }
  bool HasPreset(const std::string& id) const { return detail::Has(presetIds, id); }

  size_t Count() const { return ampIds.size() + irIds.size() + pedalIds.size() + presetIds.size(); }
  bool Empty() const { return Count() == 0; }

  // Every id the Pack carries is ticked. Not a count comparison: a tick list can
  // hold an id the Pack does not have, and that must not pass for "all".
  bool AllSelected(const PackContents& pack) const
  {
    const auto& r = pack.library;
    std::unordered_set<std::string_view> ampSet(ampIds.begin(), ampIds.end());
    for (const auto& a : r.amps)
      if (ampSet.find(a.id) == ampSet.end())
        return false;
    std::unordered_set<std::string_view> irSet(irIds.begin(), irIds.end());
    for (const auto& ir : r.irs)
      if (irSet.find(ir.id) == irSet.end())
        return false;
    std::unordered_set<std::string_view> pedalSet(pedalIds.begin(), pedalIds.end());
    for (const auto& p : r.pedals)
      if (pedalSet.find(p.id) == pedalSet.end())
        return false;
    std::unordered_set<std::string_view> presetSet(presetIds.begin(), presetIds.end());
    for (const auto& bank : r.presetBanks)
      for (const auto& pr : bank.second)
        if (presetSet.find(pr.id) == presetSet.end())
          return false;
    return true;
  }
};

inline ImportTicks AllTicks(const PackContents& pack)
{
  ImportTicks ticks;
  ticks.ampIds.reserve(pack.library.amps.size());
  for (const auto& a : pack.library.amps)
    ticks.ampIds.push_back(a.id);
  ticks.irIds.reserve(pack.library.irs.size());
  for (const auto& ir : pack.library.irs)
    ticks.irIds.push_back(ir.id);
  ticks.pedalIds.reserve(pack.library.pedals.size());
  for (const auto& p : pack.library.pedals)
    ticks.pedalIds.push_back(p.id);
  ticks.presetIds.reserve(PresetCount(pack.library));
  for (const auto& bank : pack.library.presetBanks)
    for (const auto& pr : bank.second)
      ticks.presetIds.push_back(pr.id);
  return ticks;
}

// The closure that makes a tick list importable, using the same rule the export
// preview shows: a preset carries its IR, its PRE pedal and its support partner,
// so ticking the preset ticks those too. Companions are locked in the UI - a
// requirement is not a choice - and the direction of the amp rule is the other
// way round: an amp the user unticked takes its own presets out with it, so a
// preset can never be imported onto an amp that did not come along.
inline ImportTicks ApplyCompanionLock(const content::Registry& incoming, ImportTicks ticks)
{
  using namespace detail;
  const RegistryIndex idx(incoming);

  std::unordered_set<std::string_view> seenAmps;
  seenAmps.reserve(incoming.amps.size());
  {
    std::vector<std::string> kept;
    kept.reserve(ticks.ampIds.size());
    for (const auto& id : ticks.ampIds)
      if (const auto* amp = idx.FindAmp(incoming, id))
        if (seenAmps.insert(amp->id).second)
          kept.push_back(amp->id);
    ticks.ampIds = std::move(kept);
  }

  std::unordered_set<std::string_view> seenIrs;
  seenIrs.reserve(incoming.irs.size());
  {
    std::vector<std::string> kept;
    kept.reserve(ticks.irIds.size());
    for (const auto& id : ticks.irIds)
      if (const auto* ir = idx.FindIr(id))
        if (seenIrs.insert(ir->id).second)
          kept.push_back(ir->id);
    ticks.irIds = std::move(kept);
  }

  std::unordered_set<std::string_view> seenPedals;
  seenPedals.reserve(incoming.pedals.size());
  {
    std::vector<std::string> kept;
    kept.reserve(ticks.pedalIds.size());
    for (const auto& id : ticks.pedalIds)
      if (const auto* p = idx.FindPedal(id))
        if (seenPedals.insert(p->id).second)
          kept.push_back(p->id);
    ticks.pedalIds = std::move(kept);
  }

  std::unordered_set<std::string_view> seenPresets;
  seenPresets.reserve(idx.presetById.size());
  std::vector<std::string> presets;
  presets.reserve(ticks.presetIds.size());
  for (const auto& id : ticks.presetIds)
  {
    const auto* ref = idx.FindPreset(id);
    if (!ref)
      continue;
    // A bank owned by a custom amp the Pack carries but the user did not tick is
    // a preset with nowhere to live. A factory owner is always here, so those are
    // free to travel alone.
    if (idx.ampIndex.find(*ref->ownerKey) != idx.ampIndex.end() && seenAmps.find(*ref->ownerKey) == seenAmps.end())
      continue;
    if (seenPresets.insert(ref->preset->id).second)
      presets.push_back(ref->preset->id);
  }
  ticks.presetIds = std::move(presets);

  // Single O(A + I + D + P) BFS over the preset/amp dependency graph. An amp is
  // only expanded when a ticked or reachable preset visits it (either as its
  // owner or via supportCustomId), so an amp ticked without any of its presets
  // does not pull its unticked bank back in. Expanding an amp pulls every
  // preset's concrete settings directly (so duplicate preset ids across banks
  // still pull each expanded bank's own dependencies) and also queues its id.
  std::vector<uint8_t> ampExpanded(incoming.amps.size(), 0);
  std::vector<size_t> ampQueue;
  ampQueue.reserve(incoming.amps.size());
  auto enqueueAmp = [&](size_t ampIdx) {
    const auto& amp = incoming.amps[ampIdx];
    if (!amp.id.empty() && seenAmps.insert(amp.id).second)
      ticks.ampIds.push_back(amp.id);
    if (!ampExpanded[ampIdx])
    {
      ampExpanded[ampIdx] = 1;
      ampQueue.push_back(ampIdx);
    }
  };

  auto pullSettings = [&](const VoLumAmpSettings& s) {
    for (const std::string* irId : {&s.activeIrId, &s.supportActiveIrId})
      if (const auto* ir = idx.FindIr(*irId))
        if (!ir->id.empty() && seenIrs.insert(ir->id).second)
          ticks.irIds.push_back(ir->id);
    for (int capture : {s.preNam1Capture, s.preNam2Capture})
      if (const auto* p = idx.FindPedalByCapture(capture))
        if (!p->id.empty() && seenPedals.insert(p->id).second)
          ticks.pedalIds.push_back(p->id);
    if (const auto supIt = idx.ampIndex.find(s.supportCustomId); supIt != idx.ampIndex.end())
      enqueueAmp(supIt->second);
  };

  size_t presetCursor = 0;
  size_t ampCursor = 0;
  while (presetCursor < ticks.presetIds.size() || ampCursor < ampQueue.size())
  {
    while (presetCursor < ticks.presetIds.size())
    {
      const auto* ref = idx.FindPreset(ticks.presetIds[presetCursor++]);
      if (!ref)
        continue;
      if (const auto ownerIt = idx.ampIndex.find(*ref->ownerKey); ownerIt != idx.ampIndex.end())
        enqueueAmp(ownerIt->second);
      pullSettings(ref->preset->settings);
    }
    while (ampCursor < ampQueue.size())
    {
      const auto& amp = incoming.amps[ampQueue[ampCursor++]];
      const auto bank = incoming.presetBanks.find(amp.id);
      if (bank == incoming.presetBanks.end())
        continue;
      for (const auto& pr : bank->second)
      {
        if (!pr.id.empty() && seenPresets.insert(pr.id).second)
          ticks.presetIds.push_back(pr.id);
        pullSettings(pr.settings);
      }
    }
  }
  return ticks;
}

// The subset of `ticks` that something else in the list requires, so the UI can
// draw those rows ticked and refuse to unclick them. Takes an already-closed tick
// list (the output of ApplyCompanionLock).
inline ImportTicks CompanionLocks(const content::Registry& incoming, const ImportTicks& ticks)
{
  using namespace detail;
  const RegistryIndex idx(incoming);
  ImportTicks locked;

  std::vector<const PresetRef*> seeds;
  seeds.reserve(ticks.presetIds.size());
  {
    std::unordered_set<std::string_view> seenSeeds;
    seenSeeds.reserve(ticks.presetIds.size());
    for (const auto& presetId : ticks.presetIds)
      if (const auto* ref = idx.FindPreset(presetId))
        if (seenSeeds.insert(ref->preset->id).second)
          seeds.push_back(ref);
  }
  if (seeds.empty())
    return locked;

  std::unordered_set<std::string_view> lockedIrs;
  std::unordered_set<std::string_view> lockedPedals;
  lockedIrs.reserve(incoming.irs.size());
  lockedPedals.reserve(incoming.pedals.size());

  auto lockSettingsIrsAndPedals = [&](const VoLumAmpSettings& s) {
    for (const std::string* irId : {&s.activeIrId, &s.supportActiveIrId})
      if (const auto* ir = idx.FindIr(*irId))
        if (!ir->id.empty() && lockedIrs.insert(ir->id).second)
          locked.irIds.push_back(ir->id);
    for (int capture : {s.preNam1Capture, s.preNam2Capture})
      if (const auto* p = idx.FindPedalByCapture(capture))
        if (!p->id.empty() && lockedPedals.insert(p->id).second)
          locked.pedalIds.push_back(p->id);
  };

  // Propagate up to two distinct seed-preset sources per custom amp in O(A + P):
  // - 0 sources: amp is not required.
  // - 1 source (seed S): amp is required; every preset in amp's bank except S is locked.
  // - 2+ sources: amp is required; every preset in amp's bank is locked by some other seed.
  const size_t numAmps = incoming.amps.size();
  std::vector<int> src1(numAmps, -1);
  std::vector<int> src2(numAmps, -1);
  std::vector<uint8_t> ampScanned(numAmps, 0);
  std::vector<std::vector<size_t>> ampSupportEdges(numAmps);
  std::vector<std::pair<size_t, int>> queue;
  queue.reserve(numAmps * 2);

  auto visitAmp = [&](size_t ampIdx, int seedIdx) {
    if (src1[ampIdx] == seedIdx || src2[ampIdx] == seedIdx)
      return;
    if (src1[ampIdx] == -1)
    {
      src1[ampIdx] = seedIdx;
      const auto& ampId = incoming.amps[ampIdx].id;
      if (!ampId.empty())
        locked.ampIds.push_back(ampId);
      queue.push_back({ampIdx, seedIdx});
    }
    else if (src2[ampIdx] == -1)
    {
      src2[ampIdx] = seedIdx;
      queue.push_back({ampIdx, seedIdx});
    }
  };

  for (size_t sIdx = 0; sIdx < seeds.size(); ++sIdx)
  {
    const PresetRef* ref = seeds[sIdx];
    const int seedIdx = static_cast<int>(sIdx);
    lockSettingsIrsAndPedals(ref->preset->settings);
    if (const auto ownerIt = idx.ampIndex.find(*ref->ownerKey); ownerIt != idx.ampIndex.end())
      visitAmp(ownerIt->second, seedIdx);
    if (const auto supIt = idx.ampIndex.find(ref->preset->settings.supportCustomId); supIt != idx.ampIndex.end())
      visitAmp(supIt->second, seedIdx);
  }

  for (size_t q = 0; q < queue.size(); ++q)
  {
    const size_t ampIdx = queue[q].first;
    const int seedIdx = queue[q].second;
    if (!ampScanned[ampIdx])
    {
      ampScanned[ampIdx] = 1;
      const auto bank = incoming.presetBanks.find(incoming.amps[ampIdx].id);
      if (bank != incoming.presetBanks.end())
      {
        auto& edges = ampSupportEdges[ampIdx];
        for (const auto& pr : bank->second)
        {
          lockSettingsIrsAndPedals(pr.settings);
          if (const auto supIt = idx.ampIndex.find(pr.settings.supportCustomId); supIt != idx.ampIndex.end())
            edges.push_back(supIt->second);
        }
      }
    }
    for (const size_t nextAmp : ampSupportEdges[ampIdx])
      visitAmp(nextAmp, seedIdx);
  }

  std::unordered_set<std::string_view> lockedPresets;
  lockedPresets.reserve(idx.presetById.size());
  for (size_t ampIdx = 0; ampIdx < numAmps; ++ampIdx)
  {
    if (src1[ampIdx] == -1)
      continue;
    const auto bank = incoming.presetBanks.find(incoming.amps[ampIdx].id);
    if (bank == incoming.presetBanks.end())
      continue;
    const bool allLocked = (src2[ampIdx] != -1);
    const std::string_view onlySeedId =
      allLocked ? std::string_view{} : std::string_view(seeds[static_cast<size_t>(src1[ampIdx])]->preset->id);
    for (const auto& pr : bank->second)
      if (!pr.id.empty() && (allLocked || pr.id != onlySeedId) && lockedPresets.insert(pr.id).second)
        locked.presetIds.push_back(pr.id);
  }
  return locked;
}

// Narrow a Pack to the ticked ids. Payload bytes for dropped items go too: an
// unticked IR must not leave its wav behind in the user's library.
inline PackContents SubsetPack(const PackContents& full, const ImportTicks& ticks)
{
  PackContents out = full;
  auto& r = out.library;

  const std::unordered_set<std::string_view> ampSet(ticks.ampIds.begin(), ticks.ampIds.end());
  const std::unordered_set<std::string_view> irSet(ticks.irIds.begin(), ticks.irIds.end());
  const std::unordered_set<std::string_view> pedalSet(ticks.pedalIds.begin(), ticks.pedalIds.end());
  const std::unordered_set<std::string_view> presetSet(ticks.presetIds.begin(), ticks.presetIds.end());

  r.amps.erase(std::remove_if(r.amps.begin(), r.amps.end(),
                              [&ampSet](const custom::CustomAmp& a) { return ampSet.find(a.id) == ampSet.end(); }),
               r.amps.end());
  r.irs.erase(std::remove_if(r.irs.begin(), r.irs.end(),
                             [&irSet](const content::IRItem& i) { return irSet.find(i.id) == irSet.end(); }),
              r.irs.end());
  r.pedals.erase(
    std::remove_if(r.pedals.begin(), r.pedals.end(),
                   [&pedalSet](const content::PedalItem& p) { return pedalSet.find(p.id) == pedalSet.end(); }),
    r.pedals.end());
  for (auto bank = r.presetBanks.begin(); bank != r.presetBanks.end();)
  {
    auto& presets = bank->second;
    presets.erase(
      std::remove_if(presets.begin(), presets.end(),
                     [&presetSet](const content::Preset& p) { return presetSet.find(p.id) == presetSet.end(); }),
      presets.end());
    bank = presets.empty() ? r.presetBanks.erase(bank) : std::next(bank);
  }

  std::unordered_set<std::string_view> needed;
  for (const auto& a : r.amps)
    for (const auto& f : a.files)
      if (custom::FileAssigned(f))
        needed.insert(f.storedPath);
  for (const auto& ir : r.irs)
    needed.insert(ir.file);
  for (const auto& p : r.pedals)
    needed.insert(p.file);
  for (auto f = out.files.begin(); f != out.files.end();)
    f = needed.find(f->first) != needed.end() ? std::next(f) : out.files.erase(f);

  // The sender's PLAY board is not the ticked items' to replace: ApplyPack takes
  // only the switches whose Sound is coming (see MergeSelectedMidiSlots).
  out.midiSlotsPartial = full.includesMidiSoundMap && !ticks.AllSelected(full);
  return out;
}

// Reset deletes everything the Pack does not carry, so it is only honest when the
// whole non-empty Pack is coming: a subset Reset would delete the user's library
// down to the handful of rows they happened to tick, while a vacuously complete
// empty Pack would delete the whole local library. `userTicks` must be the raw
// choices, before companion closure adds locked requirements back.
inline bool ResetAllowed(const PackContents& full, const ImportTicks& userTicks)
{
  const bool hasAny = !full.library.amps.empty() || !full.library.irs.empty() || !full.library.pedals.empty()
                      || PresetCount(full.library) > 0;
  return full.ok && hasAny && userTicks.AllSelected(full);
}

// ---------------------------------------------------------------------------
// Import: preview
// ---------------------------------------------------------------------------

// One incoming library item, with what the local library already thinks about it.
// The tick list is drawn from this, so the rows and the ids stay the same object.
enum class ItemKind
{
  Amp,
  Ir,
  Pedal,
  Preset
};

struct ImportItem
{
  ItemKind kind = ItemKind::Amp;
  std::string id;
  std::string label; // Pack wording (what lands on Overwrite / Add-new)
  std::string localLabel; // local wording when present; Keep mine shows this
  bool present = false; // an item with this id is already here
  bool nameCollision = false; // same name, different id: both are kept
  bool sounding = false; // this instance is playing it right now
};

// Every item the Pack carries, in preview order. `soundingIds` is whatever this
// instance's rig is playing; empty from a headless caller.
inline std::vector<ImportItem> ImportItems(const content::Registry& current, const PackContents& pack,
                                           const std::vector<std::string>& soundingIds = {})
{
  using namespace detail;
  std::vector<ImportItem> out;
  const auto& incoming = pack.library;
  const RegistryIndex curIdx(current);
  const RegistryIndex incIdx(incoming);

  std::unordered_set<std::string_view> soundingSet;
  soundingSet.reserve(soundingIds.size());
  for (const auto& id : soundingIds)
    if (!id.empty())
      soundingSet.insert(id);
  auto sounding = [&soundingSet](const std::string& id) {
    return !id.empty() && soundingSet.find(id) != soundingSet.end();
  };

  std::unordered_set<std::string_view> curAmpNames;
  curAmpNames.reserve(current.amps.size());
  for (const auto& mine : current.amps)
    curAmpNames.insert(mine.name);

  std::unordered_set<std::string_view> curIrNames;
  curIrNames.reserve(current.irs.size());
  for (const auto& mine : current.irs)
    curIrNames.insert(mine.name);

  std::unordered_set<std::string_view> curPedalNames;
  curPedalNames.reserve(current.pedals.size());
  for (const auto& mine : current.pedals)
    curPedalNames.insert(mine.name);

  out.reserve(incoming.amps.size() + incoming.irs.size() + incoming.pedals.size() + incIdx.presetById.size());

  for (const auto& a : incoming.amps)
  {
    const auto* mine = curIdx.FindAmp(current, a.id);
    ImportItem item{ItemKind::Amp, a.id, "Custom amp \"" + a.name + "\"", "", mine != nullptr, false, sounding(a.id)};
    if (mine)
      item.localLabel = "Custom amp \"" + mine->name + "\"";
    else
      item.nameCollision = curAmpNames.find(a.name) != curAmpNames.end();
    out.push_back(std::move(item));
  }
  for (const auto& ir : incoming.irs)
  {
    const auto* mine = curIdx.FindIr(ir.id);
    ImportItem item{ItemKind::Ir, ir.id, "IR \"" + ir.name + "\"", "", mine != nullptr, false, sounding(ir.id)};
    if (mine)
      item.localLabel = "IR \"" + mine->name + "\"";
    else
      item.nameCollision = curIrNames.find(ir.name) != curIrNames.end();
    out.push_back(std::move(item));
  }
  for (const auto& p : incoming.pedals)
  {
    const auto* mine = curIdx.FindPedal(p.id);
    ImportItem item{ItemKind::Pedal, p.id, "Pedal \"" + p.name + "\"", "", mine != nullptr, false, sounding(p.id)};
    if (mine)
      item.localLabel = "Pedal \"" + mine->name + "\"";
    else
      item.nameCollision = curPedalNames.find(p.name) != curPedalNames.end();
    out.push_back(std::move(item));
  }
  for (const auto& bank : incoming.presetBanks)
  {
    const std::string incOwnerLabel = OwnerDisplayNameIndexed(incoming, incIdx, bank.first);
    const auto mineBank = current.presetBanks.find(bank.first);
    std::unordered_set<std::string_view> bankNames;
    if (mineBank != current.presetBanks.end())
    {
      bankNames.reserve(mineBank->second.size());
      for (const auto& other : mineBank->second)
        bankNames.insert(other.name);
    }
    for (const auto& pr : bank.second)
    {
      const auto* curRef = curIdx.FindPreset(pr.id);
      ImportItem item{
        ItemKind::Preset, pr.id, PresetWithAmpLabelFromOwner(pr.name, incOwnerLabel), "", curRef != nullptr, false,
        sounding(pr.id)};
      if (curRef)
        item.localLabel = PresetWithAmpLabelFromOwner(
          curRef->preset->name, OwnerDisplayNameIndexed(current, curIdx, *curRef->ownerKey));
      else if (mineBank != current.presetBanks.end())
        item.nameCollision = bankNames.find(pr.name) != bankNames.end();
      out.push_back(std::move(item));
    }
  }
  return out;
}

struct ImportPreview
{
  std::vector<std::string> adds;
  std::vector<std::string> replaces;
  // Same name, different id. Not a replace: both are kept, and the preview says so,
  // because silently merging two people's "Plexi" loses one of them.
  std::vector<std::string> nameCollisions;
  std::vector<std::string> removals; // Reset only
  std::vector<std::string> inUseReloads; // ids this instance is currently playing
  bool writesSettings = false;
  bool replacesMidiSoundMap = false;

  bool Empty() const { return adds.empty() && replaces.empty() && removals.empty(); }
};

// `soundingIds` is whatever this instance's rig is playing (custom amp ids, IR ids,
// pedal ids). Empty from a headless caller.
inline ImportPreview BuildImportPreview(const content::Registry& current, const PackContents& packContents,
                                        ImportVerb verb, bool alsoSettings, bool standalone,
                                        const std::vector<std::string>& soundingIds = {})
{
  using namespace detail;
  ImportPreview out;
  const auto& incoming = packContents.library;

  for (const auto& item : ImportItems(current, packContents, soundingIds))
  {
    if (!item.present)
    {
      out.adds.push_back(item.label);
      if (item.nameCollision)
        out.nameCollisions.push_back(item.label);
    }
    else if (verb != ImportVerb::Add) // Add keeps mine: nothing happens to this item
    {
      out.replaces.push_back(item.label);
      if (item.sounding)
        out.inUseReloads.push_back(item.label);
    }
  }

  if (verb == ImportVerb::Reset)
  {
    const RegistryIndex incIdx(incoming);
    const RegistryIndex curIdx(current);
    // Named, not counted: "3 items will be deleted" is not consent.
    for (const auto& a : current.amps)
      if (!incIdx.FindAmp(incoming, a.id))
        out.removals.push_back("Custom amp \"" + a.name + "\"");
    for (const auto& ir : current.irs)
      if (!incIdx.FindIr(ir.id))
        out.removals.push_back("IR \"" + ir.name + "\"");
    for (const auto& p : current.pedals)
      if (!incIdx.FindPedal(p.id))
        out.removals.push_back("Pedal \"" + p.name + "\"");
    for (const auto& bank : current.presetBanks)
    {
      const std::string curOwnerLabel = OwnerDisplayNameIndexed(current, curIdx, bank.first);
      for (const auto& pr : bank.second)
        if (!incIdx.FindPreset(pr.id))
          out.removals.push_back(PresetWithAmpLabelFromOwner(pr.name, curOwnerLabel));
    }
  }

  // Machine settings are standalone-only and ride their own checkbox, never one of
  // the three verbs. A plugin has no volum-settings.json to write.
  out.writesSettings = standalone && alsoSettings && !packContents.settingsJson.empty();
  out.replacesMidiSoundMap = packContents.includesMidiSoundMap && (alsoSettings || !standalone);
  return out;
}

// ---------------------------------------------------------------------------
// Import: transactional apply
// ---------------------------------------------------------------------------

struct ImportResult
{
  bool ok = false;
  // True once the library Save has landed, even when the later machine-settings
  // write fails. The caller still reloads replaced captures in that case.
  bool libraryCommitted = false;
  std::string error;
  std::vector<std::string> replacedIds; // ids whose payload changed, for a rig reload
  size_t replacedItemCount = 0; // all replaced preview rows, including presets
  std::filesystem::path backupPath; // the prior library file, kept
  std::vector<std::string> notices; // recovery details for the Pack log

  explicit operator bool() const { return ok; }
};

// A second machine-settings document that has to land together with the library.
struct MachineSidecar
{
  std::filesystem::path path;
  nlohmann::json document;
};

// Failure injection for import transaction tests. Production callers leave this
// null; tests use it to model a process dying after a live payload write.
struct ImportTestHooks
{
  size_t interruptAfterPayloadWrites = 0;
  size_t failBeforePayloadWrite = 0;
  bool interruptAfterCatalogSave = false;
};

namespace detail
{
inline bool CopyPayloadFile(const std::filesystem::path& from, const std::filesystem::path& to)
{
  std::error_code ec;
  if (from.empty() || to.empty())
    return false;
  std::filesystem::create_directories(to.parent_path(), ec);
  if (ec)
    return false;
  std::filesystem::remove(to, ec);
  std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, ec);
  return !ec;
}

inline bool ValidateMachineSettings(const std::string& text, std::string* sanitized = nullptr)
{
  try
  {
    const auto json = nlohmann::json::parse(text);
    if (!json.is_object())
      return false;
    VoLumAmpSettings amps[kAmpCount]{};
    VoLumEffectSettings effects;
    int lastAmp = 0;
    bool healed = false;
    VolumUserSettingsFromJson(json, amps, kAmpCount, &lastAmp, &effects, &healed);
    if (sanitized)
    {
      static const char* kSharedMachineKeys[] = {
        "version",
        "lastAmpIdx",
        "preLocked",
        "postLocked",
        "liteMode",
        "animatePlayArt",
        "CalibrateInput",
        "InputCalibrationLevel",
        "liveLockedPre",
        "liveLockedPost",
        "amps",
        "effects",
        "volumCustomMainId",
        "volumActivePresetId",
        "midiCh",
        "midiRecallCc",
        "volumUiMode",
        "lastPlaySlot",
        "volumActivePresetIdByOwner",
        "volumCustomScenes",
        kOutputModeMachineKey, // the standalone's Output mode travels with the machine settings
      };
      nlohmann::json filtered = nlohmann::json::object();
      for (const char* key : kSharedMachineKeys)
        if (json.contains(key))
          filtered[key] = json.at(key);
      *sanitized = filtered.dump(2);
    }
    return true;
  }
  catch (...)
  {
    return false;
  }
}

// Merge the Pack's pedals into `reg`. A PRE slot holds a capture *index*, and the
// pool of custom indexes is 64..127, so an incoming pedal that needs a fresh index
// when the pool is spent cannot be added: it is counted in the return value, never
// given a slot past kCustomPedalIndexMax (a PRE capture param cannot hold one).
// `remap` maps the Pack's index to the one the pedal ended up with.
inline size_t MergePedals(content::Registry& reg, const content::Registry& incoming, bool packWins,
                          std::vector<std::string>* replacedIds, std::map<int, int>& remap)
{
  size_t noRoom = 0;
  // The Pack's counter is a hint, and only one inside the pool is taken: a spent or
  // hand-built counter would otherwise park this library's at 128+ and refuse every
  // pedal the user adds afterwards, for pedals that get a fresh index here anyway.
  if (incoming.nextPedalIndex <= content::kCustomPedalIndexMax)
    reg.nextPedalIndex = std::max(reg.nextPedalIndex, incoming.nextPedalIndex);
  for (const auto& theirs : incoming.pedals)
  {
    content::PedalItem* mine = nullptr;
    for (auto& p : reg.pedals)
      if (p.id == theirs.id)
      {
        mine = &p;
        break;
      }
    if (mine)
    {
      // Same pedal, already here. Its local index is what local presets and scenes
      // point at, so that index survives the replace whatever the Pack says.
      const int keep = mine->legacyIndex;
      if (packWins)
      {
        *mine = theirs;
        mine->legacyIndex = keep;
        if (replacedIds)
          replacedIds->push_back(theirs.id);
      }
      if (theirs.legacyIndex != keep)
        remap[theirs.legacyIndex] = keep;
      continue;
    }
    bool taken = false;
    for (const auto& p : reg.pedals)
      if (p.legacyIndex == theirs.legacyIndex)
        taken = true;
    content::PedalItem added = theirs;
    if (taken || added.legacyIndex < content::kCustomPedalIndexBase
        || added.legacyIndex > content::kCustomPedalIndexMax)
    {
      added.legacyIndex = std::max(reg.nextPedalIndex, content::kCustomPedalIndexBase);
      if (added.legacyIndex > content::kCustomPedalIndexMax)
      {
        ++noRoom;
        continue;
      }
      remap[theirs.legacyIndex] = added.legacyIndex;
    }
    reg.nextPedalIndex = std::max(reg.nextPedalIndex, added.legacyIndex + 1);
    reg.pedals.push_back(added);
  }
  return noRoom;
}

// A partial import's share of the sender's PLAY board: the switches whose Sound is
// one of the items that came along (a preset of an incoming bank, or an amp-only
// Sound on an incoming custom amp). Everything else on either board is left alone;
// the Add verb keeps mine, so it only fills switches that are free here.
inline void MergeSelectedMidiSlots(content::Registry& reg, const content::Registry& incoming, ImportVerb verb)
{
  for (const auto& slot : incoming.midiSoundMap)
  {
    const auto& sound = slot.second;
    bool selected = false;
    if (!sound.presetId.empty())
    {
      std::string owner;
      size_t at = 0;
      selected = FindPreset(incoming, sound.presetId, owner, at) && owner == sound.ampId;
    }
    else
      selected = FindAmp(incoming, sound.ampId) != nullptr;
    if (!selected)
      continue;
    if (verb == ImportVerb::Add)
      reg.midiSoundMap.emplace(slot.first, sound);
    else
      reg.midiSoundMap[slot.first] = sound;
  }
}

inline std::vector<std::string> CollectPayloads(const content::Registry& r)
{
  std::vector<std::string> paths;
  for (const auto& a : r.amps)
    for (const auto& f : a.files)
      if (!f.storedPath.empty())
        paths.push_back(f.storedPath);
  for (const auto& ir : r.irs)
    if (!ir.file.empty())
      paths.push_back(ir.file);
  for (const auto& p : r.pedals)
    if (!p.file.empty())
      paths.push_back(p.file);
  return paths;
}

inline bool RegistryReferencesPath(const content::Registry& r, const std::string& rel)
{
  const std::string folded = CaseFoldEntryName(rel);
  for (const auto& path : CollectPayloads(r))
    if (CaseFoldEntryName(path) == folded)
      return true;
  return false;
}

inline void RemapPayloadPath(content::Registry& r, const std::string& from, const std::string& to)
{
  for (auto& amp : r.amps)
    for (auto& file : amp.files)
      if (file.storedPath == from)
        file.storedPath = to;
  for (auto& ir : r.irs)
    if (ir.file == from)
      ir.file = to;
  for (auto& pedal : r.pedals)
    if (pedal.file == from)
      pedal.file = to;
}

inline bool ReadRegistryFile(const std::filesystem::path& path, content::Registry& out)
{
  std::string text;
  if (!ReadWholeFile(path, text))
    return false;
  try
  {
    const auto json = nlohmann::json::parse(text);
    if (!json.is_object())
      return false;
    out = content::RegistryFromJson(json);
    return true;
  }
  catch (...)
  {
    return false;
  }
}

inline bool QuarantineTransaction(const std::filesystem::path& stage, const std::filesystem::path& base,
                                  std::vector<std::string>& notices)
{
  std::error_code ec;
  std::filesystem::path quarantine;
  for (int attempt = 0; attempt < 64; ++attempt)
  {
    quarantine = base / (".volumpack-quarantine-" + content::MintRawId("journal"));
    if (!std::filesystem::exists(quarantine, ec))
      break;
  }
  ec.clear();
  std::filesystem::rename(stage, quarantine, ec);
  if (ec)
    return false;
  notices.push_back("quarantined damaged interrupted-import journal at " + quarantine.filename().string());
  return true;
}

inline bool RecoverTransaction(content::ContentStore& store, const std::filesystem::path& transaction,
                               const std::filesystem::path& backup, std::vector<std::string>& notices)
{
  std::error_code ec;
  const auto journal = transaction / "transaction.json";
  if (!std::filesystem::exists(journal, ec))
  {
    std::filesystem::remove_all(transaction, ec);
    return !ec;
  }

  content::Registry durable;
  std::string text;
  std::vector<std::string> paths;
  bool damaged = !ReadRegistryFile(store.RegistryPath(), durable) || !ReadWholeFile(journal, text);
  if (!damaged)
  {
    try
    {
      const auto values = nlohmann::json::parse(text);
      damaged = !values.is_array();
      if (!damaged)
        for (const auto& value : values)
        {
          if (!value.is_string())
          {
            damaged = true;
            break;
          }
          const std::string rel = value.get<std::string>();
          if (!content::IsSafeStoredRelPath(rel))
          {
            damaged = true;
            break;
          }
          paths.push_back(rel);
        }
    }
    catch (...)
    {
      damaged = true;
    }
  }
  if (damaged)
    return QuarantineTransaction(transaction, store.BaseDir(), notices);

  bool anyPublishedPathCommitted = false;
  for (const auto& rel : paths)
    anyPublishedPathCommitted = anyPublishedPathCommitted || RegistryReferencesPath(durable, rel);
  const auto pendingBackup = transaction / "pre-import.json";
  content::Registry preImport;
  const bool pendingBackupExists = std::filesystem::exists(pendingBackup, ec);
  const bool havePendingBackup = pendingBackupExists && ReadRegistryFile(pendingBackup, preImport);
  if (pendingBackupExists && !havePendingBackup)
    return QuarantineTransaction(transaction, store.BaseDir(), notices);
  const bool durableChanged =
    havePendingBackup && content::RegistryToJson(durable) != content::RegistryToJson(preImport);
  const bool committed = paths.empty() || anyPublishedPathCommitted || durableChanged;

  if (committed)
  {
    if (havePendingBackup)
    {
      std::string bytes;
      if (!ReadWholeFile(pendingBackup, bytes) || !WriteWholeFileAtomically(backup, bytes))
        return false;
    }
  }
  else
  {
    for (const auto& rel : paths)
      if (!RegistryReferencesPath(durable, rel))
      {
        std::filesystem::remove(store.ResolveStored(rel), ec);
        if (ec)
          return false;
      }
  }

  std::filesystem::remove_all(transaction, ec);
  return !ec;
}

inline bool RecoverInterruptedImport(content::ContentStore& store, const std::filesystem::path& stageRoot,
                                     const std::filesystem::path& rollback, const std::filesystem::path& backup,
                                     std::vector<std::string>& notices)
{
  std::error_code ec;

  // Recover transactions written by the earlier 1.3.0 implementation. Its
  // rollback directory is safe to replay only while the catalog still equals
  // the pre-import backup; a changed catalog means Save reached its commit.
  if (std::filesystem::exists(rollback, ec))
  {
    std::string liveRegistry;
    std::string backedRegistry;
    const bool uncommitted = ReadWholeFile(store.RegistryPath(), liveRegistry) && ReadWholeFile(backup, backedRegistry)
                             && liveRegistry == backedRegistry;
    if (uncommitted)
      for (std::filesystem::recursive_directory_iterator it(rollback, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file())
        {
          const auto rel = std::filesystem::relative(it->path(), rollback, ec);
          if (ec || !CopyPayloadFile(it->path(), store.BaseDir() / rel))
            return false;
        }
    if (ec)
      return false;
    std::filesystem::remove_all(rollback, ec);
    if (ec)
      return false;
  }

  if (!std::filesystem::exists(stageRoot, ec))
    return !ec;

  // Recover journals written by the first 1.3.0 development implementation.
  // New imports use one locked child directory per transaction.
  if (std::filesystem::exists(stageRoot / "transaction.json", ec))
  {
    if (!RecoverTransaction(store, stageRoot, backup, notices))
      return false;
    return true;
  }

  std::vector<std::filesystem::path> transactions;
  for (std::filesystem::directory_iterator it(stageRoot, ec), end; !ec && it != end; it.increment(ec))
    if (it->is_directory())
      transactions.push_back(it->path());
  if (ec)
    return false;

  for (const auto& transaction : transactions)
  {
    content::RegistryFileLock transactionLock;
    if (!transactionLock.Acquire(transaction / "transaction.lock", 0))
      continue; // a live importer owns this stage
    transactionLock.Release();
    if (!RecoverTransaction(store, transaction, backup, notices))
      return false;
  }
  if (std::filesystem::is_empty(stageRoot, ec))
    std::filesystem::remove(stageRoot, ec);
  return !ec;
}
} // namespace detail

// Validate, stage, lock, publish copy-on-write payloads, then persist the catalog.
// No file named by the current catalog is overwritten, so a process death before
// Save leaves a complete old library. A journal removes orphan transaction files
// on the next attempt; after Save it distinguishes committed files by whether the
// durable catalog references them. The library lock remains held through catalog
// commit, backup promotion and stage cleanup.
//
// `dualAmpSidecar` is the Dual Amp half of the machine settings (its own file, so
// older builds never see dual fields in the shared one). It is written to a
// temporary beside its target before the library is touched, so a sidecar that
// cannot be written fails the import with nothing changed; only the final rename
// happens after the commit.
inline ImportResult ApplyPack(content::ContentStore& store, const PackContents& packContents, ImportVerb verb,
                              bool alsoSettings, bool standalone, const std::filesystem::path& settingsPath = {},
                              int lockTimeoutMs = 4000, const ImportTestHooks* testHooks = nullptr,
                              const MachineSidecar* dualAmpSidecar = nullptr)
{
  using namespace detail;
  ImportResult out;
  if (!packContents)
  {
    out.error = packContents.error.empty() ? "This Pack could not be read." : packContents.error;
    return out;
  }
  const bool applySettings = standalone && alsoSettings;
  std::string sanitizedSettings;
  if (applySettings && !packContents.settingsJson.empty()
      && !detail::ValidateMachineSettings(packContents.settingsJson, &sanitizedSettings))
  {
    out.error = "This Pack contains invalid machine settings.";
    return out;
  }

  std::error_code ec;
  const auto base = store.BaseDir();
  if (base.empty())
  {
    out.error = "No content library folder.";
    return out;
  }

  // 1. Take the writer lock and finish recovery from any interrupted earlier
  // attempt before touching its stage/rollback data.
  const auto stageRoot = base / ".volumpack-stage";
  const auto rollback = base / ".volumpack-rollback";
  const auto backup = base / "volum-content.json.packbak";
  std::lock_guard<std::recursive_mutex> mutex(content::ContentStoreMutex());
  content::RegistryFileLock fileLock;
  if (!fileLock.Acquire(store.LockPath(), lockTimeoutMs))
  {
    out.error = "Your library is in use by another VoLum - the import was not applied.";
    return out;
  }
  if (!RecoverInterruptedImport(store, stageRoot, rollback, backup, out.notices))
  {
    out.error = "Could not recover the previous interrupted Pack import.";
    return out;
  }

  // Refuse before anything is staged: a pedal that cannot get one of the 64 custom
  // slots would leave the Pack's presets pointing at somebody else's capture.
  {
    content::Registry scratch;
    scratch.pedals = store.reg().pedals;
    scratch.nextPedalIndex = store.reg().nextPedalIndex;
    std::map<int, int> unused;
    const size_t noRoom = MergePedals(scratch, packContents.library, verb != ImportVerb::Add, nullptr, unused);
    if (noRoom > 0)
    {
      out.error = "This Pack needs " + std::to_string(noRoom)
                  + (noRoom == 1 ? " more custom pedal" : " more custom pedals")
                  + " than your library has room for (the limit is "
                  + std::to_string(content::kCustomPedalIndexMax - content::kCustomPedalIndexBase + 1)
                  + "). Nothing was imported.";
      return out;
    }
  }

  // Stage the Dual Amp sidecar while nothing has changed yet. Whatever happens to
  // the library from here on, this file is either renamed into place or removed.
  struct TempFileGuard
  {
    std::filesystem::path path;
    ~TempFileGuard()
    {
      std::error_code removeEc;
      if (!path.empty())
        std::filesystem::remove(path, removeEc);
    }
  } sidecarTmp;
  const bool writeSidecar =
    applySettings && !packContents.settingsJson.empty() && dualAmpSidecar && !dualAmpSidecar->path.empty();
  if (writeSidecar)
  {
    std::filesystem::create_directories(dualAmpSidecar->path.parent_path(), ec);
    ec.clear();
    const auto tmp = volum::MakeAtomicJsonTempPath(dualAmpSidecar->path);
    if (!WriteWholeFile(tmp, dualAmpSidecar->document.dump(2)))
    {
      std::filesystem::remove(tmp, ec);
      out.error = "The machine settings could not be written - the import was not applied.";
      return out;
    }
    sidecarTmp.path = tmp;
  }

  std::filesystem::create_directories(stageRoot, ec);
  if (ec)
  {
    out.error = "Could not create the Pack staging folder.";
    return out;
  }
  std::filesystem::path stage;
  bool stageCreated = false;
  for (int attempt = 0; attempt < 64; ++attempt)
  {
    stage = stageRoot / content::MintRawId("transaction");
    if (std::filesystem::create_directory(stage, ec))
    {
      stageCreated = true;
      break;
    }
    if (ec)
    {
      out.error = "Could not create the Pack transaction.";
      return out;
    }
  }
  if (!stageCreated)
  {
    out.error = "Could not reserve the Pack transaction.";
    return out;
  }
  content::RegistryFileLock stageLock;
  if (!stageLock.Acquire(stage / "transaction.lock", 0))
  {
    out.error = "Could not lock the Pack transaction.";
    return out;
  }
  auto removeStage = [&]() {
    stageLock.Release();
    std::filesystem::remove_all(stage, ec);
    std::error_code emptyEc;
    if (std::filesystem::is_empty(stageRoot, emptyEc))
      std::filesystem::remove(stageRoot, emptyEc);
  };

  // 2. Stage every payload file beside the library. Nothing in the live tree is
  // touched yet, so a failure here is a no-op for the user.
  for (const auto& f : packContents.files)
  {
    if (!content::IsSafeStoredRelPath(f.first))
    {
      removeStage();
      out.error = "This Pack contains an unsafe file path.";
      return out;
    }
    if (!WriteWholeFile(stage / content::PathFromUtf8(f.first), f.second))
    {
      removeStage();
      out.error = "Could not stage the Pack's files.";
      return out;
    }
  }

  // 3. Stage the pre-import catalog for later backup promotion. The existing
  // .packbak remains the last successful undo point until this import commits.
  content::Registry olderBackupReg;
  const bool haveOlderBackup = ReadRegistryFile(backup, olderBackupReg);
  content::Registry preImportReg;
  std::string preImportBytes;
  bool havePreImport = false;
  if (std::filesystem::exists(store.RegistryPath(), ec))
  {
    havePreImport =
      ReadWholeFile(store.RegistryPath(), preImportBytes) && ReadRegistryFile(store.RegistryPath(), preImportReg);
    if (!havePreImport || !WriteWholeFileAtomically(stage / "pre-import.json", preImportBytes))
    {
      removeStage();
      out.error = "Could not back up your library before importing.";
      return out;
    }
  }

  // 4. Publish payloads copy-on-write. A conflicting live path is never replaced:
  // the incoming catalog is remapped to a transaction-specific path, following
  // the custom-NAM import pattern. A crash before Save therefore leaves the old
  // catalog and every file it names intact.
  content::Registry incoming = packContents.library;
  std::vector<std::pair<std::string, std::string>> writes;
  std::vector<std::string> published;
  for (const auto& f : packContents.files)
  {
    std::string targetRel = f.first;
    const auto originalDst = store.ResolveStored(f.first);
    std::string existingBytes;
    ec.clear();
    const bool existed = !originalDst.empty() && std::filesystem::exists(originalDst, ec);
    if (ec)
    {
      removeStage();
      out.error = "Could not inspect the Pack's destination files.";
      return out;
    }
    const bool sameBytes = existed && ReadWholeFile(originalDst, existingBytes) && existingBytes == f.second;
    if (sameBytes)
      continue;
    if (existed)
    {
      const size_t slash = f.first.find_last_of('/');
      const std::string prefix = slash == std::string::npos ? "" : f.first.substr(0, slash + 1);
      const std::string leaf = slash == std::string::npos ? f.first : f.first.substr(slash + 1);
      bool found = false;
      for (int attempt = 0; attempt < 64; ++attempt)
      {
        targetRel = prefix + content::MintRawId("pack") + "__" + leaf;
        if (!std::filesystem::exists(store.ResolveStored(targetRel), ec))
        {
          found = true;
          break;
        }
      }
      if (!found)
      {
        removeStage();
        out.error = "Could not reserve safe paths for the Pack's files.";
        return out;
      }
      RemapPayloadPath(incoming, f.first, targetRel);
    }
    writes.push_back({f.first, targetRel});
    published.push_back(targetRel);
  }
  if (!WriteWholeFileAtomically(stage / "transaction.json", nlohmann::json(published).dump()))
  {
    removeStage();
    out.error = "Could not stage the Pack transaction.";
    return out;
  }

  auto abandonPublish = [&]() {
    for (const auto& rel : published)
      std::filesystem::remove(store.ResolveStored(rel), ec);
    removeStage();
  };

  size_t publishedCount = 0;
  for (const auto& write : writes)
  {
    if (testHooks && testHooks->failBeforePayloadWrite == publishedCount + 1)
    {
      abandonPublish();
      out.error = "Injected Pack payload write failure.";
      return out;
    }
    const auto dst = store.ResolveStored(write.second);
    std::filesystem::create_directories(dst.parent_path(), ec);
    if (ec)
    {
      abandonPublish();
      out.error = "Could not write the Pack's files into your library.";
      return out;
    }
    std::filesystem::rename(stage / content::PathFromUtf8(write.first), dst, ec);
    if (ec)
    {
      ec.clear();
      std::filesystem::copy_file(stage / content::PathFromUtf8(write.first), dst, ec);
      if (ec)
      {
        abandonPublish();
        out.error = "Could not write the Pack's files into your library.";
        return out;
      }
    }
    ++publishedCount;
    if (testHooks && testHooks->interruptAfterPayloadWrites > 0
        && publishedCount >= testHooks->interruptAfterPayloadWrites)
    {
      out.error = "Injected interrupted import.";
      return out;
    }
  }

  // 5. Merge the library while both the in-process mutex and file lock are held.
  const content::Registry priorReg = store.reg();
  auto& reg = store.reg();
  const bool packWins = verb != ImportVerb::Add;
  PackContents effectivePack;
  effectivePack.ok = true;
  effectivePack.library = incoming;
  effectivePack.includesMidiSoundMap = packContents.includesMidiSoundMap;
  if (!packContents.settingsJson.empty())
    effectivePack.settingsJson = "{}";
  out.replacedItemCount = BuildImportPreview(priorReg, effectivePack, verb, alsoSettings, standalone).replaces.size();

  auto mergeVector = [&](auto& mine, const auto& theirs, auto idOf) {
    std::unordered_map<std::string, size_t> indexById;
    indexById.reserve(mine.size() + theirs.size());
    for (size_t i = 0; i < mine.size(); ++i)
      indexById.try_emplace(idOf(mine[i]), i);
    for (const auto& item : theirs)
    {
      const auto id = idOf(item);
      if (const auto it = indexById.find(id); it != indexById.end())
      {
        if (packWins)
        {
          mine[it->second] = item;
          out.replacedIds.push_back(id);
        }
      }
      else
      {
        indexById.emplace(id, mine.size());
        mine.push_back(item);
      }
    }
  };

  mergeVector(reg.amps, incoming.amps, [](const custom::CustomAmp& a) { return a.id; });
  mergeVector(reg.irs, incoming.irs, [](const content::IRItem& i) { return i.id; });

  // Pedals are the one item referenced by something other than its id: a PRE slot
  // holds a capture *index*. Two libraries that each minted index 64 would collide
  // on import, and the loser's presets would silently play the winner's pedal, so
  // an incoming pedal may have to be renumbered and the Pack's own presets remapped
  // to follow it.
  std::map<int, int> pedalIndexRemap;
  MergePedals(reg, incoming, packWins, &out.replacedIds, pedalIndexRemap);

  auto remapPedals = [&pedalIndexRemap](VoLumAmpSettings& s) {
    for (int* capture : {&s.preNam1Capture, &s.preNam2Capture})
    {
      const auto it = pedalIndexRemap.find(*capture);
      if (it != pedalIndexRemap.end())
        *capture = it->second;
    }
  };

  for (const auto& bank : incoming.presetBanks)
  {
    auto& mine = reg.presetBanks[bank.first];
    std::unordered_map<std::string, size_t> indexById;
    indexById.reserve(mine.size() + bank.second.size());
    for (size_t i = 0; i < mine.size(); ++i)
      indexById.try_emplace(mine[i].id, i);
    for (const auto& incomingPreset : bank.second)
    {
      content::Preset pr = incomingPreset;
      remapPedals(pr.settings);
      if (const auto it = indexById.find(pr.id); it != indexById.end())
      {
        if (packWins)
          mine[it->second] = std::move(pr);
      }
      else
      {
        indexById.emplace(pr.id, mine.size());
        mine.push_back(std::move(pr));
      }
    }
  }

  if (verb == ImportVerb::Reset)
  {
    const RegistryIndex incIdx(incoming);
    // Collect first, delete after: the Remove* methods sweep references and erase
    // from the very vectors being walked.
    std::vector<std::string> dropAmps, dropIrs, dropPedals;
    for (const auto& a : reg.amps)
      if (!incIdx.FindAmp(incoming, a.id))
        dropAmps.push_back(a.id);
    for (const auto& ir : reg.irs)
      if (!incIdx.FindIr(ir.id))
        dropIrs.push_back(ir.id);
    for (const auto& p : reg.pedals)
      if (!incIdx.FindPedal(p.id))
        dropPedals.push_back(p.id);
    for (auto& bank : reg.presetBanks)
    {
      auto& mine = bank.second;
      mine.erase(std::remove_if(
                   mine.begin(), mine.end(), [&incIdx](const content::Preset& p) { return !incIdx.FindPreset(p.id); }),
                 mine.end());
    }
    for (const auto& id : dropAmps)
      store.RemoveCustomAmp(id);
    for (const auto& id : dropIrs)
      store.RemoveIR(id);
    for (const auto& id : dropPedals)
      store.RemovePedal(id);
  }
  if (havePreImport)
    for (const auto& rel : CollectPayloads(preImportReg))
      store.CancelStoredFileDelete(rel);

  // 6. MIDI map is library content (plugin + standalone). Machine settings file
  // stays standalone-only.
  if (packContents.includesMidiSoundMap && (alsoSettings || !standalone))
  {
    // Ticking "Also restore machine settings" is an explicit ask for the sender's
    // whole board. Without it (always, in a plugin) a partial import must not wipe
    // switches that have nothing to do with the items it brings.
    const bool wholeBoard = standalone && alsoSettings;
    if (packContents.midiSlotsPartial && !wholeBoard)
      MergeSelectedMidiSlots(reg, incoming, verb);
    else
      reg.midiSoundMap = incoming.midiSoundMap;
  }

  // Commit while the same cross-process lock still protects the published files,
  // the durable registry and this transaction's stage directory.
  if (!store.SaveWithHeldLock(fileLock))
  {
    store.reg() = priorReg;
    abandonPublish();
    out.error = "Your library could not be saved - the import was not applied.";
    return out;
  }
  out.libraryCommitted = true;

  if (testHooks && testHooks->interruptAfterCatalogSave)
  {
    out.error = "Injected interruption after catalog save.";
    return out; // model process death: leave the journal for durable recovery
  }

  if (havePreImport)
  {
    if (!WriteWholeFileAtomically(backup, preImportBytes))
    {
      out.error = "The library was imported, but its previous Pack backup could not be completed.";
      return out; // recovery retries promotion from stage/pre-import.json
    }
    out.backupPath = backup;
  }

  // The previous backup is now superseded. Reclaim only files named by neither
  // the newly promoted backup nor the committed live registry.
  if (haveOlderBackup)
    for (const auto& rel : CollectPayloads(olderBackupReg))
      if ((!havePreImport || !RegistryReferencesPath(preImportReg, rel)) && !store.ReferencesStoredPath(rel))
        store.RemoveStoredFile(rel);
  for (const auto& rel : published)
    if (!store.ReferencesStoredPath(rel))
      store.RemoveStoredFile(rel);
  removeStage();

  // The settings file and the Dual Amp sidecar are one machine-settings restore,
  // but two renames cannot be one atomic step. Both happen under the
  // machine-settings lock, the settings file first, so a plugin's single-key merge
  // cannot land its older read on top of either. The sidecar was staged before the
  // library commit (sidecarTmp); if its rename is what fails, the previous settings
  // file is put back (best effort, still under the lock) so the pair is not left
  // half old, half new.
  const auto replaceSidecar = [&]() {
    std::error_code sidecarEc;
    return volum::ReplaceFileAtomically(sidecarTmp.path, dualAmpSidecar->path, sidecarEc);
  };
  if (applySettings && !packContents.settingsJson.empty() && !settingsPath.empty())
  {
    std::error_code settingsEc;
    const auto settingsTmp = volum::MakeAtomicJsonTempPath(settingsPath);
    auto settingsPrev = settingsPath;
    settingsPrev += ".pre-import";
    if (!WithMachineSettingsLock(
          settingsPath,
          [&]() {
            std::error_code fsEc;
            const bool hadPrev = std::filesystem::exists(settingsPath, fsEc);
            if (writeSidecar && hadPrev)
            {
              std::filesystem::copy_file(
                settingsPath, settingsPrev, std::filesystem::copy_options::overwrite_existing, fsEc);
              if (fsEc)
                return false; // cannot promise a way back, so do not start
            }
            const bool settingsOk = WriteWholeFile(settingsTmp, sanitizedSettings)
                                    && volum::ReplaceFileAtomically(settingsTmp, settingsPath, settingsEc);
            if (!settingsOk)
            {
              std::filesystem::remove(settingsPrev, fsEc);
              return false;
            }
            if (writeSidecar && !replaceSidecar())
            {
              if (hadPrev)
                volum::ReplaceFileAtomically(settingsPrev, settingsPath, fsEc);
              else
                std::filesystem::remove(settingsPath, fsEc);
              std::filesystem::remove(settingsPrev, fsEc);
              return false;
            }
            std::filesystem::remove(settingsPrev, fsEc);
            return true;
          },
          settingsEc))
    {
      std::error_code removeEc;
      std::filesystem::remove(settingsTmp, removeEc);
      out.ok = false;
      out.error = "The library was imported, but the machine settings could not be written.";
      return out;
    }
  }
  else if (writeSidecar && !replaceSidecar())
  {
    // No settings file to lock (a path-less caller): the sidecar is all there is.
    out.error = "The library was imported, but the machine settings could not be written.";
    return out;
  }
  out.ok = true;
  return out;
}

} // namespace volum::pack
