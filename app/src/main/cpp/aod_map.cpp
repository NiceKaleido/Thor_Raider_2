#include "aod_model.h"
#include "classic_model.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace thor {

namespace {

template <typename T> T rd(const std::vector<uint8_t>& d, size_t off) {
    T v{};
    if (off + sizeof(T) <= d.size()) std::memcpy(&v, d.data() + off, sizeof(T));
    return v;
}

// A floor triangle in map units, as readMapState gives Lara: x east and z north at 4x the game's units, h down at 2x.
struct FloorTri {
    float x[3], z[3];
    int h[3];
};

struct AodLevel {
    std::string path;
    std::vector<FloorTri> floors;
    float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
};

// Room placement: the map file's scene chunk keeps, per room, {room hash, 0x0C, 0, centre, min, max} (3 x 4 floats,
// the 4th always 0). A room's mesh is in its own space around the centre; its vertices lie inside min..max (meshes
// also carry a few far-off vertices, which are dropped with the triangles that use them).
struct RoomBox {
    float c[3], mn[3], mx[3];
};

std::unordered_map<uint32_t, RoomBox> roomBoxes(const std::vector<uint8_t>& f) {
    std::unordered_map<uint32_t, RoomBox> out;
    for (size_t i = 0; i + 60 <= f.size(); i += 4) {
        if (rd<uint32_t>(f, i + 4) != 0xc || rd<uint32_t>(f, i + 8) != 0) continue;
        float v[12];
        std::memcpy(v, f.data() + i + 12, sizeof v);
        if (v[3] != 0 || v[7] != 0 || v[11] != 0 || !(v[8] > v[4])) continue;
        bool ok = true;
        for (int k = 0; k < 3 && ok; ++k) ok = std::isfinite(v[k]) && v[4 + k] <= v[k] && v[k] <= v[8 + k] && v[8 + k] - v[4 + k] < 1e6f;
        if (!ok) continue;
        RoomBox b;
        for (int k = 0; k < 3; ++k) {
            b.c[k] = v[k];
            b.mn[k] = v[4 + k];
            b.mx[k] = v[8 + k];
        }
        out.emplace(rd<uint32_t>(f, i), b);
    }
    return out;
}

std::shared_ptr<AodLevel> loadLevel(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return nullptr;
    std::vector<uint8_t> f((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (rd<uint32_t>(f, 0) != 0x40666666) return nullptr;
    auto boxes = roomBoxes(f);
    auto lv = std::make_shared<AodLevel>();
    lv->path = path;
    uint16_t files = rd<uint16_t>(f, 4);
    for (uint16_t fi = 0; fi < files; ++fi) {
        size_t base = size_t(rd<uint32_t>(f, 8 + size_t(fi) * 12 + 4)) + 0x800, size = rd<uint32_t>(f, 8 + size_t(fi) * 12 + 8);
        if (base + size > f.size() || size < 32 || rd<uint32_t>(f, base) != 32) continue;
        // A zone (format 32): its mesh section starts with the rooms, {hash, mesh} each (see aod_model.cpp).
        size_t p = base + rd<uint32_t>(f, base + 12);
        uint32_t rooms = rd<uint32_t>(f, p);
        p += 4;
        for (uint32_t r = 0; r < rooms && p + 56 <= base + size; ++r) {
            uint32_t hash = rd<uint32_t>(f, p);
            size_t m = p + 4;
            uint32_t msize = rd<uint32_t>(f, m);
            p = m + msize;
            auto bit = boxes.find(hash);
            if (bit == boxes.end() || msize < 52 || m + msize > base + size) continue;
            const RoomBox& b = bit->second;
            uint32_t nv = rd<uint32_t>(f, m + 12), ni = rd<uint32_t>(f, m + 20), ng = rd<uint32_t>(f, m + 28);
            size_t vo = m + 52, io = vo + size_t(nv) * 40, go = io + size_t(ni) * 2;
            if (go + size_t(ng) * 64 > m + msize) continue;
            auto vert = [&](uint32_t i, float* w) {
                for (int k = 0; k < 3; ++k) w[k] = rd<float>(f, vo + size_t(i) * 40 + size_t(k) * 4) + b.c[k];
                for (int k = 0; k < 3; ++k)
                    if (!(w[k] >= b.mn[k] - 64 && w[k] <= b.mx[k] + 64)) return false;
                return true;
            };
            for (uint32_t g = 0; g < ng; ++g) {
                size_t gp = go + size_t(g) * 64;
                uint32_t count = rd<uint32_t>(f, gp + 4), start = rd<uint32_t>(f, gp + 8), prim = rd<uint32_t>(f, gp + 28);
                if ((prim != 4 && prim != 5) || size_t(start) + count > ni) continue;
                bool strip = prim == 5;
                for (uint32_t t = 0; t + 2 < count; t += strip ? 1 : 3) {
                    uint32_t id[3];
                    for (int k = 0; k < 3; ++k) id[k] = rd<uint16_t>(f, io + size_t(start + t + uint32_t(k)) * 2);
                    if (strip && (t & 1)) std::swap(id[0], id[1]);
                    if (id[0] == id[1] || id[1] == id[2] || id[0] == id[2] || id[0] >= nv || id[1] >= nv || id[2] >= nv) continue;
                    float a[3], bb[3], c[3];
                    if (!vert(id[0], a) || !vert(id[1], bb) || !vert(id[2], c)) continue;
                    // Faces wind clockwise (Direct3D), so a floor's cross product points down (-z).
                    float ux = bb[0] - a[0], uy = bb[1] - a[1], uz = bb[2] - a[2];
                    float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
                    float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
                    float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                    if (len <= 0 || nz / len > -0.6f) continue;
                    FloorTri tri;
                    const float* v3[3] = {a, bb, c};
                    for (int k = 0; k < 3; ++k) {
                        tri.x[k] = v3[k][0] * 4;
                        tri.z[k] = v3[k][1] * 4;
                        tri.h[k] = int(std::lround(-v3[k][2] * 2));
                        lv->minX = std::min(lv->minX, tri.x[k]);
                        lv->maxX = std::max(lv->maxX, tri.x[k]);
                        lv->minZ = std::min(lv->minZ, tri.z[k]);
                        lv->maxZ = std::max(lv->maxZ, tri.z[k]);
                    }
                    lv->floors.push_back(tri);
                }
            }
        }
    }
    if (lv->floors.empty()) return nullptr;
    return lv;
}

std::mutex gAodMu;
std::shared_ptr<AodLevel> gAodLevel;

}

bool renderAodMap(const std::string& gmxPath, int lx, int ly, int lz, LevelMapImage& out) {
    std::shared_ptr<AodLevel> lv;
    {
        std::lock_guard g(gAodMu);
        if (!gAodLevel || gAodLevel->path != gmxPath) gAodLevel = loadLevel(gmxPath);
        lv = gAodLevel;
    }
    if (!lv) return false;
    // Same scale and limits as the I-V maps: 24 px per 1024 units, at most 2048 px a side.
    constexpr int kMaxDim = 2048, kAbove = 1536, kClimb = 320, kLayer = 1024;
    float rangeX = (lv->maxX - lv->minX) / 1024.0f, rangeZ = (lv->maxZ - lv->minZ) / 1024.0f;
    float tile = std::clamp(float(kMaxDim - 8) / std::max(rangeX, rangeZ), 3.0f, 24.0f);
    int w = std::clamp(int(rangeX * tile) + 5, 1, kMaxDim), h = std::clamp(int(rangeZ * tile) + 5, 1, kMaxDim);
    float originX = -lv->minX / 1024.0f * tile + 2, originY = lv->maxZ / 1024.0f * tile + 2;
    // Floors more than kAbove above the viewed height are cut away, so the storey being viewed shows. The cut moves
    // in steps of 256, and the raster for a cut is kept, so Lara walking about costs only the look-up below.
    int cut = (ly - kAbove) / 256 * 256;
    size_t n = size_t(w) * size_t(h);
    static std::mutex rasterMu;
    std::lock_guard rasterLock(rasterMu);
    static std::shared_ptr<AodLevel> rasterLevel;
    static int rasterCut = INT32_MIN;
    static std::vector<int> best;
    static std::vector<uint8_t> flags, cur;
    bool fresh = rasterLevel != lv || rasterCut != cut || best.size() != n;
    auto raster = [&](const FloorTri& t, auto&& fn) {
        float px[3], py[3];
        for (int k = 0; k < 3; ++k) {
            px[k] = t.x[k] / 1024.0f * tile + originX;
            py[k] = -t.z[k] / 1024.0f * tile + originY;
        }
        float area = (px[1] - px[0]) * (py[2] - py[0]) - (px[2] - px[0]) * (py[1] - py[0]);
        if (std::fabs(area) < 1e-6f) return;
        int x0 = std::max(0, int(std::floor(std::min({px[0], px[1], px[2]})))), x1 = std::min(w - 1, int(std::ceil(std::max({px[0], px[1], px[2]}))));
        int y0 = std::max(0, int(std::floor(std::min({py[0], py[1], py[2]})))), y1 = std::min(h - 1, int(std::ceil(std::max({py[0], py[1], py[2]}))));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                float cx = float(x) + 0.5f, cy = float(y) + 0.5f;
                float b0 = ((px[1] - cx) * (py[2] - cy) - (px[2] - cx) * (py[1] - cy)) / area;
                float b1 = ((px[2] - cx) * (py[0] - cy) - (px[0] - cx) * (py[2] - cy)) / area;
                float b2 = 1 - b0 - b1;
                if (b0 < -0.02f || b1 < -0.02f || b2 < -0.02f) continue;
                fn(size_t(y) * size_t(w) + size_t(x), int(b0 * float(t.h[0]) + b1 * float(t.h[1]) + b2 * float(t.h[2])));
            }
    };
    if (fresh) {
        rasterLevel = lv;
        rasterCut = cut;
        best.assign(n, INT32_MAX);
        flags.assign(n, 0);
        cur.assign(n, 0);
        // The top floor under the cut in each pixel.
        for (const FloorTri& t : lv->floors)
            raster(t, [&](size_t i, int hh) {
                if (hh >= cut && hh < best[i]) best[i] = hh;
            });
        // Other storeys: hatching where one lies above (cut away) or below the floor shown.
        for (const FloorTri& t : lv->floors)
            raster(t, [&](size_t i, int hh) {
                if (best[i] == INT32_MAX) return;
                if (hh < best[i] - kLayer) flags[i] |= 1;
                if (hh > best[i] + kLayer) flags[i] |= 2;
            });
    }
    // Lara's floor: the pixels reachable from hers in steps of at most kClimb.
    int sx = int(float(lx) / 1024.0f * tile + originX), sy = int(-float(lz) / 1024.0f * tile + originY);
    int seed = -1;
    for (int r = 0; r <= int(tile) && seed < 0; ++r)
        for (int dy = -r; dy <= r && seed < 0; ++dy)
            for (int dx = -r; dx <= r && seed < 0; ++dx) {
                int x = sx + dx, y = sy + dy;
                if (x < 0 || y < 0 || x >= w || y >= h) continue;
                size_t i = size_t(y) * size_t(w) + size_t(x);
                if (best[i] != INT32_MAX && std::abs(best[i] - ly) <= kAbove) seed = int(i);
            }
    // Still on the floor drawn last time: nothing to do.
    if (!fresh && seed >= 0 && cur[size_t(seed)] && !out.rgba.empty() && out.width == w && out.height == h) {
        out.unchanged = true;
        return true;
    }
    std::fill(cur.begin(), cur.end(), 0);
    if (seed >= 0) {
        std::vector<int> queue{seed};
        cur[size_t(seed)] = 1;
        for (size_t q = 0; q < queue.size(); ++q) {
            int i = queue[q], x = i % w, y = i / w;
            const int d[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (auto& dd : d) {
                int nx = x + dd[0], ny = y + dd[1];
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                size_t j = size_t(ny) * size_t(w) + size_t(nx);
                if (cur[j] || best[j] == INT32_MAX || std::abs(best[j] - best[size_t(i)]) > kClimb) continue;
                cur[j] = 1;
                queue.push_back(int(j));
            }
        }
    }
    out.unchanged = false;
    out.width = w;
    out.height = h;
    out.originX = originX;
    out.originY = originY;
    out.tile = tile;
    out.heightScale = tile * 0.8f / 1024.0f;
    out.rgba.assign(n, 0);
    const MapPalette pal = mapPalette(6);
    std::vector<int> comp(n, -1), hgt(n, 0);
    for (size_t i = 0; i < n; ++i) {
        if (best[i] == INT32_MAX) continue;
        comp[i] = 0;
        hgt[i] = best[i];
        // Elevation tint as in I-V: floors above the viewed height lighter, below darker.
        int dy = best[i] - ly;
        uint32_t fill = cur[i] ? pal.current : scaleRgb(pal.other, 0.92f);
        float up = std::clamp(-float(dy) / 3072.0f, 0.0f, 1.0f), down = std::clamp(float(dy) / 4096.0f, 0.0f, 1.0f);
        fill = mixRgb(fill, 0xffffffff, 0.30f * up);
        fill = mixRgb(fill, 0xff000000, 0.42f * down);
        out.rgba[i] = fill;
    }
    inkMap(out, comp, cur, hgt, flags, pal, int(tile));
    return true;
}

// Placed objects. The scene sub-file (magic 0x40666666) has one block per room; a room's node sits at block+0x60 and
// keeps, at +0x50, (first, last) offsets per node category (category = node type + 1). Nodes link to the next at +4;
// a node has its position (3 floats, z up) at +0x20, its name hash at +0x64 and its type at +0x68. Type 0 nodes are
// objects: +0x170 holds (class << 16) | index. The class list is a sub-file whose header's second word plus 0x50 is
// where its 0x60-byte entries start: a 32-byte name, then (for pickups, class __NULL__) the INVENT.DB id and count.
const std::vector<AodObject>& aodLevelObjects(const std::string& gmxPath) {
    static std::mutex mu;
    static std::string cachedPath;
    static std::vector<AodObject> cached;
    std::lock_guard g(mu);
    if (cachedPath == gmxPath) return cached;
    cachedPath = gmxPath;
    cached.clear();
    std::ifstream in(gmxPath, std::ios::binary);
    std::vector<uint8_t> f((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (rd<uint32_t>(f, 0) != 0x40666666) return cached;
    uint16_t files = rd<uint16_t>(f, 4);
    struct Raw {
        int cls, room;
        uint32_t hash;
        float p[3];
    };
    std::vector<Raw> raw;
    int maxClass = -1;
    for (uint16_t fi = 0; fi < files; ++fi) {
        size_t b = size_t(rd<uint32_t>(f, 8 + size_t(fi) * 12 + 4)) + 0x800;
        if (b + 24 > f.size() || rd<uint32_t>(f, b) != 0x40666666) continue;
        uint32_t blocks = rd<uint32_t>(f, b + 16);
        if (blocks > 4096 || b + 20 + size_t(blocks) * 4 > f.size()) continue;
        for (uint32_t r = 0; r < blocks; ++r) {
            size_t B = b + rd<uint32_t>(f, b + 20 + size_t(r) * 4);
            if (B + 0x60 + 0x50 + 8 > f.size()) continue;
            uint32_t o = rd<uint32_t>(f, B + 0x60 + 0x50 + 8); // category 1: type 0
            for (int guard = 0; o && guard < 4096 && B + o + 0x1a0 <= f.size(); ++guard) {
                size_t a = B + o;
                if (rd<uint32_t>(f, a + 0x68) == 0) {
                    Raw w{int(rd<uint32_t>(f, a + 0x170) >> 16), int(r), rd<uint32_t>(f, a + 0x64), {}};
                    for (int k = 0; k < 3; ++k) w.p[k] = rd<float>(f, a + 0x20 + size_t(k) * 4);
                    if (std::isfinite(w.p[0]) && std::isfinite(w.p[1]) && std::isfinite(w.p[2])) {
                        raw.push_back(w);
                        maxClass = std::max(maxClass, w.cls);
                    }
                }
                uint32_t next = rd<uint32_t>(f, a + 4);
                if (next == o) break;
                o = next;
            }
        }
    }
    if (raw.empty()) return cached;
    // The class list: the sub-file with entries for every class the objects use, named from the first entry on.
    struct Cls {
        std::string name;
        int item, count;
    };
    std::vector<Cls> classes;
    auto nameAt = [&](size_t e) {
        std::string n;
        for (size_t k = 0; k < 32 && e + k < f.size(); ++k) {
            uint8_t c = f[e + k];
            if (!c) break;
            if (c < 0x20 || c > 0x7e) return std::string();
            n.push_back(char(c));
        }
        return n;
    };
    for (uint16_t fi = 0; fi < files && classes.empty(); ++fi) {
        size_t b = size_t(rd<uint32_t>(f, 8 + size_t(fi) * 12 + 4)) + 0x800, size = rd<uint32_t>(f, 8 + size_t(fi) * 12 + 8);
        if (b + 8 > f.size() || b + size > f.size()) continue;
        size_t st = b + rd<uint32_t>(f, b + 4) + 0x50;
        if (rd<uint32_t>(f, b + 4) < 8 || st + size_t(maxClass + 1) * 0x60 > b + size) continue;
        std::vector<Cls> list;
        for (int k = 0; k <= maxClass; ++k) {
            size_t e = st + size_t(k) * 0x60;
            std::string n = nameAt(e);
            if (n.empty()) break;
            list.push_back({n, int(rd<uint32_t>(f, e + 0x20)), int(rd<uint32_t>(f, e + 0x24))});
        }
        if (int(list.size()) == maxClass + 1 && list[0].name.rfind("DOOR", 0) == 0) classes = std::move(list);
    }
    if (classes.empty()) return cached;
    for (const Raw& w : raw) {
        if (w.cls < 0 || w.cls >= int(classes.size())) continue;
        AodObject o;
        o.cls = classes[size_t(w.cls)].name;
        if (o.cls == "__NULL__") {
            o.item = classes[size_t(w.cls)].item;
            o.count = classes[size_t(w.cls)].count;
        }
        o.hash = w.hash;
        o.room = w.room;
        std::memcpy(o.pos, w.p, sizeof o.pos);
        o.x = int(std::lround(w.p[0] * 4));
        o.y = int(std::lround(-w.p[2] * 2));
        o.z = int(std::lround(w.p[1] * 4));
        cached.push_back(std::move(o));
    }
    return cached;
}

}
