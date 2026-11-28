/*
TOUCH_INPUT.C

The touchscreen. SDL's finger events become the menus' pointer
(touch_menu.c) while a menu is up, as the desktop mouse does
(sdl_platform.c, platform_ui_pointer_read). The gestures are worked out in
the drawable's pixels and handed to the menus in the window's units, which
differ on a computer whose display scales. Sizes are in dp (a 160th of an
inch): on Android from the display density the app passes
(HALO_DISPLAY_DENSITY, host_main.c), on a computer from the window's
display scale. The edges of the screen where Android keeps its gestures are
asked of the host at every finger down (host_gesture_insets).
*/

#include "touch_input.h"
#include "touch_menu.h"
#include "touch_overlay.h"

#include <SDL3/SDL_timer.h>
#include "port_config.h"

#include <stdlib.h>
#include <string.h>

#ifdef HALO_ANDROID
/* port/android/guest/runtime/guest_host.h */
void host_gesture_insets(int *insets);
void host_touch_read(int *state);
void host_touch_look_read(float *delta);
void host_touch_rumble(unsigned int low, unsigned int high);
void host_touch_scene(int scene);
#endif

/* the game's (port/linux/game/touch_game.c) */
int touch_game_cinematic_skippable(void);
int touch_game_cinematic_playing(void);
int touch_game_playing(void);

/* a tap moves at most this far; with input.touch_scroll "natural", a drag
of this length is one wheel step */
#define TOUCH_TAP_SLOP_DP 12.0f
#define TOUCH_SCROLL_STEP_DP 40.0f
/* with "follow", a drag of one row is one step, so that the focus keeps
under the finger: the rows of the Xbox's lists are 36 of the layout's 480
lines apart (port/assets/menus/chupathingy/main_menu.xml), at any size */
#define TOUCH_ROW_LINES 36.0f
#define TOUCH_LAYOUT_LINES 480.0f
/* the menus post one press a frame and drop presses beyond their queue
(ui_widget.c): one step a read keeps up with them without losing any */
#define TOUCH_STEPS_PER_READ 1

static struct touch_menu menu;
static int menu_ready;
static int menu_active;
/* the "natural" step, in pixels (menu_setup) */
static float finger_step;
/* polls left to hold A: a tap is shorter than the game's poll, and the
game must see the press */
static int skip_polls;
#define TOUCH_PRESS_POLLS 2

/* returns pixels per dp; 0 only while neither the density
(HALO_DISPLAY_DENSITY), the display scale nor the window's size is known */
static float pixels_per_dp(void)
{
	const char *density = getenv("HALO_DISPLAY_DENSITY");
	int width = 0, height = 0;

	if (density && atof(density) > 0.0)
		return (float)atof(density);
#ifdef HALO_PORT_DESKTOP_TOUCH
	/* a display scale of 1 is 96 pixels to the inch, and a dp a 160th */
	if (platform_video_display_scale() > 0.0f)
		return platform_video_display_scale() * 96.0f / 160.0f;
#endif
	platform_video_drawable_size(&width, &height);
	/* a phone held in landscape is about 360 dp high, whatever its density */
	return height > 0 ? (float)height / 360.0f : 0.0f;
}

/* input.touch_scroll: a drag moves the list with the finger, as on a phone
("natural", and anything else), or moves the menus' focus the way the
finger goes ("follow") */
static int scroll_follows_finger(void)
{
	static int follows;
	static unsigned long read_at = (unsigned long)-1;

	if (read_at != config_changes())
	{
		const char *value = config_string("input.touch_scroll");

		read_at = config_changes();
		follows = value && !strcmp(value, "follow");
	}
	return follows;
}

/* sets up gesture sizes once they can be known; tries again until they are */
static void menu_setup(void)
{
	if (!menu_ready)
	{
		struct touch_menu_settings settings;
		float dp = pixels_per_dp();
		int width = 0, height = 0;

		platform_video_drawable_size(&width, &height);

		settings.slop = TOUCH_TAP_SLOP_DP * (dp > 0.0f ? dp : 1.0f);
		finger_step = TOUCH_SCROLL_STEP_DP * (dp > 0.0f ? dp : 1.0f);
		settings.step = finger_step;
		settings.steps_per_read = TOUCH_STEPS_PER_READ;
		/* no zones until a finger goes down: touch_input_event reads them */
		settings.edge_left = settings.edge_top = settings.edge_right = settings.edge_bottom = 0.0f;
		settings.width = (float)width;
		settings.height = (float)height;
		touch_menu_init(&menu, &settings);
		menu_ready = dp > 0.0f && width > 0 && height > 0;
	}
}

/* updates gesture zones at every finger down: the phone rotates after startup
and zones matter only at a down, so changing them between two fingers is safe */
static void refresh_zones(int width, int height)
{
#ifdef HALO_ANDROID
	int insets[4];

	host_gesture_insets(insets);
	menu.settings.edge_left = (float)insets[0];
	menu.settings.edge_top = (float)insets[1];
	menu.settings.edge_right = (float)insets[2];
	menu.settings.edge_bottom = (float)insets[3];
#endif
	menu.settings.width = (float)width;
	menu.settings.height = (float)height;
}

/* the step a drag takes at every finger down, as input.touch_scroll has it
then and for the window's height then */
static void refresh_step(int height)
{
	if (scroll_follows_finger() && height > 0)
		menu.settings.step = (float)height * TOUCH_ROW_LINES / TOUCH_LAYOUT_LINES;
	else
		menu.settings.step = finger_step;
}

void touch_input_event(unsigned int type, const SDL_TouchFingerEvent *finger)
{
	int width = 0, height = 0;
	float x, y;

	/* in a game, the on-screen controls' fingers, and all of them while
	their layout is edited (the desktop's: Android's never come here) */
	if ((!menu_active || touch_overlay_editing()) && touch_overlay_event(type, finger))
		return;
	menu_setup();
	/* SDL gives 0..1 of the window; the window is its pixels on Android */
	platform_video_drawable_size(&width, &height);
	x = finger->x * (float)width;
	y = finger->y * (float)height;
	switch (type)
	{
	case SDL_EVENT_FINGER_DOWN:
		refresh_zones(width, height);
		refresh_step(height);
		touch_menu_down(&menu, finger->fingerID, x, y);
		break;
	case SDL_EVENT_FINGER_MOTION:
		touch_menu_move(&menu, finger->fingerID, x, y);
		break;
	case SDL_EVENT_FINGER_UP:
		touch_menu_up(&menu, finger->fingerID, x, y);
		break;
	case SDL_EVENT_FINGER_CANCELED:
		touch_menu_cancel(&menu);
		break;
	}
}

void touch_input_cancel(void)
{
	menu_setup();
	touch_menu_cancel(&menu);
	touch_overlay_cancel();
}

void touch_input_menu_set_active(int active)
{
	/* what a finger began before the menu opened or closed must not
	click in it */
	menu_setup();
	touch_menu_reset(&menu);
	menu_active = active;
}

void touch_input_menu_read(struct platform_ui_pointer *pointer)
{
	struct touch_menu_output output;
	int pixels_width = 0, pixels_height = 0, window_width = 0, window_height = 0;
	float scale_x = 1.0f, scale_y = 1.0f;

	menu_setup();
	touch_menu_read(&menu, &output);
	/* the drawable's pixels to the window's units (the same on Android) */
	platform_video_drawable_size(&pixels_width, &pixels_height);
	platform_video_window_size(&window_width, &window_height);
	if (pixels_width > 0 && pixels_height > 0 && window_width > 0 && window_height > 0)
	{
		scale_x = (float)window_width / (float)pixels_width;
		scale_y = (float)window_height / (float)pixels_height;
	}
	pointer->x = output.x * scale_x;
	pointer->y = output.y * scale_y;
	pointer->click_x = output.click_x * scale_x;
	pointer->click_y = output.click_y * scale_y;
	pointer->moved = output.moved ? TRUE : FALSE;
	pointer->left_clicks = output.clicks;
	pointer->right_clicks = 0;
	/* touch_menu's steps go back as the finger goes down, as a phone's list
	follows it; the focus following the finger is the other way round */
	pointer->wheel_steps = scroll_follows_finger() ? -output.wheel_steps : output.wheel_steps;
	pointer->downs = output.downs;
	pointer->down_x = output.down_x * scale_x;
	pointer->down_y = output.down_y * scale_y;
	pointer->touch = TRUE;
}

void touch_input_gamepad(XINPUT_GAMEPAD *pad)
{
	/* outside the menus the touchscreen only skips a cinematic that can be
	skipped: a tap there presses A */
	if (!menu_active)
	{
		struct touch_menu_output output;

		menu_setup();
		touch_menu_read(&menu, &output);
		if (output.clicks && touch_game_cinematic_skippable())
		{
			skip_polls = TOUCH_PRESS_POLLS;
			platform_log("touch: A pressed to skip a cinematic");
		}
	}
	if (skip_polls > 0)
	{
		pad->bAnalogButtons[XINPUT_GAMEPAD_A] = 0xff;
		skip_polls--;
	}
}

#if defined(HALO_ANDROID) || defined(HALO_PORT_DESKTOP_TOUCH)
/* ---------- the on-screen touch controls

On Android the overlay (port/android/app/.../TouchControls.java) draws and
reads its own fingers on Android's UI thread, and
port/android/host/host_touch.c hands its state over; on a computer they are
touch_overlay.c's. These bits tell them when to show: */
enum
{
	/* the game has read its controller: the other bits are known */
	_touch_scene_known = 1 << 0,
	/* a menu or a cinematic is up, or no game is (the game starting): the
	overlay hides and lets the fingers through to the menus' pointer above */
	_touch_scene_menus = 1 << 1,
	/* input.touch_controls: "on" and "off" (neither: "auto", shown when
	the device has a touchscreen and no controller on Android, and while
	the touchscreen was used last on a computer) */
	_touch_scene_on = 1 << 2,
	_touch_scene_off = 1 << 3,
	/* a cinematic in a game (the desktop's controls: touch_overlay.c) */
	_touch_scene_cinematic = 1 << 4,
};

/* the controls' side, Android's app or touch_overlay.c */
static void controls_scene(int scene)
{
#ifdef HALO_ANDROID
	host_touch_scene(scene);
#else
	touch_overlay_scene(scene);
#endif
}

static void controls_read(int *state)
{
#ifdef HALO_ANDROID
	host_touch_read(state);
#else
	touch_overlay_read(state);
#endif
}

static void controls_look_read(float *delta)
{
#ifdef HALO_ANDROID
	host_touch_look_read(delta);
#else
	touch_overlay_look_read(delta);
#endif
}

/* input.touch_controls as _touch_scene_on, _touch_scene_off or 0 ("auto");
none, or a value it does not know, is "on": a controller seen where there is
none would otherwise hide the controls with no way to show them */
static int touch_controls_setting(void)
{
	static int setting;
	static unsigned long read_at = (unsigned long)-1;

	if (read_at != config_changes())
	{
		const char *value = config_string("input.touch_controls");

		read_at = config_changes();
		setting = _touch_scene_on;
		if (value && !strcmp(value, "auto"))
			setting = 0;
		else if (value && !strcmp(value, "off"))
			setting = _touch_scene_off;
	}
	return setting;
}

void touch_input_controls(XINPUT_GAMEPAD *pad, int menus)
{
	/* SDL's gamepad buttons, in order (SDL_GamepadButton); the first four
	are the analog A, B, X and Y */
	static const WORD digital[] =
	{
		0, 0, 0, 0, XINPUT_GAMEPAD_BACK, 0, XINPUT_GAMEPAD_START,
		XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB,
		0, 0, XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN,
		XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT
	};
	static const int analog[] =
	{
		XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y
	};
	static int last_scene = -1;
	SHORT *sticks[4];
	int state[7];
	int scene;
	int index;

	/* (the controller is read from the first frames, before the main menu
	is up: no game yet is no place for the controls either) */
#ifdef HALO_PORT_DESKTOP_TOUCH
	/* (the game's thread kept for a second or more between two reads: said,
	with where the game was, to find what keeps it) */
	{
		static Uint64 last_read;
		Uint64 now = SDL_GetTicksNS();

		if (last_read && now - last_read >= 1000000000ULL)
		{
			platform_log("touch: the game's thread stopped for %llu ms (last read %s)",
				(unsigned long long)((now - last_read) / 1000000ULL),
				last_scene < 0 ? "none" : last_scene & _touch_scene_menus ? "in the menus" : "in a game");
		}
		last_read = now;
	}
#endif
	scene = _touch_scene_known | touch_controls_setting() |
		(menus || !touch_game_playing() || touch_game_cinematic_playing() ? _touch_scene_menus : 0);
#ifdef HALO_PORT_DESKTOP_TOUCH
	/* (a cinematic in a game, no menu over it: the desktop's controls take a
	swipe to look; Android's app does not know the bit) */
	if (!menus && touch_game_playing() && touch_game_cinematic_playing())
		scene |= _touch_scene_cinematic;
#endif
	if (scene != last_scene)
	{
		platform_log("touch: %s, input.touch_controls %s", scene & _touch_scene_menus ? "menus" : "in a game",
			scene & _touch_scene_on ? "on" : scene & _touch_scene_off ? "off" : "auto");
		last_scene = scene;
	}
	controls_scene(scene);
	sticks[0] = &pad->sThumbLX;
	sticks[1] = &pad->sThumbLY;
	sticks[2] = &pad->sThumbRX;
	sticks[3] = &pad->sThumbRY;
	controls_read(state);
	for (index = 0; index < 4; index++)
	{
		/* SDL's y runs down, the Xbox's up */
		int value = index == 1 || index == 3 ? -state[index] - 1 : state[index];

		if (value < -32768) value = -32768;
		if (value > 32767) value = 32767;
		if (abs(value) > abs(*sticks[index]))
			*sticks[index] = (SHORT)value;
		if (state[6] & (1 << index))
			pad->bAnalogButtons[analog[index]] = 0xff;
	}
	for (index = 0; index < (int)(sizeof(digital) / sizeof(digital[0])); index++)
	{
		if (state[6] & (1 << index))
			pad->wButtons |= digital[index];
	}
	/* the shoulders are white and black, as a DualSense's L1 and R1 */
	if (state[6] & (1 << 9))
		pad->bAnalogButtons[XINPUT_GAMEPAD_WHITE] = 0xff;
	if (state[6] & (1 << 10))
		pad->bAnalogButtons[XINPUT_GAMEPAD_BLACK] = 0xff;
	if (state[4])
		pad->bAnalogButtons[XINPUT_GAMEPAD_LEFT_TRIGGER] = 0xff;
	if (state[5])
		pad->bAnalogButtons[XINPUT_GAMEPAD_RIGHT_TRIGGER] = 0xff;
}

void touch_input_look(float scale, float *yaw, float *pitch)
{
	float delta[2];

	controls_look_read(delta);
	*yaw -= delta[0] * scale;
	*pitch -= delta[1] * scale;
}

/* (a computer's touchscreen has no motor) */
void touch_input_rumble(unsigned int left, unsigned int right)
{
#ifdef HALO_ANDROID
	host_touch_rumble(left, right);
#else
	(void)left;
	(void)right;
#endif
}
#endif
