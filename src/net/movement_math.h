#ifndef OCH_EX_NET_MOVEMENT_MATH_H
#define OCH_EX_NET_MOVEMENT_MATH_H

// Pure movement/rotation conversion helpers shared by the client-sync
// controller, the game hook and the unit tests. This header has no World or
// platform dependencies so the wire-level unit suite can include it.
//
// Coordinate spaces:
//  * Protocol-47 Y is the player's FEET. The engine stores the eye height in
//    Entity::y (feet + Entity::heightOffset); the game hook converts.
//  * Yaw is identical in both: look dir is (-sin(yaw), ?, cos(yaw)), so 0
//    faces +Z (south) and 90 faces -X (west).
//  * Pitch has the OPPOSITE sign. The engine derives the look vector as
//    (..., +sin(xRot), ...), i.e. positive xRot looks UP. The Java protocol
//    convention is y = -sin(pitch): +90 looks DOWN and -90 looks UP. Hence
//    protocol pitch = -engine xRot.

#include <cstdint>

namespace och::net {

inline float engine_pitch_to_proto(float engine_pitch) noexcept {
    return -engine_pitch;
}

inline float proto_pitch_to_engine(float protocol_pitch) noexcept {
    return -protocol_pitch;
}

// S08 Player Position & Look relative flags (Protocol 47, no teleport id).
constexpr std::uint8_t TP_FLAG_REL_X = 0x01;
constexpr std::uint8_t TP_FLAG_REL_Y = 0x02;
constexpr std::uint8_t TP_FLAG_REL_Z = 0x04;
constexpr std::uint8_t TP_FLAG_REL_YAW = 0x08;
constexpr std::uint8_t TP_FLAG_REL_PITCH = 0x10;

// A player pose in feet coordinates with ENGINE rotation convention
// (pitch positive = up). Used both for the current LocalPlayer pose and for
// the resolved teleport target.
struct MotionPose {
    double x{0.0};  // feet
    double y{0.0};  // feet
    double z{0.0};  // feet
    float yaw{0.0F};
    float pitch{0.0F};  // engine convention (+up)
};

// Resolves an S08 teleport against the client's current pose. The raw S08
// values are absolute unless the matching flag bit is set, in which case they
// are offsets added to the current pose. `tp_pitch_proto` is the raw protocol
// pitch (+down); the returned pose uses engine pitch (+up).
inline MotionPose resolve_teleport(double tp_x, double tp_y, double tp_z,
                                   float tp_yaw, float tp_pitch_proto,
                                   std::uint8_t flags,
                                   const MotionPose& current) noexcept {
    MotionPose out;
    out.x = (flags & TP_FLAG_REL_X) ? current.x + tp_x : tp_x;
    out.y = (flags & TP_FLAG_REL_Y) ? current.y + tp_y : tp_y;
    out.z = (flags & TP_FLAG_REL_Z) ? current.z + tp_z : tp_z;

    out.yaw = (flags & TP_FLAG_REL_YAW) ? current.yaw + tp_yaw : tp_yaw;

    float abs_pitch_proto = tp_pitch_proto;
    if (flags & TP_FLAG_REL_PITCH)
        abs_pitch_proto = engine_pitch_to_proto(current.pitch) + tp_pitch_proto;
    out.pitch = proto_pitch_to_engine(abs_pitch_proto);
    return out;
}

}  // namespace och::net

#endif  // OCH_EX_NET_MOVEMENT_MATH_H
