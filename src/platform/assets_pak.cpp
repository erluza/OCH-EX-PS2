#include "platform/assets_pak.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct Entry {
    uint32_t hash;
    uint32_t nameOffset;
    uint32_t dataOffset;
    uint32_t size;
};

bool s_loaded = false;   // a pak is open: table/names below are valid
bool s_triedCwd = false;
std::string s_pakPath;
std::vector<Entry> s_entries;
std::vector<char> s_names;
std::vector<std::string> s_triedPaths;

uint32_t be32(const unsigned char* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

uint32_t hashKey(const std::string& lower) {
    uint32_t h = 0x811C9DC5u;
    for (char c : lower) {
        h ^= (unsigned char)c;
        h *= 0x01000193u;
    }
    return h;
}

// "a\\b//c" -> "a/b/c", lowercase, no leading "./" or "/".
std::string normalize(const char* key) {
    std::string out;
    out.reserve(strlen(key));
    for (const char* p = key; *p; p++) {
        char c = *p == '\\' ? '/' : *p;
        if (c == '/' && (out.empty() || out.back() == '/')) continue;
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        out += c;
    }
    while (out.size() > 2 && out[0] == '.' && out[1] == '/') out.erase(0, 2);
    return out;
}

// Candidate pak keys for a caller path, best first: the part from the
// first "data/" on, then the whole normalized path.
void candidateKeys(const char* keyOrPath, std::string out[2], int& count) {
    count = 0;
    std::string flat = keyOrPath;
    for (char& c : flat)
        if (c == '\\') c = '/';
    const std::string::size_type at = flat.find("data/");
    if (at != std::string::npos) out[count++] = normalize(flat.c_str() + at);
    std::string whole = normalize(keyOrPath);
    if (count == 0 || whole != out[0]) out[count++] = whole;
}

// "mass:/MCOLDGEN/data/images/x.png" -> "mass:/MCOLDGEN/assets.pak".
bool pakPathNearData(const char* keyOrPath, std::string& out) {
    std::string flat = keyOrPath;
    for (char& c : flat)
        if (c == '\\') c = '/';
    const std::string::size_type at = flat.find("/data/");
    if (at == std::string::npos) return false;
    out = flat.substr(0, at + 1) + "assets.pak";
    return true;
}

bool loadPak(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    unsigned char header[32];
    bool ok = fread(header, 1, sizeof(header), f) == sizeof(header) &&
              memcmp(header, "MCPK", 4) == 0 && be32(header + 4) == 1;
    uint32_t count = 0, tableOff = 0, namesOff = 0, namesBytes = 0;
    if (ok) {
        count = be32(header + 8);
        tableOff = be32(header + 12);
        namesOff = be32(header + 16);
        namesBytes = be32(header + 20);
        // Bound the table before allocating from header values, and keep
        // table+names inside the actual file (64-bit math: no overflow).
        ok = count > 0 && count <= (1u << 20) && namesBytes > 0 && namesBytes <= (64u << 20);
        if (ok && fseek(f, 0, SEEK_END) == 0) {
            const long fileSize = ftell(f);
            ok = fileSize > 0 &&
                 (uint64_t)tableOff + (uint64_t)count * 16 <= (uint64_t)fileSize &&
                 (uint64_t)namesOff + namesBytes <= (uint64_t)fileSize;
        } else {
            ok = false;
        }
    }
    std::vector<Entry> entries;
    std::vector<char> names;
    if (ok) {
        entries.resize(count);
        ok = fseek(f, (long)tableOff, SEEK_SET) == 0;
        std::vector<unsigned char> raw((std::size_t)count * 16);
        ok = ok && fread(raw.data(), 1, raw.size(), f) == raw.size();
        if (ok) {
            for (uint32_t i = 0; i < count; i++) {
                const unsigned char* e = raw.data() + (std::size_t)i * 16;
                entries[i] = Entry{be32(e), be32(e + 4), be32(e + 8), be32(e + 12)};
            }
            names.resize(namesBytes);
            ok = fseek(f, (long)namesOff, SEEK_SET) == 0 &&
                 fread(names.data(), 1, names.size(), f) == names.size();
        }
    }
    fclose(f);
    if (!ok) return false;
    s_pakPath = path;
    s_entries = entries;
    s_names = names;
    s_loaded = true;
    return true;
}

void ensurePak(const char* keyOrPath) {
    if (s_loaded) return;
    std::string near;
    if (pakPathNearData(keyOrPath, near)) {
        bool tried = false;
        for (const std::string& p : s_triedPaths)
            tried = tried || p == near;
        if (!tried) {
            s_triedPaths.push_back(near);
            if (loadPak(near)) return;
        }
    }
    if (!s_triedCwd) {
        s_triedCwd = true;
        loadPak("assets.pak");
    }
}

const Entry* findEntry(const std::string& lowerKey) {
    if (!s_loaded) return nullptr;
    const uint32_t hash = hashKey(lowerKey);
    std::size_t lo = 0, hi = s_entries.size();
    while (lo < hi) {
        const std::size_t mid = (lo + hi) / 2;
        if (s_entries[mid].hash < hash)
            lo = mid + 1;
        else
            hi = mid;
    }
    for (std::size_t i = lo; i < s_entries.size() && s_entries[i].hash == hash; i++) {
        const uint32_t off = s_entries[i].nameOffset;
        if (off >= s_names.size()) continue;  // corrupt table: never read OOB
        const char* name = s_names.data() + off;
        if (!std::memchr(name, '\0', s_names.size() - off)) continue;
        if (normalize(name) == lowerKey) return &s_entries[i];
    }
    return nullptr;
}

} // namespace

bool assetsPakHas(const char* keyOrPath) {
    if (!keyOrPath || !*keyOrPath) return false;
    ensurePak(keyOrPath);
    if (!s_loaded) return false;
    std::string keys[2];
    int count = 0;
    candidateKeys(keyOrPath, keys, count);
    for (int i = 0; i < count; i++)
        if (findEntry(keys[i])) return true;
    return false;
}

unsigned char* assetsPakReadAll(const char* keyOrPath, std::size_t* outSize) {
    if (outSize) *outSize = 0;
    if (!keyOrPath || !*keyOrPath) return nullptr;
    ensurePak(keyOrPath);
    if (!s_loaded) return nullptr;
    std::string keys[2];
    int count = 0;
    candidateKeys(keyOrPath, keys, count);
    const Entry* entry = nullptr;
    for (int i = 0; i < count && !entry; i++)
        entry = findEntry(keys[i]);
    if (!entry) return nullptr;
    if (entry->size > (64u << 20)) return nullptr;  // corrupt entry; PNGs are small
    unsigned char* buf = (unsigned char*)malloc(entry->size ? entry->size : 1);
    if (!buf) return nullptr;
    FILE* f = fopen(s_pakPath.c_str(), "rb");
    if (!f || fseek(f, (long)entry->dataOffset, SEEK_SET) != 0 ||
        (entry->size && fread(buf, 1, entry->size, f) != entry->size)) {
        if (f) fclose(f);
        free(buf);
        return nullptr;
    }
    fclose(f);
    if (outSize) *outSize = entry->size;
    return buf;
}
