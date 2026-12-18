#pragma once

#include "game_state.h"
#include "trm_model.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace thor {

struct LevelMapImage {
    int width = 0;
    int height = 0;
    float originX = 0, originY = 0, tile = 0, heightScale = 0;
    uint64_t signature = 0;
    bool unchanged = false;
    std::vector<uint32_t> rgba;
};

struct LevelSecret {
    int cx = 0, cz = 0, h = 0, index = 0;
};

// Same map as renderLevelMap, from live rooms (their floors, the flip maps in effect), with the floor textures of
// [levelPath] when it parses (IV). [rooms] is only called when [key] changes (level, flip maps).
bool renderRoomsMap(const std::string& key, const std::function<std::vector<LiveRoom>()>& rooms, const std::string& levelPath, int game,
                    int lx, int ly, int lz, bool iso, LevelMapImage& out);
std::vector<LevelSecret> levelSecrets(const std::string& levelPath, int game);
// IV/V: the rotation of an object's root mesh in its first animation frame (radians around X, Y, Z), which the game
// applies under the inventory ring's angles.
bool objectFrameRotation(const std::string& levelPath, int game, uint32_t objectId, float out[3]);
// The first sprite of an object's sprite sequence (pickups are sprites in TR1-3), as ARGB.
bool levelSprite(const std::string& levelPath, int game, int objectId, std::vector<uint32_t>& argb, int& w, int& h);
bool renderLevelMap(const std::string& levelPath, int game, int lx, int ly, int lz, bool iso, LevelMapImage& out);

// The map style shared by all games: floor colours, and the ink-on-parchment finish over per-pixel buffers (comp:
// floor id or -1 outside; cur: Lara's floor; hgt: floor height, y down; flags: 1 floor above, 2 below, 4 grid line).
struct MapPalette {
    uint32_t current, other, water, edge;
};
MapPalette mapPalette(int game);
uint32_t scaleRgb(uint32_t c, float f);
uint32_t mixRgb(uint32_t a, uint32_t b, float t);
void inkMap(LevelMapImage& out, const std::vector<int>& comp, const std::vector<uint8_t>& cur, const std::vector<int>& hgt,
            const std::vector<uint8_t>& flags, const MapPalette& pal, int tile);
bool loadClassicModel(const std::string& levelPath, int game, uint32_t objectId, TrmModel& out, std::string* error);

}
