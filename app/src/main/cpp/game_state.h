#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace thor {

struct LaraStatus {
    int game = 0;
    bool inLevel = false;
    int health = 0;
    int air = 0;
    int airMax = 1800;
    int sprint = -1;
    int gunType = 0;
    int gunStatus = 0;
    int modern = -1;
    int ammo[9] = {};
};

LaraStatus readLaraStatus();

// A room as the running game holds it (IV/V): position, size in sectors, flags (bit 0 = water) and per sector
// (z fastest) the floor height in clicks (-127 = wall) and the room below (255 = none).
struct LiveRoom {
    int index = 0; // the room's number (as in the level file)
    int x = 0, z = 0, xs = 0, zs = 0, flags = 0;
    std::vector<int8_t> floor;
    std::vector<uint8_t> below;
};

// Identifies the current IV/V level's room layout (level, room count, flip maps); empty outside a IV/V level.
std::string liveRoomsKey();
std::vector<LiveRoom> readLiveRooms();

std::map<std::string, std::set<uint32_t>> hudHookRvas();
void setGameHudHidden(bool hidden);
// Hides the game's photo menu on the upper screen while the lower screen's Photo tab is on.
void setPhotoMenuHidden(bool hidden);

struct InventoryItem {
    int ring = 0;
    int object = 0;
    int qty = 0;
    int ringPitch = 0;
    int itemPitch = 0;
    int itemYaw = 0;
    std::string name;
    std::string model;
    std::string title; // IV-VI: the game's own (localised) item name
    std::string description; // VI: the game's item description
    bool hasRotation = false; // IV/V: the ring's item rotation (TR angle units, applied Y, X, Z)
    int rotY = 0, rotX = 0, rotZ = 0;
    // IV/V weapons with several ammo types: the chosen type and each type's count (-1 unlimited) and game name.
    int ammoChosen = -1;
    int objectNumber = 0; // IV/V: the game's object number
    float frameRot[3] = {}; // IV/V: the object's root rotation in its first animation frame (radians X, Y, Z)
    std::vector<std::pair<int, std::string>> ammo;
};

std::vector<InventoryItem> readInventory();

struct LevelStats {
    bool valid = false;
    int timer = 0;
    int ammoUsed = 0;
    int hits = 0;
    int distance = 0;
    int kills = 0;
    int secrets = 0;
    int mediHalves = 0;
    int secretFlags = 0;
    // IV-VI: counts the remaster's statistics screen adds (-1 = not shown for this game) and the totals it prints.
    int pickups = -1, pickupsTotal = 0, vessels = -1, vesselsTotal = 0, secretsTotal = 0;
};

LevelStats readStats();

struct SaveSlot {
    int slot = 0;
    bool used = false;
    int number = 0;
    int level = 0;
    int timer = 0;
    std::string levelName;
};

std::vector<SaveSlot> readSaveSlots(int game);

struct MapState {
    bool valid = false;
    int level = 0;
    int x = 0, y = 0, z = 0;
    int yaw = 0;
    int room = 0;
    int roomCount = 0;
};

MapState readMapState();
std::vector<int> readRoom(int room);

struct MapItem {
    int kind = 0;
    int object = 0;
    int x = 0, y = 0, z = 0;
    int state = 0;
    int room = 0;
    std::string name;
};

std::vector<MapItem> readMapItems();
void queueUseItem(int object);
// IV-V: press bits of the game's input words for one frame (held: the held-keys word, else the pressed one).
void pressGameKeysIV(uint64_t bits, bool held = false);
// IV-V: the game's quick save / quick load, redirected to the given slot.
void quickSaveIV(bool load, int slot = 0);
void queueSound(int sfx);
void queueHolster();
// IV/V: choose the weapon's ammo type (index into InventoryItem::ammo), as the game's "Choose ammo" does.
void queueChooseAmmo(int weapon, int index);
void queueChooseItem(int object);
void queueQuickSave(int slot);
void queueQuickLoad(int slot);
void queueTitleLoad(int slot);
void setLoadCode(int code);
void trackGameFiles();
std::string currentLevelFile(int game);

// Photo mode (TR4, TR5). Option records as the game keeps them: index = record (page * 8 + item), textId = the
// option's id in the game's PM_* text list (0 roll, 1 field of view, 2/3 vignette, 6/7 colour filter, 12-16 lights,
// 17 animate, 24 pose, 25 face, 26 outfit, 27 weapon; others are ids of general texts), type 0/1 slider,
// 2/3 choice, 4/5 button, 6 checkbox.
struct PhotoOption {
    int index, textId, type, value, step, min, max;
};
std::map<std::string, std::set<uint32_t>> photoHookRvas();
bool photoModeActive();
void queuePhotoMode(bool on);
void queuePhotoSet(int option, int value);
std::vector<PhotoOption> readPhotoOptions();
// Hides the game's photo menu for a screenshot (on) and shows it again (off); ready once it is hidden.
void setPhotoCapture(bool on);
bool photoCaptureReady();
uint32_t photoUnlockFlags();

}
