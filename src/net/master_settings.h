#ifndef OCH_EX_NET_MASTER_SETTINGS_H
#define OCH_EX_NET_MASTER_SETTINGS_H

// Persisted Master Browser settings (one small key=value file in the platform
// save directory, next to external_servers.txt). Kept separate from the
// network directory client so host unit tests do not need platform/path.

namespace och::net::master {

struct MasterSettings {
    char host[80] = "192.168.0.152";  // master HTTP host (LAN IP default for the dev setup)
    int http_port = 10000;
    int relay_port = 25601;          // raw TCP relay used by the join string
    char last_code[16] = "";
};

// Missing file/keys fall back to defaults. Never fails hard.
MasterSettings master_settings_load();
void master_settings_save(const MasterSettings& s);

}  // namespace och::net::master

#endif
