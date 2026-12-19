#ifdef __APPLE__
#include <mach/mach.h>
#else
#include <sys/uio.h>
#include <unistd.h>
#endif
#include "game_state.h"

#include "aod_model.h"
#include "classic_model.h"

#include "xrt/runtime.h"
#include "xrt/win32.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <climits>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>

namespace thor {

namespace {

struct Profile {
    const char* module;
    uint32_t lara;
    int ammoSlots[9];
    bool hasSprint;
    uint32_t mainList, mainCount, mainQty;
    uint32_t keysList, keysCount, keysQty;
    uint32_t names;
    uint32_t useItem;
    uint32_t sound;
    uint32_t frameHook;
    std::vector<uint32_t> hud;
    uint32_t ammo, ammoText, textCount;
    uint32_t hostPtr;
    uint32_t stats;
    uint32_t buildSave, saveGame, slotGlobal, loadFlag, controlPhase;
    uint32_t saveBase, levelNames;
    uint32_t rooms, roomCount;
    uint32_t chosen;
    uint32_t ringControl;
    int passport;
};

constexpr uint32_t kRoomSize = 0xa8;
constexpr uint32_t kSectorSize = 12;
constexpr uint32_t kItemRoom = 0x1c;
constexpr uint32_t kItemPos = 0x58;
constexpr uint32_t kItemYaw = 0x66;

constexpr int kSlotsPerGame = 32;
constexpr size_t kSlotSize = 0x6800;
constexpr size_t kSaveHeader = 0x2004;

constexpr uint32_t kHostGraphics = 0x854;

constexpr uint32_t kGunType = 0x04;
constexpr uint32_t kAir = 0x16;
constexpr uint32_t kSprint = 0x34;
constexpr uint32_t kLaraItem = 0x1b0;
constexpr uint32_t kHitPoints = 0x26;
constexpr int kRingCapacity = 23;

const Profile kProfiles[4] = {
    {},
    {"tomb1.dll", 0x33e8e0, {-1, 0x140, 0x148, 0x150, 0x158, -1, -1, -1, -1}, false,
     0x11bd10, 0x105abc, 0x11bdc8, 0x11c590, 0x120d44, 0x11bfe0, 0xc7ea0, 0x2a620, 0x88480, 0x6ff60, {0x70ba0, 0x71300}, 0x1b5c0, 0x120d10, 0x12664c, 0x420d70, 0x4f4bd0, 0x3c3c0, 0x1aac0, 0x120d94, 0x120d90, 0x8cf0, 0x4f45c0, 0x2c58b8, 0x420d68, 0x420c30, 0x106b28, 0x1b7b0, 0x47},
    {"tomb2.dll", 0x37ca00, {-1, 0x140, 0x148, 0x150, 0x158, 0x178, 0x168, 0x160, -1}, false,
     0x15a5f0, 0x13fedc, 0x15a6a8, 0x15a8f0, 0x15f254, 0x15a8c0, 0xfb2a0, 0x54420, 0xa6dd0, 0xa11c0, {0xa1e00, 0xa2560}, 0x365f0, 0x15f220, 0x16512c, 0x434eb0, 0x532d2c, 0x67f00, 0x26720, 0x15f2ac, 0x15f2a8, 0xc7d0, 0x532720, 0x303a50, 0x45eee0, 0x434d30, 0x13ff14, 0x36910, 0x78},
    {"tomb3.dll", 0x3d6920, {-1, 0x140, 0x148, 0x150, 0x158, 0x178, 0x168, 0x170, 0x160}, true,
     0x1b3930, 0x1933f8, 0x1b39e8, 0x1b3c30, 0x1b888c, 0x1b3c00, 0x14b650, 0x77970, 0xf2ad0, 0xee1b0, {0xeedf0, 0xef750, 0xeff10, 0xefc50}, 0x49fe0, 0x1b8858, 0x1be90c, 0x496c58, 0x594e28, 0xa3ec0, 0x3e540, 0x1b88e4, 0x1b88e0, 0x21390, 0x594580, 0x35d9b0, 0x496d00, 0x495e30, 0x194d98, 0x4ac70, 0x91},
};

template <typename T> T peek(uint64_t a) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v);
    return v;
}

// Reads memory that may not be mapped (pointers taken from game memory) without faulting.
bool safeRead(uint64_t a, void* out, size_t n) {
    if (a < 0x10000) return false;
#ifdef __APPLE__
    vm_size_t got = 0;
    return vm_read_overwrite(mach_task_self(), vm_address_t(a), vm_size_t(n), vm_address_t(out), &got) == KERN_SUCCESS && got == n;
#else
    iovec local{out, n}, remote{reinterpret_cast<void*>(a), n};
    return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == ssize_t(n);
#endif
}

enum class CommandKind { Use, Sound, Holster, QuickSave, Choose };

struct Command {
    int game;
    CommandKind kind;
    int value;
    std::chrono::steady_clock::time_point at = std::chrono::steady_clock::now();
};

constexpr auto kCommandTtl = std::chrono::milliseconds(1500);

constexpr uint32_t kGunStatus = 0x02;
constexpr int16_t kGunReady = 4;
constexpr int16_t kGunUndraw = 3;

std::mutex gMu;
std::deque<Command> gQueue;
std::atomic<bool> gHidden{false};
// The game's photo menu is not drawn while the lower screen's Photo tab is on (it shows the menu instead).
std::atomic<bool> gPhotoMenuHidden{false};
xrt::HostFn gOriginal[4][8] = {};
std::atomic<int> gPendingTitleLoad{-1};
std::atomic<int> gPendingLoad{-1};
int gChosenObject = -1;
std::chrono::steady_clock::time_point gChosenAt;
constexpr auto kChosenTtl = std::chrono::seconds(2);
std::atomic<int> gLoadCode{1};
uint64_t gInstalledBase[4] = {};
std::mutex gFilesMu;
std::vector<std::string> gItemFiles[7];
std::string gLevelFile[7];

void popReturn(xrt::CpuState* s) { s->gpr[xlate::RSP] += 8; }

void drainCommands(int game) {
    std::deque<Command> todo;
    {
        std::lock_guard g(gMu);
        todo.swap(gQueue);
    }
    xrt::Runtime& rt = xrt::Runtime::get();
    const Profile& p = kProfiles[game];
    xrt::Module* m = rt.moduleByName(p.module);
    if (!m) return;
    auto now = std::chrono::steady_clock::now();
    if (gChosenObject >= 0 && now - gChosenAt > kChosenTtl) {
        auto* chosen = reinterpret_cast<int16_t*>(m->base + p.chosen);
        if (*chosen == gChosenObject) *chosen = -1;
        gChosenObject = -1;
    }
    for (const Command& c : todo) {
        if (c.game != game || now - c.at > kCommandTtl) continue;
        switch (c.kind) {
        case CommandKind::Sound: rt.callGuest(m->base + p.sound, {uint64_t(c.value), 0, 2}); break;
        case CommandKind::Use: rt.callGuest(m->base + p.useItem, {uint64_t(uint16_t(c.value))}); break;
        case CommandKind::Choose:
            *reinterpret_cast<int16_t*>(m->base + p.chosen) = int16_t(c.value);
            gChosenObject = c.value;
            gChosenAt = now;
            break;
        case CommandKind::QuickSave:
            rt.callGuest(m->base + p.buildSave, {0});
            rt.callGuest(m->base + p.saveGame, {uint64_t(c.value)});
            break;
        case CommandKind::Holster: {
            auto* status = reinterpret_cast<int16_t*>(m->base + p.lara + kGunStatus);
            if (*status == kGunReady) *status = kGunUndraw;
            break;
        }
        }
    }
}

template <int G, int I> void hudHook(xrt::CpuState* s) {
    if (I == 0) {
        drainCommands(G);
        gOriginal[G][I](s);
        return;
    }
    if (gHidden) popReturn(s);
    else gOriginal[G][I](s);
}

template <int G> void ammoHook(xrt::CpuState* s) {
    if (!gHidden) {
        gOriginal[G][5](s);
        return;
    }
    const Profile& p = kProfiles[G];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    auto* text = reinterpret_cast<uint64_t*>(m->base + p.ammoText);
    if (*text) {
        auto* flags = reinterpret_cast<uint32_t*>(*text);
        if (*flags & 1) {
            *flags &= ~1u;
            --*reinterpret_cast<int16_t*>(m->base + p.textCount);
        }
        *text = 0;
    }
    s->gpr[xlate::RAX] = 0;
    popReturn(s);
}

template <int G> void controlHook(xrt::CpuState* s) {
    int slot = gPendingLoad.exchange(-1);
    if (slot < 0) {
        gOriginal[G][6](s);
        static const bool trace = getenv("XRT_TRACE_CONTROL") != nullptr;
        if (trace && s->gpr[xlate::RAX]) {
            const Profile& p = kProfiles[G];
            xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
            fprintf(stderr, "control: returned %#llx loadflag=%d slot=%d\n", (unsigned long long)s->gpr[xlate::RAX],
                    *reinterpret_cast<int32_t*>(m->base + p.loadFlag), *reinterpret_cast<int32_t*>(m->base + p.slotGlobal));
        }
        return;
    }
    const Profile& p = kProfiles[G];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    *reinterpret_cast<int32_t*>(m->base + p.loadFlag) = 0;
    *reinterpret_cast<int32_t*>(m->base + p.slotGlobal) = slot;
    s->gpr[xlate::RAX] = uint64_t(gLoadCode.load());
    popReturn(s);
}

template <int G> void ringHook(xrt::CpuState* s) {
    int slot = gPendingTitleLoad.exchange(-1);
    if (slot < 0) {
        gOriginal[G][7](s);
        return;
    }
    const Profile& p = kProfiles[G];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    *reinterpret_cast<int16_t*>(m->base + p.chosen) = int16_t(p.passport);
    *reinterpret_cast<int32_t*>(m->base + p.loadFlag) = 0;
    *reinterpret_cast<int32_t*>(m->base + p.slotGlobal) = slot;
    s->gpr[xlate::RAX] = 1;
    popReturn(s);
}

template <int G> xrt::HostFn hookFor(int i) {
    switch (i) {
    case 0: return &hudHook<G, 0>;
    case 1: return &hudHook<G, 1>;
    case 2: return &hudHook<G, 2>;
    case 3: return &hudHook<G, 3>;
    case 4: return &hudHook<G, 4>;
    case 6: return &controlHook<G>;
    case 7: return &ringHook<G>;
    default: return &ammoHook<G>;
    }
}

xrt::HostFn hookFn(int game, int i) {
    switch (game) {
    case 1: return hookFor<1>(i);
    case 2: return hookFor<2>(i);
    default: return hookFor<3>(i);
    }
}

void installHooks() {
    xrt::Runtime& rt = xrt::Runtime::get();
    for (int g = 1; g <= 3; ++g) {
        const Profile& p = kProfiles[g];
        xrt::Module* m = rt.moduleByName(p.module);
        if (!m || gInstalledBase[g] == m->base) continue;
        std::vector<std::pair<int, uint32_t>> rvas = {{0, p.frameHook}, {5, p.ammo}};
        if (p.controlPhase) rvas.push_back({6, p.controlPhase});
        if (p.ringControl) rvas.push_back({7, p.ringControl});
        for (size_t i = 0; i < p.hud.size(); ++i) rvas.push_back({int(i) + 1, p.hud[i]});
        bool ok = true;
        for (auto [slot, rva] : rvas) {
            xrt::HostFn orig = rt.lookup(m->base + rva);
            if (!orig) {
                ok = false;
                break;
            }
            gOriginal[g][slot] = orig;
        }
        if (!ok) continue;
        for (auto [slot, rva] : rvas) rt.setHook(p.module, rva, hookFn(g, slot));
        gInstalledBase[g] = m->base;
    }
}

std::string upper(std::string s) {
    for (char& c : s) c = char(std::toupper(uint8_t(c)));
    return s;
}

std::string objectName(const Profile& p, uint64_t base, int object) {
    if (object < 0 || object > 512) return {};
    uint64_t ptr = peek<uint64_t>(base + p.names + uint64_t(object) * 8);
    if (!ptr) return {};
    const char* c = reinterpret_cast<const char*>(ptr);
    return std::string(c, strnlen(c, 64));
}

std::string modelFor(int game, const std::string& name) {
    if (name.empty()) return {};
    std::lock_guard g(gFilesMu);
    const auto& files = gItemFiles[game];
    for (auto it = files.rbegin(); it != files.rend(); ++it)
        if (*it == name) return std::to_string(game) + "/ITEM/" + *it + ".TRM";
    std::string prefix = name + "_";
    for (auto it = files.rbegin(); it != files.rend(); ++it)
        if (it->rfind(prefix, 0) == 0) return std::to_string(game) + "/ITEM/" + *it + ".TRM";
    return {};
}

}

std::map<std::string, std::set<uint32_t>> hudHookRvas() {
    std::map<std::string, std::set<uint32_t>> out;
    for (int g = 1; g <= 3; ++g) {
        auto& s = out[kProfiles[g].module];
        s.insert(kProfiles[g].frameHook);
        s.insert(kProfiles[g].ammo);
        if (kProfiles[g].controlPhase) s.insert(kProfiles[g].controlPhase);
        if (kProfiles[g].ringControl) s.insert(kProfiles[g].ringControl);
        s.insert(kProfiles[g].hud.begin(), kProfiles[g].hud.end());
    }
    return out;
}

void installHooksIV();

bool installInputHookVI();
bool installOverlayHookVI();

void setGameHudHidden(bool hidden) {
    gHidden = hidden;
    installHooks();
    installHooksIV();
    if (xrt::currentGame() == 6) installOverlayHookVI();
}

void setPhotoMenuHidden(bool hidden) {
    gPhotoMenuHidden = hidden;
    int game = xrt::currentGame();
    if (game == 4 || game == 5) installHooksIV();
    if (game == 6 && hidden) installInputHookVI();
}

void trackGameFiles() {
    xrt::win32::onFileOpened() = [](const std::string& win) {
        std::string u = upper(win);
        for (char& c : u)
            if (c == '/') c = '\\';
        if (u.size() > 11 && u[1] == '\\' && u.compare(2, 5, "DATA\\") == 0 && u.find("TITLE") == std::string::npos &&
            (u.compare(u.size() - 4, 4, ".PHD") == 0 || u.compare(u.size() - 4, 4, ".TR2") == 0 || u.compare(u.size() - 4, 4, ".TR4") == 0 ||
             u.compare(u.size() - 4, 4, ".TRC") == 0)) {
            int game = u[0] - '0';
            if (game >= 1 && game <= 6) {
                std::string rel = win;
                for (char& c : rel)
                    if (c == '\\') c = '/';
                std::lock_guard g(gFilesMu);
                gLevelFile[game] = rel;
            }
            return;
        }
        if (u.size() < 12 || u[1] != '\\' || u.compare(2, 5, "ITEM\\") != 0) return;
        int game = u[0] - '0';
        if (game < 1 || game > 6 || u.size() < 4 || u.compare(u.size() - 4, 4, ".TRM") != 0) return;
        std::string name = u.substr(7, u.size() - 11);
        std::lock_guard g(gFilesMu);
        auto& files = gItemFiles[game];
        files.erase(std::remove(files.begin(), files.end(), name), files.end());
        files.push_back(name);
        if (files.size() > 600) files.erase(files.begin(), files.begin() + 100);
    };
}

std::string currentLevelFileVI();

std::string currentLevelFile(int game) {
    if (game < 1 || game > 6) return {};
    if (game == 6) return currentLevelFileVI();
    std::lock_guard g(gFilesMu);
    return gLevelFile[game];
}

void queueUseItemIV(int object);
void queueUseItemVI(int object);

void queueUseItem(int object) {
    int game = xrt::currentGame();
    if (game == 4 || game == 5) return queueUseItemIV(object);
    if (game == 6) return queueUseItemVI(object);
    if (game < 1 || game > 3) return;
    installHooks();
    std::lock_guard g(gMu);
    gQueue.push_back({game, CommandKind::Use, object});
}

void queueSound(int sfx) {
    int game = xrt::currentGame();
    if (game < 1 || game > 3) return;
    installHooks();
    std::lock_guard g(gMu);
    if (gQueue.size() < 8) gQueue.push_back({game, CommandKind::Sound, sfx});
}

void queueHolster() {
    int game = xrt::currentGame();
    if (game == 4 || game == 5) return queueUseItemIV(-2);
    if (game < 1 || game > 3) return;
    installHooks();
    std::lock_guard g(gMu);
    gQueue.push_back({game, CommandKind::Holster, 0});
}

void queueChooseItem(int object) {
    int game = xrt::currentGame();
    if (game < 1 || game > 3) return;
    installHooks();
    std::lock_guard g(gMu);
    gQueue.push_back({game, CommandKind::Choose, object});
}

void saveSlotVI(bool load, int slot);

void queueQuickSave(int slot) {
    int game = xrt::currentGame();
    if (game == 4 || game == 5) return quickSaveIV(false, slot);
    if (game == 6) return saveSlotVI(false, slot);
    if (game < 1 || game > 3) return;
    installHooks();
    std::lock_guard g(gMu);
    gQueue.push_back({game, CommandKind::QuickSave, slot});
}

void setLoadCode(int code) { gLoadCode = code; }

void queueTitleLoad(int slot) {
    int game = xrt::currentGame();
    if (game < 1 || game > 3) return;
    installHooks();
    gPendingTitleLoad = slot;
}

void queueQuickLoad(int slot) {
    int game = xrt::currentGame();
    if (game == 4 || game == 5) return quickSaveIV(true, slot);
    if (game == 6) return saveSlotVI(true, slot);
    if (game < 1 || game > 3 || !kProfiles[game].controlPhase) return;
    installHooks();
    gPendingLoad = slot;
}

std::vector<InventoryItem> readInventoryIV(int game);
std::vector<InventoryItem> readInventoryVI();
LaraStatus readLaraStatusVI();

std::vector<InventoryItem> readInventory() {
    std::vector<InventoryItem> out;
    int game = xrt::currentGame();
    if (game == 4 || game == 5) return readInventoryIV(game);
    if (game == 6) return readInventoryVI();
    if (game < 1 || game > 3) return out;
    const Profile& p = kProfiles[game];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m || !peek<uint64_t>(m->base + p.lara + kLaraItem)) return out;
    struct Ring {
        uint32_t list, count, qty;
    } rings[2] = {{p.mainList, p.mainCount, p.mainQty}, {p.keysList, p.keysCount, p.keysQty}};
    for (int r = 0; r < 2; ++r) {
        int n = peek<int16_t>(m->base + rings[r].count);
        if (n < 0 || n > kRingCapacity) continue;
        for (int i = 0; i < n; ++i) {
            uint64_t item = peek<uint64_t>(m->base + rings[r].list + uint64_t(i) * 8);
            if (!item) continue;
            InventoryItem it;
            it.ring = r;
            it.object = peek<int16_t>(item + 8);
            it.ringPitch = peek<int16_t>(item + 0x18);
            it.itemPitch = peek<int16_t>(item + 0x1c);
            it.itemYaw = peek<int16_t>(item + (game == 1 ? 0x20 : 0x22));
            it.qty = peek<int16_t>(m->base + rings[r].qty + uint64_t(i) * 2);
            it.name = objectName(p, m->base, it.object);
            it.model = modelFor(game, it.name);
            out.push_back(std::move(it));
        }
    }
    return out;
}

namespace {

std::string findSaveFile() {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path root = fs::path(xrt::win32::paths().writable) / "AppData" / "Roaming" / "TRX";
    for (auto& e : fs::directory_iterator(root, ec))
        if (e.is_directory() && fs::exists(e.path() / "savegame.dat")) return (e.path() / "savegame.dat").string();
    return {};
}

}

std::vector<SaveSlot> readSaveSlotsIV(int game);

std::vector<SaveSlot> readSaveSlots(int game) {
    std::vector<SaveSlot> out;
    if (game >= 4 && game <= 6) return readSaveSlotsIV(game);
    if (game < 1 || game > 3) return out;
    const Profile& p = kProfiles[game];
    std::string path = findSaveFile();
    if (path.empty()) return out;
    std::ifstream in(path, std::ios::binary);
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    uint32_t statsOff = p.stats - p.saveBase;
    uint32_t levelOff = game == 1 ? 0x628 : game == 2 ? 0x624 : 0x8d2;
    for (int i = 0; i < kSlotsPerGame; ++i) {
        SaveSlot sl;
        sl.slot = i;
        size_t b = kSaveHeader + (size_t(game - 1) * kSlotsPerGame + size_t(i)) * kSlotSize;
        if (b + kSlotSize <= d.size() && d[b] == 1) {
            sl.used = true;
            std::memcpy(&sl.number, &d[b + 8], 4);
            std::memcpy(&sl.timer, &d[b + statsOff], 4);
            int16_t lvl;
            std::memcpy(&lvl, &d[b + levelOff], 2);
            sl.level = lvl;
            if (m && lvl >= 0 && lvl < 64) {
                uint64_t name = peek<uint64_t>(m->base + p.levelNames + uint64_t(lvl) * 8);
                if (name) sl.levelName = std::string(reinterpret_cast<const char*>(name), strnlen(reinterpret_cast<const char*>(name), 64));
            }
        }
        out.push_back(sl);
    }
    return out;
}

namespace {
int levelOffset(int game) { return game == 1 ? 0x628 : game == 2 ? 0x624 : 0x8d2; }
}

MapState readMapStateIV(int game);
std::vector<MapItem> readMapItemsIV(int game);
std::vector<MapItem> readMapItemsVI();
std::vector<int> readRoomIV(int game, int room);

MapState readMapStateVI();

MapState readMapState() {
    MapState st;
    int game = xrt::currentGame();
    if (game == 4 || game == 5) return readMapStateIV(game);
    if (game == 6) return readMapStateVI();
    if (game < 1 || game > 3) return st;
    const Profile& p = kProfiles[game];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m) return st;
    uint64_t item = peek<uint64_t>(m->base + p.lara + kLaraItem);
    uint64_t rooms = peek<uint64_t>(m->base + p.rooms);
    if (!item || !rooms) return st;
    st.roomCount = peek<int16_t>(m->base + p.roomCount);
    st.room = peek<int16_t>(item + kItemRoom);
    if (st.roomCount <= 0 || st.roomCount > 1024 || st.room < 0 || st.room >= st.roomCount) return st;
    st.valid = true;
    st.level = peek<int16_t>(m->base + p.saveBase + uint32_t(levelOffset(game)));
    st.x = peek<int32_t>(item + kItemPos);
    st.y = peek<int32_t>(item + kItemPos + 4);
    st.z = peek<int32_t>(item + kItemPos + 8);
    st.yaw = peek<int16_t>(item + kItemYaw);
    return st;
}

std::vector<MapItem> readMapItems() {
    std::vector<MapItem> out;
    int game = xrt::currentGame();
    if (game == 4 || game == 5) return readMapItemsIV(game);
    if (game == 6) return readMapItemsVI();
    if (game < 1 || game > 3) return out;
    const Profile& p = kProfiles[game];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m) return out;
    static const uint32_t kItems[4] = {0, 0x420d78, 0x532700, 0x4c0d28};
    uint64_t items = peek<uint64_t>(m->base + kItems[game]);
    constexpr int kMaxItems = 256;
    int count = game == 2 ? peek<int16_t>(m->base + p.roomCount + 4) : kMaxItems;
    int rooms = peek<int16_t>(m->base + p.roomCount);
    if (!items || count <= 0 || count > kMaxItems) count = kMaxItems;
    uint64_t roomBase = peek<uint64_t>(m->base + p.rooms);
    std::vector<bool> present(size_t(kMaxItems), false);
    if (roomBase)
        for (int r = 0; r < rooms; ++r) {
            int n = peek<int16_t>(roomBase + uint64_t(r) * kRoomSize + 0x60);
            for (int guard = 0; n >= 0 && n < kMaxItems && guard < kMaxItems; ++guard) {
                if (present[size_t(n)]) break;
                present[size_t(n)] = true;
                n = peek<int16_t>(items + uint64_t(n) * 0xe50 + 0x1e);
            }
        }
    for (int i = 0; i < count; ++i) {
        uint64_t it = items + uint64_t(i) * 0xe50;
        MapItem mi;
        mi.object = peek<int16_t>(it + 0x10);
        mi.room = peek<int16_t>(it + kItemRoom);
        if (mi.object < 0 || mi.object > 512 || mi.room < 0 || mi.room >= rooms) continue;
        mi.name = objectName(p, m->base, mi.object);
        const std::string& n = mi.name;
        if (n.rfind("DOOR", 0) == 0 || n.rfind("TRAPDOOR", 0) == 0) mi.kind = 1;
        else if (n.rfind("KEY_HOLE", 0) == 0) mi.kind = 2;
        else if (n.rfind("PUZZLE_HOLE", 0) == 0) mi.kind = 3;
        else if (n.rfind("SWITCH", 0) == 0 || n.find("_SWITCH") != std::string::npos) mi.kind = 4;
        else if (n.size() > 5 && n.compare(n.size() - 5, 5, "_ITEM") == 0) {
            if (!present[size_t(i)]) continue;
            if (n.rfind("SECRET_ITEM", 0) == 0) mi.kind = 7;
            else if (n.rfind("KEY_ITEM", 0) == 0 || n.rfind("PUZZLE_ITEM", 0) == 0 || n.rfind("PICKUP_ITEM", 0) == 0 ||
                     n.rfind("ICON_PICKUP", 0) == 0 || n.rfind("LEADBAR", 0) == 0 || n.rfind("SCION", 0) == 0)
                mi.kind = 6;
            else mi.kind = 5;
        } else continue;
        mi.state = peek<int16_t>(it + 0x12);
        mi.x = peek<int32_t>(it + kItemPos);
        mi.y = peek<int32_t>(it + kItemPos + 4);
        mi.z = peek<int32_t>(it + kItemPos + 8);
        out.push_back(std::move(mi));
    }
    return out;
}

std::vector<int> readRoom(int room) {
    std::vector<int> out;
    int game = xrt::currentGame();
    if (game == 4 || game == 5) return readRoomIV(game, room);
    if (game < 1 || game > 3) return out;
    const Profile& p = kProfiles[game];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m) return out;
    uint64_t rooms = peek<uint64_t>(m->base + p.rooms);
    int count = peek<int16_t>(m->base + p.roomCount);
    if (!rooms || room < 0 || room >= count) return out;
    uint64_t r = rooms + uint64_t(room) * kRoomSize;
    uint64_t floor = peek<uint64_t>(r + 0x10);
    int zs = peek<int16_t>(r + 0x3c), xs = peek<int16_t>(r + 0x3e);
    if (!floor || zs <= 0 || xs <= 0 || zs > 256 || xs > 256) return out;
    out = {peek<int32_t>(r + 0x28), peek<int32_t>(r + 0x2c), peek<int32_t>(r + 0x30), xs, zs};
    out.reserve(5 + size_t(xs * zs));
    for (int xi = 0; xi < xs; ++xi)
        for (int zi = 0; zi < zs; ++zi) {
            uint64_t sec = floor + uint64_t(zi + xi * zs) * kSectorSize;
            int8_t h = peek<int8_t>(sec + 9);
            out.push_back(h == -127 ? INT32_MIN : int(h) * 256);
        }
    return out;
}

LevelStats readStatsIV(int game);

LevelStats readStatsVI();

LevelStats readStats() {
    LevelStats st;
    int game = xrt::currentGame();
    if (game == 4 || game == 5) return readStatsIV(game);
    if (game == 6) return readStatsVI();
    if (game < 1 || game > 3) return st;
    const Profile& p = kProfiles[game];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m || !peek<uint64_t>(m->base + p.lara + kLaraItem)) return st;
    uint64_t b = m->base + p.stats;
    st.valid = true;
    st.timer = int(peek<uint32_t>(b));
    st.ammoUsed = int(peek<uint32_t>(b + 0x04));
    st.hits = int(peek<uint32_t>(b + 0x08));
    st.distance = int(peek<uint32_t>(b + 0x10));
    st.kills = peek<uint16_t>(b + 0x14);
    st.secretFlags = peek<uint8_t>(b + 0x16);
    st.secrets = __builtin_popcount(unsigned(st.secretFlags));
    st.mediHalves = peek<uint8_t>(b + 0x17);
    return st;
}

// TR4 and TR5 (build 19923088). Both keep the I-III field order at the start
// of the Lara struct; the Lara item pointer moved to +0x1C0 (I-III: +0x1B0).
// Found with XRT_DUMP / XRT_SCANPTR in the macOS harness (Cambodia, Rome).
struct ProfileIV {
    const char* module;
    uint32_t lara;
    uint32_t level; // byte, gfCurrentLevel: 0 is the title (its menu runs a fly-through level with a Lara item)
};
constexpr ProfileIV kProfilesIV[] = {{"tomb4.dll", 0x4f3d80, 0x664f10}, {"tomb5.dll", 0x4ee680, 0x65eb80}};
constexpr uint32_t kLaraItemIV = 0x1c0;

int hostGraphicsIV(int game);

LaraStatus readLaraStatusIV(int game) {
    LaraStatus s;
    s.game = game;
    s.modern = hostGraphicsIV(game);
    const ProfileIV& p = kProfilesIV[game - 4];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m || !m->image) return s;
    if (peek<uint8_t>(m->base + p.level) == 0) return s;
    uint64_t lara = m->base + p.lara;
    uint64_t item = peek<uint64_t>(lara + kLaraItemIV);
    int16_t hp = 0;
    if (!safeRead(item + kHitPoints, &hp, sizeof hp)) return s;
    if (hp < -2000 || hp > 30000) return s;
    s.inLevel = true;
    s.health = hp;
    s.air = peek<int16_t>(lara + kAir);
    s.airMax = 1800;
    // Sprint (dash) timer, full at 180; the strip's sprint bar runs to 120.
    int dash = peek<int16_t>(lara + 0x1b4);
    s.sprint = dash < 0 ? -1 : std::min(120, dash * 120 / 180);
    s.gunType = peek<int16_t>(lara + kGunType);
    s.gunStatus = peek<int16_t>(lara + kGunStatus);
    for (int& a : s.ammo) a = -1;
    if (game == 4) {
        // Gun types: 1 pistols, 2 revolver, 3 uzis, 4 shotgun, 5 grenade gun, 6 crossbow. Shotgun, grenade gun and
        // crossbow count the selected ammo (weapon byte bit 4: second, bit 5: third); shotgun shells in boxes of 6.
        auto ammo = [&](uint32_t o) { return int(peek<int16_t>(lara + o)); };
        auto pick = [&](uint32_t flags, uint32_t first) {
            uint8_t f = peek<uint8_t>(lara + flags);
            return ammo(first + (f & 0x10 ? 2 : f & 0x20 ? 4 : 0));
        };
        s.ammo[1] = ammo(0x190);
        s.ammo[2] = ammo(0x194);
        s.ammo[3] = ammo(0x192);
        int shells = ammo(peek<uint8_t>(lara + 0x162) & 0x10 ? 0x198 : 0x196);
        s.ammo[4] = shells < 0 ? -1 : shells / 6;
        s.ammo[5] = pick(0x165, 0x19c);
        s.ammo[6] = pick(0x163, 0x1a2);
    } else if (game == 5) {
        // 5 is the HK (one ammo type); 6 the grappling gun or crossbow.
        auto ammo = [&](uint32_t o) { return int(peek<int16_t>(lara + o)); };
        s.ammo[1] = ammo(0x190);
        s.ammo[2] = ammo(0x194);
        s.ammo[3] = ammo(0x192);
        int shells = ammo(peek<uint8_t>(lara + 0x162) & 0x10 ? 0x198 : 0x196);
        s.ammo[4] = shells < 0 ? -1 : shells / 6;
        s.ammo[5] = ammo(0x19a);
        s.ammo[6] = ammo(peek<uint8_t>(lara + 0x163) & 0x10 ? 0x1a4 : 0x1a2);
    }
    return s;
}

// Level statistics as the remaster's statistics screen shows them (tomb4/5.dll share that code). timer = frames
// since the level started (30 per second); block = distance (/419 = metres), ammo used, -, pickups, kills (16 bit),
// secrets (8 bit), health packs used (8 bit), ..., +0x48 flags (0x800 = the other pickup/vessel totals), +0x4C
// vessels broken (TR4).
struct StatsIV {
    const char* module;
    uint32_t timer, block;
};
constexpr StatsIV kStatsIV[] = {{"tomb4.dll", 0x66100c, 0x68f390}, {"tomb5.dll", 0x65ab18, 0x65edd0}};

LevelStats readStatsIV(int game) {
    LevelStats st;
    if (!readLaraStatusIV(game).inLevel) return st;
    const StatsIV& p = kStatsIV[game - 4];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m) return st;
    uint64_t b = m->base + p.block;
    st.valid = true;
    st.timer = int(peek<uint32_t>(m->base + p.timer));
    st.distance = int(peek<uint32_t>(b));
    st.ammoUsed = int(peek<uint32_t>(b + 0x04));
    st.hits = -1;
    st.pickups = int(peek<uint32_t>(b + 0x0c));
    st.kills = peek<uint16_t>(b + 0x10);
    st.secrets = peek<uint8_t>(b + 0x12);
    st.mediHalves = peek<uint8_t>(b + 0x13) * 2;
    bool alt = peek<uint32_t>(b + 0x48) & 0x800;
    if (game == 5) {
        st.secretsTotal = 36;
        st.pickupsTotal = 239;
    } else {
        st.secretsTotal = peek<uint8_t>(m->base + kProfilesIV[0].level) >= 0x27 ? 2 : 70;
        st.pickupsTotal = alt ? 589 : 568;
        st.vessels = int(peek<uint32_t>(b + 0x4c));
        st.vesselsTotal = alt ? 169 : 170;
    }
    return st;
}

// Inventory (TR4, TR5). The game rebuilds its item ring from Lara's fields each time it opens (tomb4.dll 0x6aa40,
// tomb5.dll 0x6a970); the
// same rules are applied here, so the list is current without opening the ring. Item ids index the inventory object
// table (20-byte entries: object, ..., text id at +14); the level script writes the per-level text ids of puzzle,
// key, pickup and quest items into that table, and the text id indexes the game's string table.
struct InventoryIVProfile {
    const char* module;
    uint32_t objects;     // inventory object table
    uint32_t objectNames; // char* per object number
    uint32_t strings;     // char* per text id
    uint32_t restricted;  // byte, bit 0: the ring shows no weapons (set by some levels)
    int16_t placeholderText; // text id of items the level script gives no name
    uint32_t statsBlock;  // level statistics (+0x13: health packs used)
    // s32 object number the inventory hands to Lara ("Use" on a key or puzzle item), -1 for none. Keyholes and
    // puzzle holes take it while Lara stands at them; otherwise the game says "no" and clears it.
    uint32_t chosen;
};
constexpr InventoryIVProfile kInventoryIV[] = {{"tomb4.dll", 0x1b6e50, 0x12b870, 0x492840, 0x6610dc, 117, 0x68f390, 0x1b6e38},
                                               {"tomb5.dll", 0x1b20d0, 0x127490, 0x48d460, 0x65abac, 117, 0x65edd0, 0x1b19e4}};
constexpr int kInventoryIds[] = {0x76, 0x5f};

std::string cstr(uint64_t p, size_t max = 64) {
    char buf[96] = {};
    if (!p || !safeRead(p, buf, std::min(max, sizeof buf - 1))) return {};
    return std::string(buf, strnlen(buf, sizeof buf - 1));
}

// Model of an inventory object: the level's DATA/<level>.MAP names per-level variants (PUZZLE_ITEM1=PUZZLE_ITEM1_SECRET);
// shared ones are EXTRA_/EXTRA4_/EXTRA5_<name>.TRM.
std::string modelForIV(int game, const std::string& name) {
    namespace fs = std::filesystem;
    static std::mutex mu;
    static std::map<std::string, std::map<std::string, std::string>> maps;
    static std::map<std::string, bool> exists;
    std::string level;
    {
        std::lock_guard g(gFilesMu);
        level = gLevelFile[game];
    }
    const std::string root = xrt::win32::paths().root + "/" + std::to_string(game);
    std::lock_guard g(mu);
    std::string mapped;
    if (!level.empty()) {
        std::string stem = fs::path(level).stem().string();
        auto it = maps.find(stem);
        if (it == maps.end()) {
            std::map<std::string, std::string> kv;
            std::ifstream in(root + "/DATA/" + stem + ".MAP");
            std::string line;
            while (std::getline(in, line)) {
                while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
                size_t eq = line.find('=');
                if (eq != std::string::npos) kv[upper(line.substr(0, eq))] = upper(line.substr(eq + 1));
            }
            it = maps.emplace(stem, std::move(kv)).first;
        }
        auto m = it->second.find(name);
        if (m != it->second.end()) {
            if (m->second == "DUMMY") return {};
            mapped = m->second;
        }
    }
    // EXTRA_ models are shared and kept in 4/ITEM; EXTRA4_ / EXTRA5_ ones in the game's own folder.
    const std::string own = std::to_string(game);
    const std::pair<std::string, std::string> candidates[] = {
        {own, mapped}, {own, name}, {own, "EXTRA" + own + "_" + name}, {"4", "EXTRA_" + name}};
    for (const auto& [dir, file] : candidates) {
        if (file.empty()) continue;
        std::string rel = dir + "/ITEM/" + file + ".TRM";
        auto e = exists.find(rel);
        if (e == exists.end()) {
            std::error_code ec;
            e = exists.emplace(rel, fs::exists(xrt::win32::paths().root + "/" + rel, ec)).first;
        }
        if (e->second) return rel;
    }
    return {};
}

// Weapons with several ammo types: Lara's "carried" byte holds the chosen type in bits 3-5 (8, 0x10, 0x20).
struct AmmoTypesIV {
    int game, weapon;  // inventory id of the weapon
    uint32_t carried;  // Lara offset of the weapon's byte
    int n;
    uint32_t counts[3]; // Lara offsets of the counts
    int ammoIds[3];     // inventory ids of the ammo (for the game's names)
    bool boxes;         // shotgun: shells, shown in boxes of 6
};
constexpr AmmoTypesIV kAmmoTypesIV[] = {
    {4, 2, 0x162, 2, {0x196, 0x198}, {8, 9}, true},
    {4, 5, 0x163, 3, {0x1a2, 0x1a4, 0x1a6}, {0xd, 0xe, 0xf}, false},
    {4, 6, 0x163, 3, {0x1a2, 0x1a4, 0x1a6}, {0xd, 0xe, 0xf}, false},
    {4, 7, 0x165, 3, {0x19c, 0x19e, 0x1a0}, {0xa, 0xb, 0xc}, false},
    {5, 2, 0x162, 2, {0x196, 0x198}, {8, 9}, true},
};
const AmmoTypesIV* ammoTypesIV(int game, int weapon) {
    for (const AmmoTypesIV& a : kAmmoTypesIV)
        if (a.game == game && a.weapon == weapon) return &a;
    return nullptr;
}

std::vector<InventoryItem> readInventoryIV(int game) {
    std::vector<InventoryItem> out;
    if ((game != 4 && game != 5) || !readLaraStatusIV(game).inLevel) return out;
    const InventoryIVProfile& p = kInventoryIV[game - 4];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m) return out;
    const uint64_t lara = m->base + kProfilesIV[game - 4].lara;
    auto u8 = [&](uint32_t o) { return peek<uint8_t>(lara + o); };
    auto s8 = [&](uint32_t o) { return int(peek<int8_t>(lara + o)); };
    auto u16 = [&](uint32_t o) { return peek<uint16_t>(lara + o); };
    auto s16 = [&](uint32_t o) { return int(peek<int16_t>(lara + o)); };
    std::vector<std::pair<int, int>> ids; // inventory id, quantity
    auto add = [&](int id, int qty) { ids.push_back({id, qty}); };
    auto boxes = [&](uint32_t o) { return s16(o) == -1 ? -1 : s16(o) / 6; };
    auto bits = [&](uint32_t o, int n, int first) {
        for (int i = 0; i < n; ++i)
            if (u16(o) >> i & 1) add(first + i, 0);
    };
    if (game == 4) {
        if (!(peek<uint8_t>(m->base + p.restricted) & 1)) {
            if (u8(0x160) & 1) add(1, 0);
            if (u8(0x161) & 1) add(0, 0);
            else if (s16(0x192)) add(0x11, s16(0x192));
            if (u8(0x166) & 1) add(u8(0x166) & 4 ? 4 : 3, 0);
            else if (s16(0x194)) add(0x10, s16(0x194));
            if (u8(0x162) & 1) add(2, 0);
            else {
                if (s16(0x196)) add(8, boxes(0x196));
                if (s16(0x198)) add(9, boxes(0x198));
            }
            if (u8(0x165) & 1) add(7, 0);
            else
                for (int i = 0; i < 3; ++i)
                    if (s16(0x19c + i * 2)) add(0xa + i, s16(0x19c + i * 2));
            if (u8(0x163) & 1) add(u8(0x163) & 4 ? 6 : 5, 0);
            else
                for (int i = 0; i < 3; ++i)
                    if (s16(0x1a2 + i * 2)) add(0xd + i, s16(0x1a2 + i * 2));
            if (u8(0x167)) add(0x13, 0);
            if (u8(0x168)) add(0x16, 0);
            if (s16(0x18e)) add(0x17, s16(0x18e));
        }
        if (s16(0x18a)) add(0x15, s16(0x18a));
        if (s16(0x18c)) add(0x14, s16(0x18c));
        if (int c = s8(0x16b)) add(0x19 + c, 0);
        if (int c = s8(0x16c)) add(0x1d + c, 0);
        if (u8(0x169)) add(0x6f, 0);
        uint8_t beetle = u8(0x16a);
        if (beetle & 1) add(0x70, 0);
        if (beetle & 2) add(0x72, 0);
        if (beetle & 4) add(0x71, 0);
        for (int i = 0; i < 12; ++i)
            if (int c = u8(0x173 + i)) add(0x24 + i, c);
        bits(0x17e, 16, 0x30);
        bits(0x180, 12, 0x40);
        bits(0x182, 16, 0x4c);
        bits(0x184, 4, 0x5c);
        bits(0x186, 8, 0x60);
        bits(0x188, 6, 0x68);
        for (int i = 0; i < 3; ++i)
            if (u8(0x16d + i)) add(0x73 + i, 0);
    } else {
        // TR5: the HK takes the grenade gun's place; levels 11-14 (the Red Alert levels) carry the crossbow, the
        // others the grappling gun, on the same Lara byte.
        bool crossbowLevels = uint8_t(peek<uint8_t>(m->base + kProfilesIV[1].level) - 11) <= 3;
        if (!(peek<uint8_t>(m->base + p.restricted) & 1)) {
            if (u8(0x160) & 1) add(1, 0);
            if (u8(0x161) & 1) add(0, 0);
            else if (s16(0x192)) add(0x11, s16(0x192));
            if (u8(0x166) & 1) add(u8(0x166) & 4 ? 4 : 3, 0);
            else if (s16(0x194)) add(0x10, s16(0x194));
            if (u8(0x162) & 1) add(2, 0);
            else {
                if (s16(0x196)) add(8, boxes(0x196));
                if (s16(0x198)) add(9, boxes(0x198));
            }
            if (u8(0x164) & 1) add(7, 0);
            else if (s16(0x19a)) add(0xd, s16(0x19a));
            if (u8(0x163) & 1) add(crossbowLevels ? 0x5b : u8(0x163) & 4 ? 6 : 5, 0);
            else if (crossbowLevels) {
                if (s16(0x1a2)) add(0x5c, s16(0x1a2));
            } else {
                if (s16(0x1a2)) add(0xe, s16(0x1a2));
                if (s16(0x1a4)) add(0xf, s16(0x1a4));
            }
            if (u8(0x167)) add(0x13, 0);
            if (u8(0x168)) add(0x16, 0);
            if (s16(0x18e)) add(0x17, s16(0x18e));
        }
        if (s16(0x18a)) add(0x15, s16(0x18a));
        if (s16(0x18c)) add(0x14, s16(0x18c));
        if (u8(0x169)) add(0x56, 0);
        for (int i = 0; i < 8; ++i)
            if (int c = u8(0x172 + i)) add(0x19 + i, c);
        bits(0x17e, 16, 0x21);
        bits(0x180, 8, 0x31);
        bits(0x182, 16, 0x39);
        bits(0x184, 3, 0x49);
        bits(0x186, 8, 0x4d);
        for (int i = 0; i < 3; ++i)
            if (u8(0x16d + i)) add(0x57 + i, 0);
        if (u8(0x170) == 2) add(0x5a, 0);
        if (u8(0x170) == 1) add(0x5d, 0);
        if (u8(0x171)) add(0x5e, 0);
    }

    std::string levelPath;
    if (std::string rel = currentLevelFile(game); !rel.empty()) levelPath = xrt::win32::paths().root + "/" + rel;
    for (auto [id, qty] : ids) {
        if (id < 0 || id >= kInventoryIds[game - 4]) continue;
        uint64_t e = m->base + p.objects + uint64_t(id) * 20;
        int16_t object = peek<int16_t>(e);
        int16_t text = peek<int16_t>(e + 14);
        InventoryItem it;
        // Ring 1 holds the level's puzzle pieces, keys, pickups, quest items and tools; ring 0 weapons, ammo,
        // medipacks, flares, binoculars and the laser sight.
        it.ring = game == 4 ? (id >= 0x1a && id != 0x6e ? 1 : 0) : (id >= 0x19 && id != 0x5b && id != 0x5c ? 1 : 0);
        it.object = id;
        it.qty = qty;
        it.name = cstr(peek<uint64_t>(m->base + p.objectNames + uint64_t(uint16_t(object)) * 8));
        if (text >= 0 && text < 1024 && text != p.placeholderText) it.title = cstr(peek<uint64_t>(m->base + p.strings + uint64_t(text) * 8));
        it.model = modelForIV(game, it.name);
        it.hasRotation = true;
        it.objectNumber = object;
        if (!levelPath.empty()) objectFrameRotation(levelPath, game, uint32_t(object), it.frameRot);
        it.rotY = peek<int16_t>(e + 6);
        it.rotX = peek<int16_t>(e + 8);
        it.rotZ = peek<int16_t>(e + 10);
        if (const AmmoTypesIV* a = ammoTypesIV(game, id)) {
            uint8_t carried = u8(a->carried);
            it.ammoChosen = carried & 0x20 ? 2 : carried & 0x10 ? 1 : 0;
            for (int k = 0; k < a->n; ++k) {
                int count = a->boxes ? boxes(a->counts[k]) : s16(a->counts[k]);
                int16_t t = peek<int16_t>(m->base + p.objects + uint64_t(a->ammoIds[k]) * 20 + 14);
                std::string name = t >= 0 && t < 1024 && t != p.placeholderText ? cstr(peek<uint64_t>(m->base + p.strings + uint64_t(t) * 8)) : "";
                it.ammo.push_back({count, name});
            }
        }
        out.push_back(std::move(it));
    }
    return out;
}

// IV-VI saves: AppData/Roaming/TRX2/<id>/savegame.dat, a 0x2004-byte header, then per game (IV, V, VI) 32 slots of
// 0xA470 bytes, each the game's savegame block: +0 in use, +0x22C level timer, +0x26B level. Level names are the
// game's text 255 + level (only while that game runs).
std::vector<SaveSlot> readSaveSlotsIV(int game) {
    namespace fs = std::filesystem;
    std::vector<SaveSlot> out;
    constexpr size_t kHeader = 0x2004, kSlot = 0xa470;
    std::error_code ec;
    fs::path root = fs::path(xrt::win32::paths().writable) / "AppData" / "Roaming" / "TRX2";
    std::string path;
    for (auto& e : fs::directory_iterator(root, ec))
        if (e.is_directory() && fs::exists(e.path() / "savegame.dat")) path = (e.path() / "savegame.dat").string();
    if (path.empty()) return out;
    std::ifstream in(path, std::ios::binary);
    xrt::Module* m = game == xrt::currentGame() && game <= 5 ? xrt::Runtime::get().moduleByName(kInventoryIV[game - 4].module) : nullptr;
    for (int i = 0; i < 32; ++i) {
        SaveSlot sl;
        sl.slot = i;
        uint8_t b[0x270] = {};
        in.seekg(std::streamoff(kHeader + (size_t(game - 4) * 32 + size_t(i)) * kSlot));
        if (game == 6) {
            // VI: "TOMB" (empty slots are zero), save number at +0x118, the game's own slot text ("09 Derelict Apartment
            // Block - 00:14:41") at +0x120 and the play time in 1/60 s at +0x220.
            if (in.read(reinterpret_cast<char*>(b), sizeof b) && std::memcmp(b, "TOMB", 4) == 0 && b[0x120] >= '0' && b[0x120] <= '9') {
                sl.used = true;
                std::memcpy(&sl.number, b + 0x118, 4);
                uint32_t t;
                std::memcpy(&t, b + 0x220, 4);
                sl.timer = int(t / 2);
                std::string text(reinterpret_cast<const char*>(b + 0x120), strnlen(reinterpret_cast<const char*>(b + 0x120), 0x100));
                size_t dash = text.rfind(" - ");
                if (dash != std::string::npos) text.resize(dash);
                size_t sp = text.find(' ');
                if (sp != std::string::npos && sp > 0 && std::all_of(text.begin(), text.begin() + long(sp), ::isdigit)) text.erase(0, sp + 1);
                sl.levelName = text;
            }
            in.clear();
            out.push_back(sl);
            continue;
        }
        if (in.read(reinterpret_cast<char*>(b), sizeof b) && b[0] == 1) {
            sl.used = true;
            std::memcpy(&sl.timer, b + 0x22c, 4);
            sl.level = b[0x26b];
            if (m && sl.level > 0) sl.levelName = cstr(peek<uint64_t>(m->base + kInventoryIV[game - 4].strings + uint64_t(255 + sl.level) * 8));
        }
        in.clear();
        out.push_back(sl);
    }
    return out;
}

// Map (TR4, TR5): rooms are 0x130-byte records (x/y/z at +0x28, sector counts at +0x3C (z) / +0x3E (x), 12-byte
// sectors at +0x10 with the floor height byte at +9, first item at +0x64), items 0x24C8 bytes (object +0x10, state
// +0x12, room +0x1C, next item in the room +0x1E, flags +0x2C, option bits +0x30, item flags +0x38, position +0x60,
// yaw +0x6E).
struct MapIV {
    const char* module;
    uint32_t rooms, roomCount, items;
};
constexpr MapIV kMapIV[] = {{"tomb4.dll", 0x664f08, 0x661750, 0x69abe0}, {"tomb5.dll", 0x65eb68, 0x65b230, 0x66d0e8}};
constexpr uint32_t kRoomSizeIV = 0x130, kItemSizeIV = 0x24c8, kItemPosIV = 0x60;

MapState readMapStateIV(int game) {
    MapState st;
    if (!readLaraStatusIV(game).inLevel) return st;
    const MapIV& p = kMapIV[game - 4];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m) return st;
    uint64_t item = peek<uint64_t>(m->base + kProfilesIV[game - 4].lara + kLaraItemIV);
    if (!item || !peek<uint64_t>(m->base + p.rooms)) return st;
    st.roomCount = peek<int16_t>(m->base + p.roomCount);
    st.room = peek<int16_t>(item + kItemRoom);
    if (st.roomCount <= 0 || st.roomCount > 2048 || st.room < 0 || st.room >= st.roomCount) return st;
    st.valid = true;
    st.level = peek<uint8_t>(m->base + kProfilesIV[game - 4].level);
    st.x = peek<int32_t>(item + kItemPosIV);
    st.y = peek<int32_t>(item + kItemPosIV + 4);
    st.z = peek<int32_t>(item + kItemPosIV + 8);
    st.yaw = peek<int16_t>(item + kItemPosIV + 0xe);
    return st;
}

std::vector<int> readRoomIV(int game, int room) {
    std::vector<int> out;
    const MapIV& p = kMapIV[game - 4];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m) return out;
    uint64_t rooms = peek<uint64_t>(m->base + p.rooms);
    int count = peek<int16_t>(m->base + p.roomCount);
    if (!rooms || room < 0 || room >= count) return out;
    uint64_t r = rooms + uint64_t(room) * kRoomSizeIV;
    uint64_t floor = peek<uint64_t>(r + 0x10);
    int zs = peek<int16_t>(r + 0x3c), xs = peek<int16_t>(r + 0x3e);
    if (!floor || zs <= 0 || xs <= 0 || zs > 256 || xs > 256) return out;
    out = {peek<int32_t>(r + 0x28), peek<int32_t>(r + 0x2c), peek<int32_t>(r + 0x30), xs, zs};
    out.reserve(5 + size_t(xs * zs));
    for (int xi = 0; xi < xs; ++xi)
        for (int zi = 0; zi < zs; ++zi) {
            int8_t h = peek<int8_t>(floor + uint64_t(zi + xi * zs) * kSectorSize + 9);
            out.push_back(h == -127 ? INT32_MIN : int(h) * 256);
        }
    return out;
}

// Rooms swapped out by a flip map stay in the array: the active one sits at the base index, its alternate is
// named by +0x68 and skipped. The sector pointers change when a flip map toggles, so they feed the key.
std::vector<int> inactiveFlipRooms(uint64_t rooms, int count) {
    std::vector<int> out;
    for (int i = 0; i < count; ++i) {
        int16_t alt = peek<int16_t>(rooms + uint64_t(i) * kRoomSizeIV + 0x68);
        if (alt >= 0 && alt < count) out.push_back(alt);
    }
    return out;
}

std::vector<MapItem> readMapItemsIV(int game) {
    std::vector<MapItem> out;
    if (!readLaraStatusIV(game).inLevel) return out;
    const MapIV& p = kMapIV[game - 4];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m) return out;
    uint64_t items = peek<uint64_t>(m->base + p.items);
    uint64_t roomBase = peek<uint64_t>(m->base + p.rooms);
    int rooms = peek<int16_t>(m->base + p.roomCount);
    if (!items || !roomBase || rooms <= 0 || rooms > 2048) return out;
    // Items still in the level are linked from their room; picked-up ones are taken out of those lists.
    constexpr int kMaxItems = 512;
    std::vector<bool> present(size_t(kMaxItems), false);
    for (int r = 0; r < rooms; ++r) {
        int n = peek<int16_t>(roomBase + uint64_t(r) * kRoomSizeIV + 0x64);
        for (int guard = 0; n >= 0 && n < kMaxItems && guard < kMaxItems; ++guard) {
            if (present[size_t(n)]) break;
            present[size_t(n)] = true;
            n = peek<int16_t>(items + uint64_t(n) * kItemSizeIV + 0x1e);
        }
    }
    const uint32_t names = kInventoryIV[game - 4].objectNames;
    for (int i = 0; i < kMaxItems; ++i) {
        if (!present[size_t(i)]) continue;
        uint64_t it = items + uint64_t(i) * kItemSizeIV;
        MapItem mi;
        mi.object = peek<int16_t>(it + 0x10);
        mi.room = peek<int16_t>(it + kItemRoom);
        if (mi.object < 0 || mi.object > 600 || mi.room < 0 || mi.room >= rooms) continue;
        mi.name = cstr(peek<uint64_t>(m->base + names + uint64_t(mi.object) * 8));
        const std::string& n = mi.name;
        auto starts = [&](const char* pre) { return n.rfind(pre, 0) == 0; };
        if (starts("DOOR_TYPE") || starts("TRAPDOOR") || starts("FLOOR_TRAPDOOR") || starts("CEILING_TRAPDOOR") || starts("UNDERWATER_DOOR") ||
            starts("DOUBLE_DOORS") || starts("SEQUENCE_DOOR") || starts("SLIDING_DOOR"))
            mi.kind = 1;
        else if (starts("KEY_HOLE")) mi.kind = 2;
        else if (starts("PUZZLE_HOLE")) mi.kind = 3;
        else if (n.find("SWITCH") != std::string::npos || starts("LEVER") || starts("PULLEY")) mi.kind = 4;
        else if (starts("KEY_ITEM") || starts("PUZZLE_ITEM") || starts("PICKUP_ITEM") || starts("QUEST_ITEM") || starts("EXAMINE") ||
                 starts("CROWBAR_ITEM") || starts("CLOCKWORK_BEETLE") || starts("WATERSKIN") || starts("WET_CLOTH") || starts("BOTTLE"))
            mi.kind = 6;
        else if (n.size() > 5 && n.compare(n.size() - 5, 5, "_ITEM") == 0) mi.kind = 5;
        else continue;
        // Pickups with option bits 0xC0 (+0x30) stay in their room when taken: the game only hides them, setting
        // the "triggered" flag (0x20 at +0x2C) and the fourth item flag (+0x3E) to 1.
        if (mi.kind >= 5 && (peek<uint16_t>(it + 0x30) & 0xc0) && (peek<uint16_t>(it + 0x2c) & 0x20) && peek<int16_t>(it + 0x3e) == 1)
            continue;
        mi.state = peek<int16_t>(it + 0x12);
        mi.x = peek<int32_t>(it + kItemPosIV);
        mi.y = peek<int32_t>(it + kItemPosIV + 4);
        mi.z = peek<int32_t>(it + kItemPosIV + 8);
        out.push_back(std::move(mi));
    }
    return out;
}

// Using an item from the lower screen, applied on the game thread (from the input hook), as the game's own
// "use" does: medipacks heal 500 / 1000 up to 1000 and count as a health pack used; weapons are requested and,
// when the hands are free, drawn.
std::atomic<int> gUseIV{-1};
std::atomic<uint64_t> gInjectIV{0};     // input bits to press once (TR4/TR5 pressed-this-frame word)
std::atomic<uint64_t> gInjectHeldIV{0}; // input bits to hold for one frame
std::atomic<int> gQuickIV{0};           // 1 quick save, 2 quick load
constexpr uint32_t kQuickSaveOption = 1u << 21; // host +0x9E4
constexpr uint64_t kKeySave = 1ull << 22, kKeyLoad = 1ull << 23;
constexpr int kHolsterIV = -2;
constexpr int kAmmoChoiceIV = 0x10000; // + weapon * 16 + ammo type
constexpr uint64_t kKeyFlare = 1ull << 19;
// Binoculars (the game's inventory "use"): gates that must be clear, then the busy flag, the zoom range and the
// camera FOV (remastered graphics).
struct BinocularsIV {
    uint32_t zeroGates[3], byteGate, cameraType, busy, range, fov, clear[2], held, host;
};
constexpr BinocularsIV kBinocularsIV[] = {
    {{0x1bc0e8, 0x1bc11c, 0}, 0, 0x664da0, 0x6132f2, 0x1bc18c, 0x664e10, {0x664e04, 0x664e0c}, 0x664e40, 0x664e48},
    {{0x1b6b00, 0x1b6b60, 0}, 0x1b6af7, 0x66d040, 0x610732, 0x1b6bd8, 0x65aaf0, {0x65aae4, 0x65aaec}, 0x65ab80, 0x66d0e0},
};

void applyUseIV(int game, uint64_t base) {
    int id = gUseIV.exchange(-1);
    if (id == -1 || (game != 4 && game != 5) || !readLaraStatusIV(game).inLevel) return;
    const InventoryIVProfile& p = kInventoryIV[game - 4];
    const uint64_t lara = base + kProfilesIV[game - 4].lara;
    if (id >= kAmmoChoiceIV) {
        const AmmoTypesIV* a = ammoTypesIV(game, (id - kAmmoChoiceIV) >> 4);
        int k = (id - kAmmoChoiceIV) & 15;
        if (!a || k >= a->n) return;
        auto* carried = reinterpret_cast<uint8_t*>(lara + a->carried);
        *carried = uint8_t((*carried & ~0x38) | (8 << k));
        return;
    }
    if (id == 0x17) { // flares: the game lights one on its flare key
        gInjectHeldIV |= kKeyFlare;
        return;
    }
    if (id == 0x16) { // binoculars, as the game's own inventory does
        const BinocularsIV& b = kBinocularsIV[game - 4];
        uint64_t item = peek<uint64_t>(lara + kLaraItemIV);
        bool standing = peek<int16_t>(item + 0x12) == 2 && peek<int16_t>(item + 0x18) == 0x67;
        bool crouched = (peek<uint32_t>(lara + 0x44) & 0x8000) && !(peek<uint64_t>(base + b.held) & 0x2000000);
        for (uint32_t g : b.zeroGates)
            if (g && peek<uint32_t>(base + g)) return;
        if (b.byteGate && peek<uint8_t>(base + b.byteGate)) return;
        if ((!standing && !crouched) || peek<uint32_t>(base + b.cameraType) == 5) return;
        *reinterpret_cast<uint8_t*>(base + b.busy) = 1;
        *reinterpret_cast<uint32_t*>(base + b.range) = 0x80;
        auto* status = reinterpret_cast<int16_t*>(lara + kGunStatus);
        if (*status) *status = 3;
        uint64_t host = peek<uint64_t>(base + b.host);
        if (host && (peek<uint32_t>(host + 0x9e4) & 2)) *reinterpret_cast<uint16_t*>(base + b.fov) = 0x71c;
        *reinterpret_cast<uint32_t*>(base + b.clear[0]) = 0;
        *reinterpret_cast<uint32_t*>(base + b.clear[1]) = 0;
        return;
    }
    if (id == kHolsterIV) {
        auto* status = reinterpret_cast<int16_t*>(lara + kGunStatus);
        if (*status == kGunReady) *status = kGunUndraw;
        return;
    }
    if (id == 0x14 || id == 0x15) {
        auto* count = reinterpret_cast<int16_t*>(lara + (id == 0x15 ? 0x18a : 0x18c));
        auto* hp = reinterpret_cast<int16_t*>(peek<uint64_t>(lara + kLaraItemIV) + kHitPoints);
        if (*count == 0 || *hp <= 0 || *hp >= 1000) return;
        if (*count != -1) --*count;
        *hp = int16_t(std::min(1000, *hp + (id == 0x15 ? 500 : 1000)));
        ++*reinterpret_cast<uint8_t*>(base + p.statsBlock + 0x13);
        return;
    }
    // Keys, puzzle items, pickups, quest items and tools: handed over as the game's inventory does.
    if (id >= 0 && id < kInventoryIds[game - 4] && (game == 4 ? id >= 0x1a && id != 0x6e : id >= 0x19 && id != 0x5b && id != 0x5c)) {
        int16_t object = peek<int16_t>(base + p.objects + uint64_t(id) * 20);
        *reinterpret_cast<int32_t*>(base + p.chosen) = object;
        return;
    }
    // Inventory id -> Lara's gun type (TR5: 7 is the HK, 0x5b the crossbow).
    static const std::pair<int, int16_t> kGuns[] = {{1, 1}, {3, 2}, {4, 2}, {0, 3}, {2, 4}, {7, 5}, {5, 6}, {6, 6}, {0x5b, 6}};
    for (auto [item, type] : kGuns) {
        if (item != id) continue;
        auto* status = reinterpret_cast<int16_t*>(lara + kGunStatus);
        auto* request = reinterpret_cast<int16_t*>(lara + 0x06);
        *request = type;
        if (*status == 0 && peek<int16_t>(lara + kGunType) == type) *status = 2; // draw
        return;
    }
}

LaraStatus readLaraStatus() {
    LaraStatus s;
    int game = xrt::currentGame();
    if (game == 4 || game == 5) return readLaraStatusIV(game);
    if (game == 6) return readLaraStatusVI();
    if (game < 1 || game > 3) {
        // Game selection and TR6: the graphics mode still comes from the host's settings in the exe.
        s.modern = hostGraphicsIV(game);
        return s;
    }
    s.game = game;
    const Profile& p = kProfiles[game];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m) return s;
    uint64_t lara = m->base + p.lara;
    if (uint64_t host = peek<uint64_t>(m->base + p.hostPtr)) s.modern = peek<uint8_t>(host + kHostGraphics) & 1;
    uint64_t item = peek<uint64_t>(lara + kLaraItem);
    if (!item || !m->image) return s;
    int16_t hp = peek<int16_t>(item + kHitPoints);
    if (hp < -2000 || hp > 30000) return s;
    s.inLevel = true;
    s.health = hp;
    s.air = peek<int16_t>(lara + kAir);
    s.airMax = s.air > 1800 ? 2700 : 1800;
    s.sprint = p.hasSprint ? peek<int16_t>(lara + kSprint) : -1;
    s.gunType = peek<int16_t>(lara + kGunType);
    s.gunStatus = peek<int16_t>(lara + kGunStatus);
    for (int t = 1; t <= 8; ++t) {
        int off = p.ammoSlots[t];
        if (off < 0) {
            s.ammo[t] = -1;
            continue;
        }
        int32_t a = peek<int32_t>(lara + uint32_t(off));
        if (t == 1) a = -2;
        else if (t == 4) a /= 6;
        s.ammo[t] = a;
    }
    return s;
}


// Photo mode, TR4 and TR5 (photomode.c in tomb4/5.dll, build 19923088; found with XRT_DUMP in the macOS harness
// and ported to TR5 by code pattern, both DLLs share the code and the option table).
// host = pointer to the exe's shared state: host+0x51C = photo mode active, host+0x520 = photo menu shown.
// options = the option records, eight per menu page, record = page * 8 + item (7 dwords each: id, type, flag,
// value, step, min, max; type 0/1 slider, 2/3 choice, 4/5 button, 6 checkbox). page/item = the menu's cursor.
// input = the game's input routine; it writes the keys newly pressed this frame (64 bit) to pressed. The app works
// the photo menu only by adding keys to that word after the routine ran, so the game's own menu code does
// everything (opening, page and item changes, value steps, redrawing its texts).
namespace {

struct PhotoIV {
    const char* module;
    uint32_t host, options, page, item, input, pressed;
    uint32_t held;     // input word of the keys held this frame
    uint32_t saveGate; // word: frames until the game takes save / load input again (non-zero after loads, fades)
    uint32_t saveSlot; // function writing the savegame to a slot (ecx); the quick save passes 0
};
constexpr PhotoIV kPhotoIV[] = {
    {"tomb4.dll", 0x664e48, 0x1b9f70, 0x28163c, 0x281574, 0xa29a0, 0x661020, 0x664e40, 0x1bc108, 0xa62b0},
    {"tomb5.dll", 0x66d0e0, 0x1b4910, 0x1f3cb8, 0x1f375c, 0x9b390, 0x65ab30, 0x65ab80, 0x1b6b48, 0x9ef90},
};
// tomb456.exe: the host function returning a slot's data (ecx = slot of the running game); the quick load asks for
// slot 0 (once to check it, once to load it).
constexpr const char* kHostModule = "tomb456.exe";
constexpr uint32_t kHostObjectRva = 0x585580;
constexpr uint32_t kHostSlotData = 0x11b0;
constexpr uint32_t kHostPhotoActiveIV = 0x51c;
constexpr uint32_t kHostPhotoMenuShown = 0x520;
constexpr int kPhotoRecords = 32;
constexpr uint64_t kKeyPhoto = 1ull << 15, kKeySelect = 1ull << 20, kKeyBack = 1ull << 21, kKeyUp = 1ull << 28,
                   kKeyDown = 1ull << 29, kKeyLeft = 1ull << 30, kKeyRight = 1ull << 31, kKeyPrevPage = 1ull << 32,
                   kKeyNextPage = 1ull << 33;

struct PhotoStepIV {
    int record = -1, value = 0, frames = 0;
};
std::mutex gPhotoMuIV;
PhotoStepIV gPhotoStepIV;
std::atomic<int> gPhotoRequestIV{-1}; // 1 = open photo mode, 0 = leave it
std::atomic<int> gPhotoCaptureIV{0};  // 1 = hide the menu for a screenshot, 2 = hidden by the app, 3 = show again
xrt::HostFn gPhotoInputOrig[2] = {};
uint64_t gPhotoHookedBase[2] = {};
xrt::HostFn gSaveSlotOrig[2] = {};
xrt::HostFn gHostSlotOrig = nullptr;
uint64_t gHostSlotHookedBase = 0;
std::atomic<int> gSaveSlotIV{-1}; // slot for the next quick save
std::atomic<int> gLoadSlotIV{-1}; // slot for the pending quick load
std::atomic<int> gLoadCallsIV{0};
// Loading from the title or the game-over menu: both load the slot the load list's function returns (the title menu
// shows the list in its state 2), so the list function answers with the requested slot.
struct TitleLoadIV {
    uint32_t state, list;
};
constexpr TitleLoadIV kTitleLoadIV[] = {{0x1bc13c, 0xd99e0}, {0x1b6b80, 0xe6aa0}};
std::atomic<int> gTitleSlotIV{-1};

template <int I> void saveSlotHook(xrt::CpuState* s) {
    int slot = gSaveSlotIV.exchange(-1);
    if (slot >= 0 && s->gpr[xlate::RCX] == 0) s->gpr[xlate::RCX] = uint64_t(slot);
    gSaveSlotOrig[I](s);
}

void hostSlotHook(xrt::CpuState* s) {
    int slot = gLoadSlotIV.load();
    if (slot >= 0 && uint32_t(s->gpr[xlate::RCX]) == 0) {
        s->gpr[xlate::RCX] = uint64_t(slot);
        if (++gLoadCallsIV >= 2) gLoadSlotIV = -1;
    }
    gHostSlotOrig(s);
}

const PhotoIV* photoProfile(int game) { return game == 4 || game == 5 ? &kPhotoIV[game - 4] : nullptr; }

uint64_t photoHost(const PhotoIV& p, uint64_t base) { return peek<uint64_t>(base + p.host); }

const int32_t* photoRecord(const PhotoIV& p, uint64_t base, int r) {
    return reinterpret_cast<const int32_t*>(base + p.options + uint64_t(r) * 0x1c);
}

// Keys that move the menu one step towards the requested value of one record (one key per frame).
uint64_t photoStepKeys(const PhotoIV& p, uint64_t base, uint64_t host) {
    std::lock_guard g(gPhotoMuIV);
    PhotoStepIV& t = gPhotoStepIV;
    if (t.record < 0) return 0;
    const int32_t* rec = photoRecord(p, base, t.record);
    if (rec[3] == t.value || ++t.frames > 600) {
        t.record = -1;
        return 0;
    }
    if (peek<uint32_t>(host + kHostPhotoMenuShown) != 1) return kKeySelect; // the menu was hidden: show it again
    int page = peek<int32_t>(base + p.page), item = peek<int32_t>(base + p.item);
    int wantPage = t.record / 8, wantItem = t.record % 8;
    if (page != wantPage) return page < wantPage ? kKeyNextPage : kKeyPrevPage;
    if (item != wantItem) return item < wantItem ? kKeyDown : kKeyUp;
    if (rec[1] == 6) return kKeySelect;
    if (std::abs(t.value - rec[3]) < std::max(1, rec[4])) {
        t.record = -1; // not reachable in whole steps
        return 0;
    }
    return t.value > rec[3] ? kKeyRight : kKeyLeft;
}

template <int I> void photoInputHook(xrt::CpuState* s) {
    gPhotoInputOrig[I](s);
    const PhotoIV& p = kPhotoIV[I];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m) return;
    uint64_t host = photoHost(p, m->base);
    if (!host) return;
    bool active = peek<uint32_t>(host + kHostPhotoActiveIV) != 0;
    if (!active) applyUseIV(I + 4, m->base);
    uint64_t keys = 0;
    int request = gPhotoRequestIV.exchange(-1);
    if (request == 1 && !active) keys = kKeyPhoto;
    else if (request == 0 && active) keys = kKeyBack;
    else if (active) {
        auto* shown = reinterpret_cast<uint32_t*>(host + kHostPhotoMenuShown);
        int capture = gPhotoCaptureIV.load();
        if (capture == 1) {
            gPhotoCaptureIV = *shown == 1 ? 2 : 0;
            if (*shown == 1) *shown = 0;
        } else if (capture == 3) {
            gPhotoCaptureIV = 0;
            *shown = 1;
        } else if (capture == 0) {
            keys = photoStepKeys(p, m->base, host);
        }
    } else {
        gPhotoCaptureIV = 0;
    }
    // Loading from the title or after Lara died goes through the game's load list (see kTitleLoadIV): the title
    // menu is put into its load list; the game-over menu (its first entry, "Load Game") is selected.
    const bool title = peek<uint8_t>(m->base + kProfilesIV[I].level) == 0;
    const LaraStatus lara = title ? LaraStatus{} : readLaraStatusIV(I + 4);
    const bool dead = lara.inLevel && lara.health <= 0;
    static int listFrames = 0;
    if (gQuickIV.load() == 2 && (title || dead)) {
        gQuickIV = 0;
        gTitleSlotIV = gLoadSlotIV.exchange(-1);
        listFrames = 0;
    }
    if (gTitleSlotIV.load() >= 0) {
        if (++listFrames > 60 * 30 || (lara.inLevel && !dead)) gTitleSlotIV = -1; // gave up, or loaded
        else if (title) *reinterpret_cast<uint32_t*>(m->base + kTitleLoadIV[I].state) = 2;
        else if (listFrames % 8 == 0) keys |= kKeySelect;
    }
    keys |= gInjectIV.exchange(0);
    if (keys) *reinterpret_cast<uint64_t*>(m->base + p.pressed) |= keys;
    if (uint64_t held = gInjectHeldIV.exchange(0)) *reinterpret_cast<uint64_t*>(m->base + p.held) |= held;
    // Quick save / load: the game does these on the save / load input when its quick-save option is on, so the
    // option is switched on for that frame and restored on the next.
    static int restoreQuick = -1;
    auto* opts = reinterpret_cast<uint32_t*>(host + 0x9e4);
    if (restoreQuick >= 0) {
        *opts = (*opts & ~kQuickSaveOption) | uint32_t(restoreQuick);
        restoreQuick = -1;
    }
    // The request waits until the game takes save / load input: in a level, the gate counter at zero and the
    // previous save's cool-down (host +0x870) over.
    int quick = gQuickIV.load();
    if (quick && !active && peek<uint16_t>(m->base + p.saveGate) == 0 && peek<uint32_t>(host + 0x870) == 0 &&
        peek<uint32_t>(host + 0x874) == 0 && lara.inLevel && !dead) {
        gQuickIV = 0;
        restoreQuick = int(*opts & kQuickSaveOption);
        *opts |= kQuickSaveOption;
        *reinterpret_cast<uint64_t*>(m->base + p.held) |= quick == 1 ? kKeySave : kKeyLoad;
    }
}

// The games' own health, air and sprint bars, hidden with "Hide the game's bars". Health and air go through small
// wrappers (normal, flashing and air bar); the sprint bar is drawn inline in DrawGameInfo through the shared bar
// drawers (remastered and classic), which other screens use too, so those skip only calls returning to the sprint
// bar's call sites.
// The photo menu's draw function (it draws only while photo mode is on and the menu shown; wrapper 3) is skipped
// while the lower screen's Photo tab is on: the tab shows the menu, and the game still reads it for input.
struct BarsIV {
    uint32_t wrappers[4];
    uint32_t drawers[2];
    uint32_t sprintReturns[2];
};
constexpr BarsIV kBarsIV[] = {
    {{0xc70e0, 0xc71a0, 0xc7250, 0xea2a0}, {0xc6ca0, 0xc6a20}, {0x3ceab, 0x3cf10}},
    {{0xbb530, 0xbb5f0, 0xbb6a0, 0xddc90}, {0xbb0f0, 0xbae70}, {0x3e057, 0x3e089}},
};
xrt::HostFn gBarOrigIV[2][7];
uint64_t gBarsHookedBase[2];

template <int I, int S> void barHookIV(xrt::CpuState* s) {
    if (S == 6) {
        int slot = gTitleSlotIV.exchange(-1);
        if (slot < 0) return gBarOrigIV[I][S](s);
        s->gpr[xlate::RAX] = uint64_t(uint32_t(slot));
        popReturn(s);
        return;
    }
    if (S == 3) {
        if (gPhotoMenuHidden) popReturn(s);
        else gBarOrigIV[I][S](s);
        return;
    }
    if (gHidden) {
        if (S < 3) {
            popReturn(s);
            return;
        }
        uint64_t ret = peek<uint64_t>(s->gpr[xlate::RSP]);
        for (uint32_t r : kBarsIV[I].sprintReturns)
            if (ret == gBarsHookedBase[I] + r) {
                popReturn(s);
                return;
            }
    }
    gBarOrigIV[I][S](s);
}

template <int I> xrt::HostFn barHookFor(int slot) {
    switch (slot) {
    case 0: return &barHookIV<I, 0>;
    case 1: return &barHookIV<I, 1>;
    case 2: return &barHookIV<I, 2>;
    case 3: return &barHookIV<I, 3>;
    case 4: return &barHookIV<I, 4>;
    case 5: return &barHookIV<I, 5>;
    default: return &barHookIV<I, 6>;
    }
}

void installBarHooksIV() {
    xrt::Runtime& rt = xrt::Runtime::get();
    for (int i = 0; i < 2; ++i) {
        const char* module = kPhotoIV[i].module;
        xrt::Module* m = rt.moduleByName(module);
        if (!m || gBarsHookedBase[i] == m->base) continue;
        const BarsIV& b = kBarsIV[i];
        uint32_t rvas[7] = {b.wrappers[0], b.wrappers[1], b.wrappers[2], b.wrappers[3], b.drawers[0], b.drawers[1], kTitleLoadIV[i].list};
        bool ok = true;
        for (int k = 0; k < 7 && ok; ++k) ok = (gBarOrigIV[i][k] = rt.lookup(m->base + rvas[k])) != nullptr;
        if (!ok) continue;
        gBarsHookedBase[i] = m->base;
        for (int k = 0; k < 7; ++k) rt.setHook(module, rvas[k], i == 0 ? barHookFor<0>(k) : barHookFor<1>(k));
    }
}

void installPhotoHooks() {
    xrt::Runtime& rt = xrt::Runtime::get();
    for (int i = 0; i < 2; ++i) {
        const PhotoIV& p = kPhotoIV[i];
        xrt::Module* m = rt.moduleByName(p.module);
        if (!m || gPhotoHookedBase[i] == m->base) continue;
        xrt::HostFn orig = rt.lookup(m->base + p.input);
        if (!orig) continue;
        gPhotoInputOrig[i] = orig;
        if (rt.setHook(p.module, p.input, i == 0 ? &photoInputHook<0> : &photoInputHook<1>)) gPhotoHookedBase[i] = m->base;
        if (xrt::HostFn save = rt.lookup(m->base + p.saveSlot)) {
            gSaveSlotOrig[i] = save;
            rt.setHook(p.module, p.saveSlot, i == 0 ? &saveSlotHook<0> : &saveSlotHook<1>);
        }
    }
    installBarHooksIV();
    xrt::Module* exe = rt.moduleByName(kHostModule);
    if (exe && gHostSlotHookedBase != exe->base) {
        if (xrt::HostFn orig = rt.lookup(exe->base + kHostSlotData)) {
            gHostSlotOrig = orig;
            if (rt.setHook(kHostModule, kHostSlotData, &hostSlotHook)) gHostSlotHookedBase = exe->base;
        }
    }
}

}

void installHooksIV() { installPhotoHooks(); }

void queueUseItemIV(int object) {
    gUseIV = object;
    installPhotoHooks();
}

void queueChooseAmmo(int weapon, int index) {
    int game = xrt::currentGame();
    if ((game != 4 && game != 5) || weapon < 0 || weapon >= 0x1000 || index < 0 || index > 2) return;
    queueUseItemIV(kAmmoChoiceIV + weapon * 16 + index);
}

void quickSaveIV(bool load, int slot) {
    if (slot < 0 || slot >= 32) return;
    if (load) {
        gLoadCallsIV = 0;
        gLoadSlotIV = slot;
    } else {
        gSaveSlotIV = slot;
    }
    gQuickIV = load ? 2 : 1;
    installPhotoHooks();
}

void pressGameKeysIV(uint64_t bits, bool held) {
    (held ? gInjectHeldIV : gInjectIV) |= bits;
    installPhotoHooks();
}

std::map<std::string, std::set<uint32_t>> hookRvasVI();

std::map<std::string, std::set<uint32_t>> photoHookRvas() {
    std::map<std::string, std::set<uint32_t>> out;
    for (const PhotoIV& p : kPhotoIV) {
        out[p.module].insert(p.input);
        out[p.module].insert(p.saveSlot);
    }
    for (int i = 0; i < 2; ++i) {
        const BarsIV& b = kBarsIV[i];
        out[kPhotoIV[i].module].insert(std::begin(b.wrappers), std::end(b.wrappers));
        out[kPhotoIV[i].module].insert(std::begin(b.drawers), std::end(b.drawers));
        out[kPhotoIV[i].module].insert(kTitleLoadIV[i].list);
    }
    out[kHostModule].insert(kHostSlotData);
    for (auto& [module, rvas] : hookRvasVI()) out[module].insert(rvas.begin(), rvas.end());
    return out;
}

bool photoActiveVI();
void photoModeVI(bool on);
void photoCaptureVI(bool on);
bool photoCaptureReadyVI();

bool photoModeActive() {
    if (xrt::currentGame() == 6) return photoActiveVI();
    const PhotoIV* p = photoProfile(xrt::currentGame());
    xrt::Module* m = p ? xrt::Runtime::get().moduleByName(p->module) : nullptr;
    if (!m || !m->image) return false;
    uint64_t host = photoHost(*p, m->base);
    return host && peek<uint32_t>(host + kHostPhotoActiveIV) != 0;
}

void queuePhotoMode(bool on) {
    if (xrt::currentGame() == 6) return photoModeVI(on);
    if (!photoProfile(xrt::currentGame())) return;
    installPhotoHooks();
    {
        std::lock_guard g(gPhotoMuIV);
        gPhotoStepIV.record = -1;
    }
    gPhotoRequestIV = on ? 1 : 0;
}

void queuePhotoSetVI(int option, int value);
std::vector<PhotoOption> readPhotoOptionsVI();

void queuePhotoSet(int option, int value) {
    if (xrt::currentGame() == 6) return queuePhotoSetVI(option, value);
    if (!photoProfile(xrt::currentGame()) || option < 0 || option >= kPhotoRecords) return;
    installPhotoHooks();
    std::lock_guard g(gPhotoMuIV);
    gPhotoStepIV = {option, value, 0};
}

std::vector<PhotoOption> readPhotoOptions() {
    if (xrt::currentGame() == 6) return readPhotoOptionsVI();
    std::vector<PhotoOption> out;
    const PhotoIV* p = photoProfile(xrt::currentGame());
    if (!p || !photoModeActive()) return out;
    xrt::Module* m = xrt::Runtime::get().moduleByName(p->module);
    if (!m) return out;
    for (int r = 0; r < kPhotoRecords; ++r) {
        const int32_t* rec = photoRecord(*p, m->base, r);
        if (rec[0] == 0 && rec[1] == 0 && rec[6] == 0) continue; // unused slot
        out.push_back({r, rec[0], rec[1], rec[3], rec[4], rec[5], rec[6]});
    }
    return out;
}

void setPhotoCapture(bool on) {
    if (xrt::currentGame() == 6) return photoCaptureVI(on);
    // Only with the menu on screen and the input hook in place (it does the hiding); otherwise capture at once.
    const PhotoIV* p = photoProfile(xrt::currentGame());
    xrt::Module* m = p ? xrt::Runtime::get().moduleByName(p->module) : nullptr;
    bool hooked = m && gPhotoHookedBase[p - kPhotoIV] == m->base;
    if (on) gPhotoCaptureIV = hooked && photoModeActive() ? 1 : 0;
    else if (gPhotoCaptureIV.load() == 2) gPhotoCaptureIV = 3;
    else gPhotoCaptureIV = 0;
}

bool photoCaptureReady() { return xrt::currentGame() == 6 ? photoCaptureReadyVI() : gPhotoCaptureIV.load() != 1; }

// Graphics mode: bit 0 of the host's option word (host+0x9E4; 1 = remastered, 0 = classic), -1 when unknown.
int hostGraphicsIV(int) {
    // The host object is a global of tomb456.exe (the games get a pointer to it); bit 0 of its option word.
    xrt::Module* exe = xrt::Runtime::get().moduleByName("tomb456.exe");
    if (!exe || !exe->image) return -1;
    return int(peek<uint32_t>(exe->base + kHostObjectRva + 0x9e4) & 1);
}

// The game's unlock flags (host+0x9E4); bit 29 = golden pistols for the photo mode.
uint32_t photoUnlockFlags() {
    const PhotoIV* p = photoProfile(xrt::currentGame());
    xrt::Module* m = p ? xrt::Runtime::get().moduleByName(p->module) : nullptr;
    uint64_t host = m && m->image ? photoHost(*p, m->base) : 0;
    return host ? peek<uint32_t>(host + 0x9e4) : 0;
}

std::string liveRoomsKey() {
    int game = xrt::currentGame();
    if (game != 4 && game != 5) return {};
    MapState st = readMapStateIV(game);
    if (!st.valid) return {};
    const MapIV& p = kMapIV[game - 4];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    uint64_t rooms = m ? peek<uint64_t>(m->base + p.rooms) : 0;
    if (!rooms) return {};
    uint64_t sig = 1469598103934665603ull;
    for (int i = 0; i < st.roomCount; ++i) sig = (sig ^ peek<uint64_t>(rooms + uint64_t(i) * kRoomSizeIV + 0x10)) * 1099511628211ull;
    return "live:" + std::to_string(game) + ":" + std::to_string(st.level) + ":" + std::to_string(st.roomCount) + ":" + std::to_string(sig);
}

std::vector<LiveRoom> readLiveRooms() {
    std::vector<LiveRoom> out;
    int game = xrt::currentGame();
    if (game != 4 && game != 5) return out;
    const MapIV& p = kMapIV[game - 4];
    xrt::Module* m = xrt::Runtime::get().moduleByName(p.module);
    if (!m) return out;
    uint64_t rooms = peek<uint64_t>(m->base + p.rooms);
    int count = peek<int16_t>(m->base + p.roomCount);
    if (!rooms || count <= 0 || count > 1024) return out;
    std::vector<int> skip = inactiveFlipRooms(rooms, count);
    for (int i = 0; i < count; ++i) {
        if (std::find(skip.begin(), skip.end(), i) != skip.end()) continue;
        uint64_t r = rooms + uint64_t(i) * kRoomSizeIV;
        uint64_t floor = peek<uint64_t>(r + 0x10);
        int zs = peek<int16_t>(r + 0x3c), xs = peek<int16_t>(r + 0x3e);
        if (!floor || zs <= 0 || xs <= 0 || zs > 256 || xs > 256) continue;
        LiveRoom lr;
        lr.index = i;
        lr.x = peek<int32_t>(r + 0x28);
        lr.z = peek<int32_t>(r + 0x30);
        lr.xs = xs;
        lr.zs = zs;
        lr.flags = peek<uint16_t>(r + 0x6c);
        size_t n = size_t(xs) * size_t(zs);
        std::vector<uint8_t> raw(n * kSectorSize);
        if (!safeRead(floor, raw.data(), raw.size())) continue;
        lr.floor.resize(n);
        lr.below.resize(n);
        for (size_t k = 0; k < n; ++k) {
            lr.below[k] = raw[k * kSectorSize + 8];
            lr.floor[k] = int8_t(raw[k * kSectorSize + 9]);
        }
        out.push_back(std::move(lr));
    }
    return out;
}

}

namespace thor {

// VI (tomb6.dll). Characters (Lara, Kurtis, the people in the level) are 0xF90-byte records in the dll's data with
// their life points (float, 100 = full) at +0xD64 and a pointer at +0xF88 to an object whose type at +8 is 1 for the
// player; the record count is just before them. The script's game state is 1 in gameplay (10 on the title, 2 in
// FMVs). The inventory: per character (Lara 0, Kurtis 1) 128 entries of 32 bytes {u16 count, u16 object, u32 type,
// u32 INVENT.DB id, ..., u32 count at +0x18}, the first word 0 when the entry is free; names and descriptions come from INVENT.DB (object, id, name text, description text) and the
// language's TEXT_xx.TXT ("number:text" lines).
namespace {
struct ProfileVI {
    uint32_t state = 0x2fcf64, count = 0x2a4810, records = 0x2a4820, recordSize = 0xf90, life = 0xd64, player = 0xf88;
    uint32_t inventory = 0x5595400, character = 0x5598400, language = 0x4d4d228;
    // The player's per-frame HUD update (runs in gameplay on the game thread) and the game's "use a health item"
    // (rcx: the inventory entry; heals by the item's amount up to the maximum life, then takes one off the count).
    uint32_t frame = 0xbb410, useHealth = 0xcc5c0;
    // Saves, as the remaster's quick save and quick load do them for slot 0 (in the per-frame function at 0x1bef40):
    // the host's function table (getSlot at +0xD0 returns the slot's 0xA470-byte record), the "saving" flag, the
    // calls that gather the game state, the save (rdx: the record; slot number at record+0x11), the load (edx:
    // slot; 0 on success) and the state byte the game sets to 3 after loading.
    uint32_t host = 0x3a6620, hostGetSlot = 0xd0, savingFlag = 0x2e36ce, saveIcon = 0x3a661c, saveIcon2 = 0x3a6618;
    uint32_t gather[3] = {0xaf3c0, 0xc85d0, 0xc8b90}, save = 0x1a0e40, saveDone = 0xaf740, load = 0x1a0d00, loadedState = 0x2e2c39;
    uint32_t slotSize = 0xa470;
    uint32_t hudAir = 0x2906a0, grip = 0xd68;
    // The gameplay overlay (called once per frame by 0x1BEF40): it first draws the "action" hand (0xF22B0), then,
    // in gameplay (state 1 or 8) with no photo mode (host +0x51C) and no menus over it (+0x9BC, +0x884), the button
    // prompts at the bottom left (0xF2C40), and then the health, air and grip bars. Everything after the prompts
    // is bars.
    uint32_t overlay = 0xf3200, actionHand = 0xf22b0, prompts = 0xf2c40;
    // The equipped weapon as the HUD shows it (0xD0B20): a pointer to its inventory entry; the weapon table (0x84
    // bytes per weapon, u16 object, u16 rounds in the clip; 15 weapons) and the ammo table (6 bytes: u16 ammo
    // object, u16 weapon object, u16) that leads to the clips in the inventory.
    // Input: 0x3BDF0 fills a player's input record (r8; 0x43C500 for the player, keys newly pressed at +0x10). The
    // frame function opens photo mode on bit 15 of that word (as IV and V; host +0x51C = on, +0x520 = menu shown),
    // and the photo menu leaves on bit 21 (back).
    uint32_t inputFill = 0x3bdf0, input = 0x43c500;
    uint32_t equipped = 0x3e08d8, weapons = 0x28fc68, weaponCount = 15, ammoTable = 0x29f270, ammoTableEnd = 0x29f2c6;
    // Map: a character record points at its actor (+0xF68), which holds the world position (3 floats, z up) at
    // +0x40 and the heading in degrees at +0x58; the path of the loaded map ("DATA\MAPS\PARIS1A.GMX"); the level.
    uint32_t actor = 0xf68, actorPos = 0x40, actorYaw = 0x58, mapPath = 0xcb5140, level = 0x561c5bc;
    // Photo mode: the option records as in IV/V (7 dwords: id, type, flag, value, step, min, max; eight per menu
    // page, 13 used, the defaults follow at +0x1C0), the menu's row and page, and the menu function (called by the
    // frame function while photo mode is on and the menu shown; it takes the menu keys and draws the menu through
    // the text and box primitives listed after it). On page 1 the outfit row is left out unless bit 0 of
    // [[[0xCB3238]+0x208]+0x178]+0x3C is set.
    uint32_t photoOptions = 0x29e5f0, photoRow = 0x3dd1b8, photoPage = 0x3dd1bc, photoMenu = 0x458b0, photoFlags = 0xcb3238;
    uint32_t photoMenuDraws[6] = {0x190d50, 0x190f00, 0x1910a0, 0x18b620, 0x18afe0, 0x18bab0};
};
constexpr ProfileVI kVI;

xrt::Module* moduleVI() {
    xrt::Module* m = xrt::Runtime::get().moduleByName("tomb6.dll");
    return m && m->image ? m : nullptr;
}

// The player's character record, 0 when not in gameplay.
uint64_t playerRecordVI(xrt::Module* m) {
    if (peek<uint32_t>(m->base + kVI.state) != 1) return 0;
    uint32_t n = peek<uint32_t>(m->base + kVI.count);
    if (n == 0 || n > 64) return 0;
    for (uint32_t i = 0; i < n; ++i) {
        uint64_t rec = m->base + kVI.records + uint64_t(i) * kVI.recordSize;
        uint64_t obj = peek<uint64_t>(rec + kVI.player);
        int32_t type = 0;
        if (obj && safeRead(obj + 8, &type, sizeof type) && type == 1) return rec;
    }
    return 0;
}

struct ItemInfoVI {
    int id = 0, nameText = -1, descText = -1;
    float turn[3] = {0, 0, 0}; // how the inventory turns the item's model (radians)
};

const std::string& textVI(int id) {
    static std::mutex mu;
    static std::map<int, std::string> texts;
    static bool loaded = false;
    static const std::string empty;
    std::lock_guard g(mu);
    if (!loaded) {
        loaded = true;
        // The language as the game keeps it (its menus pick their strings by it: 1 English, 2 French, 3 Spanish,
        // 4 German, 5 Italian, 7 Portuguese; 0, 6 and 8 use the English menu strings, and English here too).
        static const char* kLang[] = {"EN", "EN", "FR", "ES", "DE", "IT", "EN", "PT", "EN"};
        uint32_t lang = 1;
        if (xrt::Module* m = moduleVI()) lang = peek<uint32_t>(m->base + kVI.language);
        const char* code = lang < 9 ? kLang[lang] : "EN";
        std::ifstream in(xrt::win32::paths().root + "/6/TEXT/" + code + "/TEXT_" + code + ".TXT");
        if (!in) in.open(xrt::win32::paths().root + "/6/TEXT/EN/TEXT_EN.TXT");
        std::string line;
        while (std::getline(in, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
            size_t c = line.find(':');
            if (c == std::string::npos || c == 0 || !std::all_of(line.begin(), line.begin() + long(c), ::isdigit)) continue;
            // UTF-8 already; the non-breaking spaces become plain ones (the game fonts have none).
            std::string t = line.substr(c + 1);
            for (size_t k; (k = t.find("\xc2\xa0")) != std::string::npos;) t.replace(k, 2, " ");
            texts[std::stoi(line.substr(0, c))] = t;
        }
    }
    auto it = texts.find(id);
    return it == texts.end() ? empty : it->second;
}

// INVENT.DB by object number and by id.
const std::pair<std::map<int, ItemInfoVI>, std::map<int, ItemInfoVI>>& itemInfoVI() {
    static std::once_flag once;
    static std::pair<std::map<int, ItemInfoVI>, std::map<int, ItemInfoVI>> db;
    std::call_once(once, [] {
        std::ifstream in(xrt::win32::paths().root + "/6/DATA/INVENT.DB", std::ios::binary);
        std::vector<uint8_t> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (d.size() < 4) return;
        uint32_t n;
        std::memcpy(&n, d.data(), 4);
        for (uint32_t i = 0; i < n && (i + 1) * 32 <= d.size(); ++i) {
            const uint8_t* r = d.data() + i * 32;
            uint32_t id, object;
            uint16_t name, desc;
            std::memcpy(&id, r + 4, 4);
            std::memcpy(&object, r + 8, 4);
            std::memcpy(&name, r + 12, 2);
            std::memcpy(&desc, r + 14, 2);
            ItemInfoVI info{int(id), name == 0xffff ? -1 : int(name), desc >= 0xfffe ? -1 : int(desc), {}};
            std::memcpy(info.turn, r + 16, 12);
            for (float& a : info.turn)
                if (!(std::fabs(a) < 10)) a = 0;
            db.first.emplace(int(object), info);
            db.second.emplace(int(id), info);
        }
    });
    return db;
}

// INVENT.DB ids: weapons and their add-ons, ammo, and what heals.
bool isWeaponVI(int id) { return (id >= 0x73 && id <= 0x7e) || id == 0x91 || id == 0xc6 || id == 0xc7 || id == 0xcb || id == 0xcc; }
bool isAmmoVI(int id) { return (id >= 0x86 && id <= 0x90) || id == 0x92 || id == 0x93 || id == 0xcd; }
bool isHealthVI(int id) { return id == 0x18 || id == 0x19 || id == 0x1b || id == 0x1c || id == 0x1d || id == 0xbf || id == 0x48; }
}

// The loaded map file, relative to the install folder ("6/DATA/MAPS/PARIS1A.GMX"); empty outside gameplay.
std::string currentLevelFileVI() {
    xrt::Module* m = moduleVI();
    if (!m || !playerRecordVI(m)) return {};
    char buf[64] = {};
    if (!safeRead(m->base + kVI.mapPath, buf, sizeof buf - 1)) return {};
    std::string path = buf;
    if (path.size() < 5 || upper(path).compare(path.size() - 4, 4, ".GMX") != 0) return {};
    for (char& c : path)
        if (c == '\\') c = '/';
    return "6/" + path;
}

// The game builds the level's nodes in tomb456.exe's static arena, as in the map file (position at +0x20, name hash
// at +0x64) plus state: bit 0x1000 of +0x6C is set once a pickup is taken (checked against the inventory: every
// taken pickup has it, the ones still lying about do not). A node is found by its position bytes and hash; the
// address is checked again before each read, since loading a game rebuilds the arena.
constexpr uint32_t kNodeTaken = 0x1000;

bool nodeMatchesVI(uint64_t node, const AodObject& o) {
    uint32_t h = 0;
    float p[3];
    return node && safeRead(node + 0x64, &h, 4) && h == o.hash && safeRead(node + 0x20, p, sizeof p) && std::memcmp(p, o.pos, sizeof p) == 0;
}

uint64_t findNodeVI(uint64_t lo, uint64_t hi, const AodObject& o) {
    const auto* b = reinterpret_cast<const uint8_t*>(lo);
    const auto* e = reinterpret_cast<const uint8_t*>(hi);
    for (const uint8_t* p = b; p < e && (p = static_cast<const uint8_t*>(memmem(p, size_t(e - p), o.pos, sizeof o.pos))); ++p) {
        uint64_t node = uint64_t(uintptr_t(p)) - 0x20;
        if (node >= lo && nodeMatchesVI(node, o)) return node;
    }
    return 0;
}

// The map's doors, switches and pickups, from the loaded map file's placed objects (see aodLevelObjects): doors
// and switches by their class name, pickups as the classes that name an INVENT.DB item, left out once taken. Key
// items (passes, keys, quest objects) are kind 6, other pickups kind 5. The file gives no door state: -1.
std::vector<MapItem> readMapItemsVI() {
    std::vector<MapItem> out;
    std::string level = currentLevelFileVI();
    if (level.empty()) return out;
    const auto& byId = itemInfoVI().second;
    const std::vector<AodObject>& objects = aodLevelObjects(xrt::win32::paths().root + "/" + level);
    static std::string nodesFor;
    static std::vector<uint64_t> nodes;
    static auto lastScan = std::chrono::steady_clock::time_point();
    xrt::Module* exe = xrt::Runtime::get().moduleByName("tomb456.exe");
    bool stale = nodesFor != level || nodes.size() != objects.size();
    for (size_t i = 0; !stale && i < objects.size(); ++i)
        if (objects[i].item > 0 && nodes[i] && !nodeMatchesVI(nodes[i], objects[i])) stale = true;
    // A full search at most every few seconds (a pickup's node may be missing while the level is still loading).
    if (stale && exe && exe->image && std::chrono::steady_clock::now() - lastScan > std::chrono::seconds(3)) {
        lastScan = std::chrono::steady_clock::now();
        nodesFor = level;
        nodes.assign(objects.size(), 0);
        uint64_t lo = exe->base, hi = exe->base + exe->image->size();
        uint64_t near = 0;
        for (size_t i = 0; i < objects.size(); ++i) {
            if (objects[i].item <= 0) continue;
            // The nodes lie close together: after the first, look around it before searching the whole image.
            constexpr uint64_t kWindow = 64ull << 20;
            if (near) nodes[i] = findNodeVI(std::max(lo, near - std::min(near - lo, kWindow)), std::min(hi, near + kWindow), objects[i]);
            if (!nodes[i]) nodes[i] = findNodeVI(lo, hi, objects[i]);
            if (nodes[i]) near = nodes[i];
        }
    }
    for (size_t i = 0; i < objects.size(); ++i) {
        const AodObject& o = objects[i];
        std::string n = upper(o.cls);
        MapItem mi;
        if (o.item > 0) {
            if (!byId.count(o.item)) continue;
            if (i < nodes.size() && nodes[i] && nodesFor == level && (peek<uint32_t>(nodes[i] + 0x6c) & kNodeTaken)) continue;
            mi.kind = isWeaponVI(o.item) || isAmmoVI(o.item) || isHealthVI(o.item) ? 5 : 6;
            mi.object = o.item;
        } else if (n.find("DOOR") != std::string::npos || n.find("CULLIS") != std::string::npos || n.find("SHUTTER") != std::string::npos ||
                   n.find("BARRIER") != std::string::npos || n.find("GATE") != std::string::npos) {
            mi.kind = 1;
            mi.state = -1;
        } else if (n.find("SWITCH") != std::string::npos || n.find("LEVER") != std::string::npos || n.find("BUTTON") != std::string::npos) {
            mi.kind = 4;
        } else {
            continue;
        }
        mi.name = o.cls;
        mi.room = o.room;
        mi.x = o.x;
        mi.y = o.y;
        mi.z = o.z;
        // Some objects are placed twice on the same spot (a lift's switch): one marker.
        bool twin = std::any_of(out.begin(), out.end(), [&](const MapItem& e) { return e.kind == mi.kind && e.x == mi.x && e.y == mi.y && e.z == mi.z; });
        if (!twin) out.push_back(std::move(mi));
    }
    return out;
}

// Lara's (or Kurtis') place for the map, in the map's convention: x east, y down, z north. Heights at twice the
// game's units, so steps and storeys compare with the thresholds of the I-V maps; across at four times, so rooms
// come out about as large as in IV and V. Yaw as a 16-bit angle.
MapState readMapStateVI() {
    MapState st;
    xrt::Module* m = moduleVI();
    if (!m) return st;
    uint64_t rec = playerRecordVI(m);
    uint64_t actor = rec ? peek<uint64_t>(rec + kVI.actor) : 0;
    float pos[3], yaw = 0;
    if (!actor || !safeRead(actor + kVI.actorPos, pos, sizeof pos) || !safeRead(actor + kVI.actorYaw, &yaw, sizeof yaw)) return st;
    if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2]) || !std::isfinite(yaw)) return st;
    st.valid = true;
    st.level = peek<uint8_t>(m->base + kVI.level);
    st.x = int(std::lround(pos[0] * 4));
    st.y = int(std::lround(-pos[2] * 2));
    st.z = int(std::lround(pos[1] * 4));
    // The game turns right with a falling angle and faces -x at -90 degrees.
    st.yaw = int(std::lround((180.0f - yaw) / 180.0f * 32768.0f));
    st.roomCount = 1;
    return st;
}


LaraStatus readLaraStatusVI() {
    LaraStatus s;
    s.game = 6;
    s.modern = hostGraphicsIV(6);
    xrt::Module* m = moduleVI();
    if (!m) return s;
    uint64_t rec = playerRecordVI(m);
    if (!rec) return s;
    float life = 0;
    if (!safeRead(rec + kVI.life, &life, sizeof life) || !(life > -1000 && life < 10000)) return s;
    s.inLevel = true;
    // The maximum life is an int at +4 of the player object (100 for Lara); the app's bars are 0-1000, as in I-V.
    int32_t maxLife = 100;
    uint64_t obj = peek<uint64_t>(rec + kVI.player);
    if (!obj || !safeRead(obj + 4, &maxLife, sizeof maxLife) || maxLife <= 0 || maxLife > 10000) maxLife = 100;
    s.health = int(std::lround(life * 1000 / float(maxLife)));
    // Air as the game's HUD holds it (filled each frame by 0xBB410 as a fraction 0-1, 0 while the bar is off) and
    // grip, the character's own value next to life (+0xD68, 0-1; the HUD's second bar on land). The app shows grip
    // in the sprint slot (0-120) while it is not full.
    float air = peek<float>(m->base + kVI.hudAir), grip = 1;
    safeRead(rec + kVI.grip, &grip, sizeof grip);
    s.airMax = 1000;
    s.air = air > 0 && air < 1 ? int(std::lround(air * 1000)) : s.airMax;
    if (grip >= 0 && grip < 0.995f) s.sprint = std::min(119, int(std::lround(grip * 120)));
    // VI: gunType is the equipped weapon's object number; ammo[1] the rounds in its clip, ammo[2] the clips left.
    for (int& a : s.ammo) a = -1;
    if (uint64_t entry = peek<uint64_t>(m->base + kVI.equipped)) {
        uint16_t object = 0;
        if (safeRead(entry + 2, &object, 2) && object) {
            s.gunType = object;
            for (uint32_t i = 0; i < kVI.weaponCount; ++i) {
                uint64_t w = m->base + kVI.weapons + uint64_t(i) * 0x84;
                if (peek<uint16_t>(w) == object) s.ammo[1] = peek<uint16_t>(w + 2);
            }
            uint16_t ammoObject = 0;
            for (uint32_t a = kVI.ammoTable; a + 6 <= kVI.ammoTableEnd; a += 6)
                if (peek<uint16_t>(m->base + a + 2) == object) ammoObject = peek<uint16_t>(m->base + a);
            uint64_t list = m->base + kVI.inventory + (uint64_t(peek<uint8_t>(m->base + kVI.character)) << 12);
            if (ammoObject) {
                s.ammo[2] = 0;
                for (int i = 0; i < 128; ++i)
                    if (peek<uint16_t>(list + uint64_t(i) * 32) && peek<uint16_t>(list + uint64_t(i) * 32 + 2) == ammoObject)
                        s.ammo[2] = int(peek<uint32_t>(list + uint64_t(i) * 32 + 0x18));
            }
        }
    }
    return s;
}

namespace {
std::atomic<int> gUseVI{-1};
std::atomic<int> gSaveVI{-1}, gLoadVI{-1};
xrt::HostFn gFrameOrigVI = nullptr;
uint64_t gFrameHookedVI = 0;

void slotCommandVI(xrt::Module* m) {
    xrt::Runtime& rt = xrt::Runtime::get();
    uint64_t host = peek<uint64_t>(m->base + kVI.host);
    if (!host) return;
    uint64_t getSlot = peek<uint64_t>(host + kVI.hostGetSlot);
    if (int slot = gSaveVI.exchange(-1); slot >= 0 && slot < 32) {
        uint64_t rec = rt.callGuest(getSlot, {uint64_t(slot)});
        if (!rec) return;
        std::memset(reinterpret_cast<void*>(rec), 0, kVI.slotSize);
        *reinterpret_cast<uint8_t*>(rec + 0x11) = uint8_t(slot);
        *reinterpret_cast<uint8_t*>(m->base + kVI.savingFlag) = 1;
        for (uint32_t g : kVI.gather) rt.callGuest(m->base + g, {});
        rt.callGuest(m->base + kVI.save, {0, rec});
        rt.callGuest(m->base + kVI.saveDone, {});
        *reinterpret_cast<uint8_t*>(m->base + kVI.savingFlag) = 0;
        *reinterpret_cast<uint32_t*>(m->base + kVI.saveIcon) = 0x78;
        *reinterpret_cast<uint32_t*>(m->base + kVI.saveIcon2) = 0;
    }
    if (int slot = gLoadVI.exchange(-1); slot >= 0 && slot < 32) {
        uint64_t rec = rt.callGuest(getSlot, {uint64_t(slot)});
        if (!rec || peek<uint32_t>(rec) != 0x424d4f54 || peek<uint32_t>(rec + 0x11c) == 0) return;
        if (uint32_t(rt.callGuest(m->base + kVI.load, {0, uint64_t(slot)})) == 0) *reinterpret_cast<uint8_t*>(m->base + kVI.loadedState) = 3;
    }
}

void frameHookVI(xrt::CpuState* st) {
    gFrameOrigVI(st);
    if (xrt::Module* m = moduleVI(); m && (gSaveVI.load() >= 0 || gLoadVI.load() >= 0)) slotCommandVI(m);
    int object = gUseVI.exchange(-1);
    if (object < 0) return;
    xrt::Module* m = moduleVI();
    uint64_t rec = m ? playerRecordVI(m) : 0;
    if (!rec) return;
    uint64_t list = m->base + kVI.inventory + (uint64_t(peek<uint8_t>(m->base + kVI.character)) << 12);
    for (int i = 0; i < 128; ++i) {
        uint64_t e = list + uint64_t(i) * 32;
        if (peek<uint16_t>(e) && peek<uint16_t>(e + 2) == object && peek<uint32_t>(e + 0x18) > 0) {
            xrt::Runtime::get().callGuest(m->base + kVI.useHealth, {e});
            return;
        }
    }
}

// With the game's bars hidden the overlay still draws the action hand and the button prompts (the lower screen
// shows neither), then returns before the bars.
xrt::HostFn gOverlayOrigVI = nullptr;
uint64_t gOverlayHookedVI = 0;

void overlayHookVI(xrt::CpuState* st) {
    xrt::Module* m = gHidden ? moduleVI() : nullptr;
    if (!m) return gOverlayOrigVI(st);
    xrt::Runtime& rt = xrt::Runtime::get();
    rt.callGuest(m->base + kVI.actionHand, {});
    uint32_t state = peek<uint32_t>(m->base + kVI.state);
    uint64_t host = peek<uint64_t>(m->base + kVI.host);
    if ((state == 1 || state == 8) && host && !peek<uint32_t>(host + 0x51c) && !peek<uint32_t>(host + 0x9bc) &&
        !peek<uint32_t>(host + 0x884))
        rt.callGuest(m->base + kVI.prompts, {});
    popReturn(st);
}
}

bool installOverlayHookVI() {
    xrt::Runtime& rt = xrt::Runtime::get();
    xrt::Module* m = moduleVI();
    if (!m) return false;
    if (gOverlayHookedVI != m->base) {
        xrt::HostFn orig = rt.lookup(m->base + kVI.overlay);
        if (!orig) return false;
        gOverlayOrigVI = orig;
        if (!rt.setHook("tomb6.dll", kVI.overlay, &overlayHookVI)) return false;
        gOverlayHookedVI = m->base;
    }
    return true;
}

std::map<std::string, std::set<uint32_t>> hookRvasVI() {
    std::set<uint32_t> rvas{kVI.frame, kVI.inputFill, kVI.photoMenu, kVI.overlay};
    rvas.insert(std::begin(kVI.photoMenuDraws), std::end(kVI.photoMenuDraws));
    return {{"tomb6.dll", rvas}};
}

bool installFrameHookVI() {
    xrt::Runtime& rt = xrt::Runtime::get();
    xrt::Module* m = moduleVI();
    if (!m) return false;
    if (gFrameHookedVI != m->base) {
        xrt::HostFn orig = rt.lookup(m->base + kVI.frame);
        if (!orig) return false;
        gFrameOrigVI = orig;
        if (!rt.setHook("tomb6.dll", kVI.frame, &frameHookVI)) return false;
        gFrameHookedVI = m->base;
    }
    return true;
}

std::atomic<int> gPhotoRequestVI{-1}; // 1 = open photo mode, 0 = leave it
xrt::HostFn gInputOrigVI = nullptr;
uint64_t gInputHookedVI = 0;
xrt::HostFn gMenuOrigVI = nullptr;
xrt::HostFn gMenuDrawOrigVI[6] = {};
std::atomic<bool> gInMenuVI{false};

// With the lower screen's Photo tab on, the game's photo menu runs (it takes the keys the app sends) but draws
// nothing: its drawing calls return at once while it runs.
void photoMenuHookVI(xrt::CpuState* st) {
    gInMenuVI = gPhotoMenuHidden.load();
    gMenuOrigVI(st);
    gInMenuVI = false;
}

template <int K> void photoMenuDrawHookVI(xrt::CpuState* st) {
    if (!gInMenuVI) return gMenuDrawOrigVI[K](st);
    st->gpr[xlate::RAX] = 0;
    popReturn(st);
}

const int32_t* photoRecordVI(uint64_t base, int r) { return reinterpret_cast<const int32_t*>(base + kVI.photoOptions + uint64_t(r) * 0x1c); }

bool photoOutfitRowVI(uint64_t base) {
    uint64_t a = peek<uint64_t>(base + kVI.photoFlags);
    a = a ? peek<uint64_t>(a + 0x208) : 0;
    a = a ? peek<uint64_t>(a + 0x178) : 0;
    return a && (peek<uint32_t>(a + 0x3c) & 1);
}

// The record under the menu's cursor (page 1 skips the outfit, record 10, when the game leaves it out).
int photoRecordAtVI(uint64_t base, int page, int row) {
    if (page != 0 && !photoOutfitRowVI(base) && row >= 2) ++row;
    return page * 8 + row;
}

struct PhotoStepVI {
    int record = -1, value = 0, frames = 0;
};
std::mutex gPhotoMuVI;
PhotoStepVI gPhotoStepVI;

uint64_t photoStepKeysVI(uint64_t base, uint64_t host) {
    constexpr uint64_t kSelect = 1ull << 20, kUp = 1ull << 28, kDown = 1ull << 29, kLeft = 1ull << 30, kRight = 1ull << 31,
                       kPrevPage = 1ull << 32, kNextPage = 1ull << 33;
    std::lock_guard g(gPhotoMuVI);
    PhotoStepVI& t = gPhotoStepVI;
    if (t.record < 0) return 0;
    const int32_t* rec = photoRecordVI(base, t.record);
    if (rec[3] == t.value || ++t.frames > 600) {
        t.record = -1;
        return 0;
    }
    if (peek<uint32_t>(host + 0x520) != 1) return kSelect; // hidden with the game's own key: back on, for its input
    int page = peek<int32_t>(base + kVI.photoPage), row = peek<int32_t>(base + kVI.photoRow);
    int wantPage = t.record / 8;
    if (page != wantPage) return page < wantPage ? kNextPage : kPrevPage;
    int at = photoRecordAtVI(base, page, row);
    if (at != t.record) return at < t.record ? kDown : kUp;
    if (rec[1] == 6) return kSelect;
    if (std::abs(t.value - rec[3]) < std::max(1, rec[4])) {
        t.record = -1; // not reachable in whole steps
        return 0;
    }
    return t.value > rec[3] ? kRight : kLeft;
}

void inputHookVI(xrt::CpuState* st) {
    uint64_t record = st->gpr[xlate::R8];
    gInputOrigVI(st);
    xrt::Module* m = moduleVI();
    if (!m || record != m->base + kVI.input) return;
    uint64_t host = peek<uint64_t>(m->base + kVI.host);
    if (!host) return;
    bool active = peek<uint32_t>(host + 0x51c) != 0;
    uint64_t keys = 0;
    int request = gPhotoRequestVI.exchange(-1);
    if (request == 1 && !active) keys = 1ull << 15;
    else if (request == 0 && active) keys = 1ull << 21;
    // The lower screen works the menu: one key per frame, then a frame without, so each counts as a new press.
    static bool pressedLast = false;
    if (active && !keys && !pressedLast) keys = photoStepKeysVI(m->base, host);
    pressedLast = keys != 0;
    // The routine fills the held keys (+0); the newly pressed ones (+0x10) are worked out after it, so a key is
    // held for one frame. The menus read the arrows from the routine's repeat word (+8), filled inside it.
    if (keys) {
        *reinterpret_cast<uint64_t*>(record) |= keys;
        *reinterpret_cast<uint64_t*>(record + 8) |= keys & (0xfull << 28);
    }
}

bool installInputHookVI() {
    xrt::Runtime& rt = xrt::Runtime::get();
    xrt::Module* m = moduleVI();
    if (!m) return false;
    if (gInputHookedVI != m->base) {
        xrt::HostFn orig = rt.lookup(m->base + kVI.inputFill);
        if (!orig) return false;
        xrt::HostFn menu = rt.lookup(m->base + kVI.photoMenu);
        xrt::HostFn draws[6];
        for (int k = 0; k < 6; ++k)
            if (!(draws[k] = rt.lookup(m->base + kVI.photoMenuDraws[k]))) return false;
        if (!menu) return false;
        gInputOrigVI = orig;
        gMenuOrigVI = menu;
        std::copy(std::begin(draws), std::end(draws), gMenuDrawOrigVI);
        static const xrt::HostFn hooks[6] = {&photoMenuDrawHookVI<0>, &photoMenuDrawHookVI<1>, &photoMenuDrawHookVI<2>,
                                             &photoMenuDrawHookVI<3>, &photoMenuDrawHookVI<4>, &photoMenuDrawHookVI<5>};
        bool ok = rt.setHook("tomb6.dll", kVI.inputFill, &inputHookVI) && rt.setHook("tomb6.dll", kVI.photoMenu, &photoMenuHookVI);
        for (int k = 0; k < 6 && ok; ++k) ok = rt.setHook("tomb6.dll", kVI.photoMenuDraws[k], hooks[k]);
        if (!ok) return false;
        gInputHookedVI = m->base;
    }
    return true;
}

bool photoActiveVI() {
    xrt::Module* m = moduleVI();
    uint64_t host = m && m->image ? peek<uint64_t>(m->base + kVI.host) : 0;
    return host && peek<uint32_t>(host + 0x51c) != 0;
}

void photoModeVI(bool on) {
    if (installInputHookVI()) gPhotoRequestVI = on ? 1 : 0;
}

// The game's menu is never drawn (see photoMenuDrawHookVI), so a screenshot needs no preparation.
void photoCaptureVI(bool) {}

bool photoCaptureReadyVI() { return true; }

void queuePhotoSetVI(int option, int value) {
    if (option < 0 || option >= 16 || !installInputHookVI()) return;
    std::lock_guard g(gPhotoMuVI);
    gPhotoStepVI = {option, value, 0};
}

std::vector<PhotoOption> readPhotoOptionsVI() {
    std::vector<PhotoOption> out;
    xrt::Module* m = moduleVI();
    if (!m || !photoActiveVI()) return out;
    installInputHookVI(); // photo mode opened with the game's own key: hide its menu from now on
    bool outfit = photoOutfitRowVI(m->base);
    for (int r = 0; r < 16; ++r) {
        const int32_t* rec = photoRecordVI(m->base, r);
        if (rec[0] == 0 && rec[1] == 0 && rec[6] == 0) continue; // unused slot
        if (r == 10 && !outfit) continue;
        out.push_back({r, rec[0], rec[1], rec[3], rec[4], rec[5], rec[6]});
    }
    return out;
}

void saveSlotVI(bool load, int slot) {
    if (slot < 0 || slot >= 32 || !installFrameHookVI()) return;
    (load ? gLoadVI : gSaveVI) = slot;
}

void queueUseItemVI(int object) {
    if (!installFrameHookVI()) return;
    // Only what heals goes through here (the game's use function is for health items).
    const auto& byObject = itemInfoVI().first;
    auto it = byObject.find(object);
    if (it == byObject.end() || !isHealthVI(it->second.id)) return;
    gUseVI = object;
}

// VI's statistics screen (the game's totals, 0xD6F10): time (1/60 s), distance (units, / 419.6 = metres), hits, ammo
// used, u16 pickups, u16 health items found (Lara), u8 chocobars found, u16 kills, u8 health restored. The totals
// it prints: pickups 320 (318 and 19 chocobars without the bonus flag at 0xC5F840 bit 27; 295 + flag for Kurtis),
// health items 70, chocobars 20.
// The app reuses LevelStats: secrets = health items found (total -1 for Kurtis), vessels = chocobars,
// mediHalves = health restored; timer in 1/30 s as for IV and V.
LevelStats readStatsVI() {
    LevelStats st;
    xrt::Module* m = moduleVI();
    if (!m || !readLaraStatusVI().inLevel) return st;
    const uint64_t b = m->base + 0x561c780;
    st.valid = true;
    st.timer = int(peek<uint32_t>(b) / 2);
    st.distance = int(peek<uint32_t>(b + 0x04));
    st.ammoUsed = int(peek<uint32_t>(b + 0x08));
    st.hits = int(peek<uint32_t>(b + 0x0c));
    st.pickups = peek<uint16_t>(b + 0x10);
    st.secrets = peek<uint16_t>(b + 0x12);
    st.vessels = peek<uint8_t>(b + 0x14);
    st.kills = peek<uint16_t>(b + 0x16);
    st.mediHalves = peek<uint8_t>(b + 0x18);
    const bool kurtis = peek<uint32_t>(m->base + 0x561c760) != 0;
    const bool bonus = (peek<uint32_t>(m->base + 0xc5f840) & 0x8000000) != 0;
    st.pickupsTotal = kurtis ? 0x127 + (bonus ? 1 : 0) : bonus ? 0x140 : 0x13e;
    st.secretsTotal = kurtis ? -1 : 70;
    st.vesselsTotal = bonus || kurtis ? 20 : 19;
    return st;
}

std::vector<InventoryItem> readInventoryVI() {
    std::vector<InventoryItem> out;
    xrt::Module* m = moduleVI();
    if (!m || !playerRecordVI(m)) return out;
    const auto& [byObject, byId] = itemInfoVI();
    static const std::map<int, int> objects = aodInventoryObjects(xrt::win32::paths().root + "/6/DATA/MAPS/INVENT.GMX");
    uint64_t list = m->base + kVI.inventory + (uint64_t(peek<uint8_t>(m->base + kVI.character)) << 12);
    for (int i = 0; i < 128; ++i) {
        uint8_t e[32];
        if (!safeRead(list + uint64_t(i) * 32, e, sizeof e)) break;
        uint16_t used, object;
        uint32_t id, count;
        std::memcpy(&used, e, 2);
        std::memcpy(&object, e + 2, 2);
        std::memcpy(&id, e + 8, 4);
        std::memcpy(&count, e + 0x18, 4);
        if (used == 0 || count == 0) continue;
        ItemInfoVI info;
        if (auto it = byObject.find(object); it != byObject.end()) info = it->second;
        else if (auto jt = byId.find(int(id)); jt != byId.end()) info = jt->second;
        else info.id = int(id);
        InventoryItem it;
        // Ring 0 weapons and ammo, 1 key items, 2 health and the rest.
        it.ring = isWeaponVI(info.id) || isAmmoVI(info.id) ? 0 : isHealthVI(info.id) ? 2 : 1;
        it.object = object;
        it.qty = int(count);
        it.name = isWeaponVI(info.id) ? "VI_WEAPON" : isAmmoVI(info.id) ? "VI_AMMO" : isHealthVI(info.id) ? "VI_HEALTH" : "VI_ITEM";
        if (info.nameText >= 0) it.title = textVI(info.nameText);
        if (it.title.empty()) it.title = "Item " + std::to_string(info.id);
        if (info.descText >= 0) it.description = textVI(info.descText);
        // The model from the inventory's own map file (DATA/MAPS/INVENT.GMX), found through its object list.
        if (auto mt = objects.find(info.id); mt != objects.end()) {
            char turn[64];
            std::snprintf(turn, sizeof turn, "@%.3f,%.3f,%.3f", info.turn[0], info.turn[1], info.turn[2]);
            it.model = "6/DATA/MAPS/INVENT.GMX#" + std::to_string(mt->second) + turn;
        }
        out.push_back(std::move(it));
    }
    return out;
}

} // namespace thor
