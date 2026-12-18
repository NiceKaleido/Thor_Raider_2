#include "aod_model.h"

#include "game_font.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>

namespace thor {

namespace {

// GMX: "fff@" (0x40666666), u16 file count, u16, then {hash, offset, size} per file; offsets count from 0x800.
// The zone file (format id 32) holds: texture section, object section, mesh section, static collision.
//   Objects: u32 header count, u32 info count, info offsets (0xFFFFFFFF = none), 80-byte headers. An info is a
//   bounding box (7 floats) and a code stream: FFFFFFFE / FFFFFFFD open and close a scope, FFFFFFFC is followed by
//   6 floats (position, rotation), FFFFFFFF ends; otherwise a count, then 4 dwords per mesh (mesh index first).
//   Meshes: u32 room count, {hash, mesh} per room, u32 object mesh count, meshes. A mesh: 13-dword header (total
//   size, -, -, vertex count, -, index count, -, group count, ...), 40-byte vertices (x, y, z, u, v, u1, v1, normal
//   as 4 bytes, specular, diffuse), u16 indices (counted from the mesh's first vertex), 64-byte groups (faces, index
//   count, first index, material, -, first vertex, last vertex, primitive type 4 = triangle list, 5 = strip, then the
//   group's bounding box as 2 x 4 floats).
//   Textures: u32 material count, -, u32 texture count, -, then 24-byte materials (-, -, texture number, ...).
struct Zone {
    std::string path;
    std::vector<uint8_t> d;
    uint32_t tex = 0, objs = 0, msh = 0;
    std::vector<uint32_t> meshes;
};

template <typename T> T rd(const std::vector<uint8_t>& d, size_t off) {
    T v{};
    if (off + sizeof(T) <= d.size()) std::memcpy(&v, d.data() + off, sizeof(T));
    return v;
}

std::mutex gZoneMutex;
std::shared_ptr<Zone> gZone;

std::shared_ptr<Zone> openZone(const std::string& path, std::string* error) {
    std::lock_guard<std::mutex> lock(gZoneMutex);
    if (gZone && gZone->path == path) return gZone;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (error) *error = "cannot open " + path;
        return nullptr;
    }
    std::vector<uint8_t> f((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (rd<uint32_t>(f, 0) != 0x40666666) {
        if (error) *error = "not a GMX file: " + path;
        return nullptr;
    }
    auto z = std::make_shared<Zone>();
    z->path = path;
    uint16_t n = rd<uint16_t>(f, 4);
    for (uint16_t i = 0; i < n; ++i) {
        uint32_t off = rd<uint32_t>(f, 8 + size_t(i) * 12 + 4) + 0x800, size = rd<uint32_t>(f, 8 + size_t(i) * 12 + 8);
        if (size_t(off) + size > f.size() || size < 32 || rd<uint32_t>(f, off) != 32) continue;
        z->d.assign(f.begin() + off, f.begin() + off + size);
        break;
    }
    if (z->d.empty()) {
        if (error) *error = "no zone in " + path;
        return nullptr;
    }
    const auto& d = z->d;
    z->tex = rd<uint32_t>(d, 4);
    z->objs = rd<uint32_t>(d, 8);
    z->msh = rd<uint32_t>(d, 12);
    size_t p = z->msh;
    uint32_t rooms = rd<uint32_t>(d, p);
    p += 4;
    for (uint32_t i = 0; i < rooms && p < d.size(); ++i) p += 4 + rd<uint32_t>(d, p + 4);
    uint32_t count = rd<uint32_t>(d, p);
    p += 4;
    for (uint32_t i = 0; i < count && p + 52 <= d.size(); ++i) {
        uint32_t size = rd<uint32_t>(d, p);
        if (size < 52) break;
        z->meshes.push_back(uint32_t(p));
        p += size;
    }
    gZone = z;
    return z;
}

// The mesh indices an object uses, with the offset of the scope they sit in.
struct Part {
    uint32_t mesh;
    float offset[3];
};

std::vector<Part> objectParts(const Zone& z, int object) {
    std::vector<Part> parts;
    const auto& d = z.d;
    uint32_t infos = rd<uint32_t>(d, z.objs + 4);
    if (object < 0 || uint32_t(object) >= infos) return parts;
    uint32_t p = rd<uint32_t>(d, z.objs + 8 + size_t(object) * 4);
    if (p == 0xffffffff || p + 28 > d.size()) return parts;
    p += 28;
    std::vector<std::array<float, 3>> stack{{0, 0, 0}};
    std::array<float, 3> pending{0, 0, 0};
    bool first = true;
    for (int guard = 0; guard < 4096 && p + 4 <= d.size(); ++guard) {
        uint32_t w = rd<uint32_t>(d, p);
        if (w == 0xffffffff) break;
        if (w == 0xfffffffe) {
            auto top = stack.back();
            for (int k = 0; k < 3; ++k) top[k] += pending[k];
            stack.push_back(top);
            pending = {0, 0, 0};
            p += 4;
            continue;
        }
        if (w == 0xfffffffd) {
            if (stack.size() > 1) stack.pop_back();
            p += 4;
            continue;
        }
        if (w == 0xfffffffc) {
            for (int k = 0; k < 3; ++k) pending[k] = rd<float>(d, p + 4 + size_t(k) * 4);
            p += 28;
            continue;
        }
        if (first) { // the count before the first mesh
            first = false;
            p += 4;
            continue;
        }
        Part part{w, {}};
        for (int k = 0; k < 3; ++k) part.offset[k] = stack.back()[k] + pending[k];
        if (w < z.meshes.size()) parts.push_back(part);
        p += 16;
    }
    return parts;
}

std::string mapName(const std::string& path) {
    size_t a = path.find_last_of('/');
    std::string base = a == std::string::npos ? path : path.substr(a + 1);
    size_t dot = base.rfind('.');
    return dot == std::string::npos ? base : base.substr(0, dot);
}

}

std::map<int, int> aodInventoryObjects(const std::string& gmxPath) {
    // Chunk 0xFD7EFB30 lists the objects in 0x60-byte entries: a 32-byte name, then the INVENT.DB id; object k's
    // entry starts at 0xB0 + 0x60 * k (object 0 is the diary's scene).
    std::map<int, int> out;
    std::ifstream in(gmxPath, std::ios::binary);
    std::vector<uint8_t> f((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (rd<uint32_t>(f, 0) != 0x40666666) return out;
    uint16_t n = rd<uint16_t>(f, 4);
    for (uint16_t i = 0; i < n; ++i) {
        if (rd<uint32_t>(f, 8 + size_t(i) * 12) != 0xfd7efb30) continue;
        size_t off = rd<uint32_t>(f, 8 + size_t(i) * 12 + 4) + 0x800, size = rd<uint32_t>(f, 8 + size_t(i) * 12 + 8);
        if (off + size > f.size()) break;
        for (int k = 0; 0xb0 + size_t(k) * 0x60 + 0x24 <= size; ++k) {
            const uint8_t* e = f.data() + off + 0xb0 + size_t(k) * 0x60;
            if (!(e[0] == '_' || (e[0] >= 'A' && e[0] <= 'Z') || (e[0] >= 'a' && e[0] <= 'z'))) break;
            uint32_t id;
            std::memcpy(&id, e + 0x20, 4);
            if (id > 1 && id < 0x10000) out.emplace(int(id), k);
        }
    }
    return out;
}

namespace {
void turn(float* p, int axis, float a) {
    float c = std::cos(a), s = std::sin(a), x = p[0], y = p[1], z = p[2];
    if (axis == 0) { p[1] = c * y - s * z; p[2] = s * y + c * z; }
    if (axis == 1) { p[0] = c * x + s * z; p[2] = -s * x + c * z; }
    if (axis == 2) { p[0] = c * x - s * y; p[1] = s * x + c * y; }
}
}

bool loadAodModel(const std::string& gmxPath, const std::string& texDir, int object, TrmModel& out, std::string* error,
                  const float* angles) {
    std::shared_ptr<Zone> zp = openZone(gmxPath, error);
    if (!zp) return false;
    const Zone& z = *zp;
    const auto& d = z.d;
    std::vector<Part> parts = objectParts(z, object);
    if (parts.empty()) {
        if (error) *error = "no meshes for object " + std::to_string(object);
        return false;
    }
    uint32_t materials = rd<uint32_t>(d, z.tex);
    // Triangles per texture number, as vertex indices into out.vertices.
    std::map<uint32_t, std::vector<uint16_t>> byTex;
    out = TrmModel{};
    for (const Part& part : parts) {
        size_t p = z.meshes[part.mesh];
        uint32_t nv = rd<uint32_t>(d, p + 12), ni = rd<uint32_t>(d, p + 20), ng = rd<uint32_t>(d, p + 28);
        size_t vo = p + 52, io = vo + size_t(nv) * 40, go = io + size_t(ni) * 2;
        if (go + size_t(ng) * 64 > d.size() || out.vertices.size() + nv > 65535) break;
        uint32_t base = uint32_t(out.vertices.size());
        for (uint32_t i = 0; i < nv; ++i) {
            size_t v = vo + size_t(i) * 40;
            TrmVertex o{};
            for (int k = 0; k < 3; ++k) o.pos[k] = rd<float>(d, v + size_t(k) * 4) + part.offset[k];
            o.uv[0] = rd<float>(d, v + 12);
            o.uv[1] = rd<float>(d, v + 16);
            for (int k = 0; k < 3; ++k) o.normal[k] = (float(d[v + 28 + size_t(k)]) - 128.0f) / 127.0f;
            out.vertices.push_back(o);
        }
        for (uint32_t g = 0; g < ng; ++g) {
            size_t gp = go + size_t(g) * 64;
            uint32_t count = rd<uint32_t>(d, gp + 4), start = rd<uint32_t>(d, gp + 8), mat = rd<uint32_t>(d, gp + 12);
            uint32_t prim = rd<uint32_t>(d, gp + 28);
            if ((prim != 4 && prim != 5) || size_t(start) + count > ni) continue;
            uint32_t texNo = mat < materials ? rd<uint32_t>(d, z.tex + 16 + size_t(mat) * 24 + 8) : 0;
            auto& list = byTex[texNo];
            const bool strip = prim == 5;
            for (uint32_t i = 0; i + 2 < count; i += strip ? 1 : 3) {
                uint32_t t[3];
                bool ok = true;
                for (int k = 0; k < 3; ++k) {
                    t[k] = rd<uint16_t>(d, io + size_t(start + i + uint32_t(k)) * 2); // indices count from the mesh's first vertex
                    ok = ok && t[k] < nv;
                }
                if (strip && (i & 1)) std::swap(t[0], t[1]);  // keep strip winding
                if (!ok || t[0] == t[1] || t[1] == t[2] || t[0] == t[2]) continue;
                for (int k = 0; k < 3; ++k) list.push_back(uint16_t(base + t[k]));
            }
        }
    }
    if (byTex.empty()) {
        if (error) *error = "object " + std::to_string(object) + " has no triangles";
        return false;
    }
    const std::string prefix = texDir + "/" + mapName(gmxPath) + "_";
    for (auto& [texNo, list] : byTex) {
        TrmTexture tx;
        if (!loadDdsImage(prefix + std::to_string(texNo) + ".DDS", 512, tx.rgba, tx.width, tx.height, false)) {
            tx.width = tx.height = 1;
            tx.rgba = {160, 160, 160, 255};
        }
        out.groups.push_back({uint32_t(out.indices.size()), int(out.textures.size())});
        out.textures.push_back(std::move(tx));
        out.indices.insert(out.indices.end(), list.begin(), list.end());
    }
    for (TrmVertex& v : out.vertices) {
        if (angles) {
            for (float* p : {v.pos, v.normal}) {
                turn(p, 0, -angles[0]);
                turn(p, 1, angles[1]);
                turn(p, 2, angles[2]);
            }
        }
        v.pos[0] = -v.pos[0];
        v.normal[0] = -v.normal[0];
    }
    for (size_t t = 0; t + 2 < out.indices.size(); t += 3) std::swap(out.indices[t + 1], out.indices[t + 2]);
    float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
    for (uint16_t i : out.indices)
        for (int k = 0; k < 3; ++k) {
            mn[k] = std::min(mn[k], out.vertices[i].pos[k]);
            mx[k] = std::max(mx[k], out.vertices[i].pos[k]);
        }
    for (int k = 0; k < 3; ++k) out.center[k] = (mn[k] + mx[k]) * 0.5f;
    out.radius = 0;
    for (uint16_t i : out.indices) {
        const auto& v = out.vertices[i];
        float dx = v.pos[0] - out.center[0], dy = v.pos[1] - out.center[1], dz = v.pos[2] - out.center[2];
        out.radius = std::max(out.radius, std::sqrt(dx * dx + dy * dy + dz * dz));
    }
    return true;
}

}
