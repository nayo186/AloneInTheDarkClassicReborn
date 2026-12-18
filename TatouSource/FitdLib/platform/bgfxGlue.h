///////////////////////////////////////////////////////////////////////////////
// Alone In The Dark Re-Haunted
// Copyright (C) 2026 Infogrames / Spacefarer Retro Remasters LLC
// Based on FITD by yaz0r, Re-haunted is released under GPL
// Author: Jake Jackson (jake@spacefarergames.com)
//
// BGFX initialization and window management declarations
///////////////////////////////////////////////////////////////////////////////

#pragma once

#include <SDL.h>

// Creates the window and starts bgfx, ImGui and the screen effects
int initBgfxGlue(int argc, char* argv[]);

// Start of a frame: window size, scene rectangle, ImGui frame, controller in the menus
void StartFrame();
// End of a frame: draws the menus and the effects and shows the frame
void EndFrame();

extern bool gCloseApp;

extern SDL_Window* gWindowBGFX;

extern bool gIsFullscreen;
extern bool g_pendingFullscreenToggle;
// Window mode: keeps the window in the shape of the aspect ratio (window thread)
void applyWindowAspectRatio();
// Switches between window and fullscreen
void toggleFullscreen();
#if defined(__linux__) && !defined(__ANDROID__)
// Linux: writes the monitors to tatou.log and takes the launcher's one
// (--display-at x,y) for the window and the first fullscreen (BUGS.md L12)
void chooseStartDisplay(int argc, char* argv[]);
#endif

#ifdef __ANDROID__
// Android: while the app is in the background (a call, another app) nothing
// is drawn; back, bgfx gets the new surface (BUGS.md C87). Window thread,
// before each frame
void osystem_androidHoldInBackground();
#endif
