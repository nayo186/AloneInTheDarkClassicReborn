///////////////////////////////////////////////////////////////////////////////
// Alone In The Dark Re-Haunted
// Based on FITD by yaz0r, Re-haunted is released under GPL
//
// In-game advanced options window (F1), styled like the launcher
// (replaces the remaster's remasterOptions.cpp)
///////////////////////////////////////////////////////////////////////////////

#include "common.h"
#include "advancedOptions.h"
#include "advancedOptionsText.h"
#include "rendererChoice.h"
#include "settings.h"
#include "consoleLog.h"
#include "bgfxGlue.h"
#include "controllerHint.h"
#include "customBackgrounds.h"
#include "debugCheats.h"
#include "controls.h"
#include "controlsWindow.h"
#include "audioWindow.h"
#include "input.h"
#include "ui/menuBase.h"
#include "menuFonts.h"
#include "ui/menuGamepad.h"
#include "bgfxGlue.h"
#include "returnToLauncher.h"
#include "translation.h"
#include "touchControls.h"

#include <imgui.h>
#include <atomic>

static std::atomic_bool s_open(false);

bool advancedOptionsIsOpen()
{
    return s_open.load(std::memory_order_acquire);
}

bool advancedOptionsPausesGame()
{
    // The game also waits while an export runs (customBackgrounds.cpp) and
    // while the debug item window is open (debugCheats.cpp)
    return advancedOptionsIsOpen() || customBackgroundsExportBusy() || debugCheatsWindowOpen();
}

void advancedOptionsToggle()
{
    s_open.store(!advancedOptionsIsOpen(), std::memory_order_release);
}

// The controls window waits for a new input (input.cpp then leaves the
// "Options window" controls alone: they may be the new input)
static std::atomic_bool s_capturing(false);

bool advancedOptionsCapturingInput()
{
    return s_capturing.load(std::memory_order_acquire);
}

static void advancedOptionsClose()
{
    s_open.store(false, std::memory_order_release);
}

// Controls window (Shared/controlsWindow.h): shown instead of the options
// window, so they never overlap; changes apply at once (controls.cpp) and are
// saved with the rest when F1 closes
static ControlsWindowState s_controls;
static std::vector<std::vector<InputBinding>> s_controlBindings;

// Audio window (Shared/audioWindow.h): the volumes apply at once (the mixer
// reads g_settings.audio every frame) and are saved when F1 closes
static AudioWindowState s_audio;
static std::vector<std::string> s_narrators;   // looked for when the audio window opens

// Cheats window: shown instead of the options, like Controls and Audio;
// changes apply at once (core/cheats.cpp reads g_settings.cheats) and are
// saved when F1 closes
static bool s_cheatsOpen = false;
static bool s_cheatsJustOpened = false;

// "Return to the launcher" asks first (BUGS.md C94): shown instead of the
// options, like Cheats
static bool s_leaveOpen = false;
static bool s_leaveJustOpened = false;

// Editing the on-screen controls (touchControls.h, BUGS.md C101): opened from
// the Controls window on a phone; the controls show over the paused game and
// a small panel at the bottom changes their size and opacity
static bool s_touchEditOpen = false;

static void openControlsWindow()
{
    s_controlBindings.assign(kGameActionCount, {});
    for (int a = 0; a < kGameActionCount; a++)
        s_controlBindings[a] = controlsBindings((GameAction)a);
    s_controls.open = true;
    s_controls.justOpened = true;
}

// The launcher's colors (Shared/ui/menuBase.h), read again before every
// drawing (menuColours); the panel lets the game show through a little
static ImVec4 kPanel, kGold, kGoldLight, kText, kTextDisabled, kButtonDark;

// The menu's palette: the colour of the game being played (green for AITD1
// and Jack, blue for AITD2, orange for AITD3), as in the launcher
static void menuColours()
{
    menu::setGamePalette(g_gameId == AITD2 ? 1 : g_gameId == AITD3 ? 2 : 0);
    kPanel = menu::color(menu::kPanel, 0.97f);
    kGold = menu::color(menu::kGold);
    kGoldLight = menu::color(menu::kGoldLight);
    kText = menu::color(menu::kText);
    kTextDisabled = menu::color(menu::kTextDisabled);
    kButtonDark = menu::color(menu::kButtonDark);
}
static const ImVec4 kButtonHover = menu::color(menu::kButtonHover);
static const ImVec4 kHeader = menu::color(menu::kHeader);

// The size, in interface units, the F1 windows are drawn for (a 900-pixel-high
// screen gives scale 1, as before; a phone upright uses the narrow one)
static const ImVec2 kDesignLandscape(1200.0f, 900.0f);
static const ImVec2 kDesignPortrait(560.0f, 900.0f);

// Texts in the language of the game (launcher order: EN, ES, FR, IT, DE, RU)
static int textLanguage()
{
    // Russian: a built-in translation or Alone 3's Russian CD (core/translation.h)
    if (isRussianTranslation()) return 5;
    if (languageNameString == "ESPAGNOL") return 1;
    if (languageNameString == "FRANCAIS") return 2;
    if (languageNameString == "ITALIANO") return 3;
    if (languageNameString == "DEUTSCH") return 4;
    return 0;
}

static const char* text(AdvancedText id)
{
    return advancedText(id, textLanguage());
}

// "(?)": mouse, touch, keyboard and controller (Shared/ui/menuBase.h)
using menu::helpMarker;

// Next widget at the column of the drop-down lists, or right after a long
// label and its "(?)" so the list never covers them
static void comboColumn(float column)
{
    ImGui::SameLine();
    if (ImGui::GetCursorPosX() < column)
        ImGui::SetCursorPosX(column);
}

static void optionCheckbox(AdvancedText label, AdvancedText help, bool* value, const char* logName)
{
    if (ImGui::Checkbox(text(label), value))
        printf(CFG_TAG "Advanced option (F1): %s=%s\n", logName, *value ? "true" : "false");
    helpMarker(text(help));
}

// Under Scanlines, indented: their darkness in 4 steps (grey while they are off)
static void scanlineLevelSlider(float width, bool enabled, int& level)
{
    ImGui::BeginDisabled(!enabled);
    ImGui::Indent();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(text(AdvancedText::ScanlineLevel));
    helpMarker(text(AdvancedText::ScanlineLevelHelp));
    comboColumn(width * 0.4f);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderInt("##scanlineLevel", &level, 1, 4, "%d", ImGuiSliderFlags_AlwaysClamp))
        printf(CFG_TAG "Advanced option (F1): scanlineLevel=%d\n", level);
    menu::helpWhenFocused(text(AdvancedText::ScanlineLevelHelp));
    ImGui::Unindent();
    ImGui::EndDisabled();
}

static void resolutionLabel(int resolution, char* label, size_t size)
{
    advancedResolutionLabel(resolution, textLanguage(), label, size, g_settings.graphics.aspect);
}

// Disabled with integer scaling, which does not use it (integerResolutionCombo)
static void resolutionCombo(float width, int& resolution, bool disabled)
{
    ImGui::BeginDisabled(disabled);
    char current[64];
    resolutionLabel(resolution, current, sizeof(current));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(text(AdvancedText::Resolution));
    helpMarker(text(AdvancedText::ResolutionHelp));
    comboColumn(width * 0.4f);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##resolution", current))
    {
        // Zoomed aspect ratios: wide sizes (advancedResolutionList)
        int count = 0;
        const int* list = advancedResolutionList(g_settings.graphics.aspect, &count);
        for (int i = 0; i < count; i++)
        {
            char label[64];
            resolutionLabel(list[i], label, sizeof(label));
            if (ImGui::Selectable(label, resolution == list[i]))
            {
                resolution = list[i];
                printf(CFG_TAG "Advanced option (F1): resolution=%d\n", resolution);
            }
        }
        ImGui::EndCombo();
    }
    menu::helpWhenFocused(text(AdvancedText::ResolutionHelp));
    ImGui::EndDisabled();
}

// The size of the screen the game window is on, in pixels (0 if unknown)
static void windowScreenSize(int& screenWidth, int& screenHeight)
{
    screenWidth = screenHeight = 0;
    if (const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(gWindowBGFX)))
    {
        screenWidth = (int)(mode->w * mode->pixel_density);
        screenHeight = (int)(mode->h * mode->pixel_density);
    }
}

// Integer scaling, size: off, automatic or a size (of the chosen aspect
// ratio, those that fit the screen); live (bgfxGlue.cpp places the scene again)
static void integerScaleCombo(float width, int& value, int aspect)
{
    const int language = textLanguage();
    int screenWidth, screenHeight;
    windowScreenSize(screenWidth, screenHeight);
    char current[64];
    integerScaleLabel(value, aspect, language, current, sizeof(current));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(text(AdvancedText::IntegerSize));
    helpMarker(text(AdvancedText::IntegerScaleHelp));
    comboColumn(width * 0.4f);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##integerScale", current))
    {
        for (int entry = -1; entry <= kIntegerScaleMax; entry++)
        {
            // First Off (0), then Automatic (-1), then the sizes
            const int choice = (entry == -1) ? 0 : (entry == 0 ? kIntegerScaleAuto : entry);
            if (choice > 0 && !integerScaleOffered(aspect, choice, screenWidth, screenHeight))
                continue;
            char label[64];
            integerScaleLabel(choice, aspect, language, label, sizeof(label));
            if (ImGui::Selectable(label, value == choice))
            {
                value = choice;
                printf(CFG_TAG "Advanced option (F1): integerScale=%d\n", value);
            }
        }
        ImGui::EndCombo();
    }
    menu::helpWhenFocused(text(AdvancedText::IntegerScaleHelp));
}

// Integer scaling, 3D resolution: the whole size, the ones that divide it
// exactly and the original 320 x 200; disabled while integer scaling is off.
// The scene size is that of the full screen: in a smaller window the engine
// takes the nearest lower one that fits (integerResolutionImage).
static void integerResolutionCombo(float width, int& value, int integerScale, int aspect)
{
    const int language = textLanguage();
    int screenWidth, screenHeight;
    windowScreenSize(screenWidth, screenHeight);
    int scene[2] = { 0, 0 };
    if (!integerScaleResolve(integerScale, aspect, screenWidth, screenHeight, scene))
        scene[0] = scene[1] = 0;
    int currentImage[2];
    integerResolutionImage(value, scene[0], scene[1], currentImage);
    char current[64];
    integerResolutionLabel(currentImage, language, current, sizeof(current));
    ImGui::BeginDisabled(integerScale == 0);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(text(AdvancedText::IntegerResolution));
    helpMarker(text(AdvancedText::IntegerResolutionHelp));
    comboColumn(width * 0.4f);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##integerResolution", current))
    {
        // First the whole size (0), then from the sharpest down to the original (1)
        for (int entry = kIntegerScaleMax + 1; entry >= 1; entry--)
        {
            const int choice = (entry == kIntegerScaleMax + 1) ? 0 : entry;
            int image[2];
            if (!integerResolutionOffered(choice, scene[0], scene[1], image))
                continue;
            char label[64];
            integerResolutionLabel(image, language, label, sizeof(label));
            if (ImGui::Selectable(label, image[0] == currentImage[0] && image[1] == currentImage[1]))
            {
                value = choice;
                printf(CFG_TAG "Advanced option (F1): integerResolution=%d\n", value);
            }
        }
        ImGui::EndCombo();
    }
    menu::helpWhenFocused(text(AdvancedText::IntegerResolutionHelp));
    ImGui::EndDisabled();
}

// Antialiasing of the 3D models: off or FXAA (enough for these flat polygons)
static const char* antialiasingLabel(int value)
{
    return (value == 1) ? "FXAA" : text(AdvancedText::AntialiasingOff);
}

static void antialiasingCombo(float width, int& value)
{
    if (value < 0 || value > 1)
        value = 0;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(text(AdvancedText::Antialiasing));
    helpMarker(text(AdvancedText::AntialiasingHelp));
    comboColumn(width * 0.4f);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##antialiasing", antialiasingLabel(value)))
    {
        for (int i = 0; i <= 1; i++)
        {
            if (ImGui::Selectable(antialiasingLabel(i), value == i))
            {
                value = i;
                printf(CFG_TAG "Advanced option (F1): antialiasing=%d\n", i);
            }
        }
        ImGui::EndCombo();
    }
    menu::helpWhenFocused(text(AdvancedText::AntialiasingHelp));
}

// The graphics engine (graphics.renderer; Shared/rendererChoice.h): chosen
// here, the game uses it the next time it opens, as the note says while the
// choice is not the one it started with (BUGS.md C78)
static const char* rendererLabel(int index)
{
    return renderer::kChoices[index].name;
}

static void rendererCombo(float width)
{
    if (!renderer::canChoose())
        return;
    static const std::string s_startedWith = g_settings.graphics.rendererBackend;
    char* value = g_settings.graphics.rendererBackend;
    const int current = renderer::choiceIndex(value);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(text(AdvancedText::Renderer));
    helpMarker(text(AdvancedText::RendererHelp));
    comboColumn(width * 0.4f);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##renderer", rendererLabel(current)))
    {
        for (int i = 0; i < renderer::kChoiceCount; i++)
        {
            if (ImGui::Selectable(rendererLabel(i), current == i))
            {
                snprintf(value, sizeof(g_settings.graphics.rendererBackend), "%s", renderer::kChoices[i].id);
                printf(CFG_TAG "Advanced option (F1): renderer=%s (from the next start)\n", value);
            }
        }
        ImGui::EndCombo();
    }
    menu::helpWhenFocused(text(AdvancedText::RendererHelp));
    if (renderer::choiceIndex(s_startedWith.c_str()) != renderer::choiceIndex(value))
        ImGui::TextColored(kGoldLight, "%s", text(AdvancedText::RendererRestart));
}

// The cheats window: "Enable cheats" and, under it, each cheat (greyed out
// while cheats are off)
static void drawCheatsWindow(float scale)
{
    if (!s_cheatsOpen)
        return;
    ImGuiIO& io = ImGui::GetIO();
    const float width = (std::min)(460.0f * scale, io.DisplaySize.x * 0.94f);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(width, 0.0f), ImGuiCond_Always);
    if (s_cheatsJustOpened)
        ImGui::SetNextWindowFocus();
    s_cheatsJustOpened = false;
    if (ImGui::Begin("##cheatsWindow", nullptr, menu::kPanelFlags))
    {
        ImGui::PushFont(menuFonts().header);
        ImGui::TextColored(kGoldLight, "%s", text(AdvancedText::Cheats));
        ImGui::PopFont();
        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::Checkbox(text(AdvancedText::CheatsEnabled), &g_settings.cheats.enabled))
            printf(CFG_TAG "Cheats (F1): %s\n", g_settings.cheats.enabled ? "enabled" : "disabled");
        helpMarker(text(AdvancedText::CheatsEnabledHelp));
        ImGui::Spacing();

        ImGui::BeginDisabled(!g_settings.cheats.enabled);
        ImGui::Indent();
        if (ImGui::Checkbox(text(AdvancedText::InfiniteLife), &g_settings.cheats.infiniteLife))
            printf(CFG_TAG "Cheats (F1): infiniteLife=%s\n", g_settings.cheats.infiniteLife ? "true" : "false");
        helpMarker(text(AdvancedText::InfiniteLifeHelp));
        // Jack has no weapon
        if (g_gameId != JACK)
        {
            if (ImGui::Checkbox(text(AdvancedText::InfiniteAmmo), &g_settings.cheats.infiniteAmmo))
                printf(CFG_TAG "Cheats (F1): infiniteAmmo=%s\n", g_settings.cheats.infiniteAmmo ? "true" : "false");
            helpMarker(text(AdvancedText::InfiniteAmmoHelp));
        }
        ImGui::Unindent();
        ImGui::EndDisabled();

        ImGui::Spacing();
        ImGui::Separator();
        if (ImGui::Button(text(AdvancedText::Close), ImVec2(-1.0f, 0.0f))
            || (!ImGui::IsAnyItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)))
            s_cheatsOpen = false;
    }
    ImGui::End();
}

// Back from editing the on-screen controls to the Controls window
static void closeTouchEdit()
{
    touchControlsEndEdit();
    s_touchEditOpen = false;
    printf(CFG_TAG "Touch controls: edited (opacity %d %%)\n", g_settings.touch.opacity);
    openControlsWindow();
}

// The panel of the on-screen controls' editing (the controls are dragged on
// the screen itself). It hides while a finger drags a control and sits at the
// bottom of the screen, or at the top when the picked control is in the lower
// half, so it never covers where a control can go (issue #18, BUGS.md C102)
static void drawTouchEditWindow(float scale)
{
    if (!s_touchEditOpen || touchControlsDragging())
        return;
    ImGuiIO& io = ImGui::GetIO();
    const float width = (std::min)(620.0f * scale, io.DisplaySize.x * 0.9f);
    const bool atTop = touchControlsSelectedHeight() > 0.5f;
    const float margin = 8.0f * scale;
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, atTop ? margin : io.DisplaySize.y - margin),
        ImGuiCond_Always, ImVec2(0.5f, atTop ? 0.0f : 1.0f));
    ImGui::SetNextWindowSize(ImVec2(width, 0.0f), ImGuiCond_Always);
    if (ImGui::Begin("##touchEditWindow", nullptr, menu::kPanelFlags))
    {
        ImGui::TextWrapped("%s", text(AdvancedText::TouchEditHint));
        const float labelWidth = ImGui::GetContentRegionAvail().x * 0.38f;
        const int selected = touchControlsSelected();
        if (selected >= 0)
        {
            ImGui::TextColored(kGoldLight, "%s: %s", text(AdvancedText::TouchSize), touchGroupName(selected));
            ImGui::SameLine(labelWidth);
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::SliderInt("##touchSize", &g_settings.touch.place[selected].size, 50, 200, "%d %%");
        }
        else
            ImGui::TextDisabled("%s", text(AdvancedText::TouchPickOne));
        ImGui::TextUnformatted(text(AdvancedText::TouchOpacity));
        ImGui::SameLine(labelWidth);
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderInt("##touchOpacity", &g_settings.touch.opacity, 25, 200, "%d %%");
        ImGui::Spacing();
        const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2.0f;
        if (ImGui::Button(text(AdvancedText::TouchRestore), ImVec2(half, 0.0f)))
        {
            resetTouchLayout();
            printf(CFG_TAG "Touch controls: original layout restored\n");
        }
        ImGui::SameLine();
        if (ImGui::Button(text(AdvancedText::TouchDone), ImVec2(half, 0.0f))
            || (!ImGui::IsAnyItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)))
            closeTouchEdit();
    }
    ImGui::End();
}

// "Return to the launcher": what happens, then the choice
static void drawLeaveWindow(float scale)
{
    if (!s_leaveOpen)
        return;
    ImGuiIO& io = ImGui::GetIO();
    const float width = (std::min)(460.0f * scale, io.DisplaySize.x * 0.94f);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(width, 0.0f), ImGuiCond_Always);
    if (s_leaveJustOpened)
        ImGui::SetNextWindowFocus();
    s_leaveJustOpened = false;
    if (ImGui::Begin("##leaveWindow", nullptr, menu::kPanelFlags))
    {
        ImGui::PushFont(menuFonts().header);
        ImGui::TextColored(kGoldLight, "%s", text(AdvancedText::ReturnToLauncher));
        ImGui::PopFont();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextWrapped("%s", text(AdvancedText::ReturnToLauncherWarning));
        ImGui::Spacing();
        ImGui::Separator();
        const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2.0f;
        if (ImGui::Button(text(AdvancedText::ReturnToLauncher), ImVec2(half, 0.0f)))
        {
            printf(CFG_TAG "F1: return to the launcher\n");
            saveSettings();
            requestReturnToLauncher();
        }
        ImGui::SameLine();
        if (ImGui::Button(text(AdvancedText::ReturnToLauncherCancel), ImVec2(half, 0.0f))
            || (!ImGui::IsAnyItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)))
            s_leaveOpen = false;
    }
    ImGui::End();
}

void advancedOptionsDraw()
{
    // Save once when the window closes (F1, Esc or the button)
    static bool s_wasOpen = false;

    // Controller: B goes back (from Controls or Audio to the options, from
    // the options out of F1). Not while the controls window waits for an
    // input (B may be the new one). B acts when released, so the game never
    // sees it held (pause), and not when it only closed a list or a help
    // popup (ImGui does that on press). The window itself opens and closes
    // with the "Options window" controls (input.cpp).
    static menu::BackButton s_back;
    const bool capturing = s_controls.capturing >= 0 || s_controls.waitRelease;
    s_capturing.store(capturing, std::memory_order_release);
    if (s_back.released(advancedOptionsIsOpen() && !capturing))
    {
        if (s_touchEditOpen)
            closeTouchEdit();
        else if (s_controls.open)
            s_controls.open = false;
        else if (s_audio.open)
            s_audio.open = false;
        else if (s_cheatsOpen)
            s_cheatsOpen = false;
        else if (s_leaveOpen)
            s_leaveOpen = false;
        else
            advancedOptionsClose();
    }

    if (!advancedOptionsIsOpen())
    {
        if (s_wasOpen)
        {
            s_wasOpen = false;
            // Closed with F1 while the controls window was open: give back
            // ImGui's navigation (drawControlsWindow does it when closed)
            s_controls.open = false;
            s_controls.capturing = -1;
            s_controls.waitRelease = false;
            drawControlsWindow(s_controls, s_controlBindings, controlsAnalog().modernStick, controlsAnalog().vibration,
                textLanguage(), nullptr, false);
            s_audio.open = false;
            s_cheatsOpen = false;
            s_leaveOpen = false;
            if (s_touchEditOpen)
            {
                touchControlsEndEdit();
                s_touchEditOpen = false;
            }
            saveSettings();
        }
        return;
    }
    // With a controller connected, the gold cursor shows from the start
    if (!s_wasOpen && g_controllerState.connected)
        ImGui::SetNavCursorVisible(true);
    s_wasOpen = true;

    // Scale from the window and the screen's density (Shared/ui/menuBase.h):
    // the windows grow on large screens and shrink on small ones, and scroll
    // when they do not fit. The menu style (the launcher's) is used only here
    // and the game's own ImGui style is put back afterwards.
    ImGuiIO& io = ImGui::GetIO();
    const float density = gWindowBGFX ? SDL_GetWindowDisplayScale(gWindowBGFX) : 1.0f;
    const menu::Metrics metrics = menu::computeMetrics(io.DisplaySize, density, kDesignLandscape, kDesignPortrait);
    const float scale = metrics.scale;
    const float fontScale = scale / menuFontsScale();
    const float width = (std::min)(470.0f * scale, io.DisplaySize.x * 0.94f);

    // The fonts are made large (menuFonts.cpp) and drawn at this scale; the
    // global font scale also reaches the lists and help popups (windows of
    // their own)
    const ImGuiStyle gameStyle = ImGui::GetStyle();
    const float gameFontScale = io.FontGlobalScale;
    menuColours();
    menu::applyStyle(metrics, 0.97f);
    io.FontGlobalScale = fontScale;
    ImGui::PushFont(menuFonts().text);

    const bool controlsOpen = s_controls.open || s_audio.open || s_cheatsOpen || s_leaveOpen || s_touchEditOpen;   // shown instead of the options
    // The options window's size, only when it is drawn: set while another
    // window was shown instead, it stuck to that one (Controls came out as
    // narrow as the options, its drawing tiny and its texts cut)
    if (!controlsOpen)
    {
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, io.DisplaySize.y * 0.94f));
    }
    if (!controlsOpen && ImGui::Begin("##advancedOptions", nullptr, menu::kPanelFlags))
    {
        ImGui::PushFont(menuFonts().header);
        ImGui::TextColored(kGoldLight, "%s", text(AdvancedText::Title));
        ImGui::PopFont();
        ImGui::Spacing();

        // FPS
        static const int kFrameLimits[] = { 30, 60, 120, 144, 0 };
        int& frameLimit = g_settings.graphics.frameLimit;
        char current[32];
        if (frameLimit > 0)
            snprintf(current, sizeof(current), "%d", frameLimit);
        else
            snprintf(current, sizeof(current), "%s", text(AdvancedText::FrameLimitNone));
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(text(AdvancedText::FrameLimit));
        helpMarker(text(AdvancedText::FrameLimitHelp));
        comboColumn(width * 0.4f);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::BeginCombo("##framelimit", current))
        {
            for (int limit : kFrameLimits)
            {
                char label[32];
                if (limit > 0)
                    snprintf(label, sizeof(label), "%d", limit);
                else
                    snprintf(label, sizeof(label), "%s", text(AdvancedText::FrameLimitNone));
                if (ImGui::Selectable(label, frameLimit == limit))
                {
                    frameLimit = limit;
                    printf(CFG_TAG "Advanced option (F1): frameLimit=%d\n", limit);
                }
            }
            ImGui::EndCombo();
        }
        menu::helpWhenFocused(text(AdvancedText::FrameLimitHelp));

        optionCheckbox(AdvancedText::VSync, AdvancedText::VSyncHelp, &g_settings.graphics.vsync, "vsync");

        // Aspect ratio (live: the scene rectangle follows it, bgfxGlue.cpp)
        static const AdvancedText kAspects[] = { AdvancedText::Aspect4x3, AdvancedText::Aspect16x10, AdvancedText::AspectStretched,
                                                 AdvancedText::Aspect16x9Wide, AdvancedText::Aspect16x10Wide };
        int& aspect = g_settings.graphics.aspect;
        if (aspect < 0 || aspect > 4)
            aspect = 0;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(text(AdvancedText::AspectRatio));
        helpMarker(text(AdvancedText::AspectRatioHelp));
        comboColumn(width * 0.4f);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::BeginCombo("##aspect", text(kAspects[aspect])))
        {
            for (int i = 0; i < 5; i++)
            {
                // Stretched only in fullscreen
                const ImGuiSelectableFlags flags = (i == 2 && !gIsFullscreen) ? ImGuiSelectableFlags_Disabled : 0;
                if (ImGui::Selectable(text(kAspects[i]), aspect == i, flags))
                {
                    aspect = i;
                    printf(CFG_TAG "Advanced option (F1): aspect=%d\n", i);
                }
            }
            ImGui::EndCombo();
        }
        menu::helpWhenFocused(text(AdvancedText::AspectRatioHelp));

        // Resolution of the scene image (live: bgfxGlue.cpp resizes it)
        resolutionCombo(width, g_settings.graphics.resolution, g_settings.graphics.integerScale != 0);

        // Fullscreen: the window thread switches it (g_pendingFullscreenToggle);
        // not on Android, always fullscreen (BUGS.md C90)
#ifndef __ANDROID__
        bool fullscreen = gIsFullscreen;
        if (ImGui::Checkbox(text(AdvancedText::Fullscreen), &fullscreen))
        {
            g_pendingFullscreenToggle = true;
            printf(CFG_TAG "Advanced option (F1): fullscreen=%s\n", fullscreen ? "true" : "false");
        }
        helpMarker(text(AdvancedText::FullscreenHelp));
#endif

        rendererCombo(width);

        // Integer scaling: its size and the 3D resolution that fits it
        ImGui::Spacing();
        ImGui::TextColored(kGold, "%s", text(AdvancedText::IntegerScale));
        ImGui::Separator();
        // Not with the zoomed aspect ratios: part of the scene is out of the screen
        ImGui::BeginDisabled(aspectIsZoomed(g_settings.graphics.aspect));
        integerScaleCombo(width, g_settings.graphics.integerScale, g_settings.graphics.aspect);
        integerResolutionCombo(width, g_settings.graphics.integerResolution, g_settings.graphics.integerScale, g_settings.graphics.aspect);
        ImGui::EndDisabled();

        // Screen effects
        ImGui::Spacing();
        ImGui::TextColored(kGold, "%s", text(AdvancedText::Effects));
        ImGui::Separator();
        optionCheckbox(AdvancedText::FilmGrain, AdvancedText::FilmGrainHelp,
            &g_settings.postProcessing.enableFilmGrain, "filmGrain");
        optionCheckbox(AdvancedText::Scanlines, AdvancedText::ScanlinesHelp,
            &g_settings.postProcessing.enableScanlines, "scanlines");
        scanlineLevelSlider(width, g_settings.postProcessing.enableScanlines, g_settings.postProcessing.scanlineLevel);
        optionCheckbox(AdvancedText::Bloom, AdvancedText::BloomHelp,
            &g_settings.postProcessing.enableBloom, "bloom");
        optionCheckbox(AdvancedText::Ssao, AdvancedText::SsaoHelp,
            &g_settings.postProcessing.enableSSAO, "ssao");
        antialiasingCombo(width, g_settings.postProcessing.antialiasing);
        optionCheckbox(AdvancedText::EnhancedText, AdvancedText::EnhancedTextHelp,
            &g_settings.graphics.enhancedText, "enhancedText");
        optionCheckbox(AdvancedText::CustomBackgrounds, AdvancedText::CustomBackgroundsHelp,
            &g_settings.graphics.customBackgrounds, "customBackgrounds");
        // Export of every camera background (customBackgrounds.cpp, background thread)
        const int exportState = customBackgroundsExportState();
        ImGui::BeginDisabled(exportState == 1);
        if (ImGui::Button(text(AdvancedText::ExportBackgrounds)))
            customBackgroundsExportStart();
        ImGui::EndDisabled();
        helpMarker(text(AdvancedText::ExportBackgroundsHelp));
        if (exportState == 1)
            ImGui::TextColored(kGoldLight, "%s %d", text(AdvancedText::ExportWorking), customBackgroundsExportCount());
        else if (exportState == 2)
            ImGui::TextColored(kGoldLight, "%s (%d)", text(AdvancedText::ExportDone), customBackgroundsExportCount());
        else if (exportState == 3)
            ImGui::TextColored(kGoldLight, "%s", text(AdvancedText::ExportFailed));

        // Every mask of the game (customBackgrounds.cpp, background thread)
        const int maskState = customBackgroundsExportMasksState();
        ImGui::BeginDisabled(maskState == 1);
        if (ImGui::Button(text(AdvancedText::ExportMasks)))
            customBackgroundsExportMasksStart();
        ImGui::EndDisabled();
        helpMarker(text(AdvancedText::ExportMasksHelp));
        if (maskState == 1)
            ImGui::TextColored(kGoldLight, "%s %d", text(AdvancedText::ExportWorking), customBackgroundsExportMasksCount());
        else if (maskState == 2)
            ImGui::TextColored(kGoldLight, "%d %s", customBackgroundsExportMasksCount(), text(AdvancedText::ExportMasksDone));
        else if (maskState == 3)
            ImGui::TextColored(kGoldLight, "%s", text(AdvancedText::ExportFailed));

        // Every frame of the animated sequences (Jack, AITD2, AITD3), on their own:
        // the backgrounds are often wanted without them
        if (customBackgroundsHasSequences())
        {
            const int sequenceState = customBackgroundsExportSequencesState();
            ImGui::BeginDisabled(sequenceState == 1);
            if (ImGui::Button(text(AdvancedText::ExportSequences)))
                customBackgroundsExportSequencesStart();
            ImGui::EndDisabled();
            helpMarker(text(AdvancedText::ExportSequencesHelp));
            if (sequenceState == 1)
                ImGui::TextColored(kGoldLight, "%s %d", text(AdvancedText::ExportWorking), customBackgroundsExportSequencesCount());
            else if (sequenceState == 2)
                ImGui::TextColored(kGoldLight, "%d %s", customBackgroundsExportSequencesCount(), text(AdvancedText::ExportSequencesDone));
            else if (sequenceState == 3)
                ImGui::TextColored(kGoldLight, "%s", text(AdvancedText::ExportFailed));
        }

        ImGui::Spacing();
        ImGui::Spacing();
        // Controls and Audio, then Cheats and Close, side by side
        // (finger-sized after a touch)
        const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2.0f;
        const float buttonH = metrics.pressHeight(34.0f);
        if (ImGui::Button(text(AdvancedText::Controls), ImVec2(half, buttonH)))
            openControlsWindow();
        ImGui::SameLine();
        if (ImGui::Button(text(AdvancedText::Audio), ImVec2(half, buttonH)))
        {
            s_audio.open = true;
            s_audio.justOpened = true;
            s_narrators = osystem_findNarrators();
        }
        if (ImGui::Button(text(AdvancedText::Cheats), ImVec2(half, buttonH)))
        {
            s_cheatsOpen = true;
            s_cheatsJustOpened = true;
        }
        ImGui::SameLine();
        if (ImGui::Button(text(AdvancedText::Close), ImVec2(half, buttonH))
            || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            advancedOptionsClose();
        }
        // Started by the launcher: back to it (BUGS.md C94), after a question
        if (startedByLauncher() && ImGui::Button(text(AdvancedText::ReturnToLauncher), ImVec2(-1.0f, buttonH)))
        {
            s_leaveOpen = true;
            s_leaveJustOpened = true;
        }
        menu::dragScroll();
    }
    if (!controlsOpen)
        ImGui::End();

    ControlsWindowStyle controlsStyle;
    controlsStyle.scale = scale;
    controlsStyle.fontScale = 1.0f;   // the global font scale already applies
    controlsStyle.titleColor = kGoldLight;
    controlsStyle.titleFont = menuFonts().header;
    controllerDrawingTexture(&controlsStyle.padPicture, &controlsStyle.padPictureAspect);
    controlsStyle.offerTouchEdit = true;   // the button exists only on Android
    SDL_Gamepad* gamepad = g_controllerState.connected ? g_controllerState.gamepad : nullptr;
    if (drawControlsWindow(s_controls, s_controlBindings, controlsAnalog().modernStick, controlsAnalog().vibration,
        textLanguage(), gamepad, false, controlsStyle))
    {
        printf(CFG_TAG "Controls: modern left stick %s, vibration %s\n", controlsAnalog().modernStick ? "on" : "off",
            controlsAnalog().vibration ? "on" : "off");
        for (int a = 0; a < kGameActionCount; a++)
        {
            controlsSetBindings((GameAction)a, s_controlBindings[a]);
            printf(CFG_TAG "Controls: %s = %s\n", gameActionId((GameAction)a), bindingsToText(s_controlBindings[a]).c_str());
        }
    }
    if (s_controls.touchEditRequested)
    {
        s_controls.touchEditRequested = false;
        s_touchEditOpen = true;
        touchControlsStartEdit();
    }
    // Each game its own narrator: Alone 2 has its own voices (Shared/narrators.h)
    char* narrator = g_gameId == AITD2 ? g_settings.audio.voicesAitd2 : g_settings.audio.voices;
    const size_t narratorSize = g_gameId == AITD2 ? sizeof(g_settings.audio.voicesAitd2) : sizeof(g_settings.audio.voices);
    std::string voices = narrator;
    // CD or AdLib music: only the games that have both (core/music.cpp)
    const bool bothMusics = g_gameId == AITD1 || g_gameId == AITD2;
    const bool adlibBefore = g_settings.audio.adlibMusic;
    if (drawAudioWindow(s_audio, g_settings.audio.musicVolume, g_settings.audio.soundVolume,
        bothMusics ? &g_settings.audio.adlibMusic : nullptr, voices, s_narrators, textLanguage(), false, controlsStyle))
    {
        snprintf(narrator, narratorSize, "%s", voices.c_str());
        if (g_settings.audio.adlibMusic != adlibBefore)
            printf(CFG_TAG "Audio: %s music\n", g_settings.audio.adlibMusic ? "AdLib" : "CD");
    }

    drawCheatsWindow(scale);
    drawLeaveWindow(scale);
    drawTouchEditWindow(scale);

    io.FontGlobalScale = gameFontScale;
    ImGui::PopFont();
    ImGui::GetStyle() = gameStyle;
}
