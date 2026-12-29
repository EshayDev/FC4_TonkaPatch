#include <Windows.h>
#include "archive.hpp"
#include "fcb.hpp"
#include "fov.hpp"
#include "ndb.hpp"
#include "loader.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <algorithm>

namespace fs = std::filesystem;
using namespace tonka;

static void check(bool good, const char* label) {
    if (!good) throw std::runtime_error(label);
}
static void put(const fs::path& p, std::string_view value) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary);
    f.exceptions(std::ios::badbit | std::ios::failbit);
    f << value;
}
static std::string get(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static std::string asset(const fs::path& dir, uint64_t id) {
    auto entries = readArchive(dir / "patch_chn.fat");
    auto it = std::ranges::find(entries, id, &ArchiveEntry::hash);
    check(it != entries.end(), "missing asset");
    std::ifstream in(it->source, std::ios::binary);
    in.seekg(it->offset);
    std::string data(it->storedSize, '\0');
    check(bool(in.read(data.data(), it->storedSize)), "short read");
    return data;
}

static void checkMerge(const fs::path& game) {
    const std::vector<uint8_t> database{0,0,7,1,1,0,2,1,0,0,3,5,'R',0,0,'A',0,'1',0};
    auto node = ndb::decode(database);
    check(ndb::encode(node) == database, "NDB round trip");
    node.fields.at(0).data = {'2','5'};
    check(ndb::decode(ndb::encode(node)).fields.at(0).data == node.fields.at(0).data, "NDB string resize");

    std::vector<BYTE> image(0x27f5000);
    auto speed = reinterpret_cast<char*>(image.data() + 0x27f4088);
    auto scale = reinterpret_cast<char*>(image.data() + 0x26d1248);
    std::memcpy(speed,"FOVAngleAtMinSpeed",19);
    check(!enableFov(image) && !std::strcmp(speed,"FOVAngleAtMinSpeed"), "reject partial FOV match");
    std::memcpy(scale,"FOVScaleFactor",15);
    check(enableFov(image) && !std::strcmp(speed,"FOVAngleAtMaxSpeed") &&
          !std::strcmp(scale,"XOVScaleFactor"), "FOV property aliases");

    auto data = game / "data_win32";
    auto packs = data / "TonkaTools";
    auto ini = game / "bin/FC4_TonkaTools.ini";
    const auto id = pathHash("test.fcb");
    const auto bytes = fcb::encode({1, {}, {{2, {{3,{1}}}, {}}, {2, {{3,{2}}}, {}}}});
    put(packs / "base/test.fcb", {reinterpret_cast<const char*>(bytes.data()), bytes.size()});
    put(packs / "first/.tonka-fcb",
        "TTFCB1\ntest.fcb\t00000001/00000002:00000003=02\t00000004\tAA\n"
        "test.fcb\t00000001/00000002#0\t-\t\n"
        "test.fcb\t00000001/00000006@1\t+\t\n"
        "test.fcb\t00000001/00000006@1\t00000007\t77\n");
    put(packs / "second/.tonka-fcb",
        "TTFCB1\ntest.fcb\t00000001/00000002#1\t00000004\tBB\n"
        "test.fcb\t00000001/00000002#1\t00000005\tCC\n");
    put(packs / "broken/.tonka-fcb",
        "TTFCB1\ntest.fcb\t00000001\t00000009\tDD\ntest.fcb\tFFFFFFFF\t00000003\t00\n");
    auto run = [&](std::string order) {
        put(ini, "[Logging]\nEnabled=true\n[Loader]\nAutoLoad=false\n[Broken]\nEnabled=true\n" + order);
        auto result = asset(prepare(game,ini),id);
        return fcb::decode({reinterpret_cast<const uint8_t*>(result.data()),result.size()});
    };
    std::string first = "[First]\nEnabled=true\n", second = "[Second]\nEnabled=true\n", base = "[Base]\nEnabled=true\n";
    auto merged = run(first + second + base);
    check(merged.fields.empty(), "no partial edits from broken selector");
    const auto& a = merged.children.at(0).fields;
    check(a.size() == 3 && a.at(0).data.at(0) == 2 && a.at(1).data.at(0) == 0xaa &&
          a.at(2).data.at(0) == 0xcc, "field priority, stable sibling indices and independent edits");
    check(merged.children.size() == 2 && merged.children.at(1).hash == 6 &&
          merged.children.at(1).fields.at(0).data.at(0) == 0x77, "template insertion");
    check(run(second + first + base).children.at(0).fields.at(1).data.at(0) == 0xbb, "reordered fields");
    check(run(base + first + second).children.at(1).fields.size() == 1, "whole file wins");
    check(run("[First]\nEnabled=false\n" + second + base).children.at(1).fields.size() == 3, "disabled recipe");
}

int main(int argc, char** argv) try {
    if (argc != 3) return 2;
    auto source = fs::absolute(argv[1]);
    auto fixture = fs::absolute(argv[2]);
    const auto game = fixture.parent_path().parent_path() / std::to_string(GetCurrentProcessId());
    check(fs::create_directory(game), "isolated fixture");
    auto bin = game / "bin";
    auto data = game / "data_win32";
    auto root = data / "TonkaTools";
    auto ini = bin / "FC4_TonkaTools.ini";
    auto plugin = bin / source.filename();
    fs::create_directories(bin);
    fs::create_directories(root);
    fs::copy_file(source, plugin);
    fs::copy_file(source.parent_path() / ini.filename(), ini);
    auto id = pathHash("soundbinary/0019b827.spk");
    auto base = pathHash("ui/base");
    check(id == 0x6e72969ccb50a710 && id == pathHash("SOUNDBINARY\\0019B827.SPK"), "FC4 path hash");
    put(game / "source", "preserved");
    writeArchive(data / "patch_chn.fat", std::vector{looseEntry(base, game / "source")});
    check(prepare(game, ini).empty(), "empty catalog");
    put(root / "music/pack.ini", "[Pack]\nName=Loading Music\nBefore=archive\n");
    put(root / "music/soundbinary/0019b827.spk", "loose");
    put(game / "source", "archived");
    writeArchive(root / "archive.fat", std::vector{looseEntry(id, game / "source")});
    auto building = bin / "FC4_TonkaTools.cache.d/building";
    fs::create_directories(building);
    auto held = CreateFileW(building.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    check(held != INVALID_HANDLE_VALUE, "hold directory without delete sharing");
    auto cache = prepare(game, ini);
    CloseHandle(held);
    check(cache.parent_path() == bin / "FC4_TonkaTools.cache.d" &&
          !fs::exists(root / ".fc4-tonkatools"), "cache beside the INI, not among packs");
    check(asset(cache, id) == "loose" && asset(cache, base) == "preserved", "hint and preservation");
    check(get(ini).find("[Loading Music]") < get(ini).find("[Archive]"), "discovery order");
    check(get(bin / "FC4_TonkaTools.log").contains("Conflict: music wins over archive"), "conflict log");
    auto stamp = fs::last_write_time(cache / "patch_chn.dat");
    check(prepare(game, ini) == cache && fs::last_write_time(cache / "patch_chn.dat") == stamp, "cache hit");
    HANDLE reader = CreateFileW((cache / "inputs.txt").c_str(), GENERIC_READ, FILE_SHARE_READ,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    check(reader != INVALID_HANDLE_VALUE, "pin original cache");
    put(root / "music/soundbinary/0019b827.spk", "updated");
    check(asset(prepare(game, ini), id) == "updated", "loose change");
    check(asset(cache, id) == "loose", "concurrent reader retains old pair");
    CloseHandle(reader);
    std::string config = "[Logging]\nEnabled=true\n[Loader]\nAutoLoad=false\n";
    put(ini, config + "[Archive]\nEnabled=true\n[Loading Music]\nEnabled=true\n");
    check(asset(prepare(game, ini), id) == "archived", "manual order");
    put(ini, config + "[Archive]\nEnabled=false\n[Loading Music]\nEnabled=true\n");
    cache = prepare(game, ini);
    check(asset(cache, id) == "updated", "disable");
    fs::resize_file(cache / "patch_chn.dat", 0);
    cache = prepare(game, ini);
    check(asset(cache, id) == "updated", "truncated cache");
    put(cache / "patch_chn.fat", std::string(72, '\0'));
    check(asset(prepare(game, ini), id) == "updated", "damaged cache index");
    fs::rename(data / "patch_chn.fat", game / "base.fat");
    fs::rename(data / "patch_chn.dat", game / "base.dat");
    check(readArchive(prepare(game, ini) / "patch_chn.fat").size() == 1, "no installed pair");
    fs::rename(game / "base.fat", data / "patch_chn.fat");
    fs::rename(game / "base.dat", data / "patch_chn.dat");
    put(ini, config + "[Archive]\nEnabled=false\n[Loading Music]\nEnabled=false\n");
    check(prepare(game, ini).empty(), "disabled all");
    put(root / "coop/pack.ini", "[Pack]\nName=Campaign\nCampaignCoop=scubrah\nEnabled=false\n");
    put(root / "coop/test.fcb", "incomplete");
    put(ini, config + "[Campaign]\nEnabled=true\n");
    CampaignSupport campaign{false,true};
    check(prepare(game,ini,false,&campaign).empty() && !campaign.requested, "unsupported campaign build");
    campaign.supported = true;
    check(prepare(game,ini,false,&campaign).empty() && !campaign.requested, "incomplete campaign pack");
    put(ini, config + "[Loading Music]\nEnabled=true\n");
    fs::current_path(bin);
    auto engine = LoadLibraryW(fixture.c_str());
    auto asi = LoadLibraryW(plugin.c_str());
    check(engine && asi, "load test modules");
    auto initialize = reinterpret_cast<void(*)()>(GetProcAddress(asi,"InitializeASI"));
    auto probe = reinterpret_cast<bool(*)(const wchar_t*, const char*, DWORD, DWORD)>(GetProcAddress(engine,"probe"));
    check(initialize && probe, "exports");
    initialize();
    initialize();
    check(probe(L"..\\data_win32\\PATCH_CHN.FAT", "../data_win32/patch_chn.dat", 72, 16), "virtual pair");
    check(get(data / "patch_chn.dat") == "preserved", "other modules see stock");
    put(bin / "patch_chn.fat", "x");
    put(bin / "patch_chn.dat", "y");
    check(probe(L"patch_chn.fat","patch_chn.dat",1,1), "unrelated basename");
    checkMerge(game / "merge");
    std::cout << "Discovery, FCB merges, conflicts, cache and FC64 routing passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
