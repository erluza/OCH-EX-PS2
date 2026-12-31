// Headless movement/C15 loopback harness for the production RemoteClient.
//
// Links the real engine objects (see tools/movement-loopback-pc.sh) but drives
// the network controller with a null World: it connects to the scripted
// Protocol-47 peer tests/fake47_move_server.py, consumes the S08 teleport
// through the real consume_teleport() path, confirms it with C06, sends one
// forced pitch-conversion probe and then throttled movement reports. The peer
// independently asserts the wire bytes (C15 fields, exact teleport confirm,
// engine->protocol pitch sign flip).
//
// This file is NOT part of GAME_SRCS and never enters the game binaries.

#include <cstdio>
#include <cstdlib>
#include <unistd.h>

#include "net/client_sync.h"
#include "platform/dialog.h"

int main(int argc, char** argv) {
    const int port = argc > 1 ? std::atoi(argv[1]) : 25591;

    // Exercise the production profile path: an empty config username makes the
    // controller log in with g_playerName (normalised by playerNameSet()).
    // OCH_TEST_PLAYER lets a manual run target a real Paper server with a
    // distinctive name; the scripted peer uses the default MoveLoop.
    ::unsetenv("OCH_NET_USER");
    const char* test_name = std::getenv("OCH_TEST_PLAYER");
    playerNameSet(test_name != nullptr && test_name[0] != '\0' ? test_name
                                                               : "MoveLoop");

    auto& rc = och::net::RemoteClient::instance();
    och::net::RemoteClientConfig cfg;
    cfg.host = "127.0.0.1";
    cfg.port = static_cast<std::uint16_t>(port);
    cfg.view_distance = 6;
    cfg.apply_budget = 2;
    rc.configure(cfg);

    // Pre-spawn guess; the scripted S08 is absolute so these are ignored for
    // position, but they exercise the current-pose argument.
    och::net::MotionPose cur;
    cur.x = -247.0;
    cur.y = 83.0;
    cur.z = 129.0;
    cur.yaw = 0.0f;
    cur.pitch = 0.0f;

    bool confirmed = false;
    bool forced = false;
    int since_confirm = 0;

    for (int i = 0; i < 1600; ++i) {  // up to ~8 s
        rc.frame(nullptr);

        och::net::MotionPose snap;
        if (rc.consume_teleport(cur, false, &snap)) {
            confirmed = true;
            cur = snap;
            std::printf("teleport -> feet %.2f %.2f %.2f yaw %.2f "
                        "enginePitch %.2f\n",
                        snap.x, snap.y, snap.z, snap.yaw, snap.pitch);

            // Engine +45 (up) must reach the wire as protocol -45 (down).
            och::net::MotionPose probe = snap;
            probe.pitch = 45.0f;
            rc.report_movement(probe, true, true);
            forced = true;

            // One-shot block interaction probes; the scripted peer asserts the
            // exact wire bytes (face remap + quantised cursor + Slot).
            rc.send_digging(och::net::proto47::DigStatus::started_destroy,
                            -247, 84, 129,
                            5);  // F_FORWARD (+Z) -> protocol SOUTH = 3
            och::net::proto47::SlotData hand;
            hand.block_id = 1;
            hand.count = 1;
            hand.damage = 0;
            rc.send_placement(-247, 83, 129,
                              3,  // F_TOP (+Y) -> protocol UP = 1
                              hand, 0.5f, 0.5f, 0.5f);
        }

        if (confirmed) {
            ++since_confirm;
            rc.report_movement(cur, true, false);  // throttled ~20 Hz
            if (since_confirm > 300) break;        // ~1.5 s of reports
        }

        ::usleep(5000);
    }

    const auto s = rc.stats();
    std::printf("joined=%d teleports=%d pospkts=%d anchor=%.2f,%.2f,%.2f "
                "err=%s\n",
                s.joined, s.teleports, s.position_packets, s.anchor_x,
                s.anchor_y, s.anchor_z, s.last_error.c_str());

    rc.disconnect();

    const bool ok = s.joined && confirmed && forced && s.teleports >= 1 &&
                    s.position_packets >= 2 && s.dig_packets >= 1 &&
                    s.place_packets >= 1;
    std::printf(ok ? "MOVEMENT_LOOPBACK_OK\n" : "MOVEMENT_LOOPBACK_FAIL\n");
    return ok ? 0 : 2;
}
