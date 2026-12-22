// geo_archive.cpp -- geo::vt archives: PMTiles v3 and MBTiles (a small read-only SQLite page reader), gzip, and the
// tile id of the Hilbert curve (docs/planet.md, "S4").
#include "rmtn/geo_vt.hpp"
#include "rmtn/media.hpp"
#include "rmtn/json.hpp"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <list>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

// The inflate that comes with stb_image (private to this file, like media.cpp's copy).
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_THREAD_LOCALS
#include "stb/stb_image.h"

namespace fs = std::filesystem;

namespace rmtn {
namespace geo {
namespace vt {

namespace detail { extern int gBreak; }     // the test switch of geo_mvt.cpp

// ---------------------------------------------------------------- gzip
std::vector<unsigned char> gunzip(const unsigned char* data, size_t size) {
    size_t pos = 0;
    if (size >= 2 && data[0] == 0x1f && data[1] == 0x8b) {
        if (size < 18 || data[2] != 8) throw std::runtime_error("gzip: not a deflate stream");
        const unsigned flags = data[3];
        pos = 10;
        if (flags & 4) { if (pos + 2 > size) throw std::runtime_error("gzip: truncated header"); pos += 2 + (data[pos] | (data[pos + 1] << 8)); }
        if (flags & 8) { while (pos < size && data[pos]) pos++; pos++; }
        if (flags & 16) { while (pos < size && data[pos]) pos++; pos++; }
        if (flags & 2) pos += 2;
        if (pos >= size) throw std::runtime_error("gzip: truncated header");
    }
    int outLen = 0;
    char* out = stbi_zlib_decode_noheader_malloc((const char*)data + pos, (int)(size - pos), &outLen);
    if (!out) throw std::runtime_error("gzip: corrupt deflate data");
    std::vector<unsigned char> v((unsigned char*)out, (unsigned char*)out + outLen);
    STBI_FREE(out);
    return v;
}

// ---------------------------------------------------------------- archive base
bool Archive::vector(int z, int x, int y, Tile& out) const {
    if (info().type != ArchiveInfo::TileType::Mvt && info().type != ArchiveInfo::TileType::Unknown)
        throw std::runtime_error("this archive holds picture tiles, not vector tiles");
    std::vector<unsigned char> bytes;
    if (!tile(z, x, y, bytes)) return false;
    out = decode(bytes);
    return true;
}

namespace {
std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// A file read by offset, one reader at a time.
class FileReader {
public:
    explicit FileReader(const std::string& path) : path_(path), f_(fs::u8path(path), std::ios::binary) {
        if (!f_) throw std::runtime_error("cannot read " + path);
        f_.seekg(0, std::ios::end);
        size_ = (uint64_t)f_.tellg();
    }
    bool read(uint64_t off, size_t n, std::vector<unsigned char>& out) const {
        std::lock_guard<std::mutex> lock(m_);
        if (off + n > size_) return false;
        out.resize(n);
        f_.clear();
        f_.seekg((std::streamoff)off);
        f_.read((char*)out.data(), (std::streamsize)n);
        return (size_t)f_.gcount() == n;
    }
    uint64_t size() const { return size_; }
    const std::string& path() const { return path_; }
private:
    std::string path_;
    mutable std::ifstream f_;
    mutable std::mutex m_;
    uint64_t size_ = 0;
};

// ---------------------------------------------------------------- PMTiles v3
uint64_t u64(const unsigned char* p) { uint64_t v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | p[i]; return v; }
int32_t i32(const unsigned char* p) { return (int32_t)(p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24); }

uint64_t pmVarint(const std::vector<unsigned char>& b, size_t& pos) {
    uint64_t r = 0;
    for (int shift = 0; shift < 64; shift += 7) {
        if (pos >= b.size()) throw std::runtime_error("pmtiles: truncated directory");
        const unsigned char c = b[pos++];
        r |= (uint64_t)(c & 0x7f) << shift;
        if (c < 0x80) return r;
    }
    throw std::runtime_error("pmtiles: bad varint in a directory");
}

struct PmEntry { uint64_t id = 0, offset = 0, length = 0, run = 0; };

std::vector<PmEntry> parseDirectory(const std::vector<unsigned char>& b) {
    size_t pos = 0;
    const uint64_t n = pmVarint(b, pos);
    if (n > b.size()) throw std::runtime_error("pmtiles: a directory claims more entries than bytes");
    std::vector<PmEntry> e((size_t)n);
    uint64_t last = 0;
    for (auto& x : e) { last += pmVarint(b, pos); x.id = last; }
    for (auto& x : e) x.run = pmVarint(b, pos);
    for (auto& x : e) x.length = pmVarint(b, pos);
    for (size_t i = 0; i < e.size(); i++) {
        const uint64_t v = pmVarint(b, pos);
        e[i].offset = (v == 0 && i > 0) ? e[i - 1].offset + e[i - 1].length : v - 1;
    }
    return e;
}

class PmTiles : public Archive {
public:
    explicit PmTiles(const std::string& path) : file_(path) {
        std::vector<unsigned char> h;
        if (!file_.read(0, 127, h) || std::memcmp(h.data(), "PMTiles", 7) != 0) throw std::runtime_error(path + ": not a PMTiles archive");
        if (h[7] != 3) throw std::runtime_error(path + ": PMTiles version " + std::to_string(h[7]) + " (only version 3 is read)");
        rootOff_ = u64(&h[8]); rootLen_ = u64(&h[16]);
        metaOff_ = u64(&h[24]); metaLen_ = u64(&h[32]);
        leafOff_ = u64(&h[40]); dataOff_ = u64(&h[56]);
        info_.tileCount = u64(&h[72]);
        internal_ = h[97]; tileComp_ = h[98];
        const int type = h[99];
        info_.type = type == 1 ? ArchiveInfo::TileType::Mvt : type == 2 ? ArchiveInfo::TileType::Png : type == 3 ? ArchiveInfo::TileType::Jpeg
                   : type == 4 ? ArchiveInfo::TileType::Webp : type == 5 ? ArchiveInfo::TileType::Avif : ArchiveInfo::TileType::Unknown;
        info_.minZoom = h[100]; info_.maxZoom = h[101];
        info_.format = "pmtiles";
        info_.hasBounds = true;
        info_.bounds = { i32(&h[102]) / 1e7, i32(&h[106]) / 1e7, i32(&h[110]) / 1e7, i32(&h[114]) / 1e7 };
        if (internal_ > 2 || tileComp_ > 2)
            throw std::runtime_error(path + ": the archive is compressed with " + (std::max(internal_, tileComp_) == 3 ? "brotli" : "zstd") +
                                     ", which this reader does not decode; use a gzip build (the Protomaps daily builds are gzip)");
        root_ = parseDirectory(plain(rootOff_, rootLen_));
        if (metaLen_) {
            try {
                std::vector<unsigned char> m = plain(metaOff_, metaLen_);
                info_.json.assign(m.begin(), m.end());
                const Json j = Json::parse(info_.json);
                if (j.isObject()) {
                    if (j["name"].isString()) info_.name = j["name"].asString();
                    if (j["attribution"].isString()) info_.attribution = j["attribution"].asString();
                    if (j["description"].isString()) info_.description = j["description"].asString();
                }
            } catch (const std::exception&) {}
        }
    }
    const ArchiveInfo& info() const override { return info_; }

    bool tile(int z, int x, int y, std::vector<unsigned char>& out) const override {
        if (z < 0 || z > 31 || x < 0 || y < 0 || (uint64_t)x >= (1ull << z) || (uint64_t)y >= (1ull << z)) return false;
        uint64_t off = 0, len = 0;
        if (!find(pmtilesId(z, x, y), off, len)) return false;
        std::vector<unsigned char> raw;
        if (!file_.read(dataOff_ + off, (size_t)len, raw)) throw std::runtime_error(file_.path() + ": a tile points past the end of the file");
        if (tileComp_ == 2 || (tileComp_ == 0 && raw.size() > 2 && raw[0] == 0x1f && raw[1] == 0x8b)) out = gunzip(raw.data(), raw.size());
        else out = std::move(raw);
        return true;
    }

    bool anyTile(int z, int& x, int& y) const override {
        const uint64_t lo = ((1ull << (2 * z)) - 1) / 3, hi = ((1ull << (2 * (z + 1))) - 1) / 3;
        uint64_t id = 0;
        if (!firstIn(root_, lo, hi, id, 0)) return false;
        int zz;
        pmtilesCoord(id, zz, x, y);
        return zz == z;
    }

private:
    std::vector<unsigned char> plain(uint64_t off, uint64_t len) const {
        std::vector<unsigned char> raw;
        if (!file_.read(off, (size_t)len, raw)) throw std::runtime_error(file_.path() + ": truncated archive");
        return internal_ == 2 ? gunzip(raw.data(), raw.size()) : raw;
    }
    const std::vector<PmEntry>& leaf(uint64_t off, uint64_t len) const {
        std::lock_guard<std::mutex> lock(m_);
        auto it = leaves_.find(off);
        if (it == leaves_.end()) it = leaves_.emplace(off, parseDirectory(plain(leafOff_ + off, len))).first;
        return it->second;
    }
    // The entry that holds `id` in a sorted directory: the last one that starts at or before it.
    static const PmEntry* floorEntry(const std::vector<PmEntry>& d, uint64_t id) {
        auto it = std::upper_bound(d.begin(), d.end(), id, [](uint64_t v, const PmEntry& e) { return v < e.id; });
        return it == d.begin() ? nullptr : &*(it - 1);
    }
    bool find(uint64_t id, uint64_t& off, uint64_t& len) const {
        const std::vector<PmEntry>* d = &root_;
        for (int depth = 0; depth < 4; depth++) {
            const PmEntry* e = floorEntry(*d, id);
            if (!e) return false;
            if (e->run > 0) {
                if (id >= e->id + e->run) return false;
                off = e->offset; len = e->length;
                return true;
            }
            d = &leaf(e->offset, e->length);
        }
        return false;
    }
    bool firstIn(const std::vector<PmEntry>& d, uint64_t lo, uint64_t hi, uint64_t& id, int depth) const {
        if (depth > 3) return false;
        for (size_t i = 0; i < d.size(); i++) {
            const PmEntry& e = d[i];
            const uint64_t span = d[i].run > 0 ? e.id + e.run : (i + 1 < d.size() ? d[i + 1].id : ~0ull);
            if (span <= lo) continue;
            if (e.id >= hi) break;
            if (e.run > 0) { id = std::max(e.id, lo); return true; }
            if (firstIn(leaf(e.offset, e.length), lo, hi, id, depth + 1)) return true;
        }
        return false;
    }
    FileReader file_;
    ArchiveInfo info_;
    uint64_t rootOff_ = 0, rootLen_ = 0, metaOff_ = 0, metaLen_ = 0, leafOff_ = 0, dataOff_ = 0;
    int internal_ = 2, tileComp_ = 2;
    std::vector<PmEntry> root_;
    mutable std::map<uint64_t, std::vector<PmEntry>> leaves_;
    mutable std::mutex m_;
};

// ---------------------------------------------------------------- a read-only SQLite file
class Sqlite {
public:
    explicit Sqlite(const std::string& path) : file_(path) {
        std::vector<unsigned char> h;
        if (!file_.read(0, 100, h) || std::memcmp(h.data(), "SQLite format 3", 15) != 0) throw std::runtime_error(path + ": not a SQLite database");
        pageSize_ = (uint32_t)(h[16] << 8 | h[17]);
        if (pageSize_ == 1) pageSize_ = 65536;
        usable_ = pageSize_ - h[20];
        pages_ = (uint32_t)(file_.size() / pageSize_);
        if (h[56] != 0 || h[57] != 0 || h[58] != 0 || h[59] != 1) throw std::runtime_error(path + ": the database is not UTF-8 text");
        if (pageSize_ < 512 || usable_ < 480) throw std::runtime_error(path + ": unsupported SQLite page size");
    }
    struct Col {                                           // one decoded record column
        int type = 0;                                      // serial type
        int64_t i = 0;
        double d = 0;
        std::string s;                                     // text or blob bytes
        bool isNull() const { return type == 0; }
        bool isBlob() const { return type >= 12 && type % 2 == 0; }
    };

    // Visits every row of a table b-tree: (rowid, record payload local part, total payload size, first overflow page).
    // Calls `fn(rowid, cells)` with the first `want` columns decoded (a blob that is longer than the local part is not
    // loaded: only its type is known), or all columns when want < 0.
    template <class F> void scan(uint32_t root, int want, F fn) const { scanPage(root, want, fn, 0); }

    // The whole record of one row.
    bool row(uint32_t root, uint64_t rowid, std::vector<Col>& cols) const {
        uint32_t page = root;
        for (int depth = 0; depth < 20; depth++) {
            const std::vector<unsigned char>& p = *get(page);
            const size_t base = page == 1 ? 100 : 0;
            const int type = p[base];
            const int n = p[base + 3] << 8 | p[base + 4];
            if (type == 0x05) {
                const uint32_t right = be32(&p[base + 8]);
                uint32_t next = right;
                int lo = 0, hi = n - 1;                      // the first cell whose key (the largest rowid on its left) >= rowid
                while (lo <= hi) {
                    const int mid = (lo + hi) / 2;
                    const size_t c = cellOffset(p, base + 12, mid);
                    size_t q = c + 4;
                    const uint64_t key = varint(p, q);
                    if (key >= rowid) { next = be32(&p[c]); hi = mid - 1; } else lo = mid + 1;
                }
                page = next;
                continue;
            }
            if (type != 0x0d) throw std::runtime_error("sqlite: unexpected page type " + std::to_string(type) + " in a table");
            int lo = 0, hi = n - 1;
            while (lo <= hi) {
                const int mid = (lo + hi) / 2;
                size_t c = cellOffset(p, base + 8, mid);
                const uint64_t size = varint(p, c);
                const uint64_t id = varint(p, c);
                if (id == rowid) { decodeRecord(p, c, size, true, -1, cols); return true; }
                if (id < rowid) lo = mid + 1; else hi = mid - 1;
            }
            return false;
        }
        return false;
    }

    // sqlite_master: type, name, tbl_name, rootpage, sql.
    struct Master { std::string type, name, table, sql; uint32_t root = 0; };
    std::vector<Master> master() const {
        std::vector<Master> out;
        scan(1, 5, [&](uint64_t, std::vector<Col>& c) {
            if (c.size() < 5) return;
            out.push_back({ c[0].s, c[1].s, c[2].s, c[4].s, (uint32_t)c[3].i });
        });
        return out;
    }

private:
    static uint32_t be32(const unsigned char* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
    static uint64_t varint(const std::vector<unsigned char>& p, size_t& pos) {
        uint64_t v = 0;
        for (int i = 0; i < 8; i++) {
            if (pos >= p.size()) throw std::runtime_error("sqlite: truncated varint");
            const unsigned char c = p[pos++];
            v = v << 7 | (c & 0x7f);
            if (!(c & 0x80)) return v;
        }
        if (pos >= p.size()) throw std::runtime_error("sqlite: truncated varint");
        return v << 8 | p[pos++];
    }
    static size_t cellOffset(const std::vector<unsigned char>& p, size_t array, int i) { return (size_t)(p[array + 2 * (size_t)i] << 8 | p[array + 2 * (size_t)i + 1]); }

    std::shared_ptr<const std::vector<unsigned char>> get(uint32_t no) const {
        std::lock_guard<std::mutex> lock(m_);
        auto it = cache_.find(no);
        if (it != cache_.end()) { lru_.splice(lru_.begin(), lru_, it->second.second); return it->second.first; }
        if (no < 1 || no > pages_) throw std::runtime_error("sqlite: page " + std::to_string(no) + " is outside the file");
        auto page = std::make_shared<std::vector<unsigned char>>();
        if (!file_.read((uint64_t)(no - 1) * pageSize_, pageSize_, *page)) throw std::runtime_error("sqlite: truncated file");
        lru_.push_front(no);
        cache_[no] = { page, lru_.begin() };
        if (cache_.size() > 512) { cache_.erase(lru_.back()); lru_.pop_back(); }
        return page;
    }

    // The record at p[c..]: `total` payload bytes, of which some are local; follows the overflow chain when `full`.
    void decodeRecord(const std::vector<unsigned char>& p, size_t c, uint64_t total, bool tableLeaf, int want, std::vector<Col>& cols) const {
        const uint64_t U = usable_, X = tableLeaf ? U - 35 : ((U - 12) * 64 / 255) - 23, M = ((U - 12) * 32 / 255) - 23;
        uint64_t local = total;
        if (total > X) { const uint64_t K = M + (total - M) % (U - 4); local = K <= X ? K : M; }
        if (c + local > p.size()) throw std::runtime_error("sqlite: a cell runs past its page");
        std::vector<unsigned char> payload(p.begin() + (long)c, p.begin() + (long)(c + local));
        if (local < total && want < 0) {                                       // the rest is on overflow pages
            uint32_t next = c + local + 4 <= p.size() ? be32(&p[c + local]) : 0;
            while (payload.size() < total && next) {
                const auto o = get(next);
                const size_t take = (size_t)std::min<uint64_t>(U - 4, total - payload.size());
                payload.insert(payload.end(), o->begin() + 4, o->begin() + 4 + (long)take);
                next = be32(&(*o)[0]);
            }
            if (payload.size() < total) throw std::runtime_error("sqlite: an overflow chain ends early");
        }
        size_t pos = 0;
        const uint64_t hdr = varint(payload, pos);
        std::vector<int> types;
        while (pos < hdr) types.push_back((int)varint(payload, pos));
        size_t at = (size_t)hdr;
        cols.clear();
        for (size_t k = 0; k < types.size(); k++) {
            if (want >= 0 && (int)k >= want) break;
            Col col;
            col.type = types[k];
            const int t = types[k];
            size_t n = 0;
            if (t >= 1 && t <= 6) n = t <= 4 ? (size_t)t : t == 5 ? 6 : 8;
            else if (t == 7) n = 8;
            else if (t >= 12) n = (size_t)(t - 12 - (t % 2 ? 1 : 0)) / 2;
            if (t >= 12 && at + n > payload.size()) {                          // not loaded (it lives on overflow pages): leave it empty
                col.s.clear();
                cols.push_back(col);
                at += n;
                continue;
            }
            if (at + n > payload.size()) throw std::runtime_error("sqlite: a record is shorter than its header says");
            if (t >= 1 && t <= 6) {
                int64_t v = (signed char)payload[at];
                for (size_t b = 1; b < n; b++) v = v << 8 | payload[at + b];
                col.i = v;
            } else if (t == 7) {
                uint64_t u = 0;
                for (size_t b = 0; b < 8; b++) u = u << 8 | payload[at + b];
                std::memcpy(&col.d, &u, 8);
            } else if (t == 8) col.i = 0;
            else if (t == 9) col.i = 1;
            else if (t >= 12) col.s.assign((const char*)&payload[at], n);
            at += n;
            cols.push_back(std::move(col));
        }
    }

    template <class F> void scanPage(uint32_t page, int want, F& fn, int depth) const {
        if (depth > 20) throw std::runtime_error("sqlite: b-tree too deep");
        const auto pp = get(page);
        const std::vector<unsigned char>& p = *pp;
        const size_t base = page == 1 ? 100 : 0;
        const int type = p[base];
        const int n = p[base + 3] << 8 | p[base + 4];
        if (type == 0x05) {
            for (int i = 0; i < n; i++) scanPage(be32(&p[cellOffset(p, base + 12, i)]), want, fn, depth + 1);
            scanPage(be32(&p[base + 8]), want, fn, depth + 1);
            return;
        }
        if (type != 0x0d) throw std::runtime_error("sqlite: unexpected page type " + std::to_string(type) + " in a table");
        std::vector<Col> cols;
        for (int i = 0; i < n; i++) {
            size_t c = cellOffset(p, base + 8, i);
            const uint64_t size = varint(p, c);
            const uint64_t id = varint(p, c);
            decodeRecord(p, c, size, true, want, cols);
            fn(id, cols);
        }
    }

    FileReader file_;
    uint32_t pageSize_ = 4096, usable_ = 4096, pages_ = 0;
    mutable std::mutex m_;
    mutable std::list<uint32_t> lru_;
    mutable std::unordered_map<uint32_t, std::pair<std::shared_ptr<std::vector<unsigned char>>, std::list<uint32_t>::iterator>> cache_;
};

// The column names of a CREATE TABLE statement, in order.
std::vector<std::string> columnNames(const std::string& sql) {
    std::vector<std::string> names;
    const size_t open = sql.find('(');
    if (open == std::string::npos) return names;
    int depth = 0;
    std::string part;
    auto flush = [&] {
        size_t a = part.find_first_not_of(" \t\r\n\"`[");
        if (a != std::string::npos) {
            size_t b = part.find_first_of(" \t\r\n\"`],", a);
            names.push_back(lower(part.substr(a, b == std::string::npos ? std::string::npos : b - a)));
        }
        part.clear();
    };
    for (size_t i = open + 1; i < sql.size(); i++) {
        const char c = sql[i];
        if (c == '(') depth++;
        if (c == ')') { if (depth == 0) break; depth--; }
        if (c == ',' && depth == 0) { flush(); continue; }
        part += c;
    }
    flush();
    return names;
}

// ---------------------------------------------------------------- MBTiles
class MbTiles : public Archive {
public:
    explicit MbTiles(const std::string& path) : db_(path), path_(path) {
        std::string tilesSql;
        std::string metaRoot;
        uint32_t metaPage = 0;
        for (const auto& m : db_.master()) {
            if (m.name == "tiles" && m.type == "table") { tilesRoot_ = m.root; tilesSql = m.sql; }
            else if (m.name == "tiles" && m.type == "view") throw std::runtime_error(path + ": the `tiles` of this MBTiles is a view over map and images tables (a deduplicated file); only a plain `tiles` table is read");
            else if (m.name == "metadata" && m.type == "table") metaPage = m.root;
        }
        if (!tilesRoot_) throw std::runtime_error(path + ": no `tiles` table; not an MBTiles file");
        const std::vector<std::string> names = columnNames(tilesSql);
        auto idx = [&](const char* n, int def) { for (size_t i = 0; i < names.size(); i++) if (names[i] == n) return (int)i; return def; };
        cz_ = idx("zoom_level", 0); cx_ = idx("tile_column", 1); cy_ = idx("tile_row", 2); cd_ = idx("tile_data", 3);
        info_.format = "mbtiles";
        std::map<std::string, std::string> meta;
        if (metaPage) db_.scan(metaPage, 2, [&](uint64_t, std::vector<Sqlite::Col>& c) { if (c.size() >= 2) meta[c[0].s] = c[1].s; });
        info_.name = meta["name"];
        info_.attribution = meta["attribution"];
        info_.description = meta["description"];
        info_.json = meta["json"];
        const std::string fmt = lower(meta["format"]);
        info_.type = fmt == "pbf" || fmt == "mvt" ? ArchiveInfo::TileType::Mvt : fmt == "png" ? ArchiveInfo::TileType::Png
                   : fmt == "jpg" || fmt == "jpeg" ? ArchiveInfo::TileType::Jpeg : fmt == "webp" ? ArchiveInfo::TileType::Webp : ArchiveInfo::TileType::Unknown;
        if (!meta["bounds"].empty()) {
            double w, s, e, n;
            if (std::sscanf(meta["bounds"].c_str(), "%lf,%lf,%lf,%lf", &w, &s, &e, &n) == 4) { info_.hasBounds = true; info_.bounds = { w, s, e, n }; }
        }
        if (!meta["tilesize"].empty()) info_.tileSize = std::atoi(meta["tilesize"].c_str());
        index();
        info_.tileCount = keys_.size();
        if (!keys_.empty()) {
            info_.minZoom = (int)(keys_.front().key >> 58);
            info_.maxZoom = (int)(keys_.back().key >> 58);
        }
        if (!meta["minzoom"].empty()) info_.minZoom = std::atoi(meta["minzoom"].c_str());
        if (!meta["maxzoom"].empty()) info_.maxZoom = std::atoi(meta["maxzoom"].c_str());
    }
    const ArchiveInfo& info() const override { return info_; }

    bool tile(int z, int x, int y, std::vector<unsigned char>& out) const override {
        if (z < 0 || z > 30 || x < 0 || y < 0 || (uint64_t)x >= (1ull << z) || (uint64_t)y >= (1ull << z)) return false;
        const int row = detail::gBreak == 4 ? y : (int)((1ull << z) - 1 - (uint64_t)y);          // TMS rows count from the south
        const uint64_t k = pack(z, x, row);
        auto it = std::lower_bound(keys_.begin(), keys_.end(), k, [](const Key& a, uint64_t v) { return a.key < v; });
        if (it == keys_.end() || it->key != k) return false;
        std::vector<Sqlite::Col> cols;
        if (!db_.row(tilesRoot_, it->rowid, cols) || (int)cols.size() <= cd_) return false;
        const std::string& s = cols[(size_t)cd_].s;
        if (s.size() >= 2 && (unsigned char)s[0] == 0x1f && (unsigned char)s[1] == 0x8b) out = gunzip((const unsigned char*)s.data(), s.size());
        else out.assign(s.begin(), s.end());
        return true;
    }

    bool anyTile(int z, int& x, int& y) const override {
        const uint64_t lo = pack(z, 0, 0);
        auto it = std::lower_bound(keys_.begin(), keys_.end(), lo, [](const Key& a, uint64_t v) { return a.key < v; });
        if (it == keys_.end() || (int)(it->key >> 58) != z) return false;
        x = (int)((it->key >> 29) & 0x1fffffff);
        y = (int)((1ull << z) - 1 - (it->key & 0x1fffffff));
        return true;
    }

private:
    struct Key { uint64_t key, rowid; };
    static uint64_t pack(int z, int x, int row) { return (uint64_t)z << 58 | (uint64_t)x << 29 | (uint64_t)row; }
    void index() {
        db_.scan(tilesRoot_, std::max({ cz_, cx_, cy_ }) + 1, [&](uint64_t rowid, std::vector<Sqlite::Col>& c) {
            if ((int)c.size() <= std::max({ cz_, cx_, cy_ })) return;
            const int64_t z = c[(size_t)cz_].i, x = c[(size_t)cx_].i, y = c[(size_t)cy_].i;
            if (z < 0 || z > 30 || x < 0 || y < 0) return;
            keys_.push_back({ pack((int)z, (int)x, (int)y), rowid });
        });
        std::sort(keys_.begin(), keys_.end(), [](const Key& a, const Key& b) { return a.key < b.key; });
    }
    Sqlite db_;
    std::string path_;
    ArchiveInfo info_;
    uint32_t tilesRoot_ = 0;
    int cz_ = 0, cx_ = 1, cy_ = 2, cd_ = 3;
    std::vector<Key> keys_;
};
} // namespace

// ---------------------------------------------------------------- tile ids
namespace {
void rotate(uint64_t n, uint64_t& x, uint64_t& y, uint64_t rx, uint64_t ry) {
    if (ry == 0) {
        if (rx == 1) { x = n - 1 - x; y = n - 1 - y; }
        std::swap(x, y);
    }
}
} // namespace

uint64_t pmtilesId(int z, int x, int y) {
    if (detail::gBreak == 1) std::swap(x, y);
    const uint64_t n = 1ull << z;
    uint64_t acc = ((1ull << (2 * z)) - 1) / 3, d = 0, tx = (uint64_t)x, ty = (uint64_t)y;
    for (uint64_t s = n / 2; s > 0; s /= 2) {
        const uint64_t rx = (tx & s) > 0, ry = (ty & s) > 0;
        d += s * s * ((3 * rx) ^ ry);
        rotate(n, tx, ty, rx, ry);
    }
    return acc + d;
}

void pmtilesCoord(uint64_t id, int& z, int& x, int& y) {
    uint64_t acc = 0;
    z = 0;
    for (;; z++) {
        const uint64_t count = 1ull << (2 * z);
        if (id < acc + count) break;
        acc += count;
    }
    uint64_t t = id - acc, tx = 0, ty = 0;
    for (uint64_t s = 1; s < (1ull << z); s *= 2) {
        const uint64_t rx = 1 & (t / 2), ry = 1 & (t ^ rx);
        rotate(s, tx, ty, rx, ry);
        tx += s * rx;
        ty += s * ry;
        t /= 4;
    }
    x = (int)tx;
    y = (int)ty;
}

// ---------------------------------------------------------------- opening
std::shared_ptr<const Archive> openPmtiles(const std::string& path) { return std::make_shared<PmTiles>(media::resolve(path)); }
std::shared_ptr<const Archive> openMbtiles(const std::string& path) { return std::make_shared<MbTiles>(media::resolve(path)); }

std::shared_ptr<const Archive> openArchive(const std::string& path) {
    static std::mutex m;
    static std::map<std::string, std::shared_ptr<const Archive>> all;
    std::lock_guard<std::mutex> lock(m);
    const std::string full = media::resolve(path);
    auto it = all.find(full);
    if (it != all.end()) return it->second;
    const std::string ext = lower(fs::u8path(full).extension().string());
    std::shared_ptr<const Archive> a;
    if (ext == ".pmtiles") a = std::make_shared<PmTiles>(full);
    else if (ext == ".mbtiles") a = std::make_shared<MbTiles>(full);
    else throw std::runtime_error(path + ": a tile archive is a .pmtiles or .mbtiles file");
    return all[full] = a;
}

} } } // rmtn::geo::vt
