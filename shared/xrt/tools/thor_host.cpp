#include "xrt/runtime.h"
#include "aod_model.h"
#include "classic_model.h"
#include "game_state.h"
#include "xrt/win32.h"
#include "xrt/steam.h"
#include "platform_sdl.h"

#include <climits>
#include <cstring>
#include <vector>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <cstdio>
#include <filesystem>
#include <chrono>
#include <string>
#include <set>
#include <thread>

using namespace xrt;
namespace fs = std::filesystem;

static xrt::SdlPlatform& sdlShot() {
    static xrt::SdlPlatform p;
    return p;
}

int main(int argc, char** argv) {
    std::string root, data, cache;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--data") data = next();
        else if (a == "--cache") cache = next();
        else if (a == "--args") win32::commandLineArgs() = next();
        else if (a == "--exe") win32::exeName() = next();
        else root = a;
    }
    if (root.empty()) {
        fprintf(stderr, "usage: thor-host [--data DIR] [--cache DIR] <install dir>\n");
        return 2;
    }
    root = fs::absolute(root).lexically_normal().string();
    if (!root.empty() && root.back() == '/') root.pop_back();
    if (fs::exists(root + "/tomb456.exe") && !fs::exists(root + "/tomb123.exe")) win32::exeName() = "tomb456.exe";
    const bool classic123 = win32::exeName() == "tomb123.exe";
    if (!classic123) steam::appId() = 2525380;
    if (data.empty()) data = fs::absolute("thor-data").string();
    if (cache.empty()) cache = fs::absolute("thor-cache").string();
    fs::create_directories(data);
    fs::create_directories(cache);

    Runtime& rt = Runtime::get();
    registerKernel32(rt);
    registerStubs(rt);
    registerSteam(rt);
    registerUser32(rt);
    registerOpenGL(rt);
    registerWinmm(rt);
    SdlPlatform& sdl = sdlShot();
    setPlatform(&sdl);
    rt.installCrashHandler();
    win32::paths().root = root;
    win32::paths().writable = data;
    TranslationOptions to;
    to.cacheDir = cache;
    to.hookRvas = classic123 ? thor::hudHookRvas() : thor::photoHookRvas();
    if (const char* extra = getenv("XRT_HOOK_EXTRA")) {
        std::string e = extra;
        size_t pos = 0;
        while (pos < e.size()) {
            size_t sep = e.find(',', pos);
            std::string item = e.substr(pos, sep == std::string::npos ? std::string::npos : sep - pos);
            pos = sep == std::string::npos ? e.size() : sep + 1;
            size_t c = item.find(':');
            to.hookRvas[item.substr(0, c)].insert(uint32_t(std::stoul(item.substr(c + 1), nullptr, 16)));
        }
    }
    thor::trackGameFiles();
    to.progress = [](const std::string& m, double p) { fprintf(stderr, "\rxrt: translating %s %3.0f%%", m.c_str(), p * 100); if (p >= 1) fprintf(stderr, "\n"); };
    rt.setTranslationOptions(to);
    rt.setSearchRoot(root);

    std::string err;
    Module* exe = rt.loadModule(root + "/" + win32::exeName(), &err);
    if (!exe) {
        fprintf(stderr, "load failed: %s\n", err.c_str());
        return 1;
    }
    if (const char* probe = getenv("XRT_PROBE")) {
        std::string spec = probe;
        std::thread([spec] {
            Runtime& r = Runtime::get();
            for (;;) {
                std::this_thread::sleep_for(std::chrono::seconds(2));
                std::string line = "probe:";
                size_t pos = 0;
                while (pos < spec.size()) {
                    size_t comma = spec.find(',', pos);
                    std::string item = spec.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
                    pos = comma == std::string::npos ? spec.size() : comma + 1;
                    size_t plus = item.find('+'), colon = item.find(':');
                    if (plus == std::string::npos || colon == std::string::npos) continue;
                    Module* m = r.moduleByName(item.substr(0, plus));
                    if (!m) continue;
                    uint64_t a = m->base + std::stoull(item.substr(plus + 1, colon - plus - 1), nullptr, 16);
                    std::string t = item.substr(colon + 1);
                    long long v = 0;
                    if (t.rfind("p16@", 0) == 0) {
                        uint64_t ptr = *reinterpret_cast<uint64_t*>(a);
                        v = ptr ? *reinterpret_cast<int16_t*>(ptr + std::stoull(t.substr(4), nullptr, 16)) : -99999;
                    } else {
                        v = t == "i16" ? *reinterpret_cast<int16_t*>(a) : t == "i32" ? *reinterpret_cast<int32_t*>(a) : (long long)*reinterpret_cast<uint64_t*>(a);
                    }
                    line += " " + item + "=" + std::to_string(v);
                }
                fprintf(stderr, "%s\n", line.c_str());
            }
        }).detach();
    }
    if (const char* use = getenv("XRT_TEST_USE")) {
        std::string spec = use;
        std::thread([spec, root] {
            size_t pos = 0;
            int elapsed = 0;
            while (pos < spec.size()) {
                size_t sep = spec.find(',', pos);
                std::string item = spec.substr(pos, sep == std::string::npos ? std::string::npos : sep - pos);
                pos = sep == std::string::npos ? spec.size() : sep + 1;
                size_t colon = item.find(':');
                int at = std::stoi(item.substr(0, colon));
                std::string what = item.substr(colon + 1);
                std::this_thread::sleep_for(std::chrono::seconds(at - elapsed));
                elapsed = at;
                if (what[0] == 'p') { sdlShot().shotRequested = true; continue; }
                if (what[0] == 'Z') {
                    thor::LevelStats st = thor::readStats();
                    fprintf(stderr, "test: stats valid=%d timer=%d dist=%d ammo=%d kills=%d secrets=%d/%d medi=%d pickups=%d/%d vessels=%d/%d\n", st.valid, st.timer, st.distance, st.ammoUsed, st.kills, st.secrets, st.secretsTotal, st.mediHalves, st.pickups, st.pickupsTotal, st.vessels, st.vesselsTotal);
                    continue;
                }
                // Photo mode: P1 / P0 open / leave, Pr<record>=<value> set an option, Ph1 / Ph0 hide / show the menu,
                // Po print the options.
                if (what[0] == 'P') {
                    if (what[1] == '1' || what[1] == '0') thor::queuePhotoMode(what[1] == '1');
                    else if (what[1] == 'h') thor::setPhotoCapture(what[2] == '1');
                    else if (what[1] == 'm') thor::setPhotoMenuHidden(what[2] == '1');
                    else if (what[1] == 'r') {
                        size_t eq = what.find('=');
                        thor::queuePhotoSet(std::stoi(what.substr(2, eq - 2)), std::stoi(what.substr(eq + 1)));
                    }
                    fprintf(stderr, "test: photo %s active=%d\n", what.c_str(), thor::photoModeActive());
                    for (const auto& o : thor::readPhotoOptions())
                        fprintf(stderr, "test: photo option %d id=%d type=%d value=%d step=%d range=%d..%d\n", o.index, o.textId, o.type, o.value, o.step, o.min, o.max);
                    continue;
                }
                if (what[0] == 'N') {
                    bool five = xrt::currentGame() == 5;
                    xrt::Module* m = Runtime::get().moduleByName(five ? "tomb5.dll" : "tomb4.dll");
                    for (int i = 0; m && i < 600; ++i) {
                        const char* str = *reinterpret_cast<const char* const*>(m->base + (five ? 0x48d460 : 0x492840) + i * 8);
                        if (str) fprintf(stderr, "test: text %d '%.60s'\n", i, str);
                    }
                    continue;
                }
                if (what[0] == 'R') { // R<module>@<hex rva>[*<hex offset>]: u32 at the address, or behind the pointer there
                    size_t c = what.find('@'), st = what.find('*');
                    xrt::Module* m = Runtime::get().moduleByName(what.substr(1, c - 1));
                    if (!m) continue;
                    uint64_t a = m->base + std::stoul(what.substr(c + 1, st == std::string::npos ? std::string::npos : st - c - 1), nullptr, 16);
                    if (st != std::string::npos) a = *reinterpret_cast<uint64_t*>(a) + std::stoul(what.substr(st + 1), nullptr, 16);
                    fprintf(stderr, "test: %s = 0x%x\n", what.c_str(), *reinterpret_cast<uint32_t*>(a));
                    continue;
                }
                if (what[0] == 'H') { thor::setGameHudHidden(what.size() < 2 || what[1] != '0'); fprintf(stderr, "test: bars hidden=%d\n", what.size() < 2 || what[1] != '0'); continue; } // H / H0: hide / show the game's bars
                if (what[0] == 'M') { // M[i]: render the IV/V map around Lara to <screenshot dir>/map.ppm (i: isometric)
                    thor::MapState ms = thor::readMapState();
                    thor::LevelMapImage img;
                    std::string key = thor::liveRoomsKey();
                    std::string file = thor::currentLevelFile(xrt::currentGame());
                    bool ok = ms.valid && (xrt::currentGame() == 6 ? thor::renderAodMap(root + "/" + file, ms.x, ms.y, ms.z, img)
                                                                   : thor::renderRoomsMap(key, thor::readLiveRooms, root + "/" + file, xrt::currentGame(), ms.x, ms.y, ms.z, what.size() > 1, img));
                    fprintf(stderr, "test: map %s %s %s %dx%d rooms=%d lara %d %d %d yaw %d tile %.2f origin %.1f %.1f\n", ok ? "ok" : "FAILED", key.c_str(), file.c_str(), img.width, img.height,
                            ms.roomCount, ms.x, ms.y, ms.z, ms.yaw, img.tile, img.originX, img.originY);
                    if (const char* dir = getenv("XRT_SCREENSHOT_DIR"); ok && dir)
                        if (FILE* f = fopen((std::string(dir) + "/map" + (what.size() > 1 ? "iso" : "") + ".ppm").c_str(), "wb")) {
                            fprintf(f, "P6 %d %d 255\n", img.width, img.height);
                            for (uint32_t c : img.rgba) {
                                uint8_t a = uint8_t(c >> 24), px[3] = {uint8_t((c >> 16) & 0xff), uint8_t((c >> 8) & 0xff), uint8_t(c & 0xff)};
                                for (uint8_t& v : px) v = uint8_t((v * a + 40 * (255 - a)) / 255);
                                fwrite(px, 1, 3, f);
                            }
                            fclose(f);
                        }
                    continue;
                }
                if (what[0] == 'X') { // X<module>@<hex rva>[*<hex offset>]^<hex mask>: xor a u32 (flip flags)
                    size_t c = what.find('@'), st = what.find('*'), x = what.find('^');
                    xrt::Module* m = Runtime::get().moduleByName(what.substr(1, c - 1));
                    if (!m || x == std::string::npos) continue;
                    uint64_t a = m->base + std::stoul(what.substr(c + 1, (st == std::string::npos ? x : st) - c - 1), nullptr, 16);
                    if (st != std::string::npos) a = *reinterpret_cast<uint64_t*>(a) + std::stoul(what.substr(st + 1, x - st - 1), nullptr, 16);
                    *reinterpret_cast<uint32_t*>(a) ^= uint32_t(std::stoul(what.substr(x + 1), nullptr, 16));
                    fprintf(stderr, "test: %s -> 0x%x\n", what.c_str(), *reinterpret_cast<uint32_t*>(a));
                    continue;
                }
                if (what[0] == 'F') { // F<module>@<text>: print the rva of every copy of the text in the module image
                    size_t c = what.find('@');
                    xrt::Module* m = Runtime::get().moduleByName(what.substr(1, c - 1));
                    if (!m) continue;
                    std::string needle = what.substr(c + 1);
                    const char* p = reinterpret_cast<const char*>(m->base);
                    size_t n = m->image->size();
                    for (size_t i = 0; i + needle.size() <= n; ++i)
                        if (memcmp(p + i, needle.data(), needle.size()) == 0) fprintf(stderr, "test: found %s at +%#zx: %.40s\n", needle.c_str(), i, p + i);
                    continue;
                }
                if (what[0] == 'D') { // D<module>@<hex rva>[*<hex offset>...]#<hex length>: hex dump; each '*' follows a pointer
                    size_t c = what.find('@'), h = what.find('#');
                    xrt::Module* m = Runtime::get().moduleByName(what.substr(1, c - 1));
                    if (!m) continue;
                    std::string path = what.substr(c + 1, h - c - 1);
                    size_t star = path.find('*');
                    uint64_t a = m->base + std::stoul(path.substr(0, star), nullptr, 16);
                    while (star != std::string::npos) {
                        size_t next = path.find('*', star + 1);
                        a = *reinterpret_cast<uint64_t*>(a) + std::stoul(path.substr(star + 1, next == std::string::npos ? std::string::npos : next - star - 1), nullptr, 16);
                        star = next;
                    }
                    size_t len = std::stoul(what.substr(h + 1), nullptr, 16);
                    fprintf(stderr, "test: dump %s at %#llx\n", what.c_str(), (unsigned long long)a);
                    for (size_t o = 0; o < len; o += 16) {
                        fprintf(stderr, "test: %06zx:", o);
                        for (size_t k = 0; k < 16 && o + k < len; ++k) fprintf(stderr, " %02x", reinterpret_cast<const uint8_t*>(a)[o + k]);
                        fprintf(stderr, "\n");
                    }
                    continue;
                }
                if (what[0] == 'Q') { // Q<slot> quick save, Ql<slot> quick load
                    bool load = what.size() > 1 && what[1] == 'l';
                    std::string n = what.substr(load ? 2 : 1);
                    thor::quickSaveIV(load, n.empty() ? 0 : std::stoi(n));
                    continue;
                }
                if (what[0] == 'K' || what[0] == 'J') { thor::pressGameKeysIV(uint64_t(1) << std::stoi(what.substr(1)), what[0] == 'J'); continue; }
                if (what[0] == 'y') {
                    bool five = xrt::currentGame() == 5;
                    xrt::Module* m = Runtime::get().moduleByName(five ? "tomb5.dll" : "tomb4.dll");
                    uint64_t item = m ? *reinterpret_cast<uint64_t*>(m->base + (five ? 0x4ee680 : 0x4f3d80) + 0x1c0) : 0;
                    if (item) *reinterpret_cast<int16_t*>(item + 0x26) = int16_t(std::stoi(what.substr(1)));
                    continue;
                }
                if (what[0] == 'V') {
                    fprintf(stderr, "test: level file '%s'\n", thor::currentLevelFile(xrt::currentGame()).c_str());
                    for (const auto& it : thor::readInventory())
                        fprintf(stderr, "test: inv ring=%d id=0x%x qty=%d %s '%s' model=%s desc='%s'\n", it.ring, it.object, it.qty, it.name.c_str(), it.title.c_str(), it.model.c_str(), it.description.c_str());
                    continue;
                }
                if (what[0] == 'h') { thor::setGameHudHidden(what[1] == '1'); continue; }
                if (what[0] == 'H') thor::queueHolster();
                if (what[0] == 'S') { thor::queueQuickSave(std::stoi(what.substr(1))); continue; }
                if (what[0] == 'I') {
                    for (const auto& mi : thor::readMapItems()) fprintf(stderr, "test: item kind=%d %s state=%d room=%d at %d,%d,%d\n", mi.kind, mi.name.c_str(), mi.state, mi.room, mi.x, mi.y, mi.z);
                    continue;
                }
                if (what[0] == 'G') {
                    thor::MapState ms = thor::readMapState();
                    if (FILE* f = fopen(what.substr(1).c_str(), "w")) {
                        fprintf(f, "lara %d %d %d %d %d\n", ms.x, ms.y, ms.z, ms.yaw, ms.room);
                        for (int r = 0; r < ms.roomCount; ++r) {
                            std::vector<int> v = thor::readRoom(r);
                            fprintf(f, "room %d", r);
                            for (int x : v) fprintf(f, " %d", x);
                            fprintf(f, "\n");
                        }
                        fclose(f);
                    }
                    continue;
                }
                if (what[0] == 'M') {
                    thor::MapState ms = thor::readMapState();
                    fprintf(stderr, "test: map valid=%d level=%d pos=%d,%d,%d yaw=%d room=%d/%d\n", ms.valid, ms.level, ms.x, ms.y, ms.z, ms.yaw, ms.room, ms.roomCount);
                    std::vector<int> r = thor::readRoom(ms.room);
                    if (r.size() >= 5) {
                        int walls = 0, open = 0;
                        for (size_t i = 5; i < r.size(); ++i) (r[i] == INT32_MIN ? walls : open)++;
                        fprintf(stderr, "test: room at %d,%d,%d size %dx%d open=%d walls=%d first=%d\n", r[0], r[1], r[2], r[3], r[4], open, walls, r.size() > 5 + size_t(r[4]) ? r[5 + r[4] + 1] : 0);
                        bool inside = ms.x >= r[0] && ms.x < r[0] + r[3] * 1024 && ms.z >= r[2] && ms.z < r[2] + r[4] * 1024;
                        fprintf(stderr, "test: lara inside room bounds: %d\n", inside);
                    }
                    continue;
                }
                if (what[0] == 'B') {
                    for (const auto& sl : thor::readSaveSlots(std::stoi(what.substr(1))))
                        if (sl.used) fprintf(stderr, "test: slot %d #%d level %d '%s' timer %d\n", sl.slot, sl.number, sl.level, sl.levelName.c_str(), sl.timer);
                    fprintf(stderr, "test: slots listed\n");
                    continue;
                }
                if (what[0] == 'C') { thor::setLoadCode(int(std::stoul(what.substr(1), nullptr, 16))); continue; }
                if (what[0] == 'T') { thor::queueTitleLoad(std::stoi(what.substr(1))); continue; }
                if (what[0] == 'L') { thor::queueQuickLoad(std::stoi(what.substr(1))); continue; }
                if (what[0] == 'w') {
                    size_t c = what.find('@'), e = what.find('=');
                    xrt::Module* m = Runtime::get().moduleByName(what.substr(1, c - 1));
                    if (m) *reinterpret_cast<int16_t*>(m->base + std::stoul(what.substr(c + 1, e - c - 1), nullptr, 16)) = int16_t(std::stoi(what.substr(e + 1)));
                    continue;
                }
                if (what[0] == 'X') {
                    size_t c = what.find('@'), plus = what.find('+'), x = what.find('^');
                    xrt::Module* m = Runtime::get().moduleByName(what.substr(1, c - 1));
                    uint64_t host = m ? *reinterpret_cast<uint64_t*>(m->base + std::stoul(what.substr(c + 1, plus - c - 1), nullptr, 16)) : 0;
                    if (host) {
                        auto* b = reinterpret_cast<uint8_t*>(host + std::stoul(what.substr(plus + 1, x - plus - 1), nullptr, 16));
                        fprintf(stderr, "test: byte %02x -> ", *b);
                        *b ^= uint8_t(std::stoul(what.substr(x + 1), nullptr, 16));
                        fprintf(stderr, "%02x\n", *b);
                    }
                    continue;
                }
                // v<x>,<y>,<z>: VI, place the player at a world position (map file units, z up).
                if (what[0] == 'v') {
                    xrt::Module* m = Runtime::get().moduleByName("tomb6.dll");
                    if (!m) continue;
                    float p[3] = {};
                    if (sscanf(what.c_str() + 1, "%f%*[,/]%f%*[,/]%f", &p[0], &p[1], &p[2]) != 3) continue; // x/y/z (commas split the command list)
                    uint32_t n = *reinterpret_cast<uint32_t*>(m->base + 0x2a4810);
                    for (uint32_t i = 0; i < n && i < 64; ++i) {
                        uint64_t rec = m->base + 0x2a4820 + uint64_t(i) * 0xf90;
                        uint64_t obj = *reinterpret_cast<uint64_t*>(rec + 0xf88);
                        if (!obj || *reinterpret_cast<int32_t*>(obj + 8) != 1) continue;
                        uint64_t actor = *reinterpret_cast<uint64_t*>(rec + 0xf68);
                        if (!actor) break;
                        std::memcpy(reinterpret_cast<float*>(actor + 0x40), p, sizeof p);
                        fprintf(stderr, "test: player at %.0f,%.0f,%.0f\n", p[0], p[1], p[2]);
                        break;
                    }
                    continue;
                }
                // g<OBJECT_NAME>[:<offset>]: IV/V, place Lara on the first such item, <offset> units along its facing,
                // turned the same way (for testing keyholes and puzzle holes).
                if (what[0] == 'g') {
                    bool five = xrt::currentGame() == 5;
                    xrt::Module* m = Runtime::get().moduleByName(five ? "tomb5.dll" : "tomb4.dll");
                    if (!m) continue;
                    size_t colon = what.find(':');
                    std::string name = what.substr(1, colon == std::string::npos ? std::string::npos : colon - 1);
                    int offset = colon == std::string::npos ? 0 : std::stoi(what.substr(colon + 1));
                    uint64_t items = *reinterpret_cast<uint64_t*>(m->base + (five ? 0x66d0e8 : 0x69abe0));
                    uint64_t names = m->base + (five ? 0x127490 : 0x12b870);
                    uint64_t lara = *reinterpret_cast<uint64_t*>(m->base + (five ? 0x4ee680 : 0x4f3d80) + 0x1c0);
                    for (int i = 0; items && lara && i < 512; ++i) {
                        uint64_t it = items + uint64_t(i) * 0x24c8;
                        int16_t object = *reinterpret_cast<int16_t*>(it + 0x10);
                        if (object < 0 || object > 600) continue;
                        const char* n = *reinterpret_cast<const char* const*>(names + uint64_t(object) * 8);
                        if (!n || name != n) continue;
                        auto* pos = reinterpret_cast<int32_t*>(it + 0x60);
                        int16_t yaw = *reinterpret_cast<int16_t*>(it + 0x6e);
                        double a = yaw * 3.14159265358979 / 32768.0;
                        auto* lp = reinterpret_cast<int32_t*>(lara + 0x60);
                        lp[0] = pos[0] + int32_t(std::lround(std::sin(a) * offset));
                        lp[1] = pos[1];
                        lp[2] = pos[2] + int32_t(std::lround(std::cos(a) * offset));
                        *reinterpret_cast<int16_t*>(lara + 0x6e) = yaw;
                        *reinterpret_cast<int16_t*>(lara + 0x1c) = *reinterpret_cast<int16_t*>(it + 0x1c);
                        fprintf(stderr, "test: lara at %s #%d %d,%d,%d yaw %d room %d\n", n, i, lp[0], lp[1], lp[2], yaw, *reinterpret_cast<int16_t*>(it + 0x1c));
                        break;
                    }
                    continue;
                }
                // Y<module>@<hex rva>#<hex length>: snapshot a region; Yd: print the 16-bit words changed since.
                if (what[0] == 'Y') {
                    static std::vector<uint8_t> snap;
                    static uint64_t snapAt = 0, snapBase = 0;
                    if (what.size() > 1 && what[1] == 'd') {
                        const auto* now = reinterpret_cast<const uint8_t*>(snapAt);
                        int shown = 0;
                        for (size_t i = 0; snapAt && i + 1 < snap.size() && shown < 20000; i += 2) {
                            int16_t a, b;
                            std::memcpy(&a, &snap[i], 2);
                            std::memcpy(&b, now + i, 2);
                            if (a != b) {
                                fprintf(stderr, "test: diff +0x%llx %d -> %d\n", (unsigned long long)(snapAt + i - snapBase), a, b);
                                ++shown;
                            }
                        }
                        fprintf(stderr, "test: diff done\n");
                        continue;
                    }
                    size_t c = what.find('@'), h = what.find('#');
                    xrt::Module* m = Runtime::get().moduleByName(what.substr(1, c - 1));
                    if (!m) continue;
                    snapBase = m->base;
                    snapAt = m->base + std::stoul(what.substr(c + 1, h - c - 1), nullptr, 16);
                    size_t len = std::stoul(what.substr(h + 1), nullptr, 16);
                    snap.assign(reinterpret_cast<const uint8_t*>(snapAt), reinterpret_cast<const uint8_t*>(snapAt) + len);
                    fprintf(stderr, "test: snapshot %zu bytes\n", len);
                    continue;
                }
                if (what[0] == 'c') { // c<addr hex>/<slack hex>/<depth>: chains of pointers into [addr - slack, addr + 8) back to a module
                    size_t s1 = what.find('/'), s2 = what.find('/', s1 + 1);
                    uint64_t target = std::stoull(what.substr(1, s1 - 1), nullptr, 16), slack = std::stoull(what.substr(s1 + 1, s2 - s1 - 1), nullptr, 16);
                    int depth = std::stoi(what.substr(s2 + 1));
                    auto refs = [](uint64_t lo, uint64_t hi) {
                        std::vector<std::pair<uint64_t, uint64_t>> out;
                        static std::vector<uint64_t> buf(1 << 17);
                        mach_vm_address_t addr = 0;
                        for (;;) {
                            mach_vm_size_t size = 0;
                            vm_region_basic_info_data_64_t info;
                            mach_msg_type_number_t cnt = VM_REGION_BASIC_INFO_COUNT_64;
                            mach_port_t obj;
                            if (mach_vm_region(mach_task_self(), &addr, &size, VM_REGION_BASIC_INFO_64, vm_region_info_t(&info), &cnt, &obj) != KERN_SUCCESS) break;
                            if ((info.protection & VM_PROT_READ) && size < (1ull << 32) && addr > 0x100000000ull)
                                for (mach_vm_size_t at = 0; at < size && out.size() < 200; at += buf.size() * 8) {
                                    mach_vm_size_t want = std::min<mach_vm_size_t>(buf.size() * 8, size - at), got = 0;
                                    if (mach_vm_read_overwrite(mach_task_self(), addr + at, want, mach_vm_address_t(buf.data()), &got) != KERN_SUCCESS) continue;
                                    for (size_t k = 0; k < size_t(got / 8); ++k)
                                        if (buf[k] >= lo && buf[k] < hi) out.emplace_back(addr + at + k * 8, buf[k]);
                                }
                            addr += size;
                        }
                        return out;
                    };
                    auto where = [](uint64_t a) {
                        for (const char* name : {"tomb6.dll", "tomb456.exe", "tomb4.dll", "tomb5.dll"})
                            if (Module* m = Runtime::get().moduleByName(name); m && m->image && a >= m->base && a < m->base + m->image->size()) {
                                char t[64];
                                snprintf(t, sizeof t, "%s+%#llx", name, (unsigned long long)(a - m->base));
                                return std::string(t);
                            }
                        return std::string();
                    };
                    std::vector<std::pair<uint64_t, std::string>> frontier{{target, ""}};
                    std::set<uint64_t> seen;
                    for (int d = 0; d < depth && !frontier.empty(); ++d) {
                        std::vector<std::pair<uint64_t, std::string>> next;
                        for (const auto& [t, path] : frontier) {
                            for (const auto& [loc, val] : refs(t - slack, t + 8)) {
                                if (loc >= 0x16f000000ull && loc < 0x170000000ull) continue; // our own stack
                                if (!seen.insert(loc).second) continue;
                                char step[96];
                                snprintf(step, sizeof step, " <- [%#llx]+%#llx", (unsigned long long)loc, (unsigned long long)(t - val));
                                std::string p = path + step, mod = where(loc);
                                if (!mod.empty()) fprintf(stderr, "chain: %s%s (%s)\n", "", p.c_str(), mod.c_str());
                                else if (next.size() < 24) next.emplace_back(loc, p);
                            }
                        }
                        frontier = std::move(next);
                        fprintf(stderr, "chain: depth %d, %zu open\n", d + 1, frontier.size());
                    }
                    continue;
                }
                if (what[0] == 'd') { // d<addr hex>/<n>: dump n bytes of memory, 32 per line
                    size_t sl = what.find('/');
                    uint64_t a = std::stoull(what.substr(1, sl - 1), nullptr, 16);
                    size_t n = sl == std::string::npos ? 256 : std::stoul(what.substr(sl + 1), nullptr, 0);
                    std::vector<uint8_t> b(n);
                    mach_vm_size_t got = 0;
                    if (mach_vm_read_overwrite(mach_task_self(), a, n, mach_vm_address_t(b.data()), &got) != KERN_SUCCESS) got = 0;
                    for (size_t k = 0; k < size_t(got); k += 32) {
                        std::string line;
                        for (size_t j = k; j < k + 32 && j < size_t(got); ++j) {
                            char t[4];
                            snprintf(t, sizeof t, "%02x", b[j]);
                            line += t;
                            if (j % 8 == 7) line += ' ';
                        }
                        fprintf(stderr, "dump: %#llx %s\n", (unsigned long long)(a + k), line.c_str());
                    }
                    continue;
                }
                if (what[0] == 'r') { // r<lo hex>-<hi hex>: aligned qwords in readable memory whose value lies in [lo, hi)
                    size_t dash = what.find('-');
                    uint64_t lo = std::stoull(what.substr(1, dash - 1), nullptr, 16), hi = std::stoull(what.substr(dash + 1), nullptr, 16);
                    mach_vm_address_t addr = 0;
                    int hits = 0;
                    static std::vector<uint64_t> buf(1 << 17);
                    for (;;) {
                        mach_vm_size_t size = 0;
                        vm_region_basic_info_data_64_t info;
                        mach_msg_type_number_t cnt = VM_REGION_BASIC_INFO_COUNT_64;
                        mach_port_t obj;
                        if (mach_vm_region(mach_task_self(), &addr, &size, VM_REGION_BASIC_INFO_64, vm_region_info_t(&info), &cnt, &obj) != KERN_SUCCESS) break;
                        if ((info.protection & VM_PROT_READ) && size < (1ull << 32) && uint64_t(addr) != uint64_t(uintptr_t(buf.data())))
                            for (mach_vm_size_t at = 0; at < size && hits < 60; at += buf.size() * 8) {
                                mach_vm_size_t want = std::min<mach_vm_size_t>(buf.size() * 8, size - at), got = 0;
                                if (mach_vm_read_overwrite(mach_task_self(), addr + at, want, mach_vm_address_t(buf.data()), &got) != KERN_SUCCESS) continue;
                                for (size_t k = 0; k < size_t(got / 8) && hits < 60; ++k)
                                    if (buf[k] >= lo && buf[k] < hi) {
                                        fprintf(stderr, "ref: %#llx -> %#llx\n", (unsigned long long)(addr + at + k * 8), (unsigned long long)buf[k]);
                                        ++hits;
                                    }
                            }
                        addr += size;
                    }
                    fprintf(stderr, "ref: %d hits\n", hits);
                    continue;
                }
                if (what[0] == 'f') { // f<hex bytes>[/<n>]: find a byte pattern in all readable memory, dump n bytes around hits
                    std::string hex = what.substr(1), dumpN = "0";
                    if (size_t sl = hex.find('/'); sl != std::string::npos) { dumpN = hex.substr(sl + 1); hex = hex.substr(0, sl); }
                    std::vector<uint8_t> pat;
                    for (size_t i = 0; i + 1 < hex.size(); i += 2) pat.push_back(uint8_t(std::stoul(hex.substr(i, 2), nullptr, 16)));
                    size_t dump = std::stoul(dumpN, nullptr, 0);
                    mach_vm_address_t addr = 0;
                    int hits = 0;
                    for (;;) {
                        mach_vm_size_t size = 0;
                        vm_region_basic_info_data_64_t info;
                        mach_msg_type_number_t cnt = VM_REGION_BASIC_INFO_COUNT_64;
                        mach_port_t obj;
                        if (mach_vm_region(mach_task_self(), &addr, &size, VM_REGION_BASIC_INFO_64, vm_region_info_t(&info), &cnt, &obj) != KERN_SUCCESS) break;
                        if ((info.protection & VM_PROT_READ) && size < (1ull << 32) && !pat.empty()) {
                            // Copied through the kernel in chunks: some readable regions fault when touched directly.
                            constexpr size_t kChunk = 1 << 20;
                            static std::vector<uint8_t> buf(kChunk + 4096);
                            for (mach_vm_size_t at = 0; at < size && hits < 40; at += kChunk) {
                                size_t want = size_t(std::min<mach_vm_size_t>(kChunk + pat.size() + dump, size - at));
                                mach_vm_size_t got = 0;
                                if (want > buf.size()) buf.resize(want);
                                if (mach_vm_read_overwrite(mach_task_self(), addr + at, want, mach_vm_address_t(buf.data()), &got) != KERN_SUCCESS) continue;
                                const uint8_t* b = buf.data();
                                size_t lim = std::min<size_t>(size_t(got), kChunk + pat.size() - 1);
                                for (const uint8_t* p = b; hits < 40 && (p = static_cast<const uint8_t*>(memmem(p, lim - size_t(p - b), pat.data(), pat.size()))); ++p) {
                                    uint64_t at2 = addr + at + uint64_t(p - b);
                                    fprintf(stderr, "find: %#llx\n", (unsigned long long)at2);
                                    if (dump) {
                                        std::string line;
                                        for (size_t k = 0; k < dump && size_t(p - b) + k < size_t(got); ++k) {
                                            char t[4];
                                            snprintf(t, sizeof t, "%02x", p[k]);
                                            line += t;
                                            if (k % 16 == 15) line += ' ';
                                        }
                                        fprintf(stderr, "find:   %s\n", line.c_str());
                                    }
                                    ++hits;
                                }
                            }
                        }
                        addr += size;
                    }
                    fprintf(stderr, "find: %d hits\n", hits);
                    continue;
                }
                if (what[0] == 'U') { // U<module>@<hex rva>=<hex>: write a 32-bit value; ^<hex> xors instead
                    size_t c = what.find('@'), e = what.find_first_of("=^");
                    xrt::Module* m = Runtime::get().moduleByName(what.substr(1, c - 1));
                    if (m && e != std::string::npos) {
                        auto* p = reinterpret_cast<uint32_t*>(m->base + std::stoul(what.substr(c + 1, e - c - 1), nullptr, 16));
                        uint32_t v = uint32_t(std::stoul(what.substr(e + 1), nullptr, 16));
                        *p = what[e] == '^' ? *p ^ v : v;
                        fprintf(stderr, "test: poke %s -> %#x\n", what.c_str(), *p);
                    }
                    continue;
                }
                if (what[0] == 'W') {
                    size_t c = what.find('@'), e = what.find('=');
                    xrt::Module* m = Runtime::get().moduleByName(what.substr(1, c - 1));
                    uint64_t item = m ? *reinterpret_cast<uint64_t*>(m->base + std::stoul(what.substr(c + 1, e - c - 1), nullptr, 16)) : 0;
                    if (item) *reinterpret_cast<int16_t*>(item + 0x26) = int16_t(std::stoi(what.substr(e + 1)));
                    continue;
                }
                if (what[0] == 't') { // t<module>@<hex rva>: log calls (rcx, rdx, r8, return address) and run the function
                    size_t c = what.find('@');
                    std::string mod = what.substr(1, c - 1);
                    uint32_t rva = uint32_t(std::stoul(what.substr(c + 1), nullptr, 16));
                    xrt::Module* m = Runtime::get().moduleByName(mod);
                    static std::map<uint64_t, xrt::HostFn> origs;
                    static std::mutex tmu;
                    if (!m) continue;
                    uint64_t addr = m->base + rva;
                    xrt::HostFn orig = Runtime::get().lookup(addr);
                    if (!orig) { fprintf(stderr, "test: trace %s: no function\n", what.c_str()); continue; }
                    { std::lock_guard g(tmu); origs[addr] = orig; }
                    // One shared trampoline: the hooked address is not passed, so traces are told apart by the label.
                    static std::string label;
                    label = what;
                    static uint64_t base = m->base, at = addr;
                    static xrt::HostFn tr = [](xrt::CpuState* st) {
                        uint64_t ret = *reinterpret_cast<uint64_t*>(st->gpr[xlate::RSP]);
                        fprintf(stderr, "test: call %s rcx=0x%llx rdx=0x%llx r8=0x%llx ret=+0x%llx\n", label.c_str(),
                                (unsigned long long)st->gpr[xlate::RCX], (unsigned long long)st->gpr[xlate::RDX], (unsigned long long)st->gpr[xlate::R8],
                                (unsigned long long)(ret - base));
                        xrt::HostFn o;
                        { std::lock_guard g(tmu); o = origs[at]; }
                        o(st);
                    };
                    base = m->base;
                    at = addr;
                    bool ok = Runtime::get().setHook(mod, rva, tr);
                    fprintf(stderr, "test: trace %s %s\n", what.c_str(), ok ? "ok" : "FAILED");
                    continue;
                }
                if (what[0] == 'k') {
                    size_t c = what.find('@');
                    static xrt::HostFn pop = [](xrt::CpuState* st) { st->gpr[xlate::RSP] += 8; };
                    bool ok = Runtime::get().setHook(what.substr(1, c - 1), uint32_t(std::stoul(what.substr(c + 1), nullptr, 16)), pop);
                    fprintf(stderr, "test: hide %s %s\n", what.c_str(), ok ? "ok" : "FAILED");
                    continue;
                }
                if (what[0] == 's') thor::queueSound(std::stoi(what.substr(1)));
                else if (what[0] == 'u') thor::queueUseItem(std::stoi(what.substr(1)));
                thor::LaraStatus st = thor::readLaraStatus();
                fprintf(stderr, "test: %s game=%d hp=%d gun=%d status=%d modern=%d air=%d/%d sprint=%d ammo1=%d ammo2=%d\n", what.c_str(), st.game, st.health, st.gunType, st.gunStatus, st.modern, st.air, st.airMax, st.sprint, st.ammo[1], st.ammo[2]);
                for (const auto& it : thor::readInventory())
                    fprintf(stderr, "test: inv ring=%d obj=%d qty=%d %s %s\n", it.ring, it.object, it.qty, it.name.c_str(), it.model.c_str());
            }
        }).detach();
    }
    // XRT_SCANPTR="module:seconds:value:maxoff" follows every qword in the
    // module image that points into readable memory and reports the module
    // RVAs and offsets where an int16 equals value. Memory research helper.
    if (const char* scan = getenv("XRT_SCANPTR")) {
        std::string spec = scan;
        std::thread([spec] {
            size_t c1 = spec.find(':'), c2 = spec.find(':', c1 + 1), c3 = spec.find(':', c2 + 1);
            std::string mod = spec.substr(0, c1);
            int at = std::stoi(spec.substr(c1 + 1, c2 - c1 - 1));
            int16_t want = int16_t(std::stoi(spec.substr(c2 + 1, c3 - c2 - 1)));
            size_t maxOff = std::stoul(spec.substr(c3 + 1), nullptr, 0);
            std::this_thread::sleep_for(std::chrono::seconds(at));
            Module* m = Runtime::get().moduleByName(mod);
            if (!m || !m->image) return;
            std::vector<uint8_t> buf(maxOff + 2);
            int hits = 0;
            for (size_t rva = 0; rva + 8 <= m->image->size(); rva += 8) {
                uint64_t p = *reinterpret_cast<uint64_t*>(m->base + rva);
                if (p < 0x100000000ull || p > 0x7fffffffffffull || (p & 1)) continue;
                vm_size_t got = 0;
                if (vm_read_overwrite(mach_task_self(), vm_address_t(p), vm_size_t(buf.size()), vm_address_t(buf.data()), &got) != KERN_SUCCESS)
                    continue;
                for (size_t off = 0; off + 2 <= got; off += 2) {
                    int16_t v;
                    std::memcpy(&v, buf.data() + off, 2);
                    if (v == want && hits < 400) {
                        fprintf(stderr, "scanptr: %s+%#zx -> +%#zx\n", mod.c_str(), rva, off);
                        ++hits;
                    }
                }
            }
            fprintf(stderr, "scanptr: done, %d hits\n", hits);
        }).detach();
    }
    if (const char* dump = getenv("XRT_DUMP")) {
        std::string spec = dump;
        std::thread([spec] {
            size_t colon = spec.find(':');
            std::string dir = spec.substr(colon + 1);
            std::string times = spec.substr(0, colon);
            size_t pos = 0;
            int elapsed = 0;
            while (pos < times.size()) {
                size_t sep = times.find('/', pos);
                int at = std::stoi(times.substr(pos, sep == std::string::npos ? std::string::npos : sep - pos));
                pos = sep == std::string::npos ? times.size() : sep + 1;
                std::this_thread::sleep_for(std::chrono::seconds(at - elapsed));
                elapsed = at;
                for (const auto& m : Runtime::get().modules()) {
                    if (!m->image) continue;
                    std::string file = dir + "/" + m->name + "." + std::to_string(at) + ".bin";
                    if (FILE* f = fopen(file.c_str(), "wb")) {
                        fwrite(reinterpret_cast<const void*>(m->base), 1, m->image->size(), f);
                        fclose(f);
                    }
                }
                fprintf(stderr, "dump: %d\n", at);
            }
        }).detach();
    }
    uint64_t rc = rt.startProcess(*exe);
    fprintf(stderr, "entry returned %llu\n", (unsigned long long)rc);
    return int(rc);
}
