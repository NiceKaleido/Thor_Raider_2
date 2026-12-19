#pragma once

#include "classic_model.h"
#include "trm_model.h"

#include <map>
#include <string>

namespace thor {

// INVENT.GMX's object list: INVENT.DB item id -> object index (the first object for each id).
std::map<int, int> aodInventoryObjects(const std::string& gmxPath);

// VI (The Angel of Darkness) objects from a GMX map file (DATA/MAPS/*.GMX), e.g. the inventory's INVENT.GMX.
// [object] is the index into the zone's object list; textures come from <texDir>/<MAPNAME>_<n>.DDS. [angles]: the
// item's turn as INVENT.DB gives it (radians a, b, c; v' = Rz(c) Ry(b) Rx(-a) in the game's left-handed space). The
// model comes out right-handed (x mirrored), facing the viewer.
bool loadAodModel(const std::string& gmxPath, const std::string& texDir, int object, TrmModel& out, std::string* error,
                  const float* angles = nullptr);

// Top-down map of a VI map file's floors around Lara (map units as readMapState gives them: x east, y down, z north;
// 4x the game's units across, 2x in height), in the I-V map style. Floors more than a storey above [ly] are cut away.
bool renderAodMap(const std::string& gmxPath, int lx, int ly, int lz, LevelMapImage& out);

// An object placed in a VI map file: its class name from the map's class list (DOOR_LEFT, LEVER, __NULL__, ...),
// for pickups the INVENT.DB item id and count, and its place in map units (as renderAodMap).
struct AodObject {
    std::string cls;
    int item = 0, count = 0;
    uint32_t hash = 0;
    int room = 0;
    int x = 0, y = 0, z = 0;
    float pos[3] = {0, 0, 0}; // as stored in the node (game units, z up)
};
const std::vector<AodObject>& aodLevelObjects(const std::string& gmxPath);

}
