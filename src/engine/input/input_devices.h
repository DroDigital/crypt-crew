#pragma once
// Reads raylib keyboard/mouse and per-index gamepads into RawDeviceState
// (dead zones, hot-plug, pad family detection for glyphs). Gamepads go through SDL3 when it
// initialises (Switch Pro handshake, up-to-date mappings), else through raylib/GLFW.
#include "engine/input/input_types.h"

namespace eng {

struct DeadZones {
    float move = 0.2f;
    float aim = 0.25f;
    float trigger = 0.3f;
};

// Start/stop the gamepad backend. Call initGamepads() once after InitWindow().
void initGamepads();
void shutdownGamepads();
// Gamepad index p (device 1+p) is connected (state as of the last pollDevices()).
bool gamepadConnected(int pad);

void pollDevices(RawDeviceState out[kMaxDevices], const DeadZones& dz);
PadFamily detectPadFamily(const char* gamepadName);
// Radial dead zone with rescale so the response starts at 0 just past the dead zone.
Vector2 applyDeadZone(Vector2 v, float dz);

}  // namespace eng
