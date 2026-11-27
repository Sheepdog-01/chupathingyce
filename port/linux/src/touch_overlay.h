/*
TOUCH_OVERLAY.H

The on-screen touch controls of the desktop builds (touch_overlay.c): a
stick, buttons and a swipe to look, drawn over a game by code, as a
controller for player 1. They are what Android's are
(port/android/app/.../TouchControls.java), with the same layout, and they
reach the game the same way: touch_input.c's touch_input_controls and
touch_input_look read them as Android's host_touch_* functions are read.
Without HALO_PORT_DESKTOP_TOUCH (Android, the consoles, the dedicated
server) every function here does nothing.

Main thread only, as the rest of touch_input.c.
*/

#ifndef TOUCH_OVERLAY_H
#define TOUCH_OVERLAY_H

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_sensor.h>

/* a finger of the touchscreen, in a game; nonzero if the controls took it
(they show), zero if it is the menus' (touch_menu.c) */
int touch_overlay_event(unsigned int type, const SDL_TouchFingerEvent *finger);

/* every finger let go (the window lost the focus) */
void touch_overlay_cancel(void);

/* where the game is, at every read of port 0: touch_input.c's
_touch_scene_* bits */
void touch_overlay_scene(int scene);

/* the controls' controller: the SDL axes (left x, y, right x, y, left
trigger, right trigger), then the SDL button bits, each press held for at
least a frame */
void touch_overlay_read(int *state);

/* the view swipe since the last read, in Android's logical pixels (a 540th
of the picture's height) with input.touch_sensitivity applied */
void touch_overlay_look_read(float *delta);

/* draws the controls when they show (ui_widget.c's render_ui_widgets, as
the code-drawn screens are drawn) */
void touch_overlay_render(void);

/* opens the layout's editor over the menus (Controls Setup's EDIT LAYOUT:
menu_functions.c); while it is open it takes every finger, and the menus
take no input (ui_widget.c) */
void touch_overlay_edit_begin(void);
int touch_overlay_editing(void);

/* the editor by the keyboard, a controller or the mouse (sdl_platform.c),
so that it can be left without a touchscreen: leaves it unsaved (Escape,
B), or a mouse button at a point of the window (in its units) or the mouse
moved with it held, as a finger there */
void touch_overlay_edit_cancel(void);
void touch_overlay_edit_mouse(unsigned int type, float window_x, float window_y);

/* the layout to a file, or from one (Controls Setup's EXPORT LAYOUT and
IMPORT LAYOUT: menu_functions.c), in Android's layout file's form, picked
with the system's dialog */
void touch_overlay_layout_export(void);
void touch_overlay_layout_import(void);

/* a sensor's reading (sdl_platform.c's events): the tablet's gyroscope, while
the controls show and input.touch_gyro_aim is on */
void touch_overlay_sensor(const SDL_SensorEvent *event);

/* the gyroscope's turn since the last read, as the game's yaw (left
positive) and pitch (up positive) in radians, by input.touch_gyro_*;
nonzero if it turned (player_control.c, for the touch controls' player, as
it reads a controller's: halo_linux_gyro_look) */
int touch_overlay_gyro_look(float *yaw, float *pitch);
/* input.touch_gyro_aim = "zoom": the turn only while zoomed in */
int touch_overlay_gyro_zoom_only(void);

#endif
