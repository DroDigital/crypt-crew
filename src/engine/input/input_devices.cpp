#include "engine/input/input_devices.h"

#include <SDL3/SDL.h>

#include <cctype>
#include <cmath>
#include <string>

#include "engine/core/log.h"

namespace eng {

Vector2 applyDeadZone(Vector2 v, float dz) {
    const float len = std::sqrt(v.x * v.x + v.y * v.y);
    if (len <= dz || len < 1e-6f) return Vector2{0, 0};
    const float scaled = std::fmin((len - dz) / (1.f - dz), 1.f);
    return Vector2{v.x / len * scaled, v.y / len * scaled};
}

PadFamily detectPadFamily(const char* name) {
    if (!name) return PadFamily::Xbox;
    std::string n(name);
    for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    auto has = [&](const char* s) { return n.find(s) != std::string::npos; };
    if (has("playstation") || has("dualsense") || has("dualshock") || has("ps3") || has("ps4") || has("ps5") ||
        has("sony") || has("wireless controller"))
        return PadFamily::PlayStation;
    if (has("nintendo") || has("switch") || has("pro controller") || has("joy-con")) return PadFamily::Switch;
    return PadFamily::Xbox;
}

namespace {

uint32_t keyboardButtons() {
    uint32_t b = 0;
    auto k = [](int key) { return IsKeyDown(key); };
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) || k(KEY_J)) b |= kBtnAttack;
    if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT) || k(KEY_K)) b |= kBtnSpecial;
    if (k(KEY_SPACE) || k(KEY_LEFT_SHIFT)) b |= kBtnDodge;
    if (k(KEY_E)) b |= kBtnInteract;
    if (k(KEY_ESCAPE) || k(KEY_P)) b |= kBtnPause;
    if (k(KEY_ENTER) || k(KEY_KP_ENTER)) b |= kBtnConfirm | kBtnJoin;
    if (k(KEY_ESCAPE) || k(KEY_BACKSPACE)) b |= kBtnBack;
    if (k(KEY_UP) || k(KEY_W)) b |= kBtnUp;
    if (k(KEY_DOWN) || k(KEY_S)) b |= kBtnDown;
    if (k(KEY_LEFT) || k(KEY_A)) b |= kBtnLeft;
    if (k(KEY_RIGHT) || k(KEY_D)) b |= kBtnRight;
    return b;
}

uint32_t padButtons(int pad, Vector2 move, float triggerDz) {
    uint32_t b = 0;
    auto d = [&](int btn) { return IsGamepadButtonDown(pad, btn); };
    // Triggers: some mappings expose them as axes [-1..1], others as buttons.
    const float lt = GetGamepadAxisMovement(pad, GAMEPAD_AXIS_LEFT_TRIGGER);
    const float rt = GetGamepadAxisMovement(pad, GAMEPAD_AXIS_RIGHT_TRIGGER);
    const bool ltDown = d(GAMEPAD_BUTTON_LEFT_TRIGGER_2) || (lt > -1.f + 2.f * triggerDz && lt != 0.f);
    const bool rtDown = d(GAMEPAD_BUTTON_RIGHT_TRIGGER_2) || (rt > -1.f + 2.f * triggerDz && rt != 0.f);
    if (d(GAMEPAD_BUTTON_RIGHT_FACE_LEFT) || rtDown) b |= kBtnAttack;
    if (d(GAMEPAD_BUTTON_RIGHT_FACE_UP) || ltDown) b |= kBtnSpecial;
    if (d(GAMEPAD_BUTTON_RIGHT_FACE_DOWN) || d(GAMEPAD_BUTTON_RIGHT_TRIGGER_1)) b |= kBtnDodge;
    if (d(GAMEPAD_BUTTON_RIGHT_FACE_RIGHT) || d(GAMEPAD_BUTTON_LEFT_TRIGGER_1)) b |= kBtnInteract;
    if (d(GAMEPAD_BUTTON_MIDDLE_RIGHT)) b |= kBtnPause | kBtnJoin;
    if (d(GAMEPAD_BUTTON_RIGHT_FACE_DOWN)) b |= kBtnConfirm | kBtnJoin;
    if (d(GAMEPAD_BUTTON_RIGHT_FACE_RIGHT) || d(GAMEPAD_BUTTON_MIDDLE_LEFT)) b |= kBtnBack;
    if (d(GAMEPAD_BUTTON_LEFT_FACE_UP) || move.y < -0.6f) b |= kBtnUp;
    if (d(GAMEPAD_BUTTON_LEFT_FACE_DOWN) || move.y > 0.6f) b |= kBtnDown;
    if (d(GAMEPAD_BUTTON_LEFT_FACE_LEFT) || move.x < -0.6f) b |= kBtnLeft;
    if (d(GAMEPAD_BUTTON_LEFT_FACE_RIGHT) || move.x > 0.6f) b |= kBtnRight;
    return b;
}

void readRaylibPad(int p, RawDeviceState& s, const DeadZones& dz) {
    s.connected = IsGamepadAvailable(p);
    if (!s.connected) return;
    s.family = detectPadFamily(GetGamepadName(p));
    s.move = applyDeadZone(Vector2{GetGamepadAxisMovement(p, GAMEPAD_AXIS_LEFT_X), GetGamepadAxisMovement(p, GAMEPAD_AXIS_LEFT_Y)},
                           dz.move);
    s.aim = applyDeadZone(Vector2{GetGamepadAxisMovement(p, GAMEPAD_AXIS_RIGHT_X), GetGamepadAxisMovement(p, GAMEPAD_AXIS_RIGHT_Y)},
                          dz.aim);
    s.down = padButtons(p, s.move, dz.trigger);
}

// ---- SDL3 backend ----
// Pads keep their index (device 1+p) while connected; a new pad takes the lowest free index,
// matching the raylib/GLFW behaviour the router's reconnect logic expects.
bool g_sdl = false;
SDL_Gamepad* g_pads[kMaxPads] = {};
SDL_JoystickID g_padIds[kMaxPads] = {};

const char* orUnnamed(const char* s) { return s ? s : "(unnamed)"; }

void openSdlPad(SDL_JoystickID id) {
    for (int p = 0; p < kMaxPads; ++p)
        if (g_pads[p] && g_padIds[p] == id) return;  // already open
    for (int p = 0; p < kMaxPads; ++p) {
        if (g_pads[p]) continue;
        SDL_Gamepad* pad = SDL_OpenGamepad(id);
        if (!pad) {
            log::warn("gamepad: could not open %s: %s", orUnnamed(SDL_GetGamepadNameForID(id)), SDL_GetError());
            return;
        }
        g_pads[p] = pad;
        g_padIds[p] = id;
        log::info("gamepad %d connected: %s", p + 1, orUnnamed(SDL_GetGamepadName(pad)));
        return;
    }
    log::info("gamepad ignored (all %d gamepad slots in use): %s", kMaxPads, orUnnamed(SDL_GetGamepadNameForID(id)));
}

// Opens every connected pad that isn't open yet (at start-up, and when a slot frees up for a
// fifth pad that was turned away).
void openAllSdlPads() {
    int count = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; ++i) openSdlPad(ids[i]);
        SDL_free(ids);
    }
}

void closeSdlPad(SDL_JoystickID id) {
    bool closed = false;
    for (int p = 0; p < kMaxPads; ++p) {
        if (!g_pads[p] || g_padIds[p] != id) continue;
        SDL_CloseGamepad(g_pads[p]);
        g_pads[p] = nullptr;
        g_padIds[p] = 0;
        closed = true;
        log::info("gamepad %d disconnected", p + 1);
    }
    if (closed) openAllSdlPads();
}

void pumpSdl() {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_GAMEPAD_ADDED) openSdlPad(e.gdevice.which);
        else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) closeSdlPad(e.gdevice.which);
    }
}

PadFamily sdlPadFamily(SDL_Gamepad* pad) {
    switch (SDL_GetGamepadType(pad)) {
        case SDL_GAMEPAD_TYPE_PS3:
        case SDL_GAMEPAD_TYPE_PS4:
        case SDL_GAMEPAD_TYPE_PS5:
            return PadFamily::PlayStation;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
            return PadFamily::Switch;
        case SDL_GAMEPAD_TYPE_XBOX360:
        case SDL_GAMEPAD_TYPE_XBOXONE:
            return PadFamily::Xbox;
        default:
            return detectPadFamily(SDL_GetGamepadName(pad));
    }
}

float sdlAxis(SDL_Gamepad* pad, SDL_GamepadAxis a) {
    return std::fmax(static_cast<float>(SDL_GetGamepadAxis(pad, a)) / 32767.f, -1.f);
}

void readSdlPad(int p, RawDeviceState& s, const DeadZones& dz) {
    SDL_Gamepad* pad = g_pads[p];
    s.connected = pad != nullptr && SDL_GamepadConnected(pad);
    if (!s.connected) return;
    s.family = sdlPadFamily(pad);
    s.move = applyDeadZone(Vector2{sdlAxis(pad, SDL_GAMEPAD_AXIS_LEFTX), sdlAxis(pad, SDL_GAMEPAD_AXIS_LEFTY)}, dz.move);
    s.aim = applyDeadZone(Vector2{sdlAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX), sdlAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY)}, dz.aim);

    // Face buttons are positional (south = A on Xbox, Cross on PlayStation, B on Switch),
    // the same layout raylib's RIGHT_FACE_* buttons use.
    auto d = [&](SDL_GamepadButton b) { return SDL_GetGamepadButton(pad, b); };
    const bool ltDown = sdlAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > dz.trigger;   // 0..1 in SDL
    const bool rtDown = sdlAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > dz.trigger;
    uint32_t b = 0;
    if (d(SDL_GAMEPAD_BUTTON_WEST) || rtDown) b |= kBtnAttack;
    if (d(SDL_GAMEPAD_BUTTON_NORTH) || ltDown) b |= kBtnSpecial;
    if (d(SDL_GAMEPAD_BUTTON_SOUTH) || d(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) b |= kBtnDodge;
    if (d(SDL_GAMEPAD_BUTTON_EAST) || d(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) b |= kBtnInteract;
    if (d(SDL_GAMEPAD_BUTTON_START)) b |= kBtnPause | kBtnJoin;
    if (d(SDL_GAMEPAD_BUTTON_SOUTH)) b |= kBtnConfirm | kBtnJoin;
    if (d(SDL_GAMEPAD_BUTTON_EAST) || d(SDL_GAMEPAD_BUTTON_BACK)) b |= kBtnBack;
    if (d(SDL_GAMEPAD_BUTTON_DPAD_UP) || s.move.y < -0.6f) b |= kBtnUp;
    if (d(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || s.move.y > 0.6f) b |= kBtnDown;
    if (d(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || s.move.x < -0.6f) b |= kBtnLeft;
    if (d(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || s.move.x > 0.6f) b |= kBtnRight;
    s.down = b;
}

}  // namespace

void initGamepads() {
    if (g_sdl) return;
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        log::warn("gamepad: SDL init failed (%s); falling back to raylib gamepads", SDL_GetError());
        return;
    }
    g_sdl = true;
    openAllSdlPads();
    int count = 0;
    // Joysticks SDL has no mapping for can't be read as gamepads; say so to make reports actionable.
    if (SDL_JoystickID* ids = SDL_GetJoysticks(&count)) {
        for (int i = 0; i < count; ++i) {
            if (SDL_IsGamepad(ids[i])) continue;
            char guid[33] = {};
            SDL_GUIDToString(SDL_GetJoystickGUIDForID(ids[i]), guid, sizeof guid);
            log::warn("gamepad: '%s' (GUID %s) has no gamepad mapping and is ignored",
                      orUnnamed(SDL_GetJoystickNameForID(ids[i])), guid);
        }
        SDL_free(ids);
    }
}

void shutdownGamepads() {
    if (!g_sdl) return;
    for (int p = 0; p < kMaxPads; ++p) {
        if (g_pads[p]) SDL_CloseGamepad(g_pads[p]);
        g_pads[p] = nullptr;
    }
    SDL_Quit();
    g_sdl = false;
}

bool gamepadConnected(int pad) {
    if (pad < 0 || pad >= kMaxPads) return false;
    if (g_sdl) return g_pads[pad] != nullptr;
    return IsGamepadAvailable(pad);
}

void pollDevices(RawDeviceState out[kMaxDevices], const DeadZones& dz) {
    // Keyboard + mouse (always connected).
    RawDeviceState& kb = out[kKeyboardDevice];
    kb.connected = true;
    kb.family = PadFamily::Keyboard;
    Vector2 mv{0, 0};
    if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP)) mv.y -= 1.f;
    if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN)) mv.y += 1.f;
    if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) mv.x -= 1.f;
    if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) mv.x += 1.f;
    const float l = std::sqrt(mv.x * mv.x + mv.y * mv.y);
    kb.move = l > 0.f ? Vector2{mv.x / l, mv.y / l} : Vector2{0, 0};
    kb.aim = Vector2{0, 0};
    kb.usesMouse = true;
    kb.mouse = GetMousePosition();
    kb.down = keyboardButtons();

    if (g_sdl) pumpSdl();
    for (int p = 0; p < kMaxPads; ++p) {
        RawDeviceState& s = out[1 + p];
        s.usesMouse = false;
        s.move = s.aim = Vector2{0, 0};
        s.down = 0;
        if (g_sdl) readSdlPad(p, s, dz);
        else readRaylibPad(p, s, dz);
    }
}

}  // namespace eng
