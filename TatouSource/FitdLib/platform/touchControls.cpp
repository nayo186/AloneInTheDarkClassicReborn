///////////////////////////////////////////////////////////////////////////////
// Alone in the Dark: Classic Reborn
// Based on FITD by yaz0r and AloneInTheDarkReHaunted, released under GPL
//
// On-screen controls for touch screens: a virtual Xbox controller
// (touchControls.h)
///////////////////////////////////////////////////////////////////////////////

#include "common.h"
#include "touchControls.h"
#include "controls.h"
#include "bgfxGlue.h"
#include "settings.h"
#include <imgui.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <mutex>

namespace
{

// Sizes in density units (1 = 1/160 inch on a phone: SDL_GetWindowDisplayScale),
// at 100 % (each control can be made from 50 to 200 %, settings.h)
const float kMargin = 16.0f;
const float kStickRadius = 50.0f;         // the ring the finger moves in
const float kKnobRadius = 21.0f;
const float kPadCell = 36.0f;             // each arm of the D-pad
const float kButtonRadius = 26.0f;        // A B X Y
const float kButtonSpacing = 54.0f;       // from the centre of the diamond to each one
const float kPillWidth = 92.0f, kPillHeight = 32.0f;   // Back, Start, RT
const float kHitGrow = 1.3f;              // a touch near a button still presses it

// The buttons drawn round (A B X Y) and as pills (Back, Start, RT)
enum Button { ButtonA, ButtonB, ButtonX, ButtonY, ButtonBack, ButtonStart, ButtonRT, ButtonCount };

struct ButtonSpec
{
    const char* name;
    int padButton;      // SDL_GamepadButton, or -1 for RT (an axis)
    ImU32 colour;
};

const ButtonSpec kButtons[ButtonCount] = {
    { "A",     SDL_GAMEPAD_BUTTON_SOUTH, IM_COL32(16, 124, 16, 255) },
    { "B",     SDL_GAMEPAD_BUTTON_EAST,  IM_COL32(200, 40, 40, 255) },
    { "X",     SDL_GAMEPAD_BUTTON_WEST,  IM_COL32(30, 90, 200, 255) },
    { "Y",     SDL_GAMEPAD_BUTTON_NORTH, IM_COL32(230, 180, 0, 255) },
    { "Back",  SDL_GAMEPAD_BUTTON_BACK,  IM_COL32(0, 0, 0, 255) },
    { "Start", SDL_GAMEPAD_BUTTON_START, IM_COL32(0, 0, 0, 255) },
    { "RT",    -1,                       IM_COL32(0, 0, 0, 255) },
};

// The group each pill is (the round buttons are TouchButtons together)
TouchGroup pillGroup(int b)
{
    return b == ButtonBack ? TouchBack : b == ButtonStart ? TouchStart : TouchRT;
}

const char* const kGroupNames[TouchGroupCount] = { "Stick", "D-pad", "A B X Y", "Back", "Start", "RT" };

const int kMaxFingers = 10;

struct Finger
{
    SDL_FingerID id = 0;
    bool used = false;
    int button = -1;      // the button it holds, or -1
    bool stick = false;   // it moves the stick
    bool pad = false;     // it is on the D-pad
    int padDirections = 0;
};

// Where everything is, in window pixels, and what is held. Written by the
// window thread, copied by the game thread to draw
struct State
{
    float width = 0.0f, height = 0.0f, unit = 1.0f;
    ImVec2 buttonCentre[ButtonCount];
    bool shown[ButtonCount] = {};   // something is assigned to it (the Controls window)
    float buttonRadius = 0.0f;
    ImVec2 pillSize[ButtonCount];   // of Back, Start and RT
    ImVec2 stickHome;            // the ring when no finger is on it
    ImVec2 stickCentre, knob;    // where the finger put it
    bool stickActive = false;
    float stickRadius = 0.0f;
    float knobRadius = 0.0f;
    ImVec2 padCentre;
    float padCell = 0.0f;
    int padDirections = 0;       // 1 up, 2 down, 4 left, 8 right
    bool held[ButtonCount] = {};
    bool visible = false;
    bool menuOpen = false;
    bool back = false;           // Android's Back key (B)
    float opacity = 1.0f;        // the alphas of the drawing times this

    // Each group: its centre, half its width and height, shown or not
    ImVec2 groupCentre[TouchGroupCount];
    ImVec2 groupHalf[TouchGroupCount];
    bool groupShown[TouchGroupCount] = {};

    // Editing (F1 > Controls > Edit on-screen controls): dragged with a finger
    bool editing = false;
    int selected = -1;           // the group touched last
    bool dragging = false;
    SDL_FingerID dragFinger = 0;
    ImVec2 dragOffset;           // from the finger to the centre of the group
};

std::mutex s_mutex;
State s_state;
Finger s_fingers[kMaxFingers];

#ifdef __ANDROID__
const bool kVisibleAtStart = true;
#else
const bool kVisibleAtStart = false;
#endif
bool s_initialised = false;

void releaseAll(State& state)
{
    for (Finger& finger : s_fingers)
        finger = Finger();
    for (bool& held : state.held)
        held = false;
    state.stickActive = false;
    state.padDirections = 0;
}

// Something is assigned to the button (the Controls window); the map only
// counts in AITD3, the only game that has one
bool assigned(int b)
{
    for (int a = 0; a < kGameActionCount; a++)
    {
        // the view of the zoomed aspect ratios: not on the touch pad
        if ((GameAction)a == GameAction::LookUp || (GameAction)a == GameAction::LookDown)
            continue;
        if ((GameAction)a == GameAction::Map && g_gameId != AITD3)
            continue;
        for (const InputBinding& binding : controlsBindings((GameAction)a))
        {
            const bool match = (kButtons[b].padButton >= 0)
                ? (binding.kind == InputBinding::Kind::PadButton && binding.code == kButtons[b].padButton)
                : (binding.kind == InputBinding::Kind::PadAxis && binding.code == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER && binding.positive);
            if (match)
                return true;
        }
    }
    return false;
}

// A centre moved so that the whole group (half its size each way) stays on the screen
ImVec2 keepOnScreen(ImVec2 centre, ImVec2 half, float width, float height)
{
    return ImVec2((std::clamp)(centre.x, half.x, (std::max)(half.x, width - half.x)),
                  (std::clamp)(centre.y, half.y, (std::max)(half.y, height - half.y)));
}

// Places the controls for a window of this size. By default each side is
// centred in its black bar when it fits there, otherwise against the edge of
// the screen. Left: Back, the stick, the D-pad; right: Start, RT, the A B X Y
// diamond. Then each group the player moved goes to its place (its centre in
// fractions of the screen), and each one has its own size (settings.h)
void layout(State& state, float width, float height, float unit, const int sceneRect[4])
{
    const Settings::TouchPlace* places = g_settings.touch.place;
    auto scaleOf = [&](int g) { return (float)places[g].size / 100.0f; };

    state.width = width;
    state.height = height;
    state.unit = unit;
    state.opacity = (float)g_settings.touch.opacity / 100.0f;
    state.buttonRadius = kButtonRadius * unit * scaleOf(TouchButtons);
    const float spacing = kButtonSpacing * unit * scaleOf(TouchButtons);
    state.stickRadius = kStickRadius * unit * scaleOf(TouchStick);
    state.knobRadius = kKnobRadius * unit * scaleOf(TouchStick);
    state.padCell = kPadCell * unit * scaleOf(TouchPad);
    for (int b = ButtonBack; b <= ButtonRT; b++)
        state.pillSize[b] = ImVec2(kPillWidth * unit * scaleOf(pillGroup(b)), kPillHeight * unit * scaleOf(pillGroup(b)));
    for (int b = 0; b < ButtonCount; b++)
        state.shown[b] = assigned(b);

    const float margin = kMargin * unit;
    const float leftBar = (float)sceneRect[0];
    const float rightBar = width - (float)(sceneRect[0] + sceneRect[2]);

    // The default places
    ImVec2* centre = state.groupCentre;
    ImVec2* half = state.groupHalf;
    const float diamond = spacing + state.buttonRadius;
    const float rightX = (rightBar >= diamond * 2.0f + margin) ? width - rightBar * 0.5f : width - margin - diamond;
    centre[TouchButtons] = ImVec2(rightX, height - margin - diamond);
    half[TouchButtons] = ImVec2(diamond, diamond);
    const ImVec2 start = state.pillSize[ButtonStart], rt = state.pillSize[ButtonRT], back = state.pillSize[ButtonBack];
    centre[TouchStart] = ImVec2((std::min)(rightX, width - margin - start.x * 0.5f), margin + start.y * 0.5f);
    centre[TouchRT] = ImVec2((std::min)(rightX, width - margin - rt.x * 0.5f), margin + start.y + margin * 0.75f + rt.y * 0.5f);

    const float pad = state.padCell * 1.5f;
    const float leftWidest = (std::max)(state.stickRadius, pad);
    const float leftX = (leftBar >= leftWidest * 2.0f + margin * 2.0f) ? leftBar * 0.5f : margin + leftWidest;
    centre[TouchPad] = ImVec2(leftX, height - margin - pad);
    half[TouchPad] = ImVec2(pad, pad);
    centre[TouchStick] = ImVec2(leftX, centre[TouchPad].y - pad - margin - state.stickRadius);
    half[TouchStick] = ImVec2(state.stickRadius, state.stickRadius);
    centre[TouchBack] = ImVec2((std::max)(leftX, margin + back.x * 0.5f), margin + back.y * 0.5f);
    for (int b = ButtonBack; b <= ButtonRT; b++)
        half[pillGroup(b)] = ImVec2(state.pillSize[b].x * 0.5f, state.pillSize[b].y * 0.5f);

    // Where the player put them, always whole on the screen
    for (int g = 0; g < TouchGroupCount; g++)
    {
        if (places[g].moved)
            centre[g] = ImVec2(places[g].x * width, places[g].y * height);
        centre[g] = keepOnScreen(centre[g], half[g], width, height);
    }

    state.stickHome = centre[TouchStick];
    state.padCentre = centre[TouchPad];
    const ImVec2 d = centre[TouchButtons];
    state.buttonCentre[ButtonA] = ImVec2(d.x, d.y + spacing);
    state.buttonCentre[ButtonB] = ImVec2(d.x + spacing, d.y);
    state.buttonCentre[ButtonX] = ImVec2(d.x - spacing, d.y);
    state.buttonCentre[ButtonY] = ImVec2(d.x, d.y - spacing);
    for (int b = ButtonBack; b <= ButtonRT; b++)
        state.buttonCentre[b] = centre[pillGroup(b)];

    state.groupShown[TouchStick] = state.groupShown[TouchPad] = true;
    state.groupShown[TouchButtons] = state.shown[ButtonA] || state.shown[ButtonB] || state.shown[ButtonX] || state.shown[ButtonY];
    for (int b = ButtonBack; b <= ButtonRT; b++)
        state.groupShown[pillGroup(b)] = state.shown[b];
}

bool isPill(int b)
{
    return b == ButtonBack || b == ButtonStart || b == ButtonRT;
}

int buttonAt(const State& state, ImVec2 pos)
{
    int best = -1;
    float bestDistance = 0.0f;
    for (int b = 0; b < ButtonCount; b++)
    {
        if (!state.shown[b])
            continue;
        const ImVec2 c = state.buttonCentre[b];
        if (isPill(b))
        {
            const float grow = state.unit * 8.0f;
            if (std::fabs(pos.x - c.x) <= state.pillSize[b].x * 0.5f + grow && std::fabs(pos.y - c.y) <= state.pillSize[b].y * 0.5f + grow)
                return b;
            continue;
        }
        const float dx = pos.x - c.x, dy = pos.y - c.y;
        const float distance = std::sqrt(dx * dx + dy * dy);
        if (distance <= state.buttonRadius * kHitGrow && (best < 0 || distance < bestDistance))
        {
            best = b;
            bestDistance = distance;
        }
    }
    return best;
}

bool onPad(const State& state, ImVec2 pos)
{
    const float half = state.padCell * 1.5f * 1.15f;
    return std::fabs(pos.x - state.padCentre.x) <= half && std::fabs(pos.y - state.padCentre.y) <= half;
}

// The group shown under a finger while editing (the nearest if several), or -1
int groupAt(const State& state, ImVec2 pos)
{
    int best = -1;
    float bestDistance = 0.0f;
    const float grow = state.unit * 8.0f;
    for (int g = 0; g < TouchGroupCount; g++)
    {
        if (!state.groupShown[g])
            continue;
        const float dx = pos.x - state.groupCentre[g].x, dy = pos.y - state.groupCentre[g].y;
        if (std::fabs(dx) > state.groupHalf[g].x + grow || std::fabs(dy) > state.groupHalf[g].y + grow)
            continue;
        const float distance = dx * dx + dy * dy;
        if (best < 0 || distance < bestDistance)
        {
            best = g;
            bestDistance = distance;
        }
    }
    return best;
}

// The D-pad's directions where the finger is: the arms, and the corners
// between them as diagonals
int padDirections(const State& state, ImVec2 pos)
{
    const float dx = pos.x - state.padCentre.x, dy = pos.y - state.padCentre.y;
    const float edge = state.padCell * 0.5f;
    int bits = 0;
    if (dy < -edge) bits |= 1;
    if (dy > edge)  bits |= 2;
    if (dx < -edge) bits |= 4;
    if (dx > edge)  bits |= 8;
    return bits;
}

void moveKnob(State& state, ImVec2 pos)
{
    float dx = pos.x - state.stickCentre.x, dy = pos.y - state.stickCentre.y;
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length > state.stickRadius)
    {
        dx *= state.stickRadius / length;
        dy *= state.stickRadius / length;
    }
    state.knob = ImVec2(state.stickCentre.x + dx, state.stickCentre.y + dy);
}

Finger* findFinger(SDL_FingerID id)
{
    for (Finger& finger : s_fingers)
        if (finger.used && finger.id == id)
            return &finger;
    return nullptr;
}

void updateHeld(State& state)
{
    for (int b = 0; b < ButtonCount; b++)
        state.held[b] = false;
    state.padDirections = 0;
    for (const Finger& finger : s_fingers)
    {
        if (!finger.used)
            continue;
        if (finger.button >= 0)
            state.held[finger.button] = true;
        if (finger.pad)
            state.padDirections |= finger.padDirections;
    }
}

// A finger while editing: a touch picks the group under it, a drag moves it
// (saved in g_settings.touch as fractions of the screen)
void editEvent(State& state, const SDL_Event& event, ImVec2 pos)
{
    switch (event.type)
    {
    case SDL_EVENT_FINGER_DOWN:
    {
        if (state.dragging)
            return;
        const int g = groupAt(state, pos);
        if (g < 0)
            return;
        state.selected = g;
        state.dragging = true;
        state.dragFinger = event.tfinger.fingerID;
        state.dragOffset = ImVec2(state.groupCentre[g].x - pos.x, state.groupCentre[g].y - pos.y);
        break;
    }
    case SDL_EVENT_FINGER_MOTION:
    {
        if (!state.dragging || event.tfinger.fingerID != state.dragFinger || state.selected < 0)
            return;
        const int g = state.selected;
        const ImVec2 centre = keepOnScreen(ImVec2(pos.x + state.dragOffset.x, pos.y + state.dragOffset.y),
            state.groupHalf[g], state.width, state.height);
        Settings::TouchPlace& place = g_settings.touch.place[g];
        place.moved = true;
        place.x = centre.x / state.width;
        place.y = centre.y / state.height;
        state.groupCentre[g] = centre;
        break;
    }
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
        if (state.dragging && event.tfinger.fingerID == state.dragFinger)
            state.dragging = false;
        break;
    default:
        break;
    }
}

} // namespace

void touchControlsEvent(const SDL_Event& event)
{
    std::lock_guard<std::mutex> lock(s_mutex);
    State& state = s_state;

    if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP)
    {
        if (event.key.scancode == SDL_SCANCODE_AC_BACK)
            state.back = (event.type == SDL_EVENT_KEY_DOWN);
        return;
    }
    if (state.width <= 0.0f)
        return;
    const ImVec2 pos(event.tfinger.x * state.width, event.tfinger.y * state.height);
    if (state.editing)
    {
        editEvent(state, event, pos);
        return;
    }
    if (state.menuOpen)
        return;

    switch (event.type)
    {
    case SDL_EVENT_FINGER_DOWN:
    {
        state.visible = true;
        Finger* finger = nullptr;
        for (Finger& free : s_fingers)
            if (!free.used)
            {
                finger = &free;
                break;
            }
        if (!finger)
            return;
        *finger = Finger();
        finger->id = event.tfinger.fingerID;
        const int button = buttonAt(state, pos);
        // The stick's ring goes where the finger lands on its side of the
        // screen (the left one, or the right one if the player moved it there)
        const bool stickSide = state.stickHome.x < state.width * 0.5f ? pos.x < state.width * 0.45f
                                                                       : pos.x > state.width * 0.55f;
        if (button >= 0)
        {
            finger->used = true;
            finger->button = button;
        }
        else if (onPad(state, pos))
        {
            finger->used = true;
            finger->pad = true;
            finger->padDirections = padDirections(state, pos);
        }
        else if (stickSide && !state.stickActive)
        {
            // The ring goes where the finger lands, kept on the screen
            finger->used = true;
            finger->stick = true;
            const float ring = state.stickRadius;
            state.stickCentre = ImVec2((std::clamp)(pos.x, ring, (std::max)(ring, state.width - ring)),
                                       (std::clamp)(pos.y, ring, (std::max)(ring, state.height - ring)));
            state.stickActive = true;
            moveKnob(state, pos);
        }
        break;
    }
    case SDL_EVENT_FINGER_MOTION:
    {
        Finger* finger = findFinger(event.tfinger.fingerID);
        if (finger && finger->stick)
            moveKnob(state, pos);
        else if (finger && finger->pad)
            finger->padDirections = padDirections(state, pos);   // sliding round the cross
        break;
    }
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
    {
        Finger* finger = findFinger(event.tfinger.fingerID);
        if (!finger)
            break;
        if (finger->stick)
            state.stickActive = false;
        *finger = Finger();
        break;
    }
    default:
        break;
    }
    updateHeld(state);
}

void touchControlsFrame(bool menuOpen)
{
    std::lock_guard<std::mutex> lock(s_mutex);
    State& state = s_state;
    if (!s_initialised)
    {
        state.visible = kVisibleAtStart;
        s_initialised = true;
    }
    if (menuOpen && !state.menuOpen)
        releaseAll(state);
    state.menuOpen = menuOpen;

    int width = 0, height = 0;
    if (gWindowBGFX)
        SDL_GetWindowSizeInPixels(gWindowBGFX, &width, &height);
    float unit = gWindowBGFX ? SDL_GetWindowDisplayScale(gWindowBGFX) : 1.0f;
    if (unit <= 0.1f)
        unit = 1.0f;
    int sceneRect[4];
    osystem_getSceneRect(sceneRect);
    if (width > 0 && height > 0)
        layout(state, (float)width, (float)height, unit, sceneRect);
    if (!state.stickActive)
        state.stickCentre = state.knob = state.stickHome;
}

bool touchPadButton(int button)
{
    std::lock_guard<std::mutex> lock(s_mutex);
    const State& state = s_state;
    if (button == SDL_GAMEPAD_BUTTON_EAST && state.back)
        return true;
    switch (button)
    {
    case SDL_GAMEPAD_BUTTON_DPAD_UP:    return (state.padDirections & 1) != 0;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:  return (state.padDirections & 2) != 0;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:  return (state.padDirections & 4) != 0;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return (state.padDirections & 8) != 0;
    default:
        break;
    }
    for (int b = 0; b < ButtonCount; b++)
        if (kButtons[b].padButton == button && state.held[b])
            return true;
    return false;
}

float touchPadAxis(int axis)
{
    std::lock_guard<std::mutex> lock(s_mutex);
    const State& state = s_state;
    if (axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
        return state.held[ButtonRT] ? 1.0f : 0.0f;
    if (!state.stickActive || state.stickRadius <= 0.0f)
        return 0.0f;
    if (axis == SDL_GAMEPAD_AXIS_LEFTX)
        return (state.knob.x - state.stickCentre.x) / state.stickRadius;
    if (axis == SDL_GAMEPAD_AXIS_LEFTY)
        return (state.knob.y - state.stickCentre.y) / state.stickRadius;
    return 0.0f;
}

bool touchControlsAt(float x, float y)
{
    std::lock_guard<std::mutex> lock(s_mutex);
    const State& state = s_state;
    if (!state.editing && (!state.visible || state.menuOpen))
        return false;
    if (state.width <= 0.0f || !gWindowBGFX)
        return false;
    // The mouse is in window points, the controls in pixels
    int pointsWidth = 0, pointsHeight = 0;
    SDL_GetWindowSize(gWindowBGFX, &pointsWidth, &pointsHeight);
    if (pointsWidth <= 0 || pointsHeight <= 0)
        return false;
    const ImVec2 pos(x * state.width / (float)pointsWidth, y * state.height / (float)pointsHeight);
    if (state.editing)
        return state.dragging || groupAt(state, pos) >= 0;
    return buttonAt(state, pos) >= 0 || onPad(state, pos);
}

void touchControlsHide()
{
    std::lock_guard<std::mutex> lock(s_mutex);
    if (!s_state.editing)
        s_state.visible = false;
}

void touchControlsStartEdit()
{
    std::lock_guard<std::mutex> lock(s_mutex);
    releaseAll(s_state);
    s_state.editing = true;
    s_state.selected = -1;
    s_state.dragging = false;
}

void touchControlsEndEdit()
{
    std::lock_guard<std::mutex> lock(s_mutex);
    s_state.editing = false;
    s_state.dragging = false;
    s_state.selected = -1;
    s_state.visible = true;
}

int touchControlsSelected()
{
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_state.editing ? s_state.selected : -1;
}

bool touchControlsDragging()
{
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_state.editing && s_state.dragging;
}

float touchControlsSelectedHeight()
{
    std::lock_guard<std::mutex> lock(s_mutex);
    const State& state = s_state;
    if (!state.editing || state.selected < 0 || state.height <= 0.0f)
        return -1.0f;
    return state.groupCentre[state.selected].y / state.height;
}

const char* touchGroupName(int group)
{
    return group >= 0 && group < TouchGroupCount ? kGroupNames[group] : "";
}

void touchControlsDraw()
{
    State state;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        state = s_state;
    }
    if (state.width <= 0.0f)
        return;
    if (!state.editing && (!state.visible || state.menuOpen))
        return;

    // While editing they go under the F1 panel (its buttons stay on top)
    ImDrawList* draw = state.editing ? ImGui::GetBackgroundDrawList() : ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();
    const float u = state.unit;
    // Every alpha times the opacity the player chose
    auto alpha = [&](int a) { return (ImU32)(std::min)(255.0f, (float)a * state.opacity); };
    auto white = [&](int a) { return IM_COL32(255, 255, 255, alpha(a)); };
    const ImU32 outline = white(110);
    const ImU32 letterColour = white(210);
    const ImU32 dark = IM_COL32(0, 0, 0, alpha(80)), darkHeld = white(110);

    auto centredText = [&](ImVec2 centre, float size, ImU32 colour, const char* text)
    {
        const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
        draw->AddText(font, size, ImVec2(centre.x - extent.x * 0.5f, centre.y - extent.y * 0.5f), colour, text);
    };
    auto withAlpha = [&](ImU32 colour, int a) { return (colour & 0x00FFFFFF) | (alpha(a) << IM_COL32_A_SHIFT); };

    // Stick
    draw->AddCircleFilled(state.stickCentre, state.stickRadius, dark, 48);
    draw->AddCircle(state.stickCentre, state.stickRadius, outline, 48, 2.0f * u);
    draw->AddCircleFilled(state.knob, state.knobRadius, white(state.stickActive ? 150 : 90), 32);

    // D-pad: a cross, the arms pressed lit, with little arrows
    const float c = state.padCell, h = c * 0.5f;
    const ImVec2 p = state.padCentre;
    const ImVec2 arms[4][2] = {
        { ImVec2(p.x - h, p.y - h - c), ImVec2(p.x + h, p.y - h) },   // up
        { ImVec2(p.x - h, p.y + h), ImVec2(p.x + h, p.y + h + c) },   // down
        { ImVec2(p.x - h - c, p.y - h), ImVec2(p.x - h, p.y + h) },   // left
        { ImVec2(p.x + h, p.y - h), ImVec2(p.x + h + c, p.y + h) },   // right
    };
    draw->AddRectFilled(ImVec2(p.x - h, p.y - h), ImVec2(p.x + h, p.y + h), dark);
    for (int d = 0; d < 4; d++)
    {
        draw->AddRectFilled(arms[d][0], arms[d][1], (state.padDirections & (1 << d)) ? darkHeld : dark, 4.0f * u);
        draw->AddRect(arms[d][0], arms[d][1], outline, 4.0f * u, 0, 1.5f * u);
    }
    const float a = c * 0.22f;
    const ImU32 arrow = white(170);
    draw->AddTriangleFilled(ImVec2(p.x, p.y - h - c * 0.75f), ImVec2(p.x - a, p.y - h - c * 0.3f), ImVec2(p.x + a, p.y - h - c * 0.3f), arrow);
    draw->AddTriangleFilled(ImVec2(p.x, p.y + h + c * 0.75f), ImVec2(p.x + a, p.y + h + c * 0.3f), ImVec2(p.x - a, p.y + h + c * 0.3f), arrow);
    draw->AddTriangleFilled(ImVec2(p.x - h - c * 0.75f, p.y), ImVec2(p.x - h - c * 0.3f, p.y + a), ImVec2(p.x - h - c * 0.3f, p.y - a), arrow);
    draw->AddTriangleFilled(ImVec2(p.x + h + c * 0.75f, p.y), ImVec2(p.x + h + c * 0.3f, p.y - a), ImVec2(p.x + h + c * 0.3f, p.y + a), arrow);

    // The buttons with something assigned
    for (int b = 0; b < ButtonCount; b++)
    {
        if (!state.shown[b])
            continue;
        const ImVec2 centre = state.buttonCentre[b];
        if (isPill(b))
        {
            const ImVec2 size = state.pillSize[b];
            const ImVec2 lo(centre.x - size.x * 0.5f, centre.y - size.y * 0.5f);
            const ImVec2 hi(centre.x + size.x * 0.5f, centre.y + size.y * 0.5f);
            draw->AddRectFilled(lo, hi, state.held[b] ? darkHeld : dark, size.y * 0.5f);
            draw->AddRect(lo, hi, outline, size.y * 0.5f, 0, 1.5f * u);
            centredText(centre, size.y * 0.45f, letterColour, kButtons[b].name);
        }
        else
        {
            const float radius = state.buttonRadius;
            draw->AddCircleFilled(centre, radius, withAlpha(kButtons[b].colour, state.held[b] ? 170 : 75), 40);
            draw->AddCircle(centre, radius, outline, 40, 2.0f * u);
            centredText(centre, radius, letterColour, kButtons[b].name);
        }
    }

    // Editing: a gold frame round each group, the chosen one brighter with
    // its name and size
    if (state.editing)
    {
        for (int g = 0; g < TouchGroupCount; g++)
        {
            if (!state.groupShown[g])
                continue;
            const bool chosen = g == state.selected;
            const float grow = 6.0f * u;
            const ImVec2 lo(state.groupCentre[g].x - state.groupHalf[g].x - grow, state.groupCentre[g].y - state.groupHalf[g].y - grow);
            const ImVec2 hi(state.groupCentre[g].x + state.groupHalf[g].x + grow, state.groupCentre[g].y + state.groupHalf[g].y + grow);
            draw->AddRect(lo, hi, chosen ? IM_COL32(255, 215, 90, 255) : IM_COL32(200, 170, 90, 150), 6.0f * u, 0,
                (chosen ? 3.0f : 1.5f) * u);
            if (chosen)
            {
                char label[48];
                snprintf(label, sizeof(label), "%s  %d %%", kGroupNames[g], g_settings.touch.place[g].size);
                const float size = 16.0f * u;
                const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, label);
                // Above the frame, or below it at the top of the screen
                float y = lo.y - extent.y - 4.0f * u;
                if (y < 0.0f)
                    y = hi.y + 4.0f * u;
                const float x = (std::clamp)(lo.x, 0.0f, (std::max)(0.0f, state.width - extent.x));
                draw->AddRectFilled(ImVec2(x - 4.0f * u, y - 2.0f * u), ImVec2(x + extent.x + 4.0f * u, y + extent.y + 2.0f * u),
                    IM_COL32(0, 0, 0, 170), 4.0f * u);
                draw->AddText(font, size, ImVec2(x, y), IM_COL32(255, 215, 90, 255), label);
            }
        }
    }
}
