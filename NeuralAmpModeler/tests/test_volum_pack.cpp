#include "third_party/doctest.h"
#include "VoLumTestTempDir.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "../VoLumPack.h"
#include "../VoLumPackArchive.h"

using namespace volum::pack;
using volum::content::ContentStore;
using volum::content::IRItem;
using volum::content::kCustomPedalIndexBase;
using volum::content::MidiSoundAssignment;
using volum::content::PedalItem;
using volum::content::Preset;
using volum::content::Registry;
using volum::custom::CustomAmp;
using volum::custom::CustomNamFile;
using volum::custom::kDirectSlot;

namespace
{
std::filesystem::path TestBase(const char* name)
{
  auto root = volum_test::ProcessTempRoot() / "volum-pack-tests" / name;
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root, ec);
  REQUIRE_FALSE(ec);
  return root;
}

std::filesystem::path WriteSrc(const std::filesystem::path& dir, const char* leaf, const std::string& body)
{
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  const auto p = dir / leaf;
  std::ofstream out(p, std::ios::binary);
  out << body;
  out.close();
  return p;
}

// A library with one custom amp (one capture), one IR, one pedal, and a preset in
// the amp's bank that references all three. Enough for closure, replace-in-use and
// Reset to have something to be wrong about.
struct Library
{
  std::filesystem::path base;
  ContentStore store;
  std::string ampStoredPath;

  explicit Library(const char* name, const std::string& tag = "a")
  : base(TestBase(name))
  , store(base)
  {
    const auto ampSrc = WriteSrc(base / "incoming", "Plexi.nam", "NAM-amp-" + tag);
    const auto irSrc = WriteSrc(base / "incoming", "Mesa.wav", "RIFF-ir-" + tag);
    const auto pedalSrc = WriteSrc(base / "incoming", "Klon.nam", "NAM-pedal-" + tag);

    CustomAmp amp;
    amp.id = "amp_one";
    amp.name = "Plexi";
    CustomNamFile f;
    f.file = "Plexi.nam";
    f.slot = kDirectSlot;
    f.channel = 1;
    // The tag rides the stored file names too: two libraries built by this fixture
    // must not accidentally share a payload path, or an import would look like it
    // moved a file when it only overwrote one.
    f.storedPath = store.ImportFileCopy(ampSrc, "amps", "amp_one_0_" + tag);
    amp.files = {f};
    ampStoredPath = f.storedPath;
    store.reg().amps.push_back(amp);

    IRItem ir;
    ir.id = "ir_one";
    ir.name = "Mesa OS";
    ir.file = store.ImportFileCopy(irSrc, "ir", "ir_one_" + tag);
    store.reg().irs.push_back(ir);

    PedalItem pedal;
    pedal.id = "pedal_one";
    pedal.name = "Klon";
    pedal.group = "klon";
    pedal.file = store.ImportFileCopy(pedalSrc, "pedals", "pedal_one_" + tag);
    pedal.legacyIndex = kCustomPedalIndexBase;
    store.reg().pedals.push_back(pedal);
    store.reg().nextPedalIndex = kCustomPedalIndexBase + 1;

    Preset pr;
    pr.id = "preset_one";
    pr.name = "Lead";
    pr.settings.activeIrId = "ir_one";
    pr.settings.preNam1Capture = kCustomPedalIndexBase;
    store.reg().presetBanks["amp_one"] = {pr};

    REQUIRE(store.Save());
  }
};

// Same id and same stored relative path, different bytes. The default Library
// fixture tags the path so two instances never collide; these two do, which is
// the Keep-mine overwrite and the half-applied swap.
struct CollidingPair
{
  std::filesystem::path base;
  ContentStore store;
  std::string ampRel;
  std::string irRel;

  CollidingPair(const char* name, const std::string& ampBytes, const std::string& irBytes)
  : base(TestBase(name))
  , store(base)
  {
    CustomAmp amp;
    amp.id = "amp_one";
    amp.name = "Plexi";
    CustomNamFile f;
    f.file = "Plexi.nam";
    f.slot = kDirectSlot;
    f.channel = 1;
    f.storedPath = store.ImportFileCopy(WriteSrc(base / "incoming", "Plexi.nam", ampBytes), "amps", "amp_one_0");
    amp.files = {f};
    ampRel = f.storedPath;
    store.reg().amps.push_back(amp);

    IRItem ir;
    ir.id = "ir_one";
    ir.name = "Mesa OS";
    ir.file = store.ImportFileCopy(WriteSrc(base / "incoming", "Mesa.wav", irBytes), "ir", "ir_one");
    irRel = ir.file;
    store.reg().irs.push_back(ir);
    REQUIRE(store.Save());
  }
};

ExportPlan EverythingPlan(const Registry& r)
{
  ExportSelection sel;
  sel.everything = true;
  return BuildExportPlan(r, sel);
}

bool Mentions(const std::vector<std::string>& list, const std::string& needle)
{
  return std::any_of(
    list.begin(), list.end(), [&needle](const std::string& s) { return s.find(needle) != std::string::npos; });
}

void ReplaceAllSameSize(std::string& blob, const std::string& from, const std::string& to)
{
  REQUIRE(from.size() == to.size());
  size_t at = 0;
  while ((at = blob.find(from, at)) != std::string::npos)
  {
    blob.replace(at, from.size(), to);
    at += to.size();
  }
}

void PutU32At(std::string& blob, size_t at, uint32_t value)
{
  REQUIRE(at + 4 <= blob.size());
  for (int i = 0; i < 4; ++i)
    blob[at + i] = static_cast<char>((value >> (8 * i)) & 0xff);
}
} // namespace

// ---------------------------------------------------------------------------
// Archive: the zip half
// ---------------------------------------------------------------------------

TEST_CASE("A Pack is a STORE-method zip that round-trips its entries byte for byte")
{
  std::vector<ArchiveEntry> entries;
  entries.push_back({"manifest.json", "{\"contractVersion\":1}"});
  entries.push_back({"payload/amps/a.nam", std::string("\0\1\2binary\xff", 10)});
  entries.push_back({"payload/ir/b.wav", std::string(70000, 'x')}); // spans buffer sizes

  const std::string blob = BuildArchive(entries);
  REQUIRE_FALSE(blob.empty());
  // Local file header, and method 0 at offset 8.
  CHECK(blob.compare(0, 4, "PK\x03\x04") == 0);
  CHECK(static_cast<unsigned char>(blob[8]) == 0);
  CHECK(static_cast<unsigned char>(blob[9]) == 0);

  const auto read = ParseArchive(blob);
  REQUIRE(read.ok);
  REQUIRE(read.entries.size() == 3);
  for (const auto& e : entries)
  {
    const std::string* got = read.Find(e.name);
    REQUIRE(got != nullptr);
    CHECK(*got == e.data);
  }
}

TEST_CASE("A corrupt Pack is refused with a reason, never read as a short one")
{
  std::vector<ArchiveEntry> entries;
  entries.push_back({"manifest.json", "{\"contractVersion\":1}"});
  entries.push_back({"payload/ir/b.wav", "RIFFbody"});
  const std::string good = BuildArchive(entries);
  REQUIRE(ParseArchive(good).ok);

  SUBCASE("a flipped payload byte fails the checksum")
  {
    std::string bad = good;
    const size_t at = bad.find("RIFFbody");
    REQUIRE(at != std::string::npos);
    bad[at + 2] = 'X';
    const auto read = ParseArchive(bad);
    CHECK_FALSE(read.ok);
    CHECK(read.entries.empty());
    CHECK(Mentions({read.error}, "corrupt"));
  }
  SUBCASE("a truncated download is not a two-entry Pack minus one")
  {
    const auto read = ParseArchive(good.substr(0, good.size() / 2));
    CHECK_FALSE(read.ok);
    CHECK(read.entries.empty());
  }
  SUBCASE("garbage is not a Pack at all")
  {
    const auto read = ParseArchive("this is a text file, not a zip");
    CHECK_FALSE(read.ok);
    CHECK(Mentions({read.error}, "not a Pack"));
  }
}

TEST_CASE("An entry name that escapes the archive root is refused on write and on read")
{
  CHECK(BuildArchive({{"../../evil.nam", "x"}}).empty());
  CHECK(BuildArchive({{"/etc/passwd", "x"}}).empty());
  CHECK(BuildArchive({{"payload/a/../../../b.nam", "x"}}).empty());
  CHECK_FALSE(BuildArchive({{"payload/amps/ok.nam", "x"}}).empty());

  // Hand-built archive whose central directory names a traversing path: a Pack
  // from a hostile source, which the reader has to refuse on its own.
  std::string blob = BuildArchive({{"payload/amps/ok.nam", "x"}});
  const size_t at = blob.find("payload/amps/ok.nam");
  REQUIRE(at != std::string::npos);
  blob.replace(at, 19, "payload/amps/../../x");
  const auto read = ParseArchive(blob);
  CHECK_FALSE(read.ok);
}

TEST_CASE("A crafted Pack cannot repeat or case-collide archive entries")
{
  SUBCASE("duplicate central-directory names are rejected")
  {
    std::string blob = BuildArchive({{"payload/A.nam", "one"}, {"payload/B.nam", "two"}});
    REQUIRE_FALSE(blob.empty());
    ReplaceAllSameSize(blob, "payload/B.nam", "payload/A.nam");
    const auto read = ParseArchive(blob);
    CHECK_FALSE(read.ok);
    CHECK(read.entries.empty());
    CHECK(read.Find("payload/A.nam") == nullptr);
    CHECK(Mentions({read.error}, "duplicate"));
  }

  SUBCASE("paths differing only by case are rejected")
  {
    std::string blob = BuildArchive({{"payload/Foo.nam", "one"}, {"payload/Bar.nam", "two"}});
    REQUIRE_FALSE(blob.empty());
    ReplaceAllSameSize(blob, "payload/Bar.nam", "payload/foo.nam");
    const auto read = ParseArchive(blob);
    CHECK_FALSE(read.ok);
    CHECK(read.entries.empty());
    CHECK(read.Find("payload/Foo.nam") == nullptr);
    CHECK(Mentions({read.error}, "case"));
  }
}

TEST_CASE("Archive entry count and total expanded bytes are bounded")
{
  std::vector<ArchiveEntry> many;
  for (size_t i = 0; i <= kMaxArchiveEntries; ++i)
    many.push_back({"payload/" + std::to_string(i), ""});
  std::string exportError;
  CHECK(BuildArchive(many, &exportError).empty());
  CHECK(Mentions({exportError}, "1 GiB"));
  CHECK(Mentions({exportError}, "4,096"));
  std::string writeError;
  CHECK_FALSE(WriteArchiveToFile(TestBase("archive-limit") / "too-many.volumpack", many, nullptr, &writeError));
  CHECK(Mentions({writeError}, "1 GiB"));
  CHECK(Mentions({writeError}, "4,096"));

  ContentStore store(TestBase("pack-export-limit"));
  CustomAmp oversized;
  oversized.id = "too_many";
  oversized.name = "Too many";
  for (size_t i = 0; i < kMaxArchiveEntries; ++i)
  {
    CustomNamFile file;
    file.file = std::to_string(i) + ".nam";
    file.storedPath = "amps/" + std::to_string(i) + ".nam";
    file.slot = kDirectSlot;
    file.channel = 1;
    oversized.files.push_back(std::move(file));
  }
  store.reg().amps.push_back(std::move(oversized));
  std::string packError;
  CHECK_FALSE(WritePack(store, EverythingPlan(store.reg()), "", store.BaseDir() / "too-many.volumpack", &packError));
  CHECK(Mentions({packError}, "1 GiB"));
  CHECK(Mentions({packError}, "4,096"));

  std::string blob = BuildArchive({{"payload/a", "x"}});
  REQUIRE_FALSE(blob.empty());
  const size_t central = blob.rfind("PK\x01\x02");
  REQUIRE(central != std::string::npos);
  const uint32_t tooLarge = static_cast<uint32_t>(kMaxArchiveUncompressedBytes + 1);
  PutU32At(blob, central + 20, tooLarge);
  PutU32At(blob, central + 24, tooLarge);
  const auto read = ParseArchive(blob);
  CHECK_FALSE(read.ok);
  CHECK(read.entries.empty());
  CHECK(Mentions({read.error}, "too large"));
  CHECK(Mentions({UserFacingPackArchiveError(read.error, true)}, "1 GiB"));
}

// ---------------------------------------------------------------------------
// Export: closure
// ---------------------------------------------------------------------------

TEST_CASE("Export closure auto-includes what a selection references")
{
  Library lib("export-closure");
  const Registry& r = lib.store.reg();

  SUBCASE("selecting an amp brings its bank, and the bank's IR and pedal")
  {
    ExportSelection sel;
    sel.everything = false;
    sel.ampIds = {"amp_one"};
    const auto plan = BuildExportPlan(r, sel);
    CHECK(plan.job == Job::Share);
    CHECK(plan.ampIds == std::vector<std::string>{"amp_one"});
    CHECK(plan.presetIds == std::vector<std::string>{"preset_one"});
    CHECK(plan.irIds == std::vector<std::string>{"ir_one"});
    CHECK(plan.pedalIds == std::vector<std::string>{"pedal_one"});
    // The preview names the companions; a requirement is not the user's choice.
    CHECK(Mentions(plan.alsoIncluding, "Mesa OS"));
    CHECK(Mentions(plan.alsoIncluding, "Klon"));
    CHECK(Mentions(plan.alsoIncluding, "Lead"));
  }

  SUBCASE("a preset on a factory amp packs its IR and pedal but no factory capture")
  {
    Preset pr;
    pr.id = "preset_factory";
    pr.name = "Factory lead";
    pr.settings.activeIrId = "ir_one";
    pr.settings.preNam2Capture = kCustomPedalIndexBase;
    lib.store.reg().presetBanks[volum::content::FactoryOwnerKey(7)] = {pr};

    ExportSelection sel;
    sel.everything = false;
    sel.presetIds = {"preset_factory"};
    const auto plan = BuildExportPlan(lib.store.reg(), sel);
    CHECK(plan.ampIds.empty()); // the factory capture ships with VoLum
    CHECK(plan.irIds == std::vector<std::string>{"ir_one"});
    CHECK(plan.pedalIds == std::vector<std::string>{"pedal_one"});
  }

  SUBCASE("a support partner is pulled in transitively, with its own requirements")
  {
    const auto partnerSrc = WriteSrc(lib.base / "incoming", "Partner.nam", "NAM-partner");
    const auto irSrc = WriteSrc(lib.base / "incoming", "Partner.wav", "RIFF-partner");
    CustomAmp partner;
    partner.id = "amp_partner";
    partner.name = "Partner";
    CustomNamFile f;
    f.file = "Partner.nam";
    f.slot = kDirectSlot;
    f.channel = 1;
    f.storedPath = lib.store.ImportFileCopy(partnerSrc, "amps", "amp_partner_0");
    partner.files = {f};
    lib.store.reg().amps.push_back(partner);

    IRItem partnerIr;
    partnerIr.id = "ir_partner";
    partnerIr.name = "Partner IR";
    partnerIr.file = lib.store.ImportFileCopy(irSrc, "ir", "ir_partner");
    lib.store.reg().irs.push_back(partnerIr);

    Preset partnerPreset;
    partnerPreset.id = "preset_partner";
    partnerPreset.name = "Partner tone";
    partnerPreset.settings.activeIrId = "ir_partner";
    lib.store.reg().presetBanks["amp_partner"] = {partnerPreset};

    lib.store.reg().presetBanks["amp_one"][0].settings.supportCustomId = "amp_partner";

    ExportSelection sel;
    sel.everything = false;
    sel.ampIds = {"amp_one"};
    const auto plan = BuildExportPlan(lib.store.reg(), sel);
    CHECK(Mentions(plan.ampIds, "amp_partner"));
    // ... and the partner's own bank came with it, IR and all.
    CHECK(Mentions(plan.presetIds, "preset_partner"));
    CHECK(Mentions(plan.irIds, "ir_partner"));
  }

  SUBCASE("an unreferenced IR travels only in Everything")
  {
    IRItem spare;
    spare.id = "ir_spare";
    spare.name = "Unused";
    spare.file = lib.store.ImportFileCopy(WriteSrc(lib.base / "incoming", "Spare.wav", "RIFF-spare"), "ir", "ir_spare");
    lib.store.reg().irs.push_back(spare);

    ExportSelection share;
    share.everything = false;
    share.ampIds = {"amp_one"};
    CHECK_FALSE(Mentions(BuildExportPlan(lib.store.reg(), share).irIds, "ir_spare"));
    CHECK(Mentions(EverythingPlan(lib.store.reg()).irIds, "ir_spare"));
  }

  SUBCASE("a preset on a custom amp pulls the owner amp and its captures")
  {
    ExportSelection sel;
    sel.everything = false;
    sel.presetIds = {"preset_one"};
    const auto plan = BuildExportPlan(lib.store.reg(), sel);
    CHECK(plan.ampIds == std::vector<std::string>{"amp_one"});
    CHECK(Mentions(plan.alsoIncluding, "Plexi"));
    CHECK(Mentions(PackPayloadFiles(lib.store.reg(), plan), lib.ampStoredPath));
  }
}

TEST_CASE("Pack export and import labels name the amp a preset belongs to")
{
  Library lib("preset-amp-label");
  const Registry& r = lib.store.reg();
  CHECK(OwnerDisplayName(r, "amp_one") == "Plexi");
  CHECK(PresetWithAmpLabel(r, "Lead", "amp_one") == "Preset \"Lead\"  ·  Plexi");
  CHECK(OwnerDisplayName(r, volum::content::FactoryOwnerKey(7)) == volum::kAmps[7].displayName);
  CHECK(OwnerDisplayName(r, "missing-amp") == "missing-amp");

  ExportSelection sel;
  sel.everything = false;
  sel.ampIds = {"amp_one"};
  CHECK(Mentions(BuildExportPlan(r, sel).alsoIncluding, "Preset \"Lead\"  ·  Plexi"));

  PackContents pack;
  pack.ok = true;
  pack.library = r;
  CHECK(
    Mentions(BuildImportPreview(r, pack, ImportVerb::Overwrite, false, true).replaces, "Preset \"Lead\"  ·  Plexi"));
}

TEST_CASE("A Share Pack carries no settings and no MIDI sound map; Everything carries both")
{
  Library lib("export-payload");
  lib.store.reg().midiSoundMap[5] = MidiSoundAssignment{"amp_one", "preset_one"};

  const std::string settings = "{\"volumLastAmp\":3}";

  SUBCASE("Share")
  {
    ExportSelection sel;
    sel.everything = false;
    sel.ampIds = {"amp_one"};
    const auto plan = BuildExportPlan(lib.store.reg(), sel);
    CHECK_FALSE(plan.includeSettings);
    CHECK_FALSE(plan.includeMidiSoundMap);
    CHECK(PackRegistrySubset(lib.store.reg(), plan).midiSoundMap.empty());

    const auto out = lib.base / "share.volumpack";
    std::string err;
    REQUIRE(WritePack(lib.store, plan, settings, out, &err));
    const auto archive = ReadArchiveFromFile(out);
    REQUIRE(archive.ok);
    CHECK(archive.Find(kSettingsEntry) == nullptr);

    const auto contents = OpenPack(out);
    REQUIRE(contents.ok);
    CHECK(contents.job == Job::Share);
    CHECK(contents.settingsJson.empty());
    CHECK_FALSE(contents.includesMidiSoundMap);
    CHECK(contents.library.midiSoundMap.empty());
  }

  SUBCASE("Everything")
  {
    const auto plan = EverythingPlan(lib.store.reg());
    const auto out = lib.base / "all.volumpack";
    std::string err;
    REQUIRE(WritePack(lib.store, plan, settings, out, &err));

    const auto contents = OpenPack(out);
    REQUIRE(contents.ok);
    CHECK(contents.job == Job::Everything);
    CHECK(contents.settingsJson == settings);
    CHECK(contents.includesMidiSoundMap);
    REQUIRE(contents.library.midiSoundMap.count(5) == 1);
    CHECK(contents.library.midiSoundMap.at(5).ampId == "amp_one");
  }
}

TEST_CASE("A Share Pack that arrives with settings or a MIDI map still imports as Share")
{
  // A future build, or a hand-edited Pack, could put the extra entries in a Share
  // archive. The job in the manifest is the promise made to the user, so the
  // reader enforces it instead of trusting the payload.
  Library lib("share-enforced");
  lib.store.reg().midiSoundMap[9] = MidiSoundAssignment{"amp_one", ""};
  ExportSelection sel;
  sel.everything = false;
  sel.ampIds = {"amp_one"};
  auto plan = BuildExportPlan(lib.store.reg(), sel);

  std::string err;
  auto entries = BuildPackEntries(lib.store, plan, "", &err);
  REQUIRE_FALSE(entries.empty());
  // Splice in what a Share Pack must not carry.
  Registry withMap = lib.store.reg();
  for (auto& e : entries)
    if (e.name == kLibraryEntry)
      e.data = volum::content::RegistryToJson(withMap).dump();
  entries.push_back({kSettingsEntry, "{\"volumLastAmp\":11}"});

  const auto contents = ReadPackFromArchive(ParseArchive(BuildArchive(entries)));
  REQUIRE(contents.ok);
  CHECK(contents.job == Job::Share);
  CHECK(contents.settingsJson.empty());
  CHECK(contents.library.midiSoundMap.empty());
}

TEST_CASE("Export refuses when a capture file is missing rather than packing a hole")
{
  Library lib("export-missing-file");
  std::error_code ec;
  std::filesystem::remove(lib.store.ResolveStored(lib.ampStoredPath), ec);

  std::string err;
  const auto out = lib.base / "broken.volumpack";
  CHECK_FALSE(WritePack(lib.store, EverythingPlan(lib.store.reg()), "", out, &err));
  CHECK(Mentions({err}, "Could not read"));
  CHECK_FALSE(std::filesystem::exists(out));
}

TEST_CASE("A failed export leaves an existing destination byte-for-byte intact")
{
  Library lib("export-atomic-failure");
  const auto out = lib.base / "existing.volumpack";
  REQUIRE(WriteWholeFile(out, "KEEP-THIS-PACK"));

  ArchiveWriteTestHooks hooks;
  hooks.failAfterDestinationOpen = true;
  std::string err;
  CHECK_FALSE(WritePack(lib.store, EverythingPlan(lib.store.reg()), "", out, &err, &hooks));

  std::string after;
  REQUIRE(ReadWholeFile(out, after));
  CHECK(after == "KEEP-THIS-PACK");
}

TEST_CASE("Sounds export of a custom-amp preset writes the owner amp into the Pack")
{
  Library lib("export-owner-amp");
  ExportSelection sel;
  sel.everything = false;
  sel.presetIds = {"preset_one"};
  std::string err;
  const auto out = lib.base / "sound.volumpack";
  REQUIRE_MESSAGE(WritePack(lib.store, BuildExportPlan(lib.store.reg(), sel), "", out, &err), err);
  const auto pack = OpenPack(out);
  REQUIRE(pack.ok);
  REQUIRE(pack.library.amps.size() == 1);
  CHECK(pack.library.amps[0].id == "amp_one");
  REQUIRE(pack.files.count(lib.ampStoredPath) == 1);
  CHECK(pack.files.at(lib.ampStoredPath) == "NAM-amp-a");
}

TEST_CASE("Everything export of a factory-only library still writes settings and the MIDI map")
{
  ContentStore store(TestBase("factory-only-everything"));
  store.reg().midiSoundMap[3] =
    MidiSoundAssignment{volum::content::FactoryOwnerKey(0), volum::content::FactoryOwnerKey(0) + ":v1"};
  store.reg().midiSoundMap[4] =
    MidiSoundAssignment{volum::content::FactoryOwnerKey(13), volum::content::FactoryPresetId(13, 2)};
  REQUIRE(store.Save());

  const auto plan = EverythingPlan(store.reg());
  CHECK(plan.ampIds.empty());
  CHECK(plan.irIds.empty());
  CHECK(plan.pedalIds.empty());
  CHECK(plan.presetIds.empty());
  CHECK(plan.includeSettings);
  CHECK(plan.includeMidiSoundMap);
  CHECK_FALSE(plan.Empty());
  ExportSelection shareNothing;
  shareNothing.everything = false;
  CHECK(BuildExportPlan(store.reg(), shareNothing).Empty());

  const auto out = store.BaseDir() / "factory.volumpack";
  std::string err;
  const std::string settings = "{\"volumLastAmp\":2}";
  REQUIRE_MESSAGE(WritePack(store, plan, settings, out, &err), err);
  const auto pack = OpenPack(out);
  REQUIRE(pack.ok);
  CHECK(pack.job == Job::Everything);
  CHECK(pack.includesMidiSoundMap);
  REQUIRE(pack.library.midiSoundMap.count(3) == 1);
  CHECK(pack.library.midiSoundMap.at(3).ampId == volum::content::FactoryOwnerKey(0));
  // A Factory preset is not a library item: the switch travels by id alone.
  REQUIRE(pack.library.midiSoundMap.count(4) == 1);
  CHECK(pack.library.midiSoundMap.at(4).presetId == "factory:13:v2");
  CHECK(pack.settingsJson == settings);
}

// ---------------------------------------------------------------------------
// Contract version
// ---------------------------------------------------------------------------

TEST_CASE("A newer contract is refused by name; an older one always imports")
{
  Library lib("contract");
  std::string err;
  auto entries = BuildPackEntries(lib.store, EverythingPlan(lib.store.reg()), "", &err);
  REQUIRE_FALSE(entries.empty());

  auto withContract = [&entries](int version) {
    auto copy = entries;
    for (auto& e : copy)
      if (e.name == kManifestEntry)
      {
        auto j = nlohmann::json::parse(e.data);
        j["contractVersion"] = version;
        e.data = j.dump();
      }
    return ReadPackFromArchive(ParseArchive(BuildArchive(copy)));
  };

  const auto newer = withContract(kContractVersion + 1);
  CHECK_FALSE(newer.ok);
  CHECK(Mentions({newer.error}, kContractFirstApp));
  CHECK(Mentions({newer.error}, "needs VoLum"));

  CHECK(withContract(kContractVersion).ok);

  SUBCASE("same contract, unknown keys from a newer build are ignored")
  {
    auto copy = entries;
    for (auto& e : copy)
      if (e.name == kManifestEntry)
      {
        auto j = nlohmann::json::parse(e.data);
        j["chorusPresets"] = {{"id", "x"}};
        e.data = j.dump();
      }
      else if (e.name == kLibraryEntry)
      {
        auto j = nlohmann::json::parse(e.data);
        j["someFutureList"] = nlohmann::json::array({1, 2, 3});
        e.data = j.dump();
      }
    const auto contents = ReadPackFromArchive(ParseArchive(BuildArchive(copy)));
    REQUIRE(contents.ok);
    CHECK(contents.library.amps.size() == 1);
  }
}

TEST_CASE("Wrong manifest and library JSON types never escape Pack open")
{
  Library lib("wrong-json-types");
  std::string err;
  const auto good = BuildPackEntries(lib.store, EverythingPlan(lib.store.reg()), "{}", &err);
  REQUIRE_FALSE(good.empty());

  int variant = 0;
  auto wrong = [&](const char* entryName, const char* key, const nlohmann::json& value) {
    auto entries = good;
    for (auto& e : entries)
      if (e.name == entryName)
      {
        auto j = nlohmann::json::parse(e.data);
        j[key] = value;
        e.data = j.dump();
      }
    const auto path = lib.base / ("wrong-" + std::to_string(variant++) + ".volumpack");
    REQUIRE(WriteWholeFile(path, BuildArchive(entries)));
    bool escaped = false;
    PackContents result;
    try
    {
      result = OpenPack(path);
    }
    catch (...)
    {
      escaped = true;
    }
    CHECK_FALSE(escaped);
    CHECK_FALSE(result.ok);
    CHECK(result.error == "This Pack is damaged.");
  };

  wrong(kManifestEntry, "contractVersion", nlohmann::json::array());
  wrong(kManifestEntry, "job", nlohmann::json::object());
  wrong(kManifestEntry, "includesMidiSoundMap", "yes");
  wrong(kLibraryEntry, "customAmps", "not-an-array");
  wrong(kLibraryEntry, "irLibrary", nlohmann::json::object());
  wrong(kLibraryEntry, "customPedals", false);
}

TEST_CASE("A Pack whose manifest promises a file it does not carry is incomplete")
{
  Library lib("incomplete");
  std::string err;
  auto entries = BuildPackEntries(lib.store, EverythingPlan(lib.store.reg()), "", &err);
  REQUIRE_FALSE(entries.empty());
  entries.erase(
    std::remove_if(entries.begin(), entries.end(),
                   [](const ArchiveEntry& e) { return e.name.rfind(std::string(kPayloadPrefix) + "amps/", 0) == 0; }),
    entries.end());
  const auto contents = ReadPackFromArchive(ParseArchive(BuildArchive(entries)));
  CHECK_FALSE(contents.ok);
  CHECK(Mentions({contents.error}, "incomplete"));
}

// ---------------------------------------------------------------------------
// Share import
// ---------------------------------------------------------------------------

namespace
{
// Export from `from`, then read it back ready to import into another library.
PackContents PackFrom(Library& from, const ExportPlan& plan, const std::string& settings = "")
{
  std::string err;
  const auto out = from.base / "out.volumpack";
  REQUIRE_MESSAGE(WritePack(from.store, plan, settings, out, &err), err);
  return OpenPack(out);
}
} // namespace

TEST_CASE("Share import merges by id: new ids add, extras stay")
{
  Library sender("share-add-sender", "sender");
  // Rename the sender's items so nothing collides by id with the receiver's.
  sender.store.reg().amps[0].id = "amp_two";
  sender.store.reg().amps[0].name = "Bassman";
  sender.store.reg().presetBanks["amp_two"] = sender.store.reg().presetBanks["amp_one"];
  sender.store.reg().presetBanks.erase("amp_one");
  sender.store.reg().presetBanks["amp_two"][0].id = "preset_two";
  sender.store.reg().irs[0].id = "ir_two";
  sender.store.reg().irs[0].name = "Bassman IR";
  sender.store.reg().presetBanks["amp_two"][0].settings.activeIrId = "ir_two";
  sender.store.reg().pedals[0].id = "pedal_two";
  sender.store.reg().pedals[0].name = "Tube Screamer";
  REQUIRE(sender.store.Save());

  ExportSelection sel;
  sel.everything = false;
  sel.ampIds = {"amp_two"};
  const auto pack = PackFrom(sender, BuildExportPlan(sender.store.reg(), sel));
  REQUIRE(pack.ok);

  Library receiver("share-add-receiver", "recv");
  const auto preview = BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Overwrite, false, true);
  CHECK(Mentions(preview.adds, "Bassman"));
  CHECK(preview.replaces.empty());
  CHECK(preview.removals.empty());

  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true);
  REQUIRE_MESSAGE(result.ok, result.error);

  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  CHECK(reloaded.reg().amps.size() == 2); // mine stayed
  CHECK(reloaded.reg().irs.size() == 2);
  CHECK(reloaded.reg().pedals.size() == 2);
  CHECK(reloaded.reg().presetBanks.count("amp_one") == 1);
  CHECK(reloaded.reg().presetBanks.count("amp_two") == 1);
  // The imported capture landed in the library and is the sender's bytes.
  std::string body;
  REQUIRE(ReadWholeFile(reloaded.ResolveStored(sender.ampStoredPath), body));
  CHECK(body == "NAM-amp-sender");
  // An imported pedal's index is claimed, so the next local import cannot reuse it.
  CHECK(reloaded.reg().nextPedalIndex > kCustomPedalIndexBase);
}

TEST_CASE("Same-id import replaces that item; the same name with a different id keeps both")
{
  Library sender("share-collide-sender", "sender");
  Library receiver("share-collide-receiver", "recv");

  SUBCASE("same id: one item, the Pack's payload")
  {
    const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
    REQUIRE(pack.ok);
    const auto preview = BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Overwrite, false, true);
    CHECK(Mentions(preview.replaces, "Plexi"));
    CHECK(preview.nameCollisions.empty());
    CHECK(preview.adds.empty());

    const auto result = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true);
    REQUIRE_MESSAGE(result.ok, result.error);
    CHECK(Mentions(result.replacedIds, "amp_one"));

    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    CHECK(reloaded.reg().amps.size() == 1);
    std::string body;
    REQUIRE(ReadWholeFile(reloaded.ResolveStored(sender.ampStoredPath), body));
    CHECK(body == "NAM-amp-sender"); // the Pack won
  }

  SUBCASE("same name, different id: both survive and the preview warns")
  {
    sender.store.reg().irs[0].id = "ir_other";
    sender.store.reg().irs[0].name = "Mesa OS"; // the receiver's IR name
    REQUIRE(sender.store.Save());
    const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
    REQUIRE(pack.ok);

    const auto preview = BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Overwrite, false, true);
    CHECK(Mentions(preview.nameCollisions, "Mesa OS"));
    CHECK(Mentions(preview.adds, "Mesa OS")); // an add, never a silent replace

    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true).ok);
    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    CHECK(reloaded.reg().irs.size() == 2);
  }
}

TEST_CASE("Import preview names the in-use ids this instance would have to reload")
{
  Library sender("in-use-sender", "sender");
  Library receiver("in-use-receiver", "recv");
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);

  // Nothing playing: a replace is silent as far as the rig is concerned.
  CHECK(BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Overwrite, false, true).inUseReloads.empty());

  // MAIN is playing the id the Pack replaces.
  const auto playing = BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Overwrite, false, true, {"amp_one"});
  CHECK(Mentions(playing.inUseReloads, "Plexi"));

  // Add keeps mine, so there is nothing to reload even while it is playing.
  const auto adding = BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Add, false, true, {"amp_one"});
  CHECK(adding.inUseReloads.empty());
  CHECK(adding.replaces.empty());
}

// ---------------------------------------------------------------------------
// FULL import verbs
// ---------------------------------------------------------------------------

TEST_CASE("Overwrite, Add and Reset differ exactly where the ticket says they do")
{
  auto senderPack = [](Library& sender) {
    sender.store.reg().amps[0].name = "Plexi (theirs)";
    REQUIRE(sender.store.Save());
    return PackFrom(sender, EverythingPlan(sender.store.reg()));
  };

  // A local-only item, present in the receiver and absent from every Pack.
  auto addLocalOnly = [](Library& lib) {
    IRItem mine;
    mine.id = "ir_local";
    mine.name = "My own IR";
    mine.file = lib.store.ImportFileCopy(WriteSrc(lib.base / "incoming", "Mine.wav", "RIFF-mine"), "ir", "ir_local");
    lib.store.reg().irs.push_back(mine);
    REQUIRE(lib.store.Save());
    return mine.file;
  };

  SUBCASE("Overwrite: Pack wins, local-only stays")
  {
    Library sender("verb-ow-sender", "sender");
    Library receiver("verb-ow-receiver", "recv");
    const auto mineFile = addLocalOnly(receiver);
    const auto pack = senderPack(sender);
    REQUIRE(pack.ok);

    CHECK(BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Overwrite, false, true).removals.empty());
    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true).ok);

    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    REQUIRE(reloaded.reg().amps.size() == 1);
    CHECK(reloaded.reg().amps[0].name == "Plexi (theirs)");
    CHECK(reloaded.reg().irs.size() == 2);
    CHECK(std::filesystem::exists(reloaded.ResolveStored(mineFile)));
  }

  SUBCASE("Add: mine wins, nothing is deleted")
  {
    Library sender("verb-add-sender", "sender");
    Library receiver("verb-add-receiver", "recv");
    addLocalOnly(receiver);
    const auto pack = senderPack(sender);
    REQUIRE(pack.ok);

    const auto preview = BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Add, false, true);
    CHECK(preview.replaces.empty());
    CHECK(preview.removals.empty());
    const auto result = ApplyPack(receiver.store, pack, ImportVerb::Add, false, true);
    REQUIRE(result.ok);
    CHECK(result.replacedIds.empty());

    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    REQUIRE(reloaded.reg().amps.size() == 1);
    CHECK(reloaded.reg().amps[0].name == "Plexi"); // mine, untouched
    CHECK(reloaded.reg().irs.size() == 2);
  }

  SUBCASE("Reset: Pack wins and local-only items are deleted, named first")
  {
    Library sender("verb-reset-sender", "sender");
    Library receiver("verb-reset-receiver", "recv");
    const auto mineFile = addLocalOnly(receiver);
    const auto pack = senderPack(sender);
    REQUIRE(pack.ok);

    const auto preview = BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Reset, false, true);
    CHECK(Mentions(preview.removals, "My own IR")); // named, not counted
    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Reset, false, true).ok);

    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    REQUIRE(reloaded.reg().amps.size() == 1);
    CHECK(reloaded.reg().amps[0].name == "Plexi (theirs)");
    REQUIRE(reloaded.reg().irs.size() == 1);
    CHECK(reloaded.reg().irs[0].id == "ir_one");
    // Reset removes the row immediately, but the current .packbak still names
    // its payload and must remain restorable until a later import supersedes it.
    CHECK(std::filesystem::exists(reloaded.ResolveStored(mineFile)));
  }

  SUBCASE("Reset also drops a local-only preset")
  {
    Library sender("verb-reset2-sender", "sender");
    Library receiver("verb-reset2-receiver", "recv");
    Preset mine;
    mine.id = "preset_local";
    mine.name = "My own tone";
    receiver.store.reg().presetBanks["amp_one"].push_back(mine);
    REQUIRE(receiver.store.Save());
    const auto pack = senderPack(sender);
    REQUIRE(pack.ok);

    CHECK(
      Mentions(BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Reset, false, true).removals, "My own tone"));
    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Reset, false, true).ok);

    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    REQUIRE(reloaded.reg().presetBanks.count("amp_one") == 1);
    REQUIRE(reloaded.reg().presetBanks.at("amp_one").size() == 1);
    CHECK(reloaded.reg().presetBanks.at("amp_one")[0].id == "preset_one");
  }
}

TEST_CASE("Add keeps the local capture bytes when the stored path collides")
{
  // Real collision: same id, same stored relative path, different bytes. The
  // fixture above tags sender/receiver paths apart, which is why this hole
  // stayed green.
  CollidingPair sender("keep-mine-sender", "NAM-amp-theirs", "RIFF-ir-theirs");
  CollidingPair receiver("keep-mine-receiver", "NAM-amp-mine", "RIFF-ir-mine");
  REQUIRE(sender.ampRel == receiver.ampRel);
  REQUIRE(sender.irRel == receiver.irRel);

  std::string err;
  const auto out = sender.base / "out.volumpack";
  REQUIRE_MESSAGE(WritePack(sender.store, EverythingPlan(sender.store.reg()), "", out, &err), err);
  const auto pack = OpenPack(out);
  REQUIRE(pack.ok);
  REQUIRE(pack.files.count(receiver.ampRel) == 1);
  CHECK(pack.files.at(receiver.ampRel) == "NAM-amp-theirs");

  const auto preview = BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Add, false, true);
  CHECK(preview.replaces.empty());

  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Add, false, true);
  REQUIRE_MESSAGE(result.ok, result.error);
  CHECK(result.replacedIds.empty());

  std::string ampBody, irBody;
  REQUIRE(ReadWholeFile(receiver.store.ResolveStored(receiver.ampRel), ampBody));
  REQUIRE(ReadWholeFile(receiver.store.ResolveStored(receiver.irRel), irBody));
  CHECK(ampBody == "NAM-amp-mine");
  CHECK(irBody == "RIFF-ir-mine");
}

TEST_CASE("An imported pedal whose PRE index is taken is renumbered, and the Pack's presets follow")
{
  // Two libraries both minted capture index 64 for their first pedal. Merging by id
  // alone would leave two pedals claiming one PRE slot, and the imported preset
  // would play the local pedal - the wrong sound under the right name.
  Library sender("pedal-index-sender", "sender");
  sender.store.reg().pedals[0].id = "pedal_theirs";
  sender.store.reg().pedals[0].name = "Tube Screamer";
  sender.store.reg().amps[0].id = "amp_theirs";
  sender.store.reg().presetBanks["amp_theirs"] = sender.store.reg().presetBanks["amp_one"];
  sender.store.reg().presetBanks.erase("amp_one");
  sender.store.reg().presetBanks["amp_theirs"][0].id = "preset_theirs";
  sender.store.reg().presetBanks["amp_theirs"][0].settings.activeIrId.clear();
  REQUIRE(sender.store.reg().pedals[0].legacyIndex == kCustomPedalIndexBase);
  REQUIRE(sender.store.reg().presetBanks["amp_theirs"][0].settings.preNam1Capture == kCustomPedalIndexBase);
  REQUIRE(sender.store.Save());

  Library receiver("pedal-index-receiver", "recv");
  REQUIRE(receiver.store.reg().pedals[0].legacyIndex == kCustomPedalIndexBase);

  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);
  REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true).ok);

  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  REQUIRE(reloaded.reg().pedals.size() == 2);
  int mineIdx = -1, theirsIdx = -1;
  for (const auto& p : reloaded.reg().pedals)
  {
    if (p.id == "pedal_one")
      mineIdx = p.legacyIndex;
    if (p.id == "pedal_theirs")
      theirsIdx = p.legacyIndex;
  }
  CHECK(mineIdx == kCustomPedalIndexBase); // mine kept its number
  CHECK(theirsIdx > kCustomPedalIndexBase); // theirs was renumbered
  CHECK(reloaded.reg().nextPedalIndex > theirsIdx);
  // And the imported preset points at the imported pedal, not at mine.
  REQUIRE(reloaded.reg().presetBanks.count("amp_theirs") == 1);
  CHECK(reloaded.reg().presetBanks.at("amp_theirs")[0].settings.preNam1Capture == theirsIdx);
  // A local preset still points at the local pedal.
  CHECK(reloaded.reg().presetBanks.at("amp_one")[0].settings.preNam1Capture == kCustomPedalIndexBase);
}

TEST_CASE("Re-importing the same pedal keeps the PRE index local presets already point at")
{
  // Same id, so it is the same pedal - just a newer capture. Taking the Pack's
  // index would leave every local preset pointing at an index nothing holds.
  Library sender("pedal-same-sender", "sender");
  sender.store.reg().pedals[0].legacyIndex = kCustomPedalIndexBase + 9; // their numbering
  sender.store.reg().pedals[0].name = "Klon (theirs)";
  REQUIRE(sender.store.Save());

  Library receiver("pedal-same-receiver", "recv");
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);
  REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true).ok);

  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  REQUIRE(reloaded.reg().pedals.size() == 1);
  CHECK(reloaded.reg().pedals[0].name == "Klon (theirs)"); // the Pack won the payload
  CHECK(reloaded.reg().pedals[0].legacyIndex == kCustomPedalIndexBase); // but not the number
  CHECK(reloaded.reg().presetBanks.at("amp_one")[0].settings.preNam1Capture == kCustomPedalIndexBase);
}

// ---------------------------------------------------------------------------
// Import ticks
// ---------------------------------------------------------------------------

TEST_CASE("The import header counts presets alongside amps, IRs and pedals")
{
  Library lib("import-header", "sender");
  PackContents pack;
  pack.ok = true;
  pack.job = Job::Everything;
  pack.library = lib.store.reg();

  CHECK(PresetCount(pack.library) == 1);
  CHECK(PackSummaryLine(pack) == "Everything Pack  -  1 amp, 1 IR, 1 pedal, 1 preset");

  // Plurals, and a second bank: the count is every bank summed, not the first one.
  Preset extra;
  extra.id = "preset_extra";
  extra.name = "Clean";
  pack.library.presetBanks[volum::content::FactoryOwnerKey(3)] = {extra};
  pack.library.irs.push_back(pack.library.irs[0]);
  pack.library.irs[1].id = "ir_two";
  pack.job = Job::Share;
  CHECK(PresetCount(pack.library) == 2);
  CHECK(PackSummaryLine(pack) == "Share Pack  -  1 amp, 2 IRs, 1 pedal, 2 presets");
}

TEST_CASE("Every item in an import preview is a tick, and all of them start on")
{
  Library lib("import-ticks-all", "sender");
  PackContents pack;
  pack.ok = true;
  pack.library = lib.store.reg();

  const auto all = AllTicks(pack);
  CHECK(all.ampIds == std::vector<std::string>{"amp_one"});
  CHECK(all.irIds == std::vector<std::string>{"ir_one"});
  CHECK(all.pedalIds == std::vector<std::string>{"pedal_one"});
  CHECK(all.presetIds == std::vector<std::string>{"preset_one"});
  CHECK(all.Count() == 4);
  CHECK(all.AllSelected(pack));
  CHECK(ResetAllowed(pack, all));

  // Every row the preview offers is one of those ids, so nothing can be listed
  // without a tick to turn it off.
  const auto items = ImportItems(Registry{}, pack);
  REQUIRE(items.size() == 4);
  for (const auto& item : items)
  {
    CHECK_FALSE(item.id.empty());
    CHECK_FALSE(item.label.empty());
    CHECK_FALSE(item.present); // an empty local library: all four are adds
  }

  SUBCASE("one tick off is not all selected, and Reset is off the table")
  {
    ImportTicks fewer = all;
    fewer.irIds.clear();
    CHECK_FALSE(fewer.AllSelected(pack));
    CHECK_FALSE(ResetAllowed(pack, fewer));
  }
  SUBCASE("an id the Pack does not carry cannot stand in for one it does")
  {
    ImportTicks bogus = all;
    bogus.pedalIds = {"pedal_from_another_pack"};
    CHECK_FALSE(bogus.AllSelected(pack));
    CHECK_FALSE(ResetAllowed(pack, bogus));
  }
  SUBCASE("a Pack that could not be read never allows Reset")
  {
    PackContents broken;
    broken.error = "This Pack is damaged.";
    CHECK_FALSE(ResetAllowed(broken, AllTicks(broken)));
  }
}

TEST_CASE("Reset eligibility requires a readable non-empty Pack and every raw user tick")
{
  Library lib("reset-raw-ticks", "sender");
  PackContents pack;
  pack.ok = true;
  pack.library = lib.store.reg();
  const ImportTicks all = AllTicks(pack);
  REQUIRE(ResetAllowed(pack, all));

  SUBCASE("each real item kind independently vetoes Reset")
  {
    ImportTicks withoutAmp = all;
    withoutAmp.ampIds.clear();
    CHECK_FALSE(ResetAllowed(pack, withoutAmp));

    ImportTicks withoutIr = all;
    withoutIr.irIds.clear();
    CHECK_FALSE(ResetAllowed(pack, withoutIr));

    ImportTicks withoutPedal = all;
    withoutPedal.pedalIds.clear();
    CHECK_FALSE(ResetAllowed(pack, withoutPedal));

    ImportTicks withoutPreset = all;
    withoutPreset.presetIds.clear();
    CHECK_FALSE(ResetAllowed(pack, withoutPreset));
  }

  SUBCASE("companion closure cannot turn a user-unticked row into Reset consent")
  {
    ImportTicks userTicks = all;
    userTicks.irIds.clear(); // the preset requires this IR, but the user turned its row off
    const ImportTicks closedTicks = ApplyCompanionLock(pack.library, userTicks);
    REQUIRE(closedTicks.HasIr("ir_one"));
    REQUIRE(closedTicks.AllSelected(pack));
    CHECK_FALSE(userTicks.AllSelected(pack));
    CHECK_FALSE(ResetAllowed(pack, userTicks));
  }

  SUBCASE("a damaged Pack stays ineligible even when all of its rows are selected")
  {
    PackContents damaged = pack;
    damaged.ok = false;
    damaged.error = "This Pack is damaged.";
    CHECK_FALSE(ResetAllowed(damaged, AllTicks(damaged)));
  }

  SUBCASE("a readable but empty Pack cannot Reset the local library to nothing")
  {
    PackContents empty;
    empty.ok = true;
    const ImportTicks none = AllTicks(empty);
    REQUIRE(none.Empty());
    REQUIRE(none.AllSelected(empty)); // vacuously true is not destructive consent
    CHECK_FALSE(ResetAllowed(empty, none));
    CHECK(PackSummaryLine(empty) == "Share Pack  -  0 amps, 0 IRs, 0 pedals, 0 presets");
  }
}

TEST_CASE("SubsetPack drops the unticked items and their payload bytes")
{
  Library sender("subset-sender", "sender");
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);
  const std::string irFile = pack.library.irs[0].file;

  SUBCASE("everything ticked is the Pack unchanged")
  {
    const auto same = SubsetPack(pack, AllTicks(pack));
    CHECK(same.ok);
    CHECK(same.job == pack.job);
    CHECK(same.library.amps.size() == 1);
    CHECK(same.library.irs.size() == 1);
    CHECK(same.library.pedals.size() == 1);
    CHECK(PresetCount(same.library) == 1);
    CHECK(same.files.size() == pack.files.size());
  }

  SUBCASE("unticking the amp takes the amp, its bank and its capture file out")
  {
    ImportTicks ticks = AllTicks(pack);
    ticks.ampIds.clear();
    ticks = ApplyCompanionLock(pack.library, ticks);
    const auto subset = SubsetPack(pack, ticks);

    CHECK(subset.library.amps.empty());
    CHECK(PresetCount(subset.library) == 0); // the bank had nowhere to live
    CHECK(subset.library.presetBanks.empty()); // and no empty bank is left behind
    CHECK(subset.library.irs.size() == 1); // the IR was ticked in its own right
    CHECK(subset.files.count(sender.ampStoredPath) == 0);
    CHECK(subset.files.count(irFile) == 1);
  }

  SUBCASE("unticking the IR leaves its wav out of the user's library")
  {
    ImportTicks ticks;
    ticks.ampIds = {"amp_one"}; // amp only: no preset, so nothing requires the IR
    ticks = ApplyCompanionLock(pack.library, ticks);
    const auto subset = SubsetPack(pack, ticks);

    CHECK(subset.library.amps.size() == 1);
    CHECK(subset.library.irs.empty());
    CHECK(subset.library.pedals.empty());
    CHECK(subset.files.count(irFile) == 0);
    CHECK(subset.files.count(sender.ampStoredPath) == 1);
  }
}

TEST_CASE("SubsetPack AllTicks preserves every Pack id byte and machine payload")
{
  Library sender("subset-identity", "sender");
  sender.store.reg().midiSoundMap[17] = MidiSoundAssignment{"amp_one", "preset_one"};
  REQUIRE(sender.store.Save());
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()), "{\"volumLastAmp\":7}");
  REQUIRE(pack.ok);

  const auto same = SubsetPack(pack, AllTicks(pack));
  CHECK(volum::content::RegistryToJson(same.library) == volum::content::RegistryToJson(pack.library));
  CHECK(same.files == pack.files);
  CHECK(same.settingsJson == pack.settingsJson);
  CHECK(same.includesMidiSoundMap == pack.includesMidiSoundMap);
  CHECK(same.contractVersion == pack.contractVersion);
  CHECK(same.job == pack.job);
  CHECK(AllTicks(same).ampIds == AllTicks(pack).ampIds);
  CHECK(AllTicks(same).irIds == AllTicks(pack).irIds);
  CHECK(AllTicks(same).pedalIds == AllTicks(pack).pedalIds);
  CHECK(AllTicks(same).presetIds == AllTicks(pack).presetIds);
}

TEST_CASE("Companion lock: a ticked preset drags in the IR, pedal and partner it needs")
{
  Library lib("import-companions", "sender");
  // A preset on a factory amp: nothing to untick above it, so the closure is the
  // only thing keeping its IR and pedal aboard.
  Preset factoryPreset;
  factoryPreset.id = "preset_factory";
  factoryPreset.name = "Factory lead";
  factoryPreset.settings.activeIrId = "ir_one";
  factoryPreset.settings.preNam1Capture = kCustomPedalIndexBase;
  lib.store.reg().presetBanks[volum::content::FactoryOwnerKey(7)] = {factoryPreset};

  PackContents pack;
  pack.ok = true;
  pack.library = lib.store.reg();

  SUBCASE("ticking only the preset pulls its IR and its pedal")
  {
    ImportTicks ticks;
    ticks.presetIds = {"preset_factory"};
    const auto closed = ApplyCompanionLock(pack.library, ticks);
    CHECK(closed.HasPreset("preset_factory"));
    CHECK(closed.HasIr("ir_one"));
    CHECK(closed.HasPedal("pedal_one"));
    CHECK(closed.ampIds.empty()); // a factory capture ships with VoLum

    // ... and those two are locked, so the UI cannot offer to click them off.
    const auto locks = CompanionLocks(pack.library, closed);
    CHECK(locks.HasIr("ir_one"));
    CHECK(locks.HasPedal("pedal_one"));
    CHECK_FALSE(locks.HasPreset("preset_factory")); // the user's own tick

    // The subset carries them, so the import cannot land a preset pointing at an
    // IR that is not there.
    const auto subset = SubsetPack(pack, closed);
    CHECK(subset.library.irs.size() == 1);
    CHECK(subset.library.pedals.size() == 1);
  }

  SUBCASE("unticking a companion does not stick while its preset is ticked")
  {
    ImportTicks ticks;
    ticks.presetIds = {"preset_factory"};
    ticks.irIds = {}; // the user tried to drop the IR
    CHECK(ApplyCompanionLock(pack.library, ticks).HasIr("ir_one"));
  }

  SUBCASE("a support partner and the partner's own bank come along")
  {
    const auto partnerSrc = WriteSrc(lib.base / "incoming", "Partner.nam", "NAM-partner");
    CustomAmp partner;
    partner.id = "amp_partner";
    partner.name = "Partner";
    CustomNamFile f;
    f.file = "Partner.nam";
    f.slot = kDirectSlot;
    f.channel = 1;
    f.storedPath = lib.store.ImportFileCopy(partnerSrc, "amps", "amp_partner_0");
    partner.files = {f};
    lib.store.reg().amps.push_back(partner);
    Preset partnerPreset;
    partnerPreset.id = "preset_partner";
    partnerPreset.name = "Partner tone";
    lib.store.reg().presetBanks["amp_partner"] = {partnerPreset};
    lib.store.reg().presetBanks[volum::content::FactoryOwnerKey(7)][0].settings.supportCustomId = "amp_partner";

    PackContents withPartner;
    withPartner.ok = true;
    withPartner.library = lib.store.reg();

    ImportTicks ticks;
    ticks.presetIds = {"preset_factory"};
    const auto closed = ApplyCompanionLock(withPartner.library, ticks);
    CHECK(closed.HasAmp("amp_partner"));
    CHECK(closed.HasPreset("preset_partner"));
    const auto locks = CompanionLocks(withPartner.library, closed);
    CHECK(locks.HasAmp("amp_partner"));
    CHECK(locks.HasPreset("preset_partner"));
  }
}

TEST_CASE("Preset import closure matches export across IR pedal and dual-amp partner")
{
  Library lib("import-dual-closure", "sender");

  CustomAmp partner;
  partner.id = "amp_partner";
  partner.name = "Dual partner";
  lib.store.reg().amps.push_back(partner);

  IRItem partnerIr;
  partnerIr.id = "ir_partner";
  partnerIr.name = "Partner IR";
  partnerIr.file = "ir/partner.wav";
  lib.store.reg().irs.push_back(partnerIr);

  Preset partnerPreset;
  partnerPreset.id = "preset_partner";
  partnerPreset.name = "Partner voice";
  partnerPreset.settings.activeIrId = "ir_partner";
  partnerPreset.settings.preNam2Capture = kCustomPedalIndexBase;
  lib.store.reg().presetBanks["amp_partner"] = {partnerPreset};
  lib.store.reg().presetBanks["amp_one"][0].settings.supportCustomId = "amp_partner";

  ImportTicks userTicks;
  userTicks.ampIds = {"amp_one"}; // the selected preset's custom owner must travel
  userTicks.presetIds = {"preset_one"};
  const ImportTicks closed = ApplyCompanionLock(lib.store.reg(), userTicks);

  CHECK(closed.HasPreset("preset_one"));
  CHECK(closed.HasIr("ir_one"));
  CHECK(closed.HasPedal("pedal_one"));
  CHECK(closed.HasAmp("amp_partner"));
  CHECK(closed.HasPreset("preset_partner"));
  CHECK(closed.HasIr("ir_partner"));

  ExportSelection selection;
  selection.everything = false;
  selection.presetIds = {"preset_one"};
  const ExportPlan exportClosure = BuildExportPlan(lib.store.reg(), selection);
  CHECK(exportClosure.irIds == std::vector<std::string>{"ir_one", "ir_partner"});
  CHECK(exportClosure.pedalIds == std::vector<std::string>{"pedal_one"});
  // The seed preset's owner is the same class of requirement as the partner.
  CHECK(exportClosure.ampIds == std::vector<std::string>{"amp_one", "amp_partner"});
  CHECK(exportClosure.presetIds == std::vector<std::string>{"preset_one", "preset_partner"});

  const ImportTicks locks = CompanionLocks(lib.store.reg(), closed);
  CHECK(locks.HasAmp("amp_one"));
  CHECK(locks.HasAmp("amp_partner"));
  CHECK(locks.HasPreset("preset_partner"));
  CHECK(locks.HasIr("ir_one"));
  CHECK(locks.HasIr("ir_partner"));
  CHECK(locks.HasPedal("pedal_one"));
}

TEST_CASE("A ticked preset whose amp was unticked cannot be imported at all")
{
  // The hole this exists to close: an amp left out and its preset left in would
  // import a preset onto an amp that is not there.
  Library lib("import-orphan-preset", "sender");
  PackContents pack;
  pack.ok = true;
  pack.library = lib.store.reg();

  ImportTicks ticks;
  ticks.presetIds = {"preset_one"}; // amp_one deliberately not ticked
  ticks.irIds = {"ir_one"};
  const auto closed = ApplyCompanionLock(pack.library, ticks);
  CHECK_FALSE(closed.HasPreset("preset_one"));
  CHECK_FALSE(closed.HasAmp("amp_one"));
  CHECK(SubsetPack(pack, closed).library.presetBanks.empty());

  // Tick the amp and the same preset is fine, IR and pedal in tow.
  ticks.ampIds = {"amp_one"};
  const auto both = ApplyCompanionLock(pack.library, ticks);
  CHECK(both.HasPreset("preset_one"));
  CHECK(both.HasIr("ir_one"));
  CHECK(both.HasPedal("pedal_one"));
}

TEST_CASE("Unticking a custom amp drops every preset it owns but not factory-owned presets")
{
  Library lib("import-drop-owner-bank", "sender");
  Preset second = lib.store.reg().presetBanks["amp_one"][0];
  second.id = "preset_factory";
  second.name = "Clean";
  lib.store.reg().presetBanks["factory:4"].push_back(second);

  Preset factory;
  factory.id = "preset_factory";
  factory.name = "Factory-owned";
  lib.store.reg().presetBanks[volum::content::FactoryOwnerKey(4)] = {factory};

  ImportTicks ticks;
  ticks.presetIds = {"preset_one", "preset_two", "preset_factory"};
  const ImportTicks closed = ApplyCompanionLock(lib.store.reg(), ticks);
  CHECK_FALSE(closed.HasPreset("preset_one"));
  CHECK_FALSE(closed.HasPreset("preset_two"));
  CHECK(closed.HasPreset("preset_factory"));
  CHECK(closed.ampIds.empty());
}

TEST_CASE("A factory-owned preset survives closure and SubsetPack without a custom amp")
{
  PackContents pack;
  pack.ok = true;
  Preset factory;
  factory.id = "preset_factory";
  factory.name = "Factory clean";
  pack.library.presetBanks[volum::content::FactoryOwnerKey(6)] = {factory};

  ImportTicks userTicks;
  userTicks.presetIds = {"preset_factory"};
  const ImportTicks closed = ApplyCompanionLock(pack.library, userTicks);
  REQUIRE(closed.HasPreset("preset_factory"));
  REQUIRE(closed.ampIds.empty());
  REQUIRE(ResetAllowed(pack, userTicks));

  const PackContents subset = SubsetPack(pack, closed);
  CHECK(subset.library.amps.empty());
  REQUIRE(subset.library.presetBanks.size() == 1);
  REQUIRE(subset.library.presetBanks.count(volum::content::FactoryOwnerKey(6)) == 1);
  CHECK(subset.library.presetBanks.at(volum::content::FactoryOwnerKey(6))[0].id == "preset_factory");
}

TEST_CASE("An import of a subset writes only the ticked items into the library")
{
  Library sender("subset-apply-sender", "sender");
  sender.store.reg().amps[0].id = "amp_two";
  sender.store.reg().amps[0].name = "Bassman";
  sender.store.reg().presetBanks["amp_two"] = sender.store.reg().presetBanks["amp_one"];
  sender.store.reg().presetBanks.erase("amp_one");
  sender.store.reg().presetBanks["amp_two"][0].id = "preset_two";
  sender.store.reg().irs[0].id = "ir_two";
  sender.store.reg().irs[0].name = "Bassman IR";
  sender.store.reg().presetBanks["amp_two"][0].settings.activeIrId = "ir_two";
  sender.store.reg().pedals[0].id = "pedal_two";
  sender.store.reg().pedals[0].name = "Tube Screamer";
  REQUIRE(sender.store.Save());

  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);
  const std::string senderIrFile = pack.library.irs[0].file;

  // The receiver wants the amp and nothing else: no preset, so no IR or pedal is
  // required, and none may arrive.
  ImportTicks ticks;
  ticks.ampIds = {"amp_two"};
  const auto subset = SubsetPack(pack, ApplyCompanionLock(pack.library, ticks));

  Library receiver("subset-apply-receiver", "recv");
  const auto preview = BuildImportPreview(receiver.store.reg(), subset, ImportVerb::Overwrite, false, true);
  CHECK(Mentions(preview.adds, "Bassman"));
  CHECK_FALSE(Mentions(preview.adds, "Bassman IR"));
  CHECK_FALSE(Mentions(preview.adds, "Tube Screamer"));

  REQUIRE(ApplyPack(receiver.store, subset, ImportVerb::Overwrite, false, true).ok);
  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  CHECK(reloaded.reg().amps.size() == 2);
  CHECK(reloaded.reg().irs.size() == 1); // the receiver's own, nothing added
  CHECK(reloaded.reg().pedals.size() == 1);
  CHECK(reloaded.reg().presetBanks.count("amp_two") == 0);
  CHECK_FALSE(std::filesystem::exists(reloaded.ResolveStored(senderIrFile)));
  // The one thing that was ticked did arrive, bytes and all.
  std::string body;
  REQUIRE(ReadWholeFile(reloaded.ResolveStored(sender.ampStoredPath), body));
  CHECK(body == "NAM-amp-sender");
}

TEST_CASE("SubsetPack AllTicks keeps same-id replace and same-name distinct-id add laws")
{
  Library sender("subset-collision-sender", "sender");
  Library receiver("subset-collision-receiver", "receiver");
  sender.store.reg().irs[0].id = "ir_distinct";
  sender.store.reg().irs[0].name = receiver.store.reg().irs[0].name;
  REQUIRE(sender.store.Save());

  const PackContents full = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(full.ok);
  const PackContents subset = SubsetPack(full, AllTicks(full));
  const auto preview = BuildImportPreview(receiver.store.reg(), subset, ImportVerb::Overwrite, false, true);
  CHECK(Mentions(preview.replaces, "Plexi"));
  CHECK(Mentions(preview.adds, "Mesa OS"));
  CHECK(Mentions(preview.nameCollisions, "Mesa OS"));

  REQUIRE(ApplyPack(receiver.store, subset, ImportVerb::Overwrite, false, true).ok);
  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  REQUIRE(reloaded.reg().amps.size() == 1);
  CHECK(reloaded.reg().amps[0].id == "amp_one");
  CHECK(reloaded.reg().amps[0].name == "Plexi");
  REQUIRE(reloaded.reg().irs.size() == 2);
  CHECK(std::any_of(
    reloaded.reg().irs.begin(), reloaded.reg().irs.end(), [](const IRItem& ir) { return ir.id == "ir_one"; }));
  CHECK(std::any_of(
    reloaded.reg().irs.begin(), reloaded.reg().irs.end(), [](const IRItem& ir) { return ir.id == "ir_distinct"; }));
}

TEST_CASE("Subsetting everything changes nothing about how a Pack merges")
{
  // The conflict rules are the same object before and after the tick list existed:
  // same id replaces, same name with a different id keeps both.
  Library sender("subset-neutral-sender", "sender");
  Library receiver("subset-neutral-receiver", "recv");
  sender.store.reg().irs[0].id = "ir_other";
  sender.store.reg().irs[0].name = "Mesa OS"; // the receiver's IR name
  REQUIRE(sender.store.Save());

  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);
  const auto all = SubsetPack(pack, ApplyCompanionLock(pack.library, AllTicks(pack)));

  const auto preview = BuildImportPreview(receiver.store.reg(), all, ImportVerb::Overwrite, false, true);
  CHECK(Mentions(preview.replaces, "Plexi")); // same amp id
  CHECK(Mentions(preview.nameCollisions, "Mesa OS"));
  CHECK(Mentions(preview.adds, "Mesa OS")); // an add, never a silent replace

  REQUIRE(ApplyPack(receiver.store, all, ImportVerb::Overwrite, false, true).ok);
  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  CHECK(reloaded.reg().amps.size() == 1);
  CHECK(reloaded.reg().irs.size() == 2);
  std::string body;
  REQUIRE(ReadWholeFile(reloaded.ResolveStored(sender.ampStoredPath), body));
  CHECK(body == "NAM-amp-sender"); // the Pack won its own id
}

// ---------------------------------------------------------------------------
// Machine settings checkbox
// ---------------------------------------------------------------------------

TEST_CASE("An Everything Pack with an empty MIDI map still clears stale local slots")
{
  Library sender("empty-midi-sender", "sender");
  REQUIRE(sender.store.reg().midiSoundMap.empty());
  const PackContents pack = PackFrom(sender, EverythingPlan(sender.store.reg()), "{}");
  REQUIRE(pack.ok);
  REQUIRE(pack.job == Job::Everything);
  REQUIRE(pack.library.midiSoundMap.empty());
  REQUIRE(pack.includesMidiSoundMap);

  Library receiver("empty-midi-receiver", "receiver");
  receiver.store.reg().midiSoundMap[23] = MidiSoundAssignment{"amp_one", "preset_one"};
  REQUIRE(receiver.store.Save());
  REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true).ok);

  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  CHECK(reloaded.reg().midiSoundMap.empty());
}

TEST_CASE("PLAY is never pre-filled after an Everything or Reset import with an empty MIDI map")
{
  Library sender("prefill-empty-sender", "sender");
  const PackContents pack = PackFrom(sender, EverythingPlan(sender.store.reg()), "{}");
  REQUIRE(pack.ok);
  REQUIRE(pack.includesMidiSoundMap);
  REQUIRE(pack.library.midiSoundMap.empty());
  const std::map<int, MidiSoundAssignment> prefill{{0, MidiSoundAssignment{"factory:12", "factory:12:v1"}}};

  for (const auto verb : {ImportVerb::Overwrite, ImportVerb::Reset})
  {
    CAPTURE(static_cast<int>(verb));
    Library receiver("prefill-empty-receiver", "receiver");
    // A library from before 1.3.0: no midiSoundMap key at all.
    auto old = volum::content::RegistryToJson(receiver.store.reg());
    old.erase("midiSoundMap");
    {
      std::ofstream out(receiver.store.RegistryPath(), std::ios::binary);
      out << old.dump(2);
    }
    REQUIRE(receiver.store.Load());
    REQUIRE_FALSE(receiver.store.reg().hasMidiSoundMap);

    REQUIRE(ApplyPack(receiver.store, pack, verb, true, true).ok);
    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    CHECK(reloaded.reg().hasMidiSoundMap);
    CHECK_FALSE(reloaded.PrefillMidiSoundMapOnce(prefill));
    CHECK(reloaded.reg().midiSoundMap.empty());
  }
}

TEST_CASE("Machine settings and the MIDI map ride the standalone checkbox, not the verbs")
{
  // SYSTEM Pack overlay ticks alsoSettings and calls _VolumImportPack -> ApplyPack.
  Library sender("settings-sender", "sender");
  sender.store.reg().midiSoundMap[5] = MidiSoundAssignment{"amp_one", "preset_one"};
  REQUIRE(sender.store.Save());
  const std::string settings = "{\"midiCh\":9}";
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()), settings);
  REQUIRE(pack.ok);

  SUBCASE("standalone with the box ticked writes the file and replaces the map")
  {
    Library receiver("settings-standalone", "recv");
    receiver.store.reg().midiSoundMap[1] = MidiSoundAssignment{"factory:2", ""};
    REQUIRE(receiver.store.Save());
    const auto settingsPath = receiver.base / "volum-settings.json";

    const auto preview = BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Overwrite, true, true);
    CHECK(preview.writesSettings);
    CHECK(preview.replacesMidiSoundMap);

    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true, settingsPath).ok);
    std::string got;
    REQUIRE(ReadWholeFile(settingsPath, got));
    CHECK(nlohmann::json::parse(got) == nlohmann::json::parse(settings));

    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    CHECK(reloaded.reg().midiSoundMap.count(5) == 1);
    CHECK(reloaded.reg().midiSoundMap.count(1) == 0); // replaced, not merged
  }

  SUBCASE("standalone with the box clear leaves settings and the map alone")
  {
    Library receiver("settings-unticked", "recv");
    receiver.store.reg().midiSoundMap[1] = MidiSoundAssignment{"factory:2", ""};
    REQUIRE(receiver.store.Save());
    const auto settingsPath = receiver.base / "volum-settings.json";

    const auto preview = BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Overwrite, false, true);
    CHECK_FALSE(preview.writesSettings);
    CHECK_FALSE(preview.replacesMidiSoundMap);

    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true, settingsPath).ok);
    CHECK_FALSE(std::filesystem::exists(settingsPath));

    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    CHECK(reloaded.reg().midiSoundMap.count(1) == 1);
    CHECK(reloaded.reg().midiSoundMap.count(5) == 0);
  }

  SUBCASE("a plugin never writes volum-settings.json, box or no box")
  {
    Library receiver("settings-plugin", "recv");
    const auto settingsPath = receiver.base / "volum-settings.json";

    const auto preview =
      BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Overwrite, true, /*standalone=*/false);
    CHECK_FALSE(preview.writesSettings);
    CHECK(preview.replacesMidiSoundMap);

    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, /*standalone=*/false, settingsPath).ok);
    CHECK_FALSE(std::filesystem::exists(settingsPath));
    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    CHECK(reloaded.reg().midiSoundMap.count(5) == 1);
  }
}

TEST_CASE("F-12: the Pack settings restore waits for the machine-settings lock and never writes around it")
{
  Library sender("settings-lock-sender", "sender");
  const nlohmann::json settings = {{"version", 6}, {"liteMode", true}};
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()), settings.dump());
  REQUIRE(pack.ok);

  Library receiver("settings-lock-recv", "recv");
  const auto settingsPath = receiver.base / "volum-settings.json";
  REQUIRE(WriteWholeFile(settingsPath, "{\"version\":6}"));

  {
    // Another process is in the middle of its read-merge-write.
    volum::content::RegistryFileLock holder;
    REQUIRE(holder.Acquire(volum::MachineSettingsLockPath(settingsPath)));
    const auto blocked = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true, settingsPath);
    CHECK_FALSE(blocked.ok);
    std::string during;
    REQUIRE(ReadWholeFile(settingsPath, during));
    CHECK(during == "{\"version\":6}");
  }

  const auto freed = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true, settingsPath);
  REQUIRE_MESSAGE(freed.ok, freed.error);
  std::string after;
  REQUIRE(ReadWholeFile(settingsPath, after));
  CHECK(nlohmann::json::parse(after)["liteMode"] == true);
}

TEST_CASE("F-63: an Everything Pack restores the standalone's Output mode with the machine settings")
{
  // The settings document travels verbatim, so the optional outputMode key rides
  // along. A Pack made before the key existed restores as Normalized.
  Library sender("output-mode-sender", "sender");
  REQUIRE(sender.store.Save());

  SUBCASE("a Raw standalone comes back Raw")
  {
    const nlohmann::json settings = {{"version", 6}, {volum::kOutputModeMachineKey, volum::kOutputModeRaw}};
    const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()), settings.dump());
    REQUIRE(pack.ok);
    Library receiver("output-mode-recv", "recv");
    const auto settingsPath = receiver.base / "volum-settings.json";
    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true, settingsPath).ok);
    std::string got;
    REQUIRE(ReadWholeFile(settingsPath, got));
    CHECK(volum::OutputModeFromMachineSettings(true, nlohmann::json::parse(got), volum::kOutputModeNormalized)
          == volum::kOutputModeRaw);
  }

  SUBCASE("an older Pack without the key restores Normalized")
  {
    const nlohmann::json settings = {{"version", 6}, {"liteMode", true}};
    const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()), settings.dump());
    REQUIRE(pack.ok);
    Library receiver("output-mode-recv-old", "recv");
    const auto settingsPath = receiver.base / "volum-settings.json";
    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true, settingsPath).ok);
    std::string got;
    REQUIRE(ReadWholeFile(settingsPath, got));
    CHECK(volum::OutputModeFromMachineSettings(true, nlohmann::json::parse(got), volum::kOutputModeRaw)
          == volum::kOutputModeNormalized);
  }
}

TEST_CASE("Invalid restored settings are refused before library or settings changes")
{
  Library sender("invalid-settings-sender", "sender");
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()), "{not-json");
  REQUIRE(pack.ok);

  Library receiver("invalid-settings-receiver", "receiver");
  const auto settingsPath = receiver.base / "volum-settings.json";
  REQUIRE(WriteWholeFile(settingsPath, "{\"version\":6}"));
  const std::string registryBefore = volum::content::RegistryToJson(receiver.store.reg()).dump();

  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true, settingsPath);
  CHECK_FALSE(result.ok);
  CHECK_FALSE(result.libraryCommitted);
  CHECK(volum::content::RegistryToJson(receiver.store.reg()).dump() == registryBefore);

  std::string settingsAfter;
  REQUIRE(ReadWholeFile(settingsPath, settingsAfter));
  CHECK(settingsAfter == "{\"version\":6}");
  std::string captureAfter;
  REQUIRE(ReadWholeFile(receiver.store.ResolveStored(receiver.ampStoredPath), captureAfter));
  CHECK(captureAfter == "NAM-amp-receiver");
}

TEST_CASE("Restored settings write only shared machine-settings keys")
{
  Library sender("settings-whitelist-sender", "sender");
  const std::string settings =
    R"({"version":6,"midiCh":4,"volumUiMode":"play","volumDualAmpSettings":{"version":1},"futureUnknown":17})";
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()), settings);
  REQUIRE(pack.ok);

  Library receiver("settings-whitelist-receiver", "receiver");
  const auto settingsPath = receiver.base / "volum-settings.json";
  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true, settingsPath);
  REQUIRE_MESSAGE(result.ok, result.error);

  std::string restored;
  REQUIRE(ReadWholeFile(settingsPath, restored));
  const auto json = nlohmann::json::parse(restored);
  CHECK(json["version"] == 6);
  CHECK(json["midiCh"] == 4);
  CHECK(json["volumUiMode"] == "play");
  CHECK_FALSE(json.contains("volumDualAmpSettings"));
  CHECK_FALSE(json.contains("futureUnknown"));
}

TEST_CASE("Reset without the settings box can leave a MIDI slot invalid, never renumbered")
{
  // The locked answer: numbers stay, a missing Sound goes red. Wiping the row
  // would silently move every footswitch below it.
  Library receiver("reset-midi", "recv");
  CustomAmp local;
  local.id = "amp_local";
  local.name = "Gone soon";
  receiver.store.reg().amps.push_back(local);
  receiver.store.reg().midiSoundMap[7] = MidiSoundAssignment{"amp_local", ""};
  REQUIRE(receiver.store.Save());
  REQUIRE(volum::content::ResolveMidiSlot(receiver.store.reg(), 7, 12) == volum::content::MidiSlotState::Valid);

  Library sender("reset-midi-sender", "sender");
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);
  REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Reset, false, true).ok);

  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  REQUIRE(reloaded.reg().midiSoundMap.count(7) == 1);
  CHECK(reloaded.reg().midiSoundMap.at(7).ampId == "amp_local");
  CHECK(volum::content::ResolveMidiSlot(reloaded.reg(), 7, 12) == volum::content::MidiSlotState::Invalid);
}

// ---------------------------------------------------------------------------
// Transactional failure
// ---------------------------------------------------------------------------

TEST_CASE("A corrupt Pack changes nothing at all")
{
  Library sender("txn-sender", "sender");
  Library receiver("txn-receiver", "recv");
  std::string err;
  const auto out = sender.base / "out.volumpack";
  REQUIRE(WritePack(sender.store, EverythingPlan(sender.store.reg()), "", out, &err));

  // Flip a byte in the payload: the archive still has a directory, so the damage
  // is only found at the checksum.
  std::string blob;
  REQUIRE(ReadWholeFile(out, blob));
  const size_t at = blob.find("NAM-amp-sender");
  REQUIRE(at != std::string::npos);
  blob[at + 4] = 'X';
  REQUIRE(WriteWholeFile(out, blob));

  const std::string before = volum::content::RegistryToJson(receiver.store.reg()).dump();
  const auto pack = OpenPack(out);
  CHECK_FALSE(pack.ok);
  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Reset, true, true);
  CHECK_FALSE(result.ok);
  CHECK_FALSE(result.error.empty());

  CHECK(volum::content::RegistryToJson(receiver.store.reg()).dump() == before);
  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  CHECK(reloaded.reg().amps.size() == 1);
  CHECK(reloaded.reg().amps[0].name == "Plexi");
  std::string body;
  REQUIRE(ReadWholeFile(reloaded.ResolveStored(receiver.ampStoredPath), body));
  CHECK(body == "NAM-amp-recv"); // never touched
}

TEST_CASE("A held content-store lock leaves live captures and the catalog untouched")
{
  CollidingPair sender("lock-held-sender", "NAM-amp-theirs", "RIFF-ir-theirs");
  CollidingPair receiver("lock-held-receiver", "NAM-amp-mine", "RIFF-ir-mine");
  REQUIRE(sender.ampRel == receiver.ampRel);

  std::string err;
  const auto out = sender.base / "out.volumpack";
  REQUIRE_MESSAGE(WritePack(sender.store, EverythingPlan(sender.store.reg()), "", out, &err), err);
  const auto pack = OpenPack(out);
  REQUIRE(pack.ok);

  const std::string before = volum::content::RegistryToJson(receiver.store.reg()).dump();
  volum::content::RegistryFileLock holder;
  REQUIRE(holder.Acquire(receiver.store.LockPath()));

  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true, {}, 80);
  CHECK_FALSE(result.ok);
  CHECK_FALSE(result.error.empty());

  CHECK(volum::content::RegistryToJson(receiver.store.reg()).dump() == before);
  std::string body;
  REQUIRE(ReadWholeFile(receiver.store.ResolveStored(receiver.ampRel), body));
  CHECK(body == "NAM-amp-mine");
  REQUIRE(ReadWholeFile(receiver.store.ResolveStored(receiver.irRel), body));
  CHECK(body == "RIFF-ir-mine");
  CHECK_FALSE(std::filesystem::exists(receiver.base / ".volumpack-stage"));
}

#if defined(_WIN32)
TEST_CASE("An existing payload that cannot be read is never overwritten in place")
{
  CollidingPair sender("unreadable-existing-sender", "NAM-theirs", "RIFF-theirs");
  CollidingPair receiver("unreadable-existing-receiver", "NAM-mine", "RIFF-mine");
  std::string error;
  const auto out = sender.base / "out.volumpack";
  REQUIRE_MESSAGE(WritePack(sender.store, EverythingPlan(sender.store.reg()), "", out, &error), error);
  const auto pack = OpenPack(out);
  REQUIRE(pack.ok);

  const auto original = receiver.store.ResolveStored(receiver.ampRel);
  HANDLE held = CreateFileW(original.c_str(), GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  REQUIRE(held != INVALID_HANDLE_VALUE);
  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true);
  CloseHandle(held);

  REQUIRE_MESSAGE(result.ok, result.error);
  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  const auto* imported = volum::pack::detail::FindAmp(reloaded.reg(), "amp_one");
  REQUIRE(imported);
  REQUIRE_FALSE(imported->files.empty());
  CHECK(imported->files[0].storedPath != receiver.ampRel);
  std::string body;
  REQUIRE(ReadWholeFile(original, body));
  CHECK(body == "NAM-mine");
}
#endif

TEST_CASE("A failed catalog Save restores live capture bytes")
{
  CollidingPair sender("save-fail-sender", "NAM-amp-theirs", "RIFF-ir-theirs");
  CollidingPair receiver("save-fail-receiver", "NAM-amp-mine", "RIFF-ir-mine");

  std::string err;
  const auto out = sender.base / "out.volumpack";
  REQUIRE_MESSAGE(WritePack(sender.store, EverythingPlan(sender.store.reg()), "", out, &err), err);
  const auto pack = OpenPack(out);
  REQUIRE(pack.ok);

  const auto registry = receiver.store.RegistryPath();
  std::filesystem::permissions(registry, std::filesystem::perms::owner_read, std::filesystem::perm_options::replace);

  const std::string before = volum::content::RegistryToJson(receiver.store.reg()).dump();
  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true);
  std::filesystem::permissions(registry, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace);

  CHECK_FALSE(result.ok);
  CHECK(volum::content::RegistryToJson(receiver.store.reg()).dump() == before);
  std::string body;
  REQUIRE(ReadWholeFile(receiver.store.ResolveStored(receiver.ampRel), body));
  CHECK(body == "NAM-amp-mine");
  REQUIRE(ReadWholeFile(receiver.store.ResolveStored(receiver.irRel), body));
  CHECK(body == "RIFF-ir-mine");
  CHECK_FALSE(std::filesystem::exists(receiver.base / ".volumpack-rollback"));
}

TEST_CASE("A mid-publish write error removes the transaction file that already landed")
{
  CollidingPair sender("mid-swap-sender", "NAM-amp-theirs", "RIFF-ir-theirs");
  CollidingPair receiver("mid-swap-receiver", "NAM-amp-mine", "RIFF-ir-mine");
  REQUIRE(sender.ampRel == receiver.ampRel);
  REQUIRE(sender.irRel == receiver.irRel);

  std::string err;
  const auto out = sender.base / "out.volumpack";
  REQUIRE_MESSAGE(WritePack(sender.store, EverythingPlan(sender.store.reg()), "", out, &err), err);
  const auto pack = OpenPack(out);
  REQUIRE(pack.ok);

  // amps/... sorts before ir/... in the payload map. Fail the second publication
  // after the first landed, then verify transaction cleanup removes that orphan.
  ImportTestHooks fail;
  fail.failBeforePayloadWrite = 2;
  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true, {}, 4000, &fail);
  CHECK_FALSE(result.ok);

  std::string body;
  REQUIRE(ReadWholeFile(receiver.store.ResolveStored(receiver.ampRel), body));
  CHECK(body == "NAM-amp-mine");
  CHECK_FALSE(std::filesystem::exists(receiver.base / ".volumpack-stage"));
  CHECK_FALSE(std::filesystem::exists(receiver.base / ".volumpack-rollback"));
}

TEST_CASE("Two interrupted imports cannot discard the original payload rollback")
{
  CollidingPair first("interrupt-first", "NAM-amp-first", "RIFF-ir-first");
  CollidingPair second("interrupt-second", "NAM-amp-second", "RIFF-ir-second");
  CollidingPair receiver("interrupt-receiver", "NAM-amp-original", "RIFF-ir-original");

  auto open = [](CollidingPair& source) {
    std::string err;
    const auto out = source.base / "out.volumpack";
    REQUIRE_MESSAGE(WritePack(source.store, EverythingPlan(source.store.reg()), "", out, &err), err);
    return OpenPack(out);
  };
  const auto firstPack = open(first);
  const auto secondPack = open(second);
  REQUIRE(firstPack.ok);
  REQUIRE(secondPack.ok);

  ImportTestHooks interrupt;
  interrupt.interruptAfterPayloadWrites = 1;
  CHECK_FALSE(ApplyPack(receiver.store, firstPack, ImportVerb::Overwrite, false, true, {}, 4000, &interrupt).ok);
  CHECK_FALSE(ApplyPack(receiver.store, secondPack, ImportVerb::Overwrite, false, true, {}, 4000, &interrupt).ok);

  std::string body;
  REQUIRE(ReadWholeFile(receiver.store.ResolveStored(receiver.ampRel), body));
  CHECK(body == "NAM-amp-original");

  const auto result = ApplyPack(receiver.store, secondPack, ImportVerb::Overwrite, false, true);
  REQUIRE_MESSAGE(result.ok, result.error);
  REQUIRE(std::filesystem::exists(result.backupPath));
  // The pre-import catalog backup remains usable because its original payload
  // was never overwritten or deleted by either interrupted attempt.
  REQUIRE(ReadWholeFile(receiver.store.ResolveStored(receiver.ampRel), body));
  CHECK(body == "NAM-amp-original");

  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  const auto* imported = volum::pack::detail::FindAmp(reloaded.reg(), "amp_one");
  REQUIRE(imported);
  REQUIRE_FALSE(imported->files.empty());
  REQUIRE(ReadWholeFile(reloaded.ResolveStored(imported->files[0].storedPath), body));
  CHECK(body == "NAM-amp-second");
}

TEST_CASE("Recovery trusts the durable registry when another loaded store imports")
{
  Library receiver("durable-recovery-receiver", "receiver");
  ContentStore staleSibling(receiver.base);
  REQUIRE(staleSibling.Load());

  auto distinctPack = [](const char* testName, const char* id, const char* bytes) {
    Library sender(testName, bytes);
    sender.store.reg().amps[0].id = id;
    sender.store.reg().presetBanks[id] = sender.store.reg().presetBanks["amp_one"];
    sender.store.reg().presetBanks.erase("amp_one");
    REQUIRE(sender.store.Save());
    return PackFrom(sender, EverythingPlan(sender.store.reg()));
  };

  const auto committedPack = distinctPack("durable-recovery-a", "amp_committed", "committed");
  REQUIRE(committedPack.ok);
  ImportTestHooks dieAfterSave;
  dieAfterSave.interruptAfterCatalogSave = true;
  const auto interrupted =
    ApplyPack(receiver.store, committedPack, ImportVerb::Overwrite, false, true, {}, 4000, &dieAfterSave);
  CHECK_FALSE(interrupted.ok);
  CHECK(interrupted.libraryCommitted);
  REQUIRE(std::filesystem::exists(receiver.base / ".volumpack-stage"));

  ContentStore afterFirst(receiver.base);
  REQUIRE(afterFirst.Load());
  const auto* committed = volum::pack::detail::FindAmp(afterFirst.reg(), "amp_committed");
  REQUIRE(committed);
  REQUIRE_FALSE(committed->files.empty());
  const std::string committedPath = committed->files[0].storedPath;
  REQUIRE(std::filesystem::exists(afterFirst.ResolveStored(committedPath)));

  const auto siblingPack = distinctPack("durable-recovery-b", "amp_sibling", "sibling");
  REQUIRE(siblingPack.ok);
  const auto result = ApplyPack(staleSibling, siblingPack, ImportVerb::Overwrite, false, true);
  REQUIRE_MESSAGE(result.ok, result.error);

  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  committed = volum::pack::detail::FindAmp(reloaded.reg(), "amp_committed");
  REQUIRE(committed);
  REQUIRE_FALSE(committed->files.empty());
  CHECK(std::filesystem::exists(reloaded.ResolveStored(committed->files[0].storedPath)));
}

TEST_CASE("Recovery skips a transaction whose stage lock is still held")
{
  Library sender("live-stage-sender", "sender");
  Library receiver("live-stage-receiver", "receiver");
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);

  const auto liveStage = receiver.base / ".volumpack-stage" / "live-transaction";
  const auto orphan = receiver.base / "amps" / "live-orphan.nam";
  REQUIRE(WriteWholeFile(orphan, "still being published"));
  REQUIRE(WriteWholeFile(liveStage / "transaction.json", nlohmann::json({"amps/live-orphan.nam"}).dump()));
  volum::content::RegistryFileLock stageLock;
  REQUIRE(stageLock.Acquire(liveStage / "transaction.lock"));

  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true);
  REQUIRE_MESSAGE(result.ok, result.error);
  CHECK(std::filesystem::exists(orphan));
  CHECK(std::filesystem::exists(liveStage));
}

TEST_CASE("A corrupt transaction journal is quarantined instead of wedging imports")
{
  Library sender("corrupt-journal-sender", "sender");
  Library receiver("corrupt-journal-receiver", "receiver");
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);

  const auto stage = receiver.base / ".volumpack-stage";
  REQUIRE(WriteWholeFile(stage / "transaction.json", "{truncated"));
  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true);
  REQUIRE_MESSAGE(result.ok, result.error);
  CHECK(Mentions(result.notices, "quarantined"));
}

TEST_CASE("Reset keeps every payload named by the current Pack backup")
{
  Library sender("reset-backup-sender", "sender");
  Library receiver("reset-backup-receiver", "receiver");

  IRItem local;
  local.id = "local_ir";
  local.name = "Local only";
  local.file =
    receiver.store.ImportFileCopy(WriteSrc(receiver.base / "incoming", "Local.wav", "RIFF-local"), "ir", "local_ir");
  REQUIRE_FALSE(local.file.empty());
  receiver.store.reg().irs.push_back(local);
  REQUIRE(receiver.store.Save());

  const auto firstPack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(firstPack.ok);
  const auto first = ApplyPack(receiver.store, firstPack, ImportVerb::Reset, false, true);
  REQUIRE_MESSAGE(first.ok, first.error);
  REQUIRE(std::filesystem::exists(first.backupPath));
  CHECK(std::filesystem::exists(receiver.store.ResolveStored(local.file)));

  Library later("reset-backup-later", "later");
  const auto laterPack = PackFrom(later, EverythingPlan(later.store.reg()));
  REQUIRE(laterPack.ok);
  REQUIRE(ApplyPack(receiver.store, laterPack, ImportVerb::Overwrite, false, true).ok);
  CHECK_FALSE(std::filesystem::exists(receiver.store.ResolveStored(local.file)));
}

TEST_CASE("A failed import does not replace the previous Pack backup")
{
  CollidingPair first("failed-backup-first", "NAM-first", "RIFF-first");
  CollidingPair second("failed-backup-second", "NAM-second", "RIFF-second");
  CollidingPair receiver("failed-backup-receiver", "NAM-original", "RIFF-original");

  auto open = [](CollidingPair& source) {
    std::string error;
    const auto path = source.base / "out.volumpack";
    REQUIRE_MESSAGE(WritePack(source.store, EverythingPlan(source.store.reg()), "", path, &error), error);
    return OpenPack(path);
  };
  const auto firstPack = open(first);
  const auto secondPack = open(second);
  REQUIRE(firstPack.ok);
  REQUIRE(secondPack.ok);
  const auto committed = ApplyPack(receiver.store, firstPack, ImportVerb::Overwrite, false, true);
  REQUIRE_MESSAGE(committed.ok, committed.error);
  std::string previousBackup;
  REQUIRE(ReadWholeFile(committed.backupPath, previousBackup));

  ImportTestHooks interrupt;
  interrupt.interruptAfterPayloadWrites = 1;
  CHECK_FALSE(ApplyPack(receiver.store, secondPack, ImportVerb::Overwrite, false, true, {}, 4000, &interrupt).ok);
  std::string backupAfterFailure;
  REQUIRE(ReadWholeFile(committed.backupPath, backupAfterFailure));
  CHECK(backupAfterFailure == previousBackup);
}

TEST_CASE("A successful import leaves the prior library in a backup")
{
  Library sender("backup-sender", "sender");
  Library receiver("backup-receiver", "recv");
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);
  const std::string before = volum::content::RegistryToJson(receiver.store.reg()).dump();

  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Reset, false, true);
  REQUIRE_MESSAGE(result.ok, result.error);
  REQUIRE_FALSE(result.backupPath.empty());
  REQUIRE(std::filesystem::exists(result.backupPath));

  std::string backup;
  REQUIRE(ReadWholeFile(result.backupPath, backup));
  CHECK(nlohmann::json::parse(backup).dump() == before);
  // And no staging directory is left behind.
  CHECK_FALSE(std::filesystem::exists(receiver.base / ".volumpack-stage"));
  CHECK_FALSE(std::filesystem::exists(receiver.base / ".volumpack-rollback"));
}

TEST_CASE("Apply replacement count matches every replacement row in the preview")
{
  Library sender("replace-count-sender", "sender");
  Library receiver("replace-count-receiver", "receiver");
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);
  const auto preview = BuildImportPreview(receiver.store.reg(), pack, ImportVerb::Overwrite, false, true);
  REQUIRE(preview.replaces.size() == 4);

  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true);
  REQUIRE_MESSAGE(result.ok, result.error);
  CHECK(result.replacedItemCount == preview.replaces.size());
  CHECK(result.replacedIds.size() == 3); // only payload-bearing ids need a live rig reload
}

TEST_CASE("An import is a catalog writer: a sibling's unflushed item survives it")
{
  // Import goes through ContentStore::Save, so the same locked read-merge-write
  // that protects two plugin instances protects an import against one.
  Library sender("import-merge-sender", "sender");
  Library receiver("import-merge-receiver", "recv");
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);

  // A sibling store on the same library adds an IR and flushes it.
  ContentStore sibling(receiver.base);
  REQUIRE(sibling.Load());
  IRItem theirs;
  theirs.id = "ir_sibling";
  theirs.name = "Sibling IR";
  sibling.reg().irs.push_back(theirs);
  REQUIRE(sibling.Save());

  // The importing store never saw it, and must not drop it.
  REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true).ok);
  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  bool found = false;
  for (const auto& ir : reloaded.reg().irs)
    if (ir.id == "ir_sibling")
      found = true;
  CHECK(found);
}

TEST_CASE("tier2c a settings write failure still commits the library")
{
  Library sender("settings-fail-sender", "sender");
  const std::string settings = "{\"volumLastAmp\":9}";
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()), settings);
  REQUIRE(pack.ok);

  Library receiver("settings-fail-receiver", "recv");
  const auto settingsPath = receiver.base / "blocked-settings";
  std::error_code ec;
  std::filesystem::create_directories(settingsPath, ec);
  REQUIRE_FALSE(ec);

  const auto result = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true, settingsPath);
  CHECK_FALSE(result.ok);
  CHECK(result.libraryCommitted);
  CHECK(result.error.find("machine settings") != std::string::npos);

  ContentStore reloaded(receiver.base);
  REQUIRE(reloaded.Load());
  CHECK(reloaded.reg().amps.size() == 1);
}

TEST_CASE("tier2c an empty Sounds or Amps selection is not an export")
{
  ExportSelection sounds;
  sounds.everything = false;
  CHECK_FALSE(ExportSelectionHasCargo(sounds));
  sounds.presetIds.push_back("preset_one");
  CHECK(ExportSelectionHasCargo(sounds));

  ExportSelection everything;
  CHECK(ExportSelectionHasCargo(everything));
}

TEST_CASE("tier2c a Pack marks entry names as UTF-8")
{
  const std::string blob = BuildArchive({{"payload/amps/id__Muller.nam", "x"}});
  REQUIRE(blob.size() > 8);
  CHECK(static_cast<unsigned char>(blob[6]) == 0x00);
  CHECK(static_cast<unsigned char>(blob[7]) == 0x08);
  const auto central = blob.find("PK\x01\x02");
  REQUIRE(central != std::string::npos);
  REQUIRE(central + 10 < blob.size());
  CHECK(static_cast<unsigned char>(blob[central + 8]) == 0x00);
  CHECK(static_cast<unsigned char>(blob[central + 9]) == 0x08);
}

TEST_CASE("A capture named with a colon is stored under a leaf the library can resolve and pack")
{
  using volum::content::IsSafeStoredRelPath;
  using volum::content::StoredLeafName;
  // macOS allows ':' in a file name; the store and the archive both refuse it
  // mid-path, so the copy must not keep it or the amp can never load or travel.
  CHECK(StoredLeafName("Foo:Bar.nam") == "Foo_Bar.nam");
  CHECK(StoredLeafName("Plexi.nam") == "Plexi.nam");
  CHECK(IsSafeStoredRelPath("amps/amp_c_0__" + StoredLeafName("Foo:Bar.nam")));

#if !defined(_WIN32)
  // Windows cannot hold such a name (':' opens an alternate data stream).
  const auto base = TestBase("colon-leaf");
  ContentStore store(base);
  const auto src = WriteSrc(base / "incoming", "Foo:Bar.nam", "NAM-colon");
  const std::string rel = store.ImportFileCopy(src, "amps", "amp_c_0");
  REQUIRE_FALSE(rel.empty());
  CHECK(IsSafeStoredRelPath(rel));
  CHECK_FALSE(store.ResolveStored(rel).empty());

  CustomAmp amp;
  amp.id = "amp_c";
  amp.name = "Colon";
  amp.files = {{"Foo:Bar.nam", kDirectSlot, 1, rel}};
  store.reg().amps.push_back(amp);
  REQUIRE(store.Save());
  std::string err;
  CHECK_MESSAGE(WritePack(store, EverythingPlan(store.reg()), "", base / "colon.volumpack", &err), err);
#endif
}

TEST_CASE("Screenshot-seed library WritePacks an Everything Pack the import shot can open")
{
  // docs/screenshot-seed is the how-to library. Recapture used to export it
  // through the OS Save As dialog; this writes the same Pack from the seed so
  // Import Pack... can open a known path. VOLUM_WRITE_SEED_PACK copies it out
  // for ui-drive.ps1 -PackOpen (do not commit the .volumpack).
  const auto seed =
    std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "docs" / "screenshot-seed" / "content";
  REQUIRE(std::filesystem::exists(seed / "volum-content.json"));

  auto work = TestBase("screenshot-seed-pack");
  std::error_code ec;
  std::filesystem::remove_all(work, ec);
  std::filesystem::copy(seed, work, std::filesystem::copy_options::recursive, ec);
  REQUIRE_FALSE(ec);

  ContentStore store(work);
  REQUIRE(store.Load());
  REQUIRE_FALSE(store.reg().amps.empty());
  CHECK(store.reg().amps[0].name == "Monomyth Skeleton Key");
  REQUIRE_FALSE(store.reg().irs.empty());
  CHECK(store.reg().irs[0].name.find("Marshall 4x12") != std::string::npos);
  REQUIRE_FALSE(store.reg().pedals.empty());
  CHECK(store.reg().pedals[0].name.find("Klon") != std::string::npos);

  const auto out = work / "seed.volumpack";
  std::string err;
  REQUIRE_MESSAGE(WritePack(store, EverythingPlan(store.reg()), "", out, &err), err);
  const auto contents = OpenPack(out);
  REQUIRE(contents.ok);
  CHECK(contents.job == Job::Everything);
  REQUIRE_FALSE(contents.library.amps.empty());
  CHECK(contents.library.amps[0].name == "Monomyth Skeleton Key");
  CHECK_FALSE(contents.library.irs.empty());
  CHECK_FALSE(contents.library.pedals.empty());

  if (const char* dest = std::getenv("VOLUM_WRITE_SEED_PACK"))
  {
    const std::filesystem::path copyTo(dest);
    std::filesystem::create_directories(copyTo.parent_path(), ec);
    std::filesystem::copy_file(out, copyTo, std::filesystem::copy_options::overwrite_existing, ec);
    REQUIRE_FALSE(ec);
    REQUIRE(std::filesystem::exists(copyTo));
  }
}

// ---------------------------------------------------------------------------
// Round-3 Pack UX fixes (ticket 23)
// ---------------------------------------------------------------------------

TEST_CASE("Sounds export rows list PLAY assignments by program number, not bank key")
{
  Registry r;
  Preset a, b, c, spare;
  a.id = "p_a";
  a.name = "A";
  b.id = "p_b";
  b.name = "B";
  c.id = "p_c";
  c.name = "C";
  spare.id = "p_spare";
  spare.name = "Spare";
  // Bank keys that would sort A before the factory slots if we walked the map:
  // amp_zzz first alphabetically among these, then factory:0, factory:9.
  r.presetBanks["amp_zzz"] = {b};
  r.presetBanks[volum::content::FactoryOwnerKey(0)] = {a, spare};
  r.presetBanks[volum::content::FactoryOwnerKey(9)] = {c};
  r.midiSoundMap[5] = MidiSoundAssignment{volum::content::FactoryOwnerKey(9), "p_c"};
  r.midiSoundMap[0] = MidiSoundAssignment{volum::content::FactoryOwnerKey(0), "p_a"};
  r.midiSoundMap[1] = MidiSoundAssignment{"amp_zzz", "p_b"};

  const auto rows = BuildExportSoundRows(r);
  REQUIRE(rows.size() == 4);
  CHECK(rows[0].pc == 0);
  CHECK(rows[0].presetId == "p_a");
  CHECK(rows[1].pc == 1);
  CHECK(rows[1].presetId == "p_b");
  CHECK(rows[2].pc == 5);
  CHECK(rows[2].presetId == "p_c");
  CHECK(rows[3].pc == -1);
  CHECK(rows[3].presetId == "p_spare");
}

TEST_CASE("Archive failures surface Pack copy, with the technical reason kept aside")
{
  std::vector<ArchiveEntry> entries;
  entries.push_back({"manifest.json", "{\"contractVersion\":1,\"job\":\"share\",\"files\":[]}"});
  entries.push_back({"library.json", "{\"schemaVersion\":1}"});
  const std::string good = BuildArchive(entries);
  REQUIRE(good.size() >= 2);
  REQUIRE(good[0] == 'P');

  SUBCASE("a truncated zip that looked like a Pack is damaged")
  {
    const auto cut = ReadPackFromArchive(ParseArchive(good.substr(0, good.size() / 2)), true);
    CHECK_FALSE(cut.ok);
    CHECK(cut.error == "This Pack is damaged.");
    CHECK_FALSE(cut.detail.empty());
    const bool knownWhy = cut.detail.find("not a Pack file (no archive directory)") != std::string::npos
                          || cut.detail.find("truncated") != std::string::npos;
    CHECK(knownWhy);
  }
  SUBCASE("plain garbage is not a VoLum Pack")
  {
    const auto junk = ReadPackFromArchive(ParseArchive("this is a text file, not a zip"), false);
    CHECK_FALSE(junk.ok);
    CHECK(junk.error == "This is not a VoLum Pack.");
    CHECK(Mentions({junk.detail}, "not a Pack"));
  }
  SUBCASE("OpenPack on a truncated file keeps the detail for the log")
  {
    const auto base = TestBase("pack-user-facing-open");
    const auto path = base / "cut.volumpack";
    {
      std::ofstream out(path, std::ios::binary);
      out.write(good.data(), static_cast<std::streamsize>(good.size() / 2));
    }
    const auto pack = OpenPack(path);
    CHECK_FALSE(pack.ok);
    CHECK(pack.error == "This Pack is damaged.");
    CHECK_FALSE(pack.detail.empty());
  }
}

TEST_CASE("Keep mine names the local item, not the Pack's")
{
  Library mine("keep-mine-local", "mine");
  mine.store.reg().amps[0].name = "Mine Renamed";
  mine.store.reg().presetBanks["amp_one"][0].name = "Mine Renamed";
  mine.store.reg().irs[0].name = "My IR";
  mine.store.reg().pedals[0].name = "My Pedal";
  REQUIRE(mine.store.Save());

  Library sender("keep-mine-pack", "pack");
  sender.store.reg().amps[0].name = "Skeleton Lead";
  sender.store.reg().presetBanks["amp_one"][0].name = "Skeleton Lead";
  REQUIRE(sender.store.Save());
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);

  const auto items = ImportItems(mine.store.reg(), pack);
  auto find = [&](ItemKind kind, const std::string& id) -> const ImportItem* {
    for (const auto& i : items)
      if (i.kind == kind && i.id == id)
        return &i;
    return nullptr;
  };
  const auto* amp = find(ItemKind::Amp, "amp_one");
  REQUIRE(amp);
  CHECK(amp->present);
  CHECK(amp->label == "Custom amp \"Skeleton Lead\"");
  CHECK(amp->localLabel == "Custom amp \"Mine Renamed\"");
  const auto* pr = find(ItemKind::Preset, "preset_one");
  REQUIRE(pr);
  CHECK(Mentions({pr->label}, "Skeleton Lead"));
  CHECK(Mentions({pr->localLabel}, "Mine Renamed"));
  CHECK_FALSE(Mentions({pr->localLabel}, "Skeleton Lead"));
}

TEST_CASE("Import keeps backup payloads and never deletes a file two items still share")
{
  // Receiver has amp_one at path A and a second amp that also names path A.
  // Overwriting amp_one with a Pack that points at path B must delete nothing at A
  // while amp_two still references it, and must remove the receiver's replaced-only
  // file when nothing else names it.
  Library sender("orphan-sender", "snd");
  Library receiver("orphan-receiver", "rcv");

  const std::string sharedPath = receiver.ampStoredPath;
  CustomAmp partner = receiver.store.reg().amps[0];
  partner.id = "amp_two";
  partner.name = "Partner";
  // Same storedPath string: two catalog rows, one file.
  receiver.store.reg().amps.push_back(partner);
  REQUIRE(receiver.store.Save());
  REQUIRE(std::filesystem::exists(receiver.store.ResolveStored(sharedPath)));

  // Pack replaces amp_one with a different payload path (sender's tag).
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);
  REQUIRE(pack.library.amps[0].files[0].storedPath != sharedPath);

  SUBCASE("Overwrite keeps the replaced amp's private file for the Pack backup")
  {
    // Give amp_one a private capture that only it names; partner keeps sharedPath.
    const auto privateSrc = WriteSrc(receiver.base / "incoming", "Private.nam", "PRIVATE-BYTES");
    const std::string privatePath = receiver.store.ImportFileCopy(privateSrc, "amps", "amp_one_private");
    receiver.store.reg().amps[0].files[0].storedPath = privatePath;
    // amp_two still at sharedPath
    REQUIRE(receiver.store.Save());
    REQUIRE(std::filesystem::exists(receiver.store.ResolveStored(privatePath)));
    REQUIRE(std::filesystem::exists(receiver.store.ResolveStored(sharedPath)));

    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true).ok);

    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    CHECK(std::filesystem::exists(reloaded.ResolveStored(privatePath))); // volum-content.json.packbak still names it
    CHECK(std::filesystem::exists(reloaded.ResolveStored(sharedPath))); // amp_two still names it
    REQUIRE(reloaded.ReferencesStoredPath(sharedPath));
    const auto* one = volum::pack::detail::FindAmp(reloaded.reg(), "amp_one");
    REQUIRE(one);
    CHECK(one->files[0].storedPath == sender.ampStoredPath);
    CHECK(std::filesystem::exists(reloaded.ResolveStored(sender.ampStoredPath)));
  }

  SUBCASE("Add of a same-id Pack path writes then deletes the unreferenced Pack file")
  {
    REQUIRE(std::filesystem::exists(receiver.store.ResolveStored(sharedPath)));
    REQUIRE_FALSE(std::filesystem::exists(receiver.store.ResolveStored(sender.ampStoredPath)));

    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Add, false, true).ok);

    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    // Keep mine: local catalog row and its file stay.
    CHECK(reloaded.reg().amps[0].files[0].storedPath == sharedPath);
    CHECK(std::filesystem::exists(reloaded.ResolveStored(sharedPath)));
    // The Pack's payload was written to a new path, then dropped as unreferenced.
    CHECK_FALSE(std::filesystem::exists(reloaded.ResolveStored(sender.ampStoredPath)));
  }
}

// ---------------------------------------------------------------------------
// hunt-09 pack repair: F-28, F-52, F-53, F-102
// ---------------------------------------------------------------------------

namespace
{
// A sender whose Pack, once only `preset_one` is ticked, leaves something behind
// (an unrelated IR), so the import is genuinely partial. Its board has one switch
// for the ticked Sound, one for a factory amp, one for an unticked preset of a factory amp.
struct PartialPlaySetup
{
  Library sender;
  PackContents pack;
  ImportTicks closed;

  PartialPlaySetup()
  : sender("partial-play-sender", "sender")
  {
    IRItem extra;
    extra.id = "ir_extra";
    extra.name = "Unrelated IR";
    extra.file =
      sender.store.ImportFileCopy(WriteSrc(sender.base / "incoming", "Extra.wav", "RIFF-extra"), "ir", "ir_extra");
    sender.store.reg().irs.push_back(extra);
    Preset second;
    second.id = "preset_factory";
    second.name = "Rhythm";
    sender.store.reg().presetBanks["factory:4"].push_back(second);
    sender.store.reg().midiSoundMap[5] = MidiSoundAssignment{"amp_one", "preset_one"};
    sender.store.reg().midiSoundMap[6] = MidiSoundAssignment{"factory:2", ""};
    sender.store.reg().midiSoundMap[8] = MidiSoundAssignment{"factory:4", "preset_factory"};
    sender.store.reg().midiSoundMap[9] = MidiSoundAssignment{"amp_one", "preset_one"};
    REQUIRE(sender.store.Save());

    const auto full = PackFrom(sender, EverythingPlan(sender.store.reg()), "{}");
    REQUIRE(full.ok);
    REQUIRE(full.includesMidiSoundMap);
    ImportTicks user;
    user.ampIds = {"amp_one"};
    user.presetIds = {"preset_one"};
    closed = ApplyCompanionLock(full.library, user);
    REQUIRE_FALSE(closed.AllSelected(full));
    pack = SubsetPack(full, closed);
  }
};

void SeedReceiverBoard(Library& receiver)
{
  receiver.store.reg().midiSoundMap[1] = MidiSoundAssignment{"factory:2", ""};
  receiver.store.reg().midiSoundMap[5] = MidiSoundAssignment{"factory:3", ""};
  receiver.store.reg().midiSoundMap[8] = MidiSoundAssignment{"factory:4", ""};
  REQUIRE(receiver.store.Save());
}
} // namespace

TEST_CASE("F-28 a partial Everything import takes only the PLAY switches of the ticked items")
{
  PartialPlaySetup setup;
  REQUIRE(setup.pack.midiSlotsPartial);

  SUBCASE("Overwrite in a plugin: ticked Sound's switches win, every other switch stays")
  {
    Library receiver("partial-play-overwrite", "recv");
    SeedReceiverBoard(receiver);
    REQUIRE(ApplyPack(receiver.store, setup.pack, ImportVerb::Overwrite, false, /*standalone=*/false).ok);

    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    const auto& map = reloaded.reg().midiSoundMap;
    CHECK(map.at(1).ampId == "factory:2"); // not the Pack's to touch
    CHECK(map.at(8).ampId == "factory:4"); // the Pack's switch 8 is an unticked preset
    CHECK(map.count(6) == 0); // a factory-amp switch is not a ticked item
    REQUIRE(map.count(5) == 1);
    CHECK(map.at(5).ampId == "amp_one");
    CHECK(map.at(5).presetId == "preset_one");
    REQUIRE(map.count(9) == 1);
    CHECK(map.at(9).presetId == "preset_one");
  }

  SUBCASE("Add keeps mine: only free switches are filled")
  {
    Library receiver("partial-play-add", "recv");
    SeedReceiverBoard(receiver);
    REQUIRE(ApplyPack(receiver.store, setup.pack, ImportVerb::Add, false, /*standalone=*/false).ok);

    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    const auto& map = reloaded.reg().midiSoundMap;
    CHECK(map.at(1).ampId == "factory:2");
    CHECK(map.at(5).ampId == "factory:3"); // occupied here: mine stays
    CHECK(map.at(8).ampId == "factory:4");
    REQUIRE(map.count(9) == 1); // free here: filled
    CHECK(map.at(9).presetId == "preset_one");
  }

  SUBCASE("Ticking Also restore machine settings asks for the sender's whole board")
  {
    Library receiver("partial-play-whole", "recv");
    SeedReceiverBoard(receiver);
    REQUIRE(ApplyPack(receiver.store, setup.pack, ImportVerb::Overwrite, true, /*standalone=*/true).ok);

    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    CHECK(reloaded.reg().midiSoundMap.count(1) == 0);
    CHECK(reloaded.reg().midiSoundMap.count(6) == 1);
    CHECK(reloaded.reg().midiSoundMap.count(8) == 1);
  }

  SUBCASE("Ticking everything is not partial and replaces the board as before")
  {
    const auto full = PackFrom(setup.sender, EverythingPlan(setup.sender.store.reg()), "{}");
    const auto all = SubsetPack(full, AllTicks(full));
    CHECK_FALSE(all.midiSlotsPartial);
    Library receiver("partial-play-all", "recv");
    SeedReceiverBoard(receiver);
    REQUIRE(ApplyPack(receiver.store, all, ImportVerb::Overwrite, false, /*standalone=*/false).ok);
    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    CHECK(reloaded.reg().midiSoundMap.count(1) == 0);
    CHECK(reloaded.reg().midiSoundMap.count(6) == 1);
  }
}

TEST_CASE("F-52 a Pack import never mints a custom pedal slot past 127")
{
  auto maxIndex = [](const Registry& r) {
    int hi = 0;
    for (const auto& p : r.pedals)
      hi = std::max(hi, p.legacyIndex);
    return hi;
  };

  Library sender("pedal-cap-sender", "sender");
  sender.store.reg().pedals[0].id = "pedal_new"; // new here; its index 64 is taken here
  sender.store.reg().pedals[0].name = "New Klon";
  sender.store.reg().presetBanks["amp_one"][0].settings.preNam1Capture = kCustomPedalIndexBase;
  REQUIRE(sender.store.Save());
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()));
  REQUIRE(pack.ok);

  SUBCASE("a spent pool refuses the whole import and changes nothing")
  {
    Library receiver("pedal-cap-full", "recv");
    receiver.store.reg().nextPedalIndex = volum::content::kCustomPedalIndexMax + 1;
    REQUIRE(receiver.store.Save());
    const std::string before = volum::content::RegistryToJson(receiver.store.reg()).dump();

    const auto result = ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true);
    CHECK_FALSE(result.ok);
    CHECK_FALSE(result.libraryCommitted);
    CHECK(Mentions({result.error}, "pedal"));
    CHECK(Mentions({result.error}, "Nothing was imported"));
    CHECK(volum::content::RegistryToJson(receiver.store.reg()).dump() == before);
    CHECK(maxIndex(receiver.store.reg()) <= volum::content::kCustomPedalIndexMax);
    CHECK_FALSE(std::filesystem::exists(receiver.base / ".volumpack-stage"));
  }

  SUBCASE("one slot left takes one pedal; a second one is refused, not minted at 128")
  {
    Library receiver("pedal-cap-last", "recv");
    receiver.store.reg().nextPedalIndex = volum::content::kCustomPedalIndexMax; // 127 is the last free index
    REQUIRE(receiver.store.Save());
    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true).ok);
    CHECK(maxIndex(receiver.store.reg()) == volum::content::kCustomPedalIndexMax);

    // A second new pedal now has no slot left.
    Library second("pedal-cap-second", "sender2");
    second.store.reg().pedals[0].id = "pedal_newer";
    second.store.reg().pedals[0].name = "Newer Klon";
    REQUIRE(second.store.Save());
    const auto pack2 = PackFrom(second, EverythingPlan(second.store.reg()));
    REQUIRE(pack2.ok);
    const auto refused = ApplyPack(receiver.store, pack2, ImportVerb::Overwrite, false, true);
    CHECK_FALSE(refused.ok);
    CHECK(maxIndex(receiver.store.reg()) == volum::content::kCustomPedalIndexMax);
  }

  SUBCASE("a pedal already here is replaced in place even when the pool is spent")
  {
    Library same("pedal-cap-same-sender", "sender");
    const auto samePack = PackFrom(same, EverythingPlan(same.store.reg()));
    REQUIRE(samePack.ok);
    Library receiver("pedal-cap-same", "recv");
    receiver.store.reg().nextPedalIndex = volum::content::kCustomPedalIndexMax + 1;
    REQUIRE(receiver.store.Save());
    CHECK(ApplyPack(receiver.store, samePack, ImportVerb::Overwrite, false, true).ok);
  }

  SUBCASE("an index outside the pool in a hand-built Pack is re-minted inside it")
  {
    auto handBuilt = pack;
    handBuilt.library.pedals[0].legacyIndex = 500;
    handBuilt.library.nextPedalIndex = 9000;
    handBuilt.library.presetBanks["amp_one"][0].settings.preNam1Capture = 500;
    Library receiver("pedal-cap-hand", "recv");
    REQUIRE(ApplyPack(receiver.store, handBuilt, ImportVerb::Overwrite, false, true).ok);
    CHECK(maxIndex(receiver.store.reg()) <= volum::content::kCustomPedalIndexMax);
    CHECK(receiver.store.reg().nextPedalIndex <= volum::content::kCustomPedalIndexMax + 1);
    const auto& reg = receiver.store.reg();
    const auto* added = volum::pack::detail::FindPedal(reg, "pedal_new");
    REQUIRE(added);
    CHECK(reg.presetBanks.at("amp_one")[0].settings.preNam1Capture == added->legacyIndex);
  }
}

TEST_CASE("F-53 a library entry whose capture file is not in the Pack is skipped and reported")
{
  Library lib("missing-capture", "a");
  // Things in the library that lean on the amp, the IR and the pedal: a factory
  // amp's preset that uses all three, and PLAY switches on the custom amp.
  {
    Preset leaner;
    leaner.id = "preset_leaner";
    leaner.name = "Leaner";
    leaner.settings.activeIrId = "ir_one";
    leaner.settings.supportActiveIrId = "ir_one";
    leaner.settings.preNam2Capture = kCustomPedalIndexBase;
    leaner.settings.dualAmpActive = true;
    leaner.settings.supportAmpIdx = -1;
    leaner.settings.supportCustomId = "amp_one";
    lib.store.reg().presetBanks["factory:4"] = {leaner};
    lib.store.reg().midiSoundMap[3] = MidiSoundAssignment{"amp_one", "preset_one"};
    lib.store.reg().midiSoundMap[4] = MidiSoundAssignment{"factory:4", "preset_leaner"};
    lib.store.reg().midiSoundMap[7] = MidiSoundAssignment{"amp_one", ""};
    REQUIRE(lib.store.Save());
  }
  std::string err;
  const auto good = BuildPackEntries(lib.store, EverythingPlan(lib.store.reg()), "", &err);
  REQUIRE_FALSE(good.empty());

  // Drop one payload from both the archive and the manifest's promise, so the
  // existing "incomplete Pack" check passes and only the library still names it.
  auto without = [&](const std::string& prefix) {
    auto entries = good;
    std::string dropped;
    for (const auto& e : entries)
      if (e.name.rfind(std::string(kPayloadPrefix) + prefix, 0) == 0)
        dropped = e.name.substr(std::strlen(kPayloadPrefix));
    REQUIRE_FALSE(dropped.empty());
    entries.erase(
      std::remove_if(entries.begin(), entries.end(),
                     [&](const ArchiveEntry& e) { return e.name == std::string(kPayloadPrefix) + dropped; }),
      entries.end());
    for (auto& e : entries)
      if (e.name == kManifestEntry)
      {
        auto j = nlohmann::json::parse(e.data);
        auto& files = j["files"];
        files.erase(std::remove(files.begin(), files.end(), dropped), files.end());
        e.data = j.dump();
      }
    return ReadPackFromArchive(ParseArchive(BuildArchive(entries)));
  };

  SUBCASE("an IR without its file")
  {
    const auto pack = without("ir/");
    REQUIRE(pack.ok);
    CHECK(pack.library.irs.empty());
    CHECK(pack.library.amps.size() == 1);
    REQUIRE(pack.skipped.size() == 1);
    CHECK(Mentions(pack.skipped, "IR \"Mesa OS\""));
    // Nothing in the Pack still names it: those presets are back on the baked cab.
    CHECK(Mentions(pack.skipped, "baked cab restored in 2 presets"));
    CHECK(pack.library.presetBanks.at("amp_one")[0].settings.activeIrId.empty());
    const auto& leaner = pack.library.presetBanks.at("factory:4")[0].settings;
    CHECK(leaner.activeIrId.empty());
    CHECK(leaner.supportActiveIrId.empty());
  }

  SUBCASE("a pedal without its file")
  {
    const auto pack = without("pedals/");
    REQUIRE(pack.ok);
    CHECK(pack.library.pedals.empty());
    CHECK(Mentions(pack.skipped, "Pedal \"Klon\""));
    CHECK(Mentions(pack.skipped, "PRE slot emptied in 2 presets"));
    CHECK(pack.library.presetBanks.at("amp_one")[0].settings.preNam1Capture == 0);
    CHECK(pack.library.presetBanks.at("factory:4")[0].settings.preNam2Capture == 0);

    // The skipped pedal's number must not land on a different local pedal.
    Library receiver("missing-pedal-recv", "recv");
    receiver.store.reg().presetBanks.clear();
    receiver.store.reg().pedals[0].id = "local_pedal";
    receiver.store.reg().pedals[0].legacyIndex = kCustomPedalIndexBase;
    REQUIRE(receiver.store.Save());
    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, false).ok);
    for (const auto& bank : receiver.store.reg().presetBanks)
      for (const auto& pr : bank.second)
        CHECK(pr.settings.preNam1Capture != kCustomPedalIndexBase);
  }

  SUBCASE("an amp without its file leaves with its preset bank")
  {
    const auto pack = without("amps/");
    REQUIRE(pack.ok);
    CHECK(pack.library.amps.empty());
    CHECK(pack.library.presetBanks.count("amp_one") == 0);
    CHECK(Mentions(pack.skipped, "Custom amp \"Plexi\""));
    CHECK(pack.library.irs.size() == 1);

    // The skipped amp is not a SUPPORT partner any more, and its PLAY switches are
    // not imported (the switch on another amp's preset stays).
    CHECK(Mentions(pack.skipped, "SUPPORT switched off in 1 preset"));
    CHECK(Mentions(pack.skipped, "PLAY switches 03, 07 not imported"));
    const auto& leaner = pack.library.presetBanks.at("factory:4")[0].settings;
    CHECK(leaner.supportCustomId.empty());
    CHECK_FALSE(leaner.dualAmpActive);
    CHECK(pack.library.midiSoundMap.count(3) == 0);
    CHECK(pack.library.midiSoundMap.count(7) == 0);
    CHECK(pack.library.midiSoundMap.count(4) == 1);

    Library receiver("missing-capture-recv", "recv");
    receiver.store.reg().amps.clear();
    receiver.store.reg().presetBanks.clear();
    REQUIRE(receiver.store.Save());
    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true).ok);
    CHECK(receiver.store.reg().amps.empty()); // nothing half-imported
  }

  SUBCASE("a Pack that carries everything it names skips nothing")
  {
    const auto pack = ReadPackFromArchive(ParseArchive(BuildArchive(good)));
    REQUIRE(pack.ok);
    CHECK(pack.skipped.empty());
    CHECK(pack.library.amps.size() == 1);
  }
}

TEST_CASE("F-102 the Dual Amp sidecar is staged before the library commit")
{
  Library sender("sidecar-sender", "sender");
  const auto pack = PackFrom(sender, EverythingPlan(sender.store.reg()), "{\"midiCh\":9}");
  REQUIRE(pack.ok);
  const nlohmann::json doc = {{"amps", {{"1", {{"dualAmpActive", true}}}}}};

  auto strayTemps = [](const std::filesystem::path& dir) {
    size_t n = 0;
    for (const auto& e : std::filesystem::directory_iterator(dir))
      if (e.path().filename().string().find(".tmp.") != std::string::npos)
        ++n;
    return n;
  };

  SUBCASE("both machine files land with the library")
  {
    Library receiver("sidecar-ok", "recv");
    const auto settingsPath = receiver.base / "volum-settings.json";
    MachineSidecar sidecar{receiver.base / "volum-dual-amp-settings.json", doc};
    const auto result =
      ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true, settingsPath, 4000, nullptr, &sidecar);
    REQUIRE(result.ok);
    std::string text;
    REQUIRE(ReadWholeFile(sidecar.path, text));
    CHECK(nlohmann::json::parse(text) == doc);
    CHECK(std::filesystem::exists(settingsPath));
    CHECK(strayTemps(receiver.base) == 0);
  }

  SUBCASE("a sidecar that cannot be written refuses the import before anything changes")
  {
    Library receiver("sidecar-blocked", "recv");
    const auto settingsPath = receiver.base / "volum-settings.json";
    REQUIRE(WriteWholeFile(receiver.base / "blocker", "a file where a folder should be"));
    MachineSidecar sidecar{receiver.base / "blocker" / "volum-dual-amp-settings.json", doc};
    const std::string before = volum::content::RegistryToJson(receiver.store.reg()).dump();

    const auto result =
      ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true, settingsPath, 4000, nullptr, &sidecar);
    CHECK_FALSE(result.ok);
    CHECK_FALSE(result.libraryCommitted);
    CHECK(volum::content::RegistryToJson(receiver.store.reg()).dump() == before);
    ContentStore reloaded(receiver.base);
    REQUIRE(reloaded.Load());
    CHECK(volum::content::RegistryToJson(reloaded.reg()).dump() == before);
    CHECK_FALSE(std::filesystem::exists(settingsPath));
    CHECK(strayTemps(receiver.base) == 0);
  }

  SUBCASE("a library write that fails leaves the old sidecar and no temp behind")
  {
    Library receiver("sidecar-lib-fail", "recv");
    const auto settingsPath = receiver.base / "volum-settings.json";
    MachineSidecar sidecar{receiver.base / "volum-dual-amp-settings.json", doc};
    REQUIRE(WriteWholeFile(sidecar.path, "{\"amps\":{}}"));
    ImportTestHooks fail;
    fail.failBeforePayloadWrite = 1;
    CHECK_FALSE(
      ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true, settingsPath, 4000, &fail, &sidecar).ok);
    std::string text;
    REQUIRE(ReadWholeFile(sidecar.path, text));
    CHECK(nlohmann::json::parse(text) == nlohmann::json::parse("{\"amps\":{}}"));
    CHECK(strayTemps(receiver.base) == 0);
  }

  SUBCASE("a sidecar rename that fails puts the previous settings file back")
  {
    Library receiver("sidecar-rename-fail", "recv");
    const auto settingsPath = receiver.base / "volum-settings.json";
    REQUIRE(WriteWholeFile(settingsPath, "{\"midiCh\":3}"));
    // A folder where the sidecar file belongs: staging beside it works, the final
    // rename onto it cannot.
    MachineSidecar sidecar{receiver.base / "volum-dual-amp-settings.json", doc};
    std::filesystem::create_directories(sidecar.path);
    const auto result =
      ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true, settingsPath, 4000, nullptr, &sidecar);
    CHECK_FALSE(result.ok);
    CHECK(result.libraryCommitted); // the library is in; only the machine pair failed
    CHECK(Mentions({result.error}, "machine settings"));
    std::string text;
    REQUIRE(ReadWholeFile(settingsPath, text));
    CHECK(nlohmann::json::parse(text) == nlohmann::json::parse("{\"midiCh\":3}")); // not the Pack's
    CHECK(strayTemps(receiver.base) == 0);
    CHECK_FALSE(std::filesystem::exists(settingsPath.string() + ".pre-import"));
  }

  SUBCASE("a sidecar rename that fails leaves no settings file where there was none")
  {
    Library receiver("sidecar-rename-fail-new", "recv");
    const auto settingsPath = receiver.base / "volum-settings.json";
    MachineSidecar sidecar{receiver.base / "volum-dual-amp-settings.json", doc};
    std::filesystem::create_directories(sidecar.path);
    CHECK_FALSE(
      ApplyPack(receiver.store, pack, ImportVerb::Overwrite, true, true, settingsPath, 4000, nullptr, &sidecar).ok);
    CHECK_FALSE(std::filesystem::exists(settingsPath));
  }

  SUBCASE("unticked machine settings leave the sidecar alone")
  {
    Library receiver("sidecar-unticked", "recv");
    MachineSidecar sidecar{receiver.base / "volum-dual-amp-settings.json", doc};
    REQUIRE(ApplyPack(receiver.store, pack, ImportVerb::Overwrite, false, true, receiver.base / "s.json", 4000, nullptr,
                      &sidecar)
              .ok);
    CHECK_FALSE(std::filesystem::exists(sidecar.path));
  }
}

// ---------------------------------------------------------------------------
// Indexed Pack closure equivalence, slicing-by-8 CRC32, bulk ReadWholeFile
// ---------------------------------------------------------------------------

namespace
{
uint32_t ReferenceBytewiseCrc32(const void* data, size_t size, uint32_t seed = 0)
{
  uint32_t table[256];
  for (uint32_t i = 0; i < 256; ++i)
  {
    uint32_t c = i;
    for (int k = 0; k < 8; ++k)
      c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
    table[i] = c;
  }
  uint32_t crc = seed ^ 0xFFFFFFFFu;
  const auto* p = static_cast<const unsigned char*>(data);
  for (size_t i = 0; i < size; ++i)
    crc = table[(crc ^ p[i]) & 0xFFu] ^ (crc >> 8);
  return crc ^ 0xFFFFFFFFu;
}

ExportPlan BruteForceBuildExportPlan(const Registry& r, const ExportSelection& sel)
{
  auto findAmp = [&](const std::string& id) -> const CustomAmp* {
    for (const auto& a : r.amps)
      if (a.id == id)
        return &a;
    return nullptr;
  };
  auto findIr = [&](const std::string& id) -> const IRItem* {
    for (const auto& ir : r.irs)
      if (ir.id == id)
        return &ir;
    return nullptr;
  };
  auto findPedalByCap = [&](int cap) -> const PedalItem* {
    if (cap < kCustomPedalIndexBase)
      return nullptr;
    for (const auto& p : r.pedals)
      if (p.legacyIndex == cap)
        return &p;
    return nullptr;
  };
  auto findPreset = [&](const std::string& id, std::string& owner, size_t& at) -> bool {
    for (const auto& bank : r.presetBanks)
      for (size_t i = 0; i < bank.second.size(); ++i)
        if (bank.second[i].id == id)
        {
          owner = bank.first;
          at = i;
          return true;
        }
    return false;
  };
  auto addUnique = [](std::vector<std::string>& v, const std::string& s) {
    if (!s.empty() && std::find(v.begin(), v.end(), s) == v.end())
      v.push_back(s);
  };

  ExportPlan plan;
  plan.job = sel.everything ? Job::Everything : Job::Share;
  plan.includeSettings = sel.everything;
  plan.includeMidiSoundMap = sel.everything;
  if (sel.everything)
  {
    for (const auto& a : r.amps)
      plan.ampIds.push_back(a.id);
    for (const auto& ir : r.irs)
      plan.irIds.push_back(ir.id);
    for (const auto& p : r.pedals)
      plan.pedalIds.push_back(p.id);
    for (const auto& bank : r.presetBanks)
      for (const auto& pr : bank.second)
        plan.presetIds.push_back(pr.id);
    return plan;
  }

  for (const auto& id : sel.ampIds)
    if (findAmp(id))
      addUnique(plan.ampIds, id);
  for (const auto& id : sel.presetIds)
  {
    std::string owner;
    size_t at = 0;
    if (!findPreset(id, owner, at))
      continue;
    addUnique(plan.presetIds, id);
    if (const auto* amp = findAmp(owner))
      if (std::find(plan.ampIds.begin(), plan.ampIds.end(), amp->id) == plan.ampIds.end())
      {
        plan.ampIds.push_back(amp->id);
        plan.alsoIncluding.push_back("Custom amp \"" + amp->name + "\"");
      }
  }
  for (const auto& ampId : plan.ampIds)
  {
    const auto bank = r.presetBanks.find(ampId);
    if (bank == r.presetBanks.end())
      continue;
    for (const auto& pr : bank->second)
      if (std::find(plan.presetIds.begin(), plan.presetIds.end(), pr.id) == plan.presetIds.end())
      {
        plan.presetIds.push_back(pr.id);
        plan.alsoIncluding.push_back(PresetWithAmpLabel(r, pr.name, ampId));
      }
  }
  auto pullSettings = [&](const volum::VoLumAmpSettings& s) {
    for (const std::string* irId : {&s.activeIrId, &s.supportActiveIrId})
      if (const auto* ir = findIr(*irId))
        if (std::find(plan.irIds.begin(), plan.irIds.end(), ir->id) == plan.irIds.end())
        {
          plan.irIds.push_back(ir->id);
          plan.alsoIncluding.push_back("IR \"" + ir->name + "\"");
        }
    for (int cap : {s.preNam1Capture, s.preNam2Capture})
      if (const auto* p = findPedalByCap(cap))
        if (std::find(plan.pedalIds.begin(), plan.pedalIds.end(), p->id) == plan.pedalIds.end())
        {
          plan.pedalIds.push_back(p->id);
          plan.alsoIncluding.push_back("Pedal \"" + p->name + "\"");
        }
    if (const auto* amp = findAmp(s.supportCustomId))
      if (std::find(plan.ampIds.begin(), plan.ampIds.end(), amp->id) == plan.ampIds.end())
      {
        plan.ampIds.push_back(amp->id);
        plan.alsoIncluding.push_back("Custom amp \"" + amp->name + "\"");
      }
  };
  for (size_t i = 0; i < plan.presetIds.size(); ++i)
  {
    std::string owner;
    size_t at = 0;
    if (findPreset(plan.presetIds[i], owner, at))
      pullSettings(r.presetBanks.at(owner)[at].settings);
  }
  for (size_t i = 0; i < plan.ampIds.size(); ++i)
  {
    const auto bank = r.presetBanks.find(plan.ampIds[i]);
    if (bank == r.presetBanks.end())
      continue;
    for (const auto& pr : bank->second)
      if (std::find(plan.presetIds.begin(), plan.presetIds.end(), pr.id) == plan.presetIds.end())
      {
        plan.presetIds.push_back(pr.id);
        plan.alsoIncluding.push_back(PresetWithAmpLabel(r, pr.name, plan.ampIds[i]));
        pullSettings(pr.settings);
      }
  }
  return plan;
}

ImportTicks BruteForceApplyCompanionLock(const Registry& incoming, ImportTicks ticks)
{
  auto addUnique = [](std::vector<std::string>& v, const std::string& s) {
    if (!s.empty() && std::find(v.begin(), v.end(), s) == v.end())
      v.push_back(s);
  };
  auto has = [](const std::vector<std::string>& v, const std::string& s) {
    return std::find(v.begin(), v.end(), s) != v.end();
  };
  auto keepKnown = [&](std::vector<std::string>& ids, auto exists) {
    std::vector<std::string> kept;
    for (const auto& id : ids)
      if (exists(id) && !has(kept, id))
        kept.push_back(id);
    ids = std::move(kept);
  };
  keepKnown(ticks.ampIds, [&](const std::string& id) {
    return std::any_of(incoming.amps.begin(), incoming.amps.end(), [&](const auto& a) { return a.id == id; });
  });
  keepKnown(ticks.irIds, [&](const std::string& id) {
    return std::any_of(incoming.irs.begin(), incoming.irs.end(), [&](const auto& i) { return i.id == id; });
  });
  keepKnown(ticks.pedalIds, [&](const std::string& id) {
    return std::any_of(incoming.pedals.begin(), incoming.pedals.end(), [&](const auto& p) { return p.id == id; });
  });
  std::vector<std::string> presets;
  for (const auto& id : ticks.presetIds)
  {
    std::string owner;
    bool found = false;
    for (const auto& bank : incoming.presetBanks)
      for (const auto& pr : bank.second)
        if (!found && pr.id == id)
        {
          owner = bank.first;
          found = true;
        }
    if (!found || has(presets, id))
      continue;
    const bool ownerIsCustom =
      std::any_of(incoming.amps.begin(), incoming.amps.end(), [&](const auto& a) { return a.id == owner; });
    if (ownerIsCustom && !ticks.HasAmp(owner))
      continue;
    presets.push_back(id);
  }
  ticks.presetIds = std::move(presets);
  for (size_t i = 0; i < ticks.presetIds.size(); ++i)
  {
    ExportSelection one;
    one.everything = false;
    one.presetIds = {ticks.presetIds[i]};
    const auto plan = BruteForceBuildExportPlan(incoming, one);
    for (const auto& id : plan.ampIds)
      addUnique(ticks.ampIds, id);
    for (const auto& id : plan.irIds)
      addUnique(ticks.irIds, id);
    for (const auto& id : plan.pedalIds)
      addUnique(ticks.pedalIds, id);
    for (const auto& id : plan.presetIds)
      addUnique(ticks.presetIds, id);
  }
  return ticks;
}

ImportTicks BruteForceCompanionLocks(const Registry& incoming, const ImportTicks& ticks)
{
  auto addUnique = [](std::vector<std::string>& v, const std::string& s) {
    if (!s.empty() && std::find(v.begin(), v.end(), s) == v.end())
      v.push_back(s);
  };
  ImportTicks locked;
  for (const auto& presetId : ticks.presetIds)
  {
    ExportSelection one;
    one.everything = false;
    one.presetIds = {presetId};
    const auto plan = BruteForceBuildExportPlan(incoming, one);
    for (const auto& id : plan.ampIds)
      addUnique(locked.ampIds, id);
    for (const auto& id : plan.irIds)
      addUnique(locked.irIds, id);
    for (const auto& id : plan.pedalIds)
      addUnique(locked.pedalIds, id);
    for (const auto& id : plan.presetIds)
      if (id != presetId)
        addUnique(locked.presetIds, id);
  }
  return locked;
}

std::set<std::string> ToSet(const std::vector<std::string>& v)
{
  return std::set<std::string>(v.begin(), v.end());
}
} // namespace

TEST_CASE("Indexed Pack closure, locks and export plans match brute-force oracle on randomized graphs")
{
  std::mt19937 rng(0x50A3C10Du);
  auto pick = [&](size_t n) -> size_t { return n ? (rng() % n) : 0; };

  for (int trial = 0; trial < 40; ++trial)
  {
    Registry reg;
    const size_t numAmps = 4 + pick(8);
    const size_t numIrs = 3 + pick(8);
    const size_t numPedals = 2 + pick(6);
    const size_t numPresets = 6 + pick(25);

    for (size_t i = 0; i < numAmps; ++i)
    {
      CustomAmp a;
      a.id = "amp_" + std::to_string(i);
      a.name = "Amp " + std::to_string(i);
      CustomNamFile f;
      f.file = a.id + ".nam";
      f.storedPath = "amps/" + a.id + ".nam";
      f.slot = kDirectSlot;
      f.channel = 1;
      a.files = {f};
      reg.amps.push_back(std::move(a));
    }
    for (size_t i = 0; i < numIrs; ++i)
    {
      IRItem ir;
      ir.id = "ir_" + std::to_string(i);
      ir.name = "IR " + std::to_string(i);
      ir.file = "ir/" + ir.id + ".wav";
      reg.irs.push_back(std::move(ir));
    }
    for (size_t i = 0; i < numPedals; ++i)
    {
      PedalItem p;
      p.id = "pedal_" + std::to_string(i);
      p.name = "Pedal " + std::to_string(i);
      p.file = "pedals/" + p.id + ".nam";
      p.legacyIndex = kCustomPedalIndexBase + static_cast<int>(i);
      reg.pedals.push_back(std::move(p));
    }
    reg.nextPedalIndex = kCustomPedalIndexBase + static_cast<int>(numPedals);

    std::vector<std::string> allPresetIds;
    for (size_t i = 0; i < numPresets; ++i)
    {
      Preset pr;
      pr.id = "pr_" + std::to_string(i);
      pr.name = "Sound " + std::to_string(i);
      if (pick(2) == 0)
        pr.settings.activeIrId = reg.irs[pick(numIrs)].id;
      if (pick(4) == 0)
        pr.settings.supportActiveIrId = reg.irs[pick(numIrs)].id;
      if (pick(3) == 0)
        pr.settings.preNam1Capture = reg.pedals[pick(numPedals)].legacyIndex;
      if (pick(4) == 0)
        pr.settings.preNam2Capture = reg.pedals[pick(numPedals)].legacyIndex;
      // Include support chains and cycles across custom amps.
      if (pick(3) == 0)
        pr.settings.supportCustomId = reg.amps[pick(numAmps)].id;
      const std::string owner =
        (pick(3) != 0) ? reg.amps[pick(numAmps)].id : volum::content::FactoryOwnerKey(static_cast<int>(pick(8)));
      reg.presetBanks[owner].push_back(std::move(pr));
      allPresetIds.push_back("pr_" + std::to_string(i));
    }

    // Export plan equivalence (exact vectors including order and alsoIncluding).
    ExportSelection sel;
    sel.everything = false;
    for (const auto& a : reg.amps)
      if (pick(4) == 0)
        sel.ampIds.push_back(a.id);
    for (const auto& id : allPresetIds)
      if (pick(3) == 0)
        sel.presetIds.push_back(id);
    if (pick(2) == 0)
      sel.presetIds.push_back("nonexistent_preset");
    const auto gotPlan = BuildExportPlan(reg, sel);
    const auto refPlan = BruteForceBuildExportPlan(reg, sel);
    REQUIRE(gotPlan.ampIds == refPlan.ampIds);
    REQUIRE(gotPlan.irIds == refPlan.irIds);
    REQUIRE(gotPlan.pedalIds == refPlan.pedalIds);
    REQUIRE(gotPlan.presetIds == refPlan.presetIds);
    REQUIRE(gotPlan.alsoIncluding == refPlan.alsoIncluding);

    // Import companion closure + locks equivalence (including unclosed + duplicate ticks).
    ImportTicks user;
    for (const auto& a : reg.amps)
      if (pick(2) == 0)
        user.ampIds.push_back(a.id);
    for (const auto& ir : reg.irs)
      if (pick(2) == 0)
        user.irIds.push_back(ir.id);
    for (const auto& p : reg.pedals)
      if (pick(2) == 0)
        user.pedalIds.push_back(p.id);
    for (const auto& id : allPresetIds)
      if (pick(2) == 0)
        user.presetIds.push_back(id);
    if (!user.presetIds.empty() && pick(2) == 0)
      user.presetIds.push_back(user.presetIds.front()); // duplicate tick
    user.ampIds.push_back("ghost_amp");
    user.presetIds.push_back("ghost_preset");

    const auto gotClosed = ApplyCompanionLock(reg, user);
    const auto refClosed = BruteForceApplyCompanionLock(reg, user);
    REQUIRE(ToSet(gotClosed.ampIds) == ToSet(refClosed.ampIds));
    REQUIRE(ToSet(gotClosed.irIds) == ToSet(refClosed.irIds));
    REQUIRE(ToSet(gotClosed.pedalIds) == ToSet(refClosed.pedalIds));
    REQUIRE(ToSet(gotClosed.presetIds) == ToSet(refClosed.presetIds));
    REQUIRE(gotClosed.ampIds.size() == refClosed.ampIds.size());
    REQUIRE(gotClosed.irIds.size() == refClosed.irIds.size());
    REQUIRE(gotClosed.pedalIds.size() == refClosed.pedalIds.size());
    REQUIRE(gotClosed.presetIds.size() == refClosed.presetIds.size());

    // Compare CompanionLocks on BOTH closed ticks AND raw unclosed ticks (with duplicates).
    const ImportTicks* samples[2] = {&gotClosed, &user};
    for (const ImportTicks* sample : samples)
    {
      const auto gotLocks = CompanionLocks(reg, *sample);
      const auto refLocks = BruteForceCompanionLocks(reg, *sample);
      REQUIRE(ToSet(gotLocks.ampIds) == ToSet(refLocks.ampIds));
      REQUIRE(ToSet(gotLocks.irIds) == ToSet(refLocks.irIds));
      REQUIRE(ToSet(gotLocks.pedalIds) == ToSet(refLocks.pedalIds));
      REQUIRE(ToSet(gotLocks.presetIds) == ToSet(refLocks.presetIds));
      REQUIRE(gotLocks.ampIds.size() == refLocks.ampIds.size());
      REQUIRE(gotLocks.irIds.size() == refLocks.irIds.size());
      REQUIRE(gotLocks.pedalIds.size() == refLocks.pedalIds.size());
      REQUIRE(gotLocks.presetIds.size() == refLocks.presetIds.size());
    }
  }
}

TEST_CASE("Duplicate preset ids across banks preserve bank-specific dependencies in closure and locks")
{
  volum::content::Registry reg;

  volum::custom::CustomAmp ampA;
  ampA.id = "amp-a";
  ampA.name = "Amp A";
  reg.amps.push_back(ampA);

  volum::custom::CustomAmp ampB;
  ampB.id = "amp-b";
  ampB.name = "Amp B";
  reg.amps.push_back(ampB);

  volum::content::IRItem irX;
  irX.id = "ir-x";
  irX.name = "IR X";
  reg.irs.push_back(irX);

  // Banks A and B share preset id "p", but only B's copy references IR X.
  volum::content::Preset pInA;
  pInA.id = "p";
  pInA.name = "Shared A";
  reg.presetBanks["amp-a"].push_back(pInA);

  volum::content::Preset pInB;
  pInB.id = "p";
  pInB.name = "Shared B";
  pInB.settings.activeIrId = "ir-x";
  reg.presetBanks["amp-b"].push_back(pInB);

  // Factory preset F supports custom amp B.
  volum::content::Preset factoryF;
  factoryF.id = "factory-f";
  factoryF.name = "Factory F";
  factoryF.settings.supportCustomId = "amp-b";
  reg.presetBanks[volum::content::FactoryOwnerKey(0)].push_back(factoryF);

  ExportSelection sel;
  sel.everything = false;
  sel.presetIds = {"factory-f"};
  const auto gotPlan = BuildExportPlan(reg, sel);
  const auto refPlan = BruteForceBuildExportPlan(reg, sel);
  CHECK(gotPlan.ampIds == refPlan.ampIds);
  CHECK(gotPlan.irIds == refPlan.irIds);
  CHECK(gotPlan.presetIds == refPlan.presetIds);
  CHECK(ToSet(gotPlan.irIds).count("ir-x") == 1u);

  ImportTicks user;
  user.presetIds = {"factory-f"};
  const auto gotClosed = ApplyCompanionLock(reg, user);
  const auto refClosed = BruteForceApplyCompanionLock(reg, user);
  CHECK(ToSet(gotClosed.ampIds) == ToSet(refClosed.ampIds));
  CHECK(ToSet(gotClosed.irIds) == ToSet(refClosed.irIds));
  CHECK(ToSet(gotClosed.pedalIds) == ToSet(refClosed.pedalIds));
  CHECK(ToSet(gotClosed.presetIds) == ToSet(refClosed.presetIds));
  CHECK(ToSet(gotClosed.irIds).count("ir-x") == 1u);

  const auto gotLocks = CompanionLocks(reg, gotClosed);
  const auto refLocks = BruteForceCompanionLocks(reg, gotClosed);
  CHECK(ToSet(gotLocks.ampIds) == ToSet(refLocks.ampIds));
  CHECK(ToSet(gotLocks.irIds) == ToSet(refLocks.irIds));
  CHECK(ToSet(gotLocks.pedalIds) == ToSet(refLocks.pedalIds));
  CHECK(ToSet(gotLocks.presetIds) == ToSet(refLocks.presetIds));
  CHECK(ToSet(gotLocks.irIds).count("ir-x") == 1u);

  // Exporting bank B (either directly or via factory-f) must serialize B's copy
  // of preset "p" (with IR X) into bank "amp-b", never A's copy into "amp-a".
  const auto subsetViaFactory = PackRegistrySubset(reg, gotPlan);
  CHECK(subsetViaFactory.presetBanks.count("amp-a") == 0u);
  REQUIRE(subsetViaFactory.presetBanks.count("amp-b") == 1u);
  REQUIRE(subsetViaFactory.presetBanks.at("amp-b").size() == 1u);
  CHECK(subsetViaFactory.presetBanks.at("amp-b")[0].id == "p");
  CHECK(subsetViaFactory.presetBanks.at("amp-b")[0].name == "Shared B");
  CHECK(subsetViaFactory.presetBanks.at("amp-b")[0].settings.activeIrId == "ir-x");

  ExportSelection selB;
  selB.everything = false;
  selB.ampIds = {"amp-b"};
  const auto planB = BuildExportPlan(reg, selB);
  const auto subsetB = PackRegistrySubset(reg, planB);
  CHECK(subsetB.presetBanks.count("amp-a") == 0u);
  REQUIRE(subsetB.presetBanks.count("amp-b") == 1u);
  REQUIRE(subsetB.presetBanks.at("amp-b").size() == 1u);
  CHECK(subsetB.presetBanks.at("amp-b")[0].id == "p");
  CHECK(subsetB.presetBanks.at("amp-b")[0].name == "Shared B");
  CHECK(subsetB.presetBanks.at("amp-b")[0].settings.activeIrId == "ir-x");

  // Full WritePack -> OpenPack round-trip with real payloads on disk.
  const auto root = TestBase("dup_preset_id_roundtrip");
  ContentStore store(root / "lib");
  const auto ampASrc = WriteSrc(root / "src", "amp-a.nam", "{\"version\":\"0.5.4\",\"a\":1}");
  const auto ampBSrc = WriteSrc(root / "src", "amp-b.nam", "{\"version\":\"0.5.4\",\"b\":2}");
  const auto irXSrc = WriteSrc(root / "src", "ir-x.wav", "RIFF....WAVEfmt ");

  auto makeStoredAmp = [&](const std::string& id, const std::string& name, const std::filesystem::path& src) {
    CustomAmp amp;
    amp.id = id;
    amp.name = name;
    CustomNamFile f;
    f.file = src.filename().string();
    f.slot = kDirectSlot;
    f.channel = 1;
    f.storedPath = store.ImportFileCopy(src, "amps", id + "_0");
    amp.files = {f};
    return amp;
  };
  store.reg().amps.push_back(makeStoredAmp("amp-a", "Amp A", ampASrc));
  store.reg().amps.push_back(makeStoredAmp("amp-b", "Amp B", ampBSrc));

  IRItem storedIr;
  storedIr.id = "ir-x";
  storedIr.name = "IR X";
  storedIr.file = store.ImportFileCopy(irXSrc, "ir", "ir-x");
  store.reg().irs.push_back(storedIr);

  Preset dupA;
  dupA.id = "p";
  dupA.name = "Shared A";
  store.reg().presetBanks["amp-a"].push_back(dupA);

  Preset dupB;
  dupB.id = "p";
  dupB.name = "Shared B";
  dupB.settings.activeIrId = "ir-x";
  store.reg().presetBanks["amp-b"].push_back(dupB);
  REQUIRE(store.Save());

  ExportSelection exportB;
  exportB.everything = false;
  exportB.ampIds = {"amp-b"};
  const auto packPath = root / "bank-b.volumpack";
  std::string writeErr;
  REQUIRE_MESSAGE(WritePack(store, BuildExportPlan(store.reg(), exportB), "", packPath, &writeErr), writeErr);
  const auto opened = OpenPack(packPath);
  REQUIRE_MESSAGE(opened.ok, opened.error);
  REQUIRE(opened.library.amps.size() == 1u);
  CHECK(opened.library.amps[0].id == "amp-b");
  REQUIRE(opened.library.irs.size() == 1u);
  CHECK(opened.library.irs[0].id == "ir-x");
  CHECK(opened.library.presetBanks.count("amp-a") == 0u);
  REQUIRE(opened.library.presetBanks.count("amp-b") == 1u);
  REQUIRE(opened.library.presetBanks.at("amp-b").size() == 1u);
  CHECK(opened.library.presetBanks.at("amp-b")[0].id == "p");
  CHECK(opened.library.presetBanks.at("amp-b")[0].name == "Shared B");
  CHECK(opened.library.presetBanks.at("amp-b")[0].settings.activeIrId == "ir-x");
  std::error_code rmEc;
  std::filesystem::remove_all(root, rmEc);
}

TEST_CASE("Slicing-by-8 CRC32 matches IEEE 802.3 test vectors, unaligned inputs and multi-MB oracle")
{
  CHECK(Crc32(std::string()) == 0x00000000u);
  CHECK(Crc32(std::string("123456789")) == 0xCBF43926u);
  CHECK(Crc32(nullptr, 0) == 0x00000000u);

  // Every size 1..63 and unaligned start offsets 0..7.
  std::string sample(80, '\0');
  for (size_t i = 0; i < sample.size(); ++i)
    sample[i] = static_cast<char>((i * 73u + 19u) & 0xFFu);
  for (size_t offset = 0; offset < 8; ++offset)
    for (size_t len = 1; len <= 63; ++len)
      REQUIRE(Crc32(sample.data() + offset, len) == ReferenceBytewiseCrc32(sample.data() + offset, len));

  // Seed chaining matches full-buffer CRC across arbitrary split points.
  for (size_t split : {size_t{0}, size_t{1}, size_t{7}, size_t{8}, size_t{9}, size_t{31}, size_t{64}})
  {
    const uint32_t part1 = Crc32(sample.data(), split, 0);
    const uint32_t chained = Crc32(sample.data() + split, sample.size() - split, part1);
    REQUIRE(chained == ReferenceBytewiseCrc32(sample.data(), sample.size()));
  }

  // Multi-MB pseudo-random buffer matches bytewise reference oracle.
  std::string big(4u * 1024u * 1024u + 13u, '\0');
  std::mt19937 rng(0xC0FFEE42u);
  for (size_t i = 0; i + 4 <= big.size(); i += 4)
  {
    const uint32_t v = rng();
    std::memcpy(&big[i], &v, 4);
  }
  big[big.size() - 1] = '\xA5';
  CHECK(Crc32(big) == ReferenceBytewiseCrc32(big.data(), big.size()));
}

TEST_CASE("Streaming WriteArchiveToFile is byte-identical to BuildArchive")
{
  const auto dir = TestBase("zip-byte-identity");
  std::vector<ArchiveEntry> entries;
  entries.push_back({"manifest.json", "{\"contractVersion\":1,\"job\":\"share\"}"});
  entries.push_back({"payload/empty.bin", ""});
  entries.push_back({"payload/odd.nam", std::string("123456789\0\xff", 11)});
  std::string big(256u * 1024u + 17u, '\0');
  for (size_t i = 0; i < big.size(); ++i)
    big[i] = static_cast<char>((i * 131u) & 0xFFu);
  entries.push_back({"payload/big.wav", big});

  const std::string built = BuildArchive(entries);
  REQUIRE_FALSE(built.empty());

  const auto filePath = dir / "streamed.volumpack";
  std::string err;
  REQUIRE_MESSAGE(WriteArchiveToFile(filePath, entries, nullptr, &err), err);

  std::string onDisk;
  REQUIRE(ReadWholeFile(filePath, onDisk));
  CHECK(onDisk == built);

  const auto parsed = ReadArchiveFromFile(filePath);
  REQUIRE(parsed.ok);
  REQUIRE(parsed.entries.size() == entries.size());
  for (const auto& e : entries)
  {
    const std::string* got = parsed.Find(e.name);
    REQUIRE(got != nullptr);
    CHECK(*got == e.data);
  }
}

TEST_CASE("Bulk ReadWholeFile roundtrips multi-MB files and handles missing, empty and directory paths")
{
  const auto dir = TestBase("read-whole-file-edges");

  // Multi-MB roundtrip.
  std::string payload(8u * 1024u * 1024u + 37u, '\0');
  for (size_t i = 0; i < payload.size(); ++i)
    payload[i] = static_cast<char>((i * 29u + 7u) & 0xFFu);
  const auto bigPath = dir / "big.bin";
  REQUIRE(WriteWholeFile(bigPath, payload));
  std::string got = "stale";
  REQUIRE(ReadWholeFile(bigPath, got));
  CHECK(got.size() == payload.size());
  CHECK(got == payload);

  // Empty 0-byte file clears prior output and returns true.
  const auto emptyPath = dir / "empty.bin";
  REQUIRE(WriteWholeFile(emptyPath, ""));
  got = "stale";
  REQUIRE(ReadWholeFile(emptyPath, got));
  CHECK(got.empty());

  // Missing file clears output and returns false.
  got = "stale";
  CHECK_FALSE(ReadWholeFile(dir / "does-not-exist.bin", got));
  CHECK(got.empty());

  // Directory path returns false without hanging or throwing.
  got = "stale";
  CHECK_FALSE(ReadWholeFile(dir, got));
  CHECK(got.empty());
}
