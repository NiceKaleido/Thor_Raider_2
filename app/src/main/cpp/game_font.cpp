#include "game_font.h"

#include "bcdec.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

namespace thor {

namespace {

const char* const kRows[4] = {
    "!\"#$%&'()*+,-./0123456789",
    ":;<=>?@ABCDEFGHIJKLMN",
    "OPQRSTUVWXYZ[\\]^_`abc",
    "defghijklmnopqrstuvwxyz",
};

struct Run {
    int start;
    int end;
};

std::vector<Run> runs(const std::vector<int>& counts, int maxGap) {
    std::vector<Run> out;
    int n = int(counts.size());
    for (int i = 0; i < n;) {
        if (!counts[size_t(i)]) {
            ++i;
            continue;
        }
        int j = i;
        while (j < n && counts[size_t(j)]) ++j;
        if (!out.empty() && i - out.back().end <= maxGap) out.back().end = j;
        else out.push_back({i, j});
        i = j;
    }
    return out;
}

}

namespace {

int maskShift(uint32_t m) {
    int s = 0;
    while (m && !(m & 1)) {
        m >>= 1;
        ++s;
    }
    return s;
}

}

bool decodeDds(const std::vector<uint8_t>& d, std::vector<uint8_t>& rgba, uint32_t& w, uint32_t& h) {
    if (d.size() < 128) return false;
    std::memcpy(&h, &d[12], 4);
    std::memcpy(&w, &d[16], 4);
    uint32_t fourcc, bits, masks[4];
    std::memcpy(&fourcc, &d[84], 4);
    std::memcpy(&bits, &d[88], 4);
    std::memcpy(masks, &d[92], 16);
    rgba.assign(size_t(w) * h * 4, 0);
    if (fourcc == 0x30315844) {
        uint32_t fmt;
        std::memcpy(&fmt, &d[128], 4);
        if ((fmt != 98 && fmt != 99) || d.size() < 148 + size_t(w) * h) return false;
        const uint8_t* src = d.data() + 148;
        for (uint32_t by = 0; by < h / 4; ++by)
            for (uint32_t bx = 0; bx < w / 4; ++bx) {
                bcdec_bc7(src, rgba.data() + (size_t(by) * 4 * w + bx * 4) * 4, int(w) * 4);
                src += 16;
            }
        return true;
    }
    if (fourcc == 0 && bits == 32 && d.size() >= 128 + size_t(w) * h * 4) {
        const uint8_t* src = d.data() + 128;
        for (size_t i = 0; i < size_t(w) * h; ++i) {
            uint32_t v;
            std::memcpy(&v, src + i * 4, 4);
            for (int c = 0; c < 4; ++c) rgba[i * 4 + size_t(c)] = masks[c] ? uint8_t((v & masks[c]) >> maskShift(masks[c])) : 255;
        }
        return true;
    }
    return false;
}

bool loadDdsImage(const std::string& path, int maxWidth, std::vector<uint8_t>& out, int& outW, int& outH, bool premultiply) {
    std::ifstream in(path, std::ios::binary);
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (d.size() < 148) return false;
    uint32_t h, w;
    std::vector<uint8_t> rgba;
    if (!decodeDds(d, rgba, w, h)) return false;
    int step = 1;
    while (int(w) / step > maxWidth) step *= 2;
    outW = int(w) / step;
    outH = int(h) / step;
    out.assign(size_t(outW) * size_t(outH) * 4, 0);
    for (int y = 0; y < outH; ++y)
        for (int x = 0; x < outW; ++x) {
            uint32_t acc[4] = {0, 0, 0, 0};
            for (int dy = 0; dy < step; ++dy)
                for (int dx = 0; dx < step; ++dx) {
                    const uint8_t* p = &rgba[(size_t(y * step + dy) * w + size_t(x * step + dx)) * 4];
                    uint32_t a = premultiply ? p[3] : 255;
                    acc[0] += p[0] * a / 255;
                    acc[1] += p[1] * a / 255;
                    acc[2] += p[2] * a / 255;
                    acc[3] += p[3];
                }
            uint8_t* o = &out[(size_t(y) * size_t(outW) + size_t(x)) * 4];
            for (int c = 0; c < 4; ++c) o[c] = uint8_t(acc[c] / uint32_t(step * step));
        }
    return true;
}

void storePixels(const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, int scale, GameFont& out) {
    out.width = int(w) / scale;
    out.height = int(h) / scale;
    out.pixels.assign(size_t(out.width) * out.height * 4, 0);
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            uint32_t acc[4] = {0, 0, 0, 0};
            for (int dy = 0; dy < scale; ++dy)
                for (int dx = 0; dx < scale; ++dx) {
                    const uint8_t* p = &rgba[(size_t(y * scale + dy) * w + size_t(x * scale + dx)) * 4];
                    uint32_t a = p[3];
                    acc[0] += p[0] * a / 255;
                    acc[1] += p[1] * a / 255;
                    acc[2] += p[2] * a / 255;
                    acc[3] += a;
                }
            uint8_t* o = &out.pixels[(size_t(y) * size_t(out.width) + size_t(x)) * 4];
            for (int c = 0; c < 4; ++c) o[c] = uint8_t(acc[c] / uint32_t(scale * scale));
        }
}

namespace {

// Sets each glyph's ink top; accents (combining marks) are cropped to their ink, sitting on their box bottom.
void finishGlyphs(GameFont& f) {
    auto ink = [&](int x, int y) { return f.pixels[(size_t(y) * size_t(f.width) + size_t(x)) * 4 + 3] > 96; };
    for (Glyph& g : f.glyphs) {
        int x0 = g.x + g.w, x1 = g.x - 1, y0 = g.y + g.h, y1 = g.y - 1;
        for (int y = g.y; y < g.y + g.h && y < f.height; ++y)
            for (int x = g.x; x < g.x + g.w && x < f.width; ++x)
                if (ink(x, y)) {
                    x0 = std::min(x0, x);
                    x1 = std::max(x1, x);
                    y0 = std::min(y0, y);
                    y1 = std::max(y1, y);
                }
        if (x1 < x0) continue;
        if (g.codepoint >= 0x300 && g.codepoint < 0x370) {
            g.x = x0;
            g.y = y0;
            g.w = x1 - x0 + 1;
            g.h = y1 - y0 + 1;
            g.baseline = g.h;
            g.top = 0;
        } else {
            g.top = y0 - g.y;
        }
    }
}

}

bool loadGameFont(const std::string& path, GameFont& out, std::string* error) {
    std::ifstream in(path, std::ios::binary);
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> rgba;
    if (!decodeDds(d, rgba, w, h)) {
        if (error) *error = "font missing or unsupported: " + path;
        return false;
    }
    // The classic sheet (FONT*_OG.DDS, 256 px) has the remastered sheet's layout at 1/8 scale, but its rows touch, so
    // its glyph boxes are taken from the remastered sheet and scaled down.
    if (size_t og = path.rfind("_OG.DDS"); og != std::string::npos && og + 7 == path.size()) {
        GameFont hi;
        if (loadGameFont(path.substr(0, og) + ".DDS", hi, nullptr) && hi.width > int(w)) {
            double f = double(w) / hi.width;
            out.glyphs.clear();
            for (const Glyph& g : hi.glyphs) {
                Glyph o = g;
                o.x = int(g.x * f);
                o.y = int(g.y * f);
                o.w = std::max(1, int(std::ceil((g.x + g.w) * f)) - o.x);
                o.h = std::max(1, int(std::ceil((g.y + g.h) * f)) - o.y);
                o.baseline = int(std::lround((g.y + g.baseline) * f)) - o.y;
                out.glyphs.push_back(o);
            }
            storePixels(rgba, w, h, 1, out);
            finishGlyphs(out);
            return true;
        }
    }
    auto alpha = [&](uint32_t x, uint32_t y) { return rgba[(size_t(y) * w + x) * 4 + 3]; };
    std::vector<int> rowCount(h, 0);
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x)
            if (alpha(x, y) > 96) ++rowCount[y];
    std::vector<Run> bands = runs(rowCount, 4);
    std::vector<Run> big;
    for (const Run& b : bands) {
        if (getenv("THOR_FONT_DEBUG")) fprintf(stderr, "band %d-%d (%d)\n", b.start, b.end, b.end - b.start);
        if (b.end - b.start >= int(h) * 45 / 1000) big.push_back(b);
    }
    if (big.size() < 4) {
        int peakRow = *std::max_element(rowCount.begin(), rowCount.end());
        for (int pct = 4; pct <= 16 && big.size() < 4; pct += 2) {
            std::vector<int> sparse(rowCount.size());
            for (size_t y = 0; y < rowCount.size(); ++y) sparse[y] = rowCount[y] * 100 > peakRow * pct ? rowCount[y] : 0;
            big.clear();
            for (const Run& b : runs(sparse, 0))
                if (b.end - b.start >= int(h) * 45 / 1000) big.push_back(b);
        }
    }
    if (big.size() < 4) {
        if (error) *error = "font rows not found";
        return false;
    }
    // Rows joined by descenders (TR6's handwriting) show up as one tall band: split such bands at their thinnest
    // lines, as many times as they are taller than a normal row.
    if (big.size() > 4) {
        std::vector<int> hs;
        for (size_t i = 2; i < big.size(); ++i) hs.push_back(big[i].end - big[i].start);
        std::sort(hs.begin(), hs.end());
        int row = hs[hs.size() / 2];
        std::vector<Run> split;
        for (size_t i = 0; i < big.size(); ++i) {
            Run b = big[i];
            int parts = i < 2 ? 1 : int(std::lround(double(b.end - b.start) / row));
            for (int k = 1; k < parts; ++k) {
                int target = b.start + (b.end - b.start) / (parts - k + 1);
                int best = target, bestFill = 1 << 30;
                for (int y = target - row / 3; y <= target + row / 3; ++y)
                    if (y > b.start && y < b.end && rowCount[size_t(y)] < bestFill) {
                        bestFill = rowCount[size_t(y)];
                        best = y;
                    }
                split.push_back({b.start, best});
                b.start = best + 1;
            }
            split.push_back(b);
        }
        big = split;
    }
    out.glyphs.clear();
    int scale = w >= 1024 ? 2 : 1;
    {
        const Run& band = big[0];
        std::vector<int> colCount(w, 0);
        for (int y = band.start; y < band.end; ++y)
            for (uint32_t x = 0; x < w; ++x)
                if (alpha(x, uint32_t(y)) > 96) ++colCount[x];
        int first = 0;
        while (first < int(w) && !colCount[size_t(first)]) ++first;
        int pitch = int(w) * 40 / 1024;
        std::vector<int> digitRows(size_t(band.end - band.start), 0);
        for (int y = band.start; y < band.end; ++y)
            for (int x = first; x < std::min(int(w), first + 10 * pitch); ++x)
                if (alpha(uint32_t(x), uint32_t(y)) > 96) ++digitRows[size_t(y - band.start)];
        std::vector<Run> digitRuns = runs(digitRows, 0);
        int digitTop = band.start + (digitRuns.empty() ? 0 : digitRuns[0].start);
        int digitBottom = band.start + (digitRuns.empty() ? band.end - band.start : digitRuns[0].end);
        for (int d = 0; d < 10; ++d) {
            Glyph g;
            g.codepoint = 0xE000 + uint32_t(d);
            g.x = (first + d * pitch) / scale;
            g.y = digitTop / scale;
            g.w = pitch / scale;
            g.h = (digitBottom - digitTop + scale - 1) / scale;
            g.baseline = g.h;
            out.glyphs.push_back(g);
        }
    }
    // IV-VI sheet: after the HUD digits and a row of loose accents come the characters in a fixed order, one
    // string per row. The glyphs are calligraphic (strokes of one letter can be further apart than two letters),
    // so each row is split into exactly as many glyphs as the row holds by merging the smallest gaps between
    // columns of ink.
    static const char32_t* const kRowsIV[] = {
        U"!\"#$%&'()*+,-./0123",
        U"456789:;<=>?@ABC",
        U"DEFGHIJKLMNOPQ",
        U"RSTUVWXYZ[\\]^_`",
        U"abcdefghijklmnopqr",
        U"stuvwxyz{|}~¡¢£¤¥¦§",
        U"©ª«¬®°±µ¶·º»¼½¾",
        U"¿ÆÇÐ×ØÞßæçð÷øþĄ",
        // Letters whose marks are not set above them (ogonek, cedilla, stroke) and the dotless i.
        U"ąđĘęĢģĦħĮįıĵĶķĸĻļ",
    };
    // The loose accents, in the sheet's order, as the combining marks they stand for (the grave is the acute
    // mirrored, see GameText.kt).
    static const char32_t kAccents[] = {0x302, 0x301, 0x308, 0x304, 0x30C, 0x306, 0x307, 0x30A, 0x303, 0x30B, 0x344};
    if (big.size() > 1) {
        Run accents{0, 0};
        for (const Run& b : bands)
            if (b.start >= big[0].end && b.end <= big[1].start && b.end - b.start > accents.end - accents.start) accents = b;
        // VI's accents stand one empty line below the HUD icons, inside the digit band.
        if (accents.end == accents.start) {
            std::vector<int> top(rowCount.begin() + big[0].start, rowCount.begin() + big[0].end);
            std::vector<Run> parts = runs(top, 0);
            if (parts.size() >= 2) accents = {big[0].start + parts.back().start, big[0].start + parts.back().end};
        }
        if (accents.end > accents.start) {
            std::vector<int> colCount(w, 0);
            for (int y = accents.start; y < accents.end; ++y)
                for (uint32_t x = 0; x < w; ++x)
                    if (alpha(x, uint32_t(y)) > 96) ++colCount[x];
            std::vector<Run> marks = runs(colCount, 0);
            // Pieces of one accent (the dots of a diaeresis) stand closer together than two accents.
            while (marks.size() > std::size(kAccents)) {
                size_t best = 1;
                for (size_t i = 1; i < marks.size(); ++i)
                    if (marks[i].start - marks[i - 1].end < marks[best].start - marks[best - 1].end) best = i;
                marks[best - 1].end = marks[best].end;
                marks.erase(marks.begin() + long(best));
            }
            if (getenv("THOR_FONT_DEBUG")) fprintf(stderr, "accents %d-%d: %zu marks\n", accents.start, accents.end, marks.size());
            if (marks.size() == std::size(kAccents))
                for (size_t i = 0; i < marks.size(); ++i) {
                    Glyph g;
                    g.codepoint = uint32_t(kAccents[i]);
                    g.x = marks[i].start / scale;
                    g.y = accents.start / scale;
                    g.w = (marks[i].end - marks[i].start + scale - 1) / scale;
                    g.h = (accents.end - accents.start + scale - 1) / scale;
                    out.glyphs.push_back(g);
                }
        }
    }
    size_t rowIndex = 0;
    for (size_t b = 1; b < big.size() && rowIndex < std::size(kRowsIV); ++b, ++rowIndex) {
        const char32_t* row = kRowsIV[rowIndex];
        size_t want = std::char_traits<char32_t>::length(row);
        const Run& band = big[b];
        std::vector<int> colCount(w, 0);
        std::vector<int> rowFill(size_t(band.end - band.start), 0);
        for (int y = band.start; y < band.end; ++y)
            for (uint32_t x = 0; x < w; ++x)
                if (alpha(x, uint32_t(y)) > 96) {
                    ++colCount[x];
                    ++rowFill[size_t(y - band.start)];
                }
        std::vector<Run> glyphs = runs(colCount, 0);
        // The last row may hold more glyphs than listed: only the listed ones (from the left) are used.
        while (glyphs.size() > want) {
            size_t best = 1;
            int bestGap = 1 << 30;
            // The cost favours closing small gaps that leave a narrow glyph (the two strokes of a quote) over
            // joining two whole glyphs that happen to stand close together.
            for (size_t i = 1; i < glyphs.size(); ++i) {
                int gap = (glyphs[i].start - glyphs[i - 1].end) * 3 + (glyphs[i].end - glyphs[i - 1].start);
                if (gap < bestGap) {
                    bestGap = gap;
                    best = i;
                }
            }
            glyphs[best - 1].end = glyphs[best].end;
            glyphs.erase(glyphs.begin() + long(best));
        }
        if (getenv("THOR_FONT_DEBUG")) fprintf(stderr, "band %d-%d: %zu glyphs for %zu\n", band.start, band.end, glyphs.size(), want);
        if (glyphs.size() != want) continue;
        int peak = *std::max_element(rowFill.begin(), rowFill.end());
        int baseline = 0;
        for (int y = 0; y < int(rowFill.size()); ++y)
            if (rowFill[size_t(y)] > peak * 45 / 100) baseline = y;
        for (size_t i = 0; i < want; ++i) {
            const Run& r = glyphs[i];
            Glyph g;
            g.codepoint = uint32_t(row[i]);
            g.x = r.start / scale;
            g.y = band.start / scale;
            g.w = (r.end - r.start + scale - 1) / scale;
            g.h = (band.end - band.start + scale - 1) / scale;
            g.baseline = baseline / scale;
            out.glyphs.push_back(g);
        }
    }
    if (out.glyphs.empty()) {
        if (error) *error = "no glyphs matched";
        return false;
    }
    storePixels(rgba, w, h, scale, out);
    finishGlyphs(out);
    return true;
}

}
