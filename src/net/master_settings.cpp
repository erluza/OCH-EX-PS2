#include "net/master_settings.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "platform/path.h"

namespace och::net::master {

namespace {
constexpr const char* kFileName = "master_client.conf";

void set_str(char* dst, int cap, const char* src) {
    if (!dst || cap <= 0) return;
    std::strncpy(dst, src ? src : "", static_cast<std::size_t>(cap - 1));
    dst[cap - 1] = '\0';
}
}  // namespace

MasterSettings master_settings_load() {
    MasterSettings s;
    std::FILE* f = std::fopen(savePath(kFileName), "r");
    if (!f) return s;

    char line[160];
    while (std::fgets(line, sizeof(line), f)) {
        char key[48], val[112];
        if (std::sscanf(line, "%47[^=]=%111[^\n]", key, val) != 2) continue;
        // Trim leading spaces in value.
        char* v = val;
        while (*v == ' ' || *v == '\t') ++v;

        if (std::strcmp(key, "host") == 0) set_str(s.host, sizeof(s.host), v);
        else if (std::strcmp(key, "http_port") == 0) s.http_port = std::atoi(v);
        else if (std::strcmp(key, "relay_port") == 0) s.relay_port = std::atoi(v);
        else if (std::strcmp(key, "last_code") == 0) set_str(s.last_code, sizeof(s.last_code), v);
    }
    std::fclose(f);

    if (s.http_port <= 0 || s.http_port > 65535) s.http_port = 10000;
    if (s.relay_port <= 0 || s.relay_port > 65535) s.relay_port = 25601;
    if (s.host[0] == '\0') set_str(s.host, sizeof(s.host), "127.0.0.1");
    return s;
}

void master_settings_save(const MasterSettings& s) {
    std::FILE* f = std::fopen(savePath(kFileName), "w");
    if (!f) return;
    std::fprintf(f,
                 "host=%s\n"
                 "http_port=%d\n"
                 "relay_port=%d\n"
                 "last_code=%s\n",
                 s.host, s.http_port, s.relay_port, s.last_code);
    std::fclose(f);
}

}  // namespace och::net::master
