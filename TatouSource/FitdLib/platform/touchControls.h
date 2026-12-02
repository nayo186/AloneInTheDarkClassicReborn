///////////////////////////////////////////////////////////////////////////////
// Alone in the Dark: Classic Reborn
// Based on FITD by yaz0r and AloneInTheDarkReHaunted, released under GPL
//
// On-screen controls for touch screens (phones): a semi-transparent Xbox
// controller drawn over the game. It is a virtual controller: its buttons
// (A B X Y, Back, Start, RT, the D-pad) and its left stick go through the
// same controls as a real one (controls.cpp, Shared/controlsBindings.h), so
// they mean the same as on PC (the D-pad turns as a tank, the stick walks
// where it points with the modern stick) and a change in the Controls window
// changes them too. A button shows only when something is assigned to it.
// Sized in millimetres, they sit in the
// black bars at the sides of the picture when these are wide enough,
// otherwise over its edges. Several fingers at once. They show at a touch and
// hide when the keyboard or a controller is used (shown from the start on
// Android). Android's Back key is the B button.
// The player can move each group and change its size and the opacity of
// all (F1 > Controls > Edit on-screen controls, saved in aitd_remaster.cfg
// as g_settings.touch; BUGS.md C101).
///////////////////////////////////////////////////////////////////////////////

#pragma once

#include <SDL.h>

// The parts of the controls that move and grow together, in the order of
// g_settings.touch.place (settings.h)
enum TouchGroup { TouchStick, TouchPad, TouchButtons, TouchBack, TouchStart, TouchRT, TouchGroupCount };

// A finger event or the Back key (window thread, readKeyboard)
void touchControlsEvent(const SDL_Event& event);
// Once per frame before the inputs are read (window thread): places the
// controls for the window; menuOpen: the F1 window owns the screen (all let go)
void touchControlsFrame(bool menuOpen);
// A button of the virtual controller (SDL_GamepadButton) is held
bool touchPadButton(int button);
// An axis of the virtual controller (SDL_GamepadAxis): the left stick from
// -1 to 1, the right trigger 0 or 1; 0 for the rest
float touchPadAxis(int axis);
// A shown button or the D-pad of the visible controls is at that point of the
// window (SDL's mouse coordinates). The mouse SDL makes from such a touch
// must not reach the menus: Start on the right picked Carnby (BUGS.md C79)
bool touchControlsAt(float x, float y);
// The keyboard or a controller was used: the controls hide until a touch
void touchControlsHide();
// Draws the controls over the game (game thread, inside the ImGui frame)
void touchControlsDraw();
// Editing them: shown even with the F1 window open; a finger drags a group
// (it no longer plays) and picks it for its size
void touchControlsStartEdit();
// Back to playing with them
void touchControlsEndEdit();
// The group picked while editing (TouchGroup), or -1
int touchControlsSelected();
// While editing: a finger is dragging a group
bool touchControlsDragging();
// While editing: height of the picked group's centre, 0 (top) to 1 (bottom),
// or -1 if none is picked
float touchControlsSelectedHeight();
// Name of a group shown while editing ("Stick", "D-pad", "A B X Y"...)
const char* touchGroupName(int group);
