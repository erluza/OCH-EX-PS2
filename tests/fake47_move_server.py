#!/usr/bin/env python3
"""Scripted Protocol 47 peer for tests/net_movement_loopback_pc.cpp.

Sends Login Success + Join Game + an absolute S08 teleport with a known
protocol pitch, then drains client frames for a few seconds and asserts:
  * C15 Client Settings: en_US, view 6, chat 0, colors 1, mask 0x7f
  * a C06 confirming the S08 exactly (feet xyz, yaw, protocol pitch +30)
  * a forced report whose ENGINE pitch was converted (engine +45 -> wire -45)
  * the C00 Keep Alive is answered.

Prints MOVE_SERVER_OK / MOVE_SERVER_FAIL and exits 0/2. Self-contained: it does
NOT need a real Minecraft server.
"""
import socket, struct, sys, time

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 25591
DEADLINE = float(sys.argv[2]) if len(sys.argv) > 2 else 5.0


def ev(n):
    n &= 0xFFFFFFFF
    out = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        if n:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


def dv(buf, i):
    shift = 0
    val = 0
    while True:
        b = buf[i]
        i += 1
        val |= (b & 0x7F) << shift
        if not (b & 0x80):
            return val, i
        shift += 7


def es(s):
    b = s.encode()
    return ev(len(b)) + b


def unpack_pos(b, i):
    """Unpack a 1.8 packed Position (8 bytes: x26 y12 z26) at offset i."""
    v = struct.unpack(">Q", b[i:i + 8])[0]
    x = v >> 38
    y = (v >> 26) & 0xFFF
    z = v & 0x3FFFFFF
    if x >= 1 << 25:
        x -= 1 << 26
    if y >= 1 << 11:
        y -= 1 << 12
    if z >= 1 << 25:
        z -= 1 << 26
    return x, y, z, i + 8


def frame(p):
    return ev(len(p)) + p


def pkt(pid, body=b""):
    return frame(ev(pid) + body)


class R:
    def __init__(self, c):
        self.c = c
        self.b = b""

    def frame(self):
        while True:
            try:
                ln, i = dv(self.b, 0)
            except (IndexError, ValueError):
                ln = None
                i = 0
            if ln is not None and len(self.b) >= i + ln:
                p = self.b[i:i + ln]
                self.b = self.b[i + ln:]
                return p
            d = self.c.recv(4096)
            if not d:
                raise ConnectionError("closed")
            self.b += d

    def string(self, b, i):
        ln, i = dv(b, i)
        return b[i:i + ln].decode(), i + ln


srv = socket.socket()
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", PORT))
srv.listen(1)
srv.settimeout(5.0)
print(f"move server listening {PORT}", flush=True)

fail = None
login_name = None
c06 = []
c07 = []
c08 = []
c15 = None
c00 = 0
conn = None
try:
    conn, _ = srv.accept()
    conn.settimeout(0.4)
    r = R(conn)

    hs = r.frame()
    assert hs[0] == 0x00
    _, i = dv(hs, 1)
    _, i = r.string(hs, i)
    nxt, _ = dv(hs, i + 2)
    assert nxt == 2

    ls = r.frame()
    assert ls[0] == 0x00
    name, _ = r.string(ls, 1)
    login_name = name
    print(f"login {name}", flush=True)

    conn.sendall(pkt(0x02, es("00000000-0000-0000-0000-000000000001") + es(name)))
    conn.sendall(pkt(0x01, struct.pack(">iBBBB", 100, 0, 0, 2, 20) + es("default") + b"\x00"))

    # Absolute S08: feet (-247.5, 84, 129.5), yaw 0, protocol pitch +30 (down).
    s08 = struct.pack(">dddffB", -247.5, 84.0, 129.5, 0.0, 30.0, 0)
    conn.sendall(pkt(0x08, s08))
    conn.sendall(pkt(0x00, ev(777)))  # keep alive

    end = time.time() + DEADLINE
    while time.time() < end:
        try:
            f = r.frame()
        except socket.timeout:
            continue
        except ConnectionError:
            break
        pid, j = dv(f, 0)
        if pid == 0x15:
            loc, k = r.string(f, j)
            view = struct.unpack(">b", f[k:k + 1])[0]; k += 1
            chat = struct.unpack(">b", f[k:k + 1])[0]; k += 1
            colors = f[k]; k += 1
            mask = f[k]
            c15 = (loc, view, chat, colors, mask)
            print(f"C15 {c15}", flush=True)
        elif pid == 0x06:
            # body after id: f64 x,y,z (24) + f32 yaw,pitch (8) + bool (1)
            x, y, z, yw, pit = struct.unpack(">dddff", f[j:j + 32])
            gnd = f[j + 32]
            c06.append((x, y, z, yw, pit, gnd))
            print(f"C06 x={x:.2f} y={y:.2f} z={z:.2f} yaw={yw:.1f} "
                  f"pitch={pit:.1f} g={gnd}", flush=True)
        elif pid == 0x07:
            status, k = dv(f, j)
            dx, dy, dz, k = unpack_pos(f, k)
            face = f[k]
            c07.append((status, dx, dy, dz, face))
            print(f"C07 status={status} pos=({dx},{dy},{dz}) face={face}",
                  flush=True)
        elif pid == 0x08:
            bx, by, bz, k = unpack_pos(f, j)
            face = f[k]; k += 1
            slot_id = struct.unpack(">h", f[k:k + 2])[0]; k += 2
            count = damage = nbt = 0
            if slot_id >= 0:
                count = f[k]; k += 1
                damage = struct.unpack(">h", f[k:k + 2])[0]; k += 2
                nbt = f[k]; k += 1
            cx, cy, cz = f[k], f[k + 1], f[k + 2]
            c08.append((bx, by, bz, face, slot_id, count, damage, nbt,
                        cx, cy, cz))
            print(f"C08 pos=({bx},{by},{bz}) face={face} slot={slot_id}x"
                  f"{count}:{damage} nbt={nbt} cur=({cx},{cy},{cz})",
                  flush=True)
        elif pid == 0x00:
            c00 += 1
        else:
            print(f"other C->S id=0x{pid:02x}", flush=True)

    if login_name != "MoveLoop":
        fail = f"login name {login_name!r}, expected 'MoveLoop' from g_playerName"

    if c15 is None:
        fail = fail or "no C15 received"
    else:
        loc, view, chat, colors, mask = c15
        if loc != "en_US":
            fail = f"locale {loc!r}"
        if view != 6:
            fail = f"view {view}"
        if chat != 0:
            fail = f"chat {chat}"
        if colors != 1:
            fail = f"colors {colors}"
        if mask != 0x7F:
            fail = f"mask {mask:#x}"

    confirm = [p for p in c06
               if abs(p[0] - (-247.5)) < 1e-6 and abs(p[1] - 84.0) < 1e-6
               and abs(p[2] - 129.5) < 1e-6 and abs(p[4] - 30.0) < 1e-3]
    if not confirm:
        fail = fail or "no C06 confirming S08 (exact xyz + proto pitch 30)"

    forced = [p for p in c06 if abs(p[4] - (-45.0)) < 1e-3]
    if not forced:
        fail = fail or "no forced report with converted pitch -45"

    # C07: started-digging at the probed block, F_FORWARD mapped to SOUTH (3).
    dig_ok = [p for p in c07
              if p == (0, -247, 84, 129, 3)]
    if not dig_ok:
        fail = fail or f"missing/incorrect C07 {c07}"

    # C08: placement on the top face (F_TOP -> UP=1) with the held Slot and
    # the 0.5 cursor quantised to 8,8,8.
    place_ok = [p for p in c08
                if p == (-247, 83, 129, 1, 1, 1, 0, 0, 8, 8, 8)]
    if not place_ok:
        fail = fail or f"missing/incorrect C08 {c08}"

    if c00 < 1:
        fail = fail or "keep alive not answered"

    print(f"counts c06={len(c06)} c07={len(c07)} c08={len(c08)} c00={c00}",
          flush=True)
    if fail:
        print(f"MOVE_SERVER_FAIL {fail}", flush=True)
        sys.exit(2)
    print("MOVE_SERVER_OK", flush=True)
finally:
    if conn is not None:
        conn.close()
    srv.close()
