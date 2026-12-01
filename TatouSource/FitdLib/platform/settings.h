///////////////////////////////////////////////////////////////////////////////
// Alone in the Dark: Classic Reborn
// Based on FITD by yaz0r and AloneInTheDarkReHaunted, released under GPL
//
// The options of the game, kept in aitd_remaster.cfg (shared by AITD1 and
// Jack, configFolder()): the ones the launcher and the F1 window change, the
// controls (platform/controls.cpp, "controls.<action>" lines) and a few
// developer settings that are only edited by hand.
///////////////////////////////////////////////////////////////////////////////

#ifndef _SETTINGS_H_
#define _SETTINGS_H_

struct Settings
{
    // Screen (launcher and F1)
    struct {
        bool fullscreen;
        int frameLimit;         // frames per second: 0 = no limit (default 60)
        bool vsync;             // wait for the monitor refresh (default on)
        int aspect;             // 0 = 4:3 (the original), 1 = 16:10, 2 = stretched
        int resolution;         // width of the scene image (always 4:3): 0 = the screen's, 640 ... 1920
        int integerScale;       // every pixel of the game the same size: 0 off, -1 automatic, N = 200 lines N times (advancedOptionsText.h)
        int integerResolution;  // the 3D models with integer scaling: 0 the whole size, N = 320 x 200 N times (1 the original)
        bool enhancedText;      // enhanced text: the new font in Alone 1 (textFont.cpp); elsewhere the game's letters rebuilt smooth (textSmooth_ps)
        bool customBackgrounds; // the player's pictures (customBackgrounds.cpp)
        // Developer setting, by hand: "auto" lets bgfx choose; or d3d11,
        // d3d12, opengl, opengles, vulkan, metal
        char rendererBackend[32];
    } graphics;

    // Screen effects (screenEffects.cpp), launcher and F1; all off by default
    struct {
        bool enableBloom;
        bool enableFilmGrain;
        bool enableScanlines;   // lines of a CRT screen over the scene
        int scanlineLevel;      // their darkness, 1 (soft) to 4 (strong)
        bool enableSSAO;
        int antialiasing;       // 3D models: 0 off, 1 FXAA
    } postProcessing;

    // Volumes, 0-100 (100 = the GOG level), launcher and F1
    struct {
        int musicVolume;   // background music (CD tracks, AdLib)
        int soundVolume;   // voices and sound effects
        char voices[64];   // narrator: a folder of Voices (Shared/narrators.h), empty = the game's (English)
        char voicesAitd2[64];   // the same for Alone in the Dark 2 (its own Voices and narrators)
        bool adlibMusic;   // AITD1 and AITD2: their AdLib music (LISTMUS.PAK) instead of the CD tracks
    } audio;

    // The on-screen controls of touch screens (touchControls.cpp), changed by
    // dragging them in F1 > Controls > Edit on-screen controls (BUGS.md C101)
    struct TouchPlace {
        bool moved;   // false: where it goes by default
        float x, y;   // its centre, 0-1 of the window's width and height (when moved)
        int size;     // percent of the default size, 50-200
    };
    struct {
        TouchPlace place[6];   // TouchGroup order (touchControls.h)
        int opacity;           // percent of the default opacity, 25-200
    } touch;

    // Cheats (F1, core/cheats.cpp): none acts while enabled is off
    struct {
        bool enabled;
        bool infiniteLife;   // a hit never takes the player's life
        bool infiniteAmmo;   // a weapon's shots never go down (not Jack)
    } cheats;

    // The game's language: the PAK chosen in the launcher, e.g. "ESPAGNOL"
    // (empty: the first available)
    struct {
        char language[16];
    } gameData;

    // Developer settings, by hand only (all off)
    struct {
        bool enableGraphicsValidation;  // graphics API validation layers
        bool logLifeScripts;            // every script instruction in tatou.log (very verbose)
        bool logDrawOrder;              // once a second: objects in drawing order and their masks ([DRAW])
        bool dumpLifeScripts;           // all LISTLIFE scripts written to a file at start
        bool generateNativeLifeScripts; // native C++ code generated for the scripts
        bool enableNativeLifeScripts;   // the generated C++ scripts used instead of the interpreter
    } debug;
};

extern Settings g_settings;

// Reads aitd_remaster.cfg (defaults for anything missing)
void loadSettings();

// Writes the options and the controls to aitd_remaster.cfg
void saveSettings();

// The on-screen controls back where and as big as they are by default, at
// the default opacity (not saved until saveSettings)
void resetTouchLayout();

#endif // _SETTINGS_H_
