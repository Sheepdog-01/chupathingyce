/*
TOUCH_OVERLAY.C

The on-screen touch controls of the desktop builds (touch_overlay.h).

The controls are Android's (port/android/app/.../TouchLayout.java and
TouchControls.java): the same eighteen, at the same places, the same sizes
and doing the same things, so a layout means the same on both. Their
places are kept as Android keeps them, on a 960x540 grid stretched over the
picture, and their sizes in Android's logical pixels; here they are drawn
in the overlay's 480 lines (ui_overlay.c), the picture's height, with the
margins of a wide picture beyond its 640 columns.

A finger that goes down on a control holds it until it is lifted; a finger
on a button that moves away also turns the view (fire and aim with one
thumb), as does any finger that goes down away from the controls. The
stick's finger moves the stick within its ring.

They show in a game (no menu or cinematic up), with input.touch_controls
"on", or "auto" (the default) while the touchscreen was the device used
last: a desktop with a touchscreen does not show them until it is touched,
and a key, the mouse or a controller hides them again (xinput_sdl.c).
They are drawn as labeled circles (with input.touch_style "buttons", the
controller's buttons, as the prompts draw them by input.button_style), the
stick as a ring with a thumb pad that follows the finger. input.touch_size and input.touch_opacity scale
them, and input.touch_sensitivity the swipe (measured by its length on
the screen, so that a thumb turns the view as far on a tablet as on a
phone); and input.touch_layout moves, resizes, hides or copies them
(touch_layout.c; empty, or a mistake: Android's usual layout).

Controls Setup's EDIT LAYOUT (menu_functions.c) opens the layout's editor
over the menus (touch_overlay_edit_begin): every control drawn where it
is, the hidden ones faint, and a panel in the middle. A finger (or the
mouse) on a control chooses it and drags it; the panel's buttons make the
chosen one smaller or bigger, hide or show it, copy it, put the usual
layout back, or leave, saving input.touch_layout or not. The editor takes
the touchscreen, and the menus take no input, until it is left. EXPORT
LAYOUT and IMPORT LAYOUT write and read Android's layout file
(touch_layout.c), so a layout goes between the phone and the computer.

The tablet's own gyroscope aims while the controls show, by
input.touch_gyro_*, the touchscreen's own settings beside the controller's
input.gyro_* (Controls Setup's TOUCHSCREEN and GAMEPAD pages): each reading
goes through gyro aiming's filter (gyro_aim.c) and its turn to
player_control.c, as a controller's does.
*/

#include "touch_overlay.h"
#include "touch_layout.h"
#include "gyro_aim.h"

#include <string.h>

#ifdef HALO_PORT_DESKTOP_TOUCH

#include "platform.h"
#include "sdl_platform.h"
#include "port_config.h"
#ifdef HALO_GAME_BROWSER
#include "ui_overlay.h"
#endif

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* (sdl_platform.c) */
SDL_Window *platform_sdl_window(void);
#ifdef _WIN32
/* (port/windows/src/win32_gyro.c: the gyrometer at its fastest, which SDL's
reading of it is not) */
int windows_gyro_open(void);
void windows_gyro_close(void);
int windows_gyro_take(unsigned long long *times, float *rates, int maximum);
#endif
/* (d3d8_gl.c) */
long halo_screen_width(void);
BOOL halo_ui_point_to_window(short x, short y, float *window_x, float *window_y);
/* (xinput_sdl.c) */
BOOL platform_input_touch_last(void);

/* touch_input.c's _touch_scene_* bits */
enum
{
	_scene_known = 1 << 0,
	_scene_menus = 1 << 1,
	_scene_on = 1 << 2,
	_scene_off = 1 << 3,
	/* (a cinematic in a game, with _scene_menus: a swipe still looks) */
	_scene_cinematic = 1 << 4,
};

/* the controls' kinds, in TouchLayout.java's order (a layout names them by
it); the stick is _kind_stick */
enum
{
	_kind_a, _kind_b, _kind_x, _kind_y, _kind_fire, _kind_grenade, _kind_crouch, _kind_zoom,
	_kind_light, _kind_grenade_type, _kind_pause, _kind_back, _kind_up, _kind_down, _kind_left,
	_kind_right, _kind_stick, _kind_fire_left,

	NUMBER_OF_KINDS
};

/* (touch_layout.c checks a layout by Android's kinds too) */
_Static_assert(NUMBER_OF_KINDS == TOUCH_LAYOUT_KINDS && _kind_stick == TOUCH_LAYOUT_STICK,
	"touch_layout.h's kinds are these");

static const struct
{
	const char *label;
	/* the SDL gamepad button it presses, or -1 */
	int button;
	/* the SDL axis it pulls (4, 5: the triggers), or -1 */
	int trigger;
	/* Android's size in its logical pixels (its places: touch_layout.c's) */
	float radius;
} kinds[NUMBER_OF_KINDS] =
{
	{ "A / Jump", 0, -1, 36 },
	{ "B / Melee", 1, -1, 32 },
	{ "X / Reload", 2, -1, 34 },
	{ "Y / Weapon", 3, -1, 32 },
	{ "Fire", -1, 5, 39 },
	{ "Grenade", -1, 4, 35 },
	{ "Crouch", 7, -1, 32 },
	{ "Zoom", 8, -1, 32 },
	{ "Light", 9, -1, 27 },
	{ "Gren. type", 10, -1, 29 },
	{ "Pause", 6, -1, 28 },
	{ "Back", 4, -1, 28 },
	{ "Up", 11, -1, 25 },
	{ "Down", 12, -1, 25 },
	{ "Left", 13, -1, 25 },
	{ "Right", 14, -1, 25 },
	{ "Move", -1, -1, 64 },
	{ "Fire", -1, 5, 39 },
};

#define GRID_WIDTH TOUCH_LAYOUT_GRID_WIDTH
#define GRID_HEIGHT TOUCH_LAYOUT_GRID_HEIGHT
#define LAYOUT_LINES 480.0f
#define MAXIMUM_CONTROLS TOUCH_LAYOUT_MAXIMUM
/* the stick's ring catches a finger a little beyond it, and the stick
rests within this much of its center */
#define STICK_REACH 1.28f
#define STICK_DEAD_ZONE 0.12f
/* a button's finger that moves this far (logical pixels) turns the view */
#define BUTTON_AIM_SLOP 10.0f
/* a press shorter than this still reaches the game, which reads the
controller once a frame (as port/android/host/host_touch.c holds it) */
#define TAP_HOLD_MS 60
#define NUMBER_OF_BUTTONS 15
#define NUMBER_OF_INPUTS (NUMBER_OF_BUTTONS + 2)


/* a finger the controls hold: the control it went down on (or NO_CONTROL: it
turns the view), whether it turns the view, where it went down and where it
was last */
#define NO_CONTROL (-1)
#define MAXIMUM_FINGERS 10
struct finger
{
	SDL_FingerID id;
	int control;
	BOOL looks;
	float down_x, down_y, last_x, last_y;
	/* a stick's finger: which (STICK_MOVE, the left stick; STICK_LOOK, the
	right), and the stick's center, where the finger went down for a
	floating one (input.touch_stick, input.touch_look) */
	int stick;
	float origin_x, origin_y;
};

enum
{
	STICK_NONE,
	STICK_MOVE,
	STICK_LOOK,
};

/* the picture as the controls lay out over it: its left edge and width in
the overlay's units (480 to its height), the scale from Android's logical
pixels, the window's units per overlay unit, with the overlay's origin in
the window, and a phone's logical pixels per overlay unit by length on the
screen (the swipe's) */
struct view
{
	float left, width, scale;
	float window_x0, window_y0, window_scale_x, window_scale_y;
	float look_scale;
};

static struct
{
	struct touch_layout_control controls[MAXIMUM_CONTROLS];
	int count;
	unsigned long layout_read_at;
	struct finger fingers[MAXIMUM_FINGERS];
	int finger_count;
	int scene;
	BOOL shown;
	/* the controller they make (touch_overlay_read) */
	int axes[6];
	unsigned int buttons;
	Uint64 pressed_ms[NUMBER_OF_INPUTS];
	float look[2];
	/* (the swipe's motion events, counted for the log) */
	unsigned int look_moves;
	/* the Hide button's: the controls put away, until Touch is pressed
	(TouchControls.java's visible, for this run) */
	BOOL hidden;
	/* a cinematic: no controls drawn, a swipe anywhere looks */
	BOOL look_only;
	/* input.touch_crouch "toggle": Crouch held down until pressed again */
	BOOL crouched;
	/* the layout being edited (touch_overlay_edit_begin): a copy of it, the
	control chosen, the finger dragging it and its offset from the control's
	center (on the grid), and the panel's button a finger is on */
	BOOL editing;
	struct touch_layout_control edit[MAXIMUM_CONTROLS];
	int edit_count;
	int chosen;
	BOOL dragging;
	SDL_FingerID drag_finger;
	float grab_x, grab_y;
	int tool;
	SDL_FingerID tool_finger;
	/* what is drawn next is this solid (the editor's hidden controls) */
	float fade;
} overlay = { .layout_read_at = (unsigned long)-1, .fade = 1.0f };

/* ---------- the layout */

static void release_all(void);

/* Android's usual layout */
static void layout_defaults(void)
{
	overlay.count = touch_layout_defaults(overlay.controls);
}

/* input.touch_layout, when it has changed; empty, or a mistake, gives the
usual layout */
static void layout_read(void)
{
	struct touch_layout_control before[MAXIMUM_CONTROLS];
	int before_count = overlay.count;
	const char *text;
	int count;

	if (overlay.layout_read_at == config_changes())
		return;
	overlay.layout_read_at = config_changes();
	memcpy(before, overlay.controls, sizeof(before));
	text = config_string("input.touch_layout");
	count = touch_layout_parse(text, overlay.controls);
	if (text && *text && !count)
		platform_log("touch: input.touch_layout not understood, using the usual layout");
	if (count)
		overlay.count = count;
	else
		layout_defaults();
	/* (a finger holds a control by its place in the layout: a layout that
	changed under it lets everything go) */
	if (overlay.count != before_count || memcmp(before, overlay.controls, sizeof(before)))
		release_all();
}

/* ---------- where things are */

/* a setting clamped to its range (one that is not a number: fallback) */
static float setting_real(const char *name, float minimum, float maximum, float fallback)
{
	double value = config_real(name);

	if (value != value)
		return fallback;
	return value < minimum ? minimum : value > maximum ? maximum : (float)value;
}

/* a word setting is this word */
static BOOL setting_is(const char *name, const char *word)
{
	const char *value = config_string(name);

	return value && !strcmp(value, word);
}

/* FALSE while the picture's place is not known (no window yet) */
static BOOL view_get(struct view *view)
{
	float x0, y0, x1, y1;
	long screen_width = halo_screen_width();

	if (screen_width <= 0 || !halo_ui_point_to_window(0, 0, &x0, &y0) ||
		!halo_ui_point_to_window(640, 480, &x1, &y1) || x1 == x0 || y1 == y0)
	{
		return FALSE;
	}
	view->width = (float)screen_width;
	view->left = -(view->width - 640.0f) * 0.5f;
	/* (Android's logical pixel: its view's scale, min(width / 960, height
	/ 540) of its pixels, in the overlay's) */
	view->scale = fminf(view->width / GRID_WIDTH, LAYOUT_LINES / GRID_HEIGHT);
	view->window_x0 = x0;
	view->window_y0 = y0;
	view->window_scale_x = (x1 - x0) / 640.0f;
	view->window_scale_y = (y1 - y0) / 480.0f;
	/* (Android's swipe is in its logical pixels, 540 to a phone's height,
	which held sideways is about 360 dp: 1.5 to a dp. A computer's dp is
	its display scale times 96 pixels to the inch, over 160) */
	{
		int pixels_width = 0, pixels_height = 0, window_width = 0, window_height = 0;
		float display_scale = platform_video_display_scale();
		float pixels_per_unit;

		platform_video_drawable_size(&pixels_width, &pixels_height);
		platform_video_window_size(&window_width, &window_height);
		pixels_per_unit = view->window_scale_y *
			(window_height > 0 && pixels_height > 0 ? (float)pixels_height / (float)window_height : 1.0f);
		if (display_scale <= 0.0f)
			display_scale = 1.0f;
		view->look_scale = pixels_per_unit / (display_scale * 96.0f / 160.0f) * (GRID_HEIGHT / 360.0f);
	}
	return TRUE;
}

static void control_place(const struct view *view, const struct touch_layout_control *control, float *x,
	float *y, float *radius)
{
	*x = view->left + control->x * view->width / GRID_WIDTH;
	*y = control->y * LAYOUT_LINES / GRID_HEIGHT;
	*radius = kinds[control->kind].radius * control->size * view->scale *
		setting_real("input.touch_size", 0.5f, 2.0f, 1.0f);
}

/* a finger's place in the overlay's units */
static void finger_place(const struct view *view, const SDL_TouchFingerEvent *finger, float *x, float *y)
{
	int width = 0, height = 0;

	platform_video_window_size(&width, &height);
	*x = (finger->x * (float)width - view->window_x0) / view->window_scale_x;
	*y = (finger->y * (float)height - view->window_y0) / view->window_scale_y;
}

static BOOL inside(float x, float y, float center_x, float center_y, float radius)
{
	return (x - center_x) * (x - center_x) + (y - center_y) * (y - center_y) <= radius * radius;
}

/* ---------- the controller they make */

static int input_bits(const int *axes, unsigned int buttons)
{
	return (int)(buttons & ((1u << NUMBER_OF_BUTTONS) - 1)) | (axes[4] ? 1 << NUMBER_OF_BUTTONS : 0) |
		(axes[5] ? 1 << (NUMBER_OF_BUTTONS + 1) : 0);
}

/* the buttons and triggers the fingers hold; a new press is timed, so that
a tap reaches the game however short */
static void publish(void)
{
	int before = input_bits(overlay.axes, overlay.buttons), after, index;
	Uint64 now = SDL_GetTicks();

	overlay.buttons = 0;
	overlay.axes[4] = overlay.axes[5] = 0;
	for (index = 0; index < overlay.finger_count; index++)
	{
		int control = overlay.fingers[index].control;
		int kind;

		if (control < 0)
			continue;
		kind = overlay.controls[control].kind;
		/* (a toggled Crouch is held by the toggle, not the finger) */
		if (kind == _kind_crouch && setting_is("input.touch_crouch", "toggle"))
			continue;
		if (kinds[kind].button >= 0)
			overlay.buttons |= 1u << kinds[kind].button;
		if (kinds[kind].trigger >= 0)
			overlay.axes[kinds[kind].trigger] = 32767;
	}
	if (overlay.crouched)
		overlay.buttons |= 1u << kinds[_kind_crouch].button;
	after = input_bits(overlay.axes, overlay.buttons);
	for (index = 0; index < NUMBER_OF_INPUTS; index++)
	{
		if ((after & ~before) & (1 << index))
			overlay.pressed_ms[index] = now;
	}
}

/* the layout's stick, or NO_CONTROL (hidden, or none) */
static int stick_control(void)
{
	int index;

	for (index = 0; index < overlay.count; index++)
	{
		if (overlay.controls[index].kind == _kind_stick && overlay.controls[index].shown)
			return index;
	}
	return NO_CONTROL;
}

/* a stick's size: the layout's stick's, or its kind's when it is hidden
(a floating stick, or the look stick, still has one) */
static float stick_radius(const struct view *view)
{
	int stick = stick_control();
	float x, y, radius;

	if (stick != NO_CONTROL)
	{
		control_place(view, &overlay.controls[stick], &x, &y, &radius);
		return radius;
	}
	return kinds[_kind_stick].radius * view->scale * setting_real("input.touch_size", 0.5f, 2.0f, 1.0f);
}

/* a stick's finger at x, y: its axes (the left stick's 0 and 1, the
right's 2 and 3) by how far it is from the stick's center */
static void stick_move(const struct view *view, const struct finger *finger, float x, float y)
{
	float radius = stick_radius(view), dx, dy, length;
	int axis = finger->stick == STICK_LOOK ? 2 : 0;

	dx = (x - finger->origin_x) / radius;
	dy = (y - finger->origin_y) / radius;
	length = sqrtf(dx * dx + dy * dy);
	if (length < STICK_DEAD_ZONE)
		dx = dy = 0.0f;
	else if (length > 1.0f)
	{
		dx /= length;
		dy /= length;
	}
	overlay.axes[axis] = (int)lroundf(dx * 32767.0f);
	overlay.axes[axis + 1] = (int)lroundf(dy * 32767.0f);
}

/* the stick a finger holds, or NULL */
static struct finger *stick_finger(int stick)
{
	int index;

	for (index = 0; index < overlay.finger_count; index++)
	{
		if (overlay.fingers[index].stick == stick)
			return &overlay.fingers[index];
	}
	return NULL;
}

/* every finger let go: the stick back to its center, nothing held */
static void release_all(void)
{
	overlay.finger_count = 0;
	memset(overlay.axes, 0, sizeof(overlay.axes));
	/* (a toggled Crouch is let go too: a menu, the controls away) */
	overlay.crouched = FALSE;
	overlay.look[0] = overlay.look[1] = 0.0f;
	publish();
}

/* ---------- the fingers */

/* the control a finger at x, y goes down on, or NO_CONTROL; the stick only if no
other finger holds it */
static int control_at(const struct view *view, float x, float y)
{
	int index, stick = NO_CONTROL;

	for (index = 0; index < overlay.count; index++)
	{
		float center_x, center_y, radius;

		if (!overlay.controls[index].shown)
			continue;
		control_place(view, &overlay.controls[index], &center_x, &center_y, &radius);
		if (overlay.controls[index].kind == _kind_stick)
		{
			if (stick == NO_CONTROL && inside(x, y, center_x, center_y, radius * STICK_REACH))
				stick = index;
			continue;
		}
		if (inside(x, y, center_x, center_y, radius))
			return index;
	}
	if (stick != NO_CONTROL)
	{
		for (index = 0; index < overlay.finger_count; index++)
		{
			if (overlay.fingers[index].stick == STICK_MOVE)
				return NO_CONTROL;
		}
	}
	return stick;
}

static BOOL looking(void)
{
	int index;

	for (index = 0; index < overlay.finger_count; index++)
	{
		if (overlay.fingers[index].looks)
			return TRUE;
	}
	return FALSE;
}

static struct finger *finger_find(SDL_FingerID id)
{
	int index;

	for (index = 0; index < overlay.finger_count; index++)
	{
		if (overlay.fingers[index].id == id)
			return &overlay.fingers[index];
	}
	return NULL;
}

/* the Hide (or Touch) button: at the top, in the middle, as Android's is,
by its size alone */
#define TOGGLE_Y 38.0f
#define TOGGLE_RADIUS 28.0f

static void toggle_place(const struct view *view, float *x, float *y, float *radius)
{
	*x = view->left + view->width * 0.5f;
	*y = TOGGLE_Y * LAYOUT_LINES / GRID_HEIGHT;
	*radius = TOGGLE_RADIUS * view->scale;
}

static void finger_down(const struct view *view, SDL_FingerID id, float x, float y)
{
	struct finger *finger;
	float toggle_x, toggle_y, toggle_radius;
	int control;

	if (overlay.finger_count == MAXIMUM_FINGERS || finger_find(id))
		return;
	/* (a cinematic: one finger looks, wherever it is) */
	if (overlay.look_only)
	{
		if (looking())
			return;
		finger = &overlay.fingers[overlay.finger_count++];
		memset(finger, 0, sizeof(*finger));
		finger->id = id;
		finger->control = NO_CONTROL;
		finger->looks = TRUE;
		finger->down_x = finger->last_x = x;
		finger->down_y = finger->last_y = y;
		return;
	}
	/* (Hide puts the controls away, Touch brings them back; while they are
	away no finger plays) */
	toggle_place(view, &toggle_x, &toggle_y, &toggle_radius);
	if (inside(x, y, toggle_x, toggle_y, toggle_radius))
	{
		overlay.hidden = !overlay.hidden;
		release_all();
		return;
	}
	if (overlay.hidden)
		return;
	control = control_at(view, x, y);
	{
		/* (away from the buttons: on the left half the stick, if it floats
		(input.touch_stick "floating") and no finger has it; on the right
		half the look stick (input.touch_look "stick"), or else one finger
		turns the view, another nothing) */
		BOOL left = x < view->left + view->width * 0.5f;
		int stick = STICK_NONE;

		if (control != NO_CONTROL && overlay.controls[control].kind == _kind_stick)
			stick = STICK_MOVE;
		else if (control == NO_CONTROL && left && setting_is("input.touch_stick", "floating") &&
			!stick_finger(STICK_MOVE))
			stick = STICK_MOVE;
		else if (control == NO_CONTROL && !left && setting_is("input.touch_look", "stick") &&
			!stick_finger(STICK_LOOK))
			stick = STICK_LOOK;
		if (control == NO_CONTROL && stick == STICK_NONE && looking())
			return;
		finger = &overlay.fingers[overlay.finger_count++];
		memset(finger, 0, sizeof(*finger));
		finger->id = id;
		finger->control = stick == STICK_NONE ? control : NO_CONTROL;
		finger->looks = control == NO_CONTROL && stick == STICK_NONE;
		finger->down_x = finger->last_x = x;
		finger->down_y = finger->last_y = y;
		finger->stick = stick;
		finger->origin_x = x;
		finger->origin_y = y;
		/* (a fixed stick's center is its place; a floating one's, and the
		look stick's, where the finger went down) */
		if (control != NO_CONTROL && stick == STICK_MOVE && !setting_is("input.touch_stick", "floating"))
		{
			float radius;

			control_place(view, &overlay.controls[control], &finger->origin_x, &finger->origin_y, &radius);
		}
		if (stick != STICK_NONE)
			stick_move(view, finger, x, y);
		/* (a toggled Crouch: each press turns it over) */
		if (control != NO_CONTROL && overlay.controls[control].kind == _kind_crouch &&
			setting_is("input.touch_crouch", "toggle"))
		{
			overlay.crouched = !overlay.crouched;
		}
	}
	publish();
}

static void finger_move(const struct view *view, SDL_FingerID id, float x, float y)
{
	struct finger *finger = finger_find(id);

	if (!finger)
		return;
	if (finger->stick != STICK_NONE)
	{
		stick_move(view, finger, x, y);
	}
	else
	{
		/* a button's finger that moves away turns the view too, if none
		does yet */
		if (!finger->looks && !looking() &&
			hypotf(x - finger->down_x, y - finger->down_y) > BUTTON_AIM_SLOP * view->scale)
		{
			finger->looks = TRUE;
			finger->last_x = finger->down_x;
			finger->last_y = finger->down_y;
		}
		if (finger->looks)
		{
			float sensitivity = setting_real("input.touch_sensitivity", 0.25f, 8.0f, 2.0f);

			overlay.look_moves++;
			overlay.look[0] += (x - finger->last_x) * view->look_scale * sensitivity;
			overlay.look[1] += (y - finger->last_y) * view->look_scale * sensitivity;
		}
	}
	finger->last_x = x;
	finger->last_y = y;
}

static void finger_up(SDL_FingerID id)
{
	struct finger *finger = finger_find(id);

	if (!finger)
		return;
	if (finger->stick == STICK_MOVE)
		overlay.axes[0] = overlay.axes[1] = 0;
	else if (finger->stick == STICK_LOOK)
		overlay.axes[2] = overlay.axes[3] = 0;
	*finger = overlay.fingers[--overlay.finger_count];
	publish();
}

/* a cinematic in a game, by input.touch_controls and the device used last:
no controls, but a swipe looks */
static BOOL look_only_now(void)
{
	if (!(overlay.scene & _scene_known) || !(overlay.scene & _scene_cinematic) || (overlay.scene & _scene_off))
		return FALSE;
	return (overlay.scene & _scene_on) || platform_input_touch_last();
}

/* whether the controls show now: in a game, and by input.touch_controls
(the scene's bits) and the device used last */
static BOOL shown_now(void)
{
	if (!(overlay.scene & _scene_known) || (overlay.scene & (_scene_menus | _scene_off)))
		return FALSE;
#ifdef HALO_GAME_BROWSER
	if (!ui_overlay_available())
		return FALSE;
#else
	return FALSE;
#endif
	return (overlay.scene & _scene_on) || platform_input_touch_last();
}

/* ---------- the layout's editor */

enum
{
	_tool_smaller,
	_tool_bigger,
	_tool_hide,
	_tool_copy,
	_tool_reset,
	_tool_cancel,
	_tool_save,

	NUMBER_OF_TOOLS
};

#define NO_TOOL (-1)
/* the panel, in the middle of the 640 columns, between the controls'
usual places; its buttons along its bottom */
#define PANEL_X 116.0f
#define PANEL_Y 150.0f
#define PANEL_WIDTH 408.0f
#define PANEL_HEIGHT 100.0f
#define TOOL_WIDTH 52.0f
#define TOOL_HEIGHT 24.0f
#define TOOL_GAP 4.0f
#define SIZE_STEP 0.1f

static void tool_rect(int tool, float *x, float *y)
{
	float row = NUMBER_OF_TOOLS * TOOL_WIDTH + (NUMBER_OF_TOOLS - 1) * TOOL_GAP;

	*x = PANEL_X + (PANEL_WIDTH - row) * 0.5f + (float)tool * (TOOL_WIDTH + TOOL_GAP);
	*y = PANEL_Y + PANEL_HEIGHT - TOOL_HEIGHT - 10.0f;
}

static int tool_at(float x, float y)
{
	int tool;

	for (tool = 0; tool < NUMBER_OF_TOOLS; tool++)
	{
		float left, top;

		tool_rect(tool, &left, &top);
		if (x >= left && x < left + TOOL_WIDTH && y >= top && y < top + TOOL_HEIGHT)
			return tool;
	}
	return NO_TOOL;
}

/* the edited control under x, y, the hidden ones too (the last drawn, on
top, first), or NO_CONTROL */
static int edit_control_at(const struct view *view, float x, float y)
{
	int index;

	for (index = overlay.edit_count - 1; index >= 0; index--)
	{
		float center_x, center_y, radius;

		control_place(view, &overlay.edit[index], &center_x, &center_y, &radius);
		if (inside(x, y, center_x, center_y, radius))
			return index;
	}
	return NO_CONTROL;
}

static void grid_place(const struct view *view, float x, float y, float *grid_x, float *grid_y)
{
	*grid_x = (x - view->left) * GRID_WIDTH / view->width;
	*grid_y = y * GRID_HEIGHT / LAYOUT_LINES;
}

/* the edited layout into input.touch_layout */
static void edit_save(void)
{
	char text[TOUCH_LAYOUT_TEXT_SIZE];

	touch_layout_format(overlay.edit, overlay.edit_count, text);
	if (!config_write("input.touch_layout", text))
		platform_log("touch: could not save input.touch_layout");
}

static void edit_tool(int tool)
{
	struct touch_layout_control *chosen = overlay.chosen != NO_CONTROL ? &overlay.edit[overlay.chosen] : NULL;

	switch (tool)
	{
	case _tool_smaller:
	case _tool_bigger:
		if (chosen)
		{
			float size = chosen->size + (tool == _tool_bigger ? SIZE_STEP : -SIZE_STEP);

			chosen->size = fminf(TOUCH_LAYOUT_BIGGEST, fmaxf(TOUCH_LAYOUT_SMALLEST, roundf(size * 20.0f) / 20.0f));
		}
		break;
	case _tool_hide:
		if (chosen)
			chosen->shown = !chosen->shown;
		break;
	case _tool_copy:
		/* (as TouchLayout.java's duplicate: beside it, on its right if
		there is room; never the stick) */
		if (chosen && chosen->kind != _kind_stick && overlay.edit_count < MAXIMUM_CONTROLS)
		{
			struct touch_layout_control *copy = &overlay.edit[overlay.edit_count];
			float radius = kinds[chosen->kind].radius * chosen->size;

			*copy = *chosen;
			copy->shown = TRUE;
			copy->x = chosen->x + radius * 2.0f + 12.0f;
			if (copy->x > GRID_WIDTH - radius)
				copy->x = chosen->x - radius * 2.0f - 12.0f;
			copy->x = fminf(GRID_WIDTH, fmaxf(0.0f, copy->x));
			overlay.chosen = overlay.edit_count++;
		}
		break;
	case _tool_reset:
		overlay.edit_count = touch_layout_defaults(overlay.edit);
		overlay.chosen = NO_CONTROL;
		break;
	case _tool_save:
		edit_save();
		overlay.editing = FALSE;
		break;
	case _tool_cancel:
		overlay.editing = FALSE;
		break;
	}
}

/* a finger (or the mouse) at x, y in the overlay's units: a down on one of
the panel's buttons presses it, one on a control chooses it and drags it
(one at a time); a button acts when it is let go of on it */
static void edit_pointer(const struct view *view, unsigned int type, SDL_FingerID id, float x, float y)
{
	switch (type)
	{
	case SDL_EVENT_FINGER_DOWN:
		if (!overlay.dragging && overlay.tool == NO_TOOL)
		{
			int control;

			/* (the panel's buttons first: a control left over them must not
			keep SAVE or CANCEL from being pressed) */
			if ((overlay.tool = tool_at(x, y)) != NO_TOOL)
			{
				overlay.tool_finger = id;
			}
			else if ((control = edit_control_at(view, x, y)) != NO_CONTROL)
			{
				float grid_x, grid_y;

				grid_place(view, x, y, &grid_x, &grid_y);
				overlay.chosen = control;
				overlay.dragging = TRUE;
				overlay.drag_finger = id;
				overlay.grab_x = overlay.edit[control].x - grid_x;
				overlay.grab_y = overlay.edit[control].y - grid_y;
			}
		}
		break;
	case SDL_EVENT_FINGER_MOTION:
		if (overlay.dragging && id == overlay.drag_finger)
		{
			struct touch_layout_control *control = &overlay.edit[overlay.chosen];
			float grid_x, grid_y;

			grid_place(view, x, y, &grid_x, &grid_y);
			control->x = fminf(GRID_WIDTH, fmaxf(0.0f, grid_x + overlay.grab_x));
			control->y = fminf(GRID_HEIGHT, fmaxf(0.0f, grid_y + overlay.grab_y));
		}
		break;
	case SDL_EVENT_FINGER_UP:
		if (overlay.dragging && id == overlay.drag_finger)
		{
			overlay.dragging = FALSE;
		}
		else if (overlay.tool != NO_TOOL && id == overlay.tool_finger)
		{
			if (tool_at(x, y) == overlay.tool)
				edit_tool(overlay.tool);
			overlay.tool = NO_TOOL;
		}
		break;
	}
}

static int edit_event(unsigned int type, const SDL_TouchFingerEvent *finger)
{
	struct view view;
	float x, y;

	if (type == SDL_EVENT_FINGER_CANCELED)
	{
		overlay.dragging = FALSE;
		overlay.tool = NO_TOOL;
		return 1;
	}
	if (!view_get(&view))
		return 1;
	finger_place(&view, finger, &x, &y);
	edit_pointer(&view, type, finger->fingerID, x, y);
	return 1;
}

/* (the mouse, as a finger of its own) */
#define MOUSE_FINGER ((SDL_FingerID)-1)

void touch_overlay_edit_mouse(unsigned int type, float window_x, float window_y)
{
	struct view view;

	if (!overlay.editing || !view_get(&view))
		return;
	edit_pointer(&view, type, MOUSE_FINGER, (window_x - view.window_x0) / view.window_scale_x,
		(window_y - view.window_y0) / view.window_scale_y);
}

void touch_overlay_edit_cancel(void)
{
	if (overlay.editing)
		edit_tool(_tool_cancel);
}

int touch_overlay_touched_last(void)
{
	return platform_input_touch_last();
}

void touch_overlay_edit_begin(void)
{
	layout_read();
	memcpy(overlay.edit, overlay.controls, sizeof(overlay.controls));
	overlay.edit_count = overlay.count;
	overlay.chosen = NO_CONTROL;
	overlay.dragging = FALSE;
	overlay.tool = NO_TOOL;
	overlay.editing = TRUE;
	release_all();
	platform_log("touch: editing the layout");
}

int touch_overlay_editing(void)
{
	return overlay.editing;
}

/* ---------- a layout's file

Android's layout file (touch_layout.c reads and writes it). Controls Setup's EXPORT LAYOUT and IMPORT LAYOUT
pick the file with the system's own dialog; where none can be shown (the
Steam Deck's Game Mode: platform_run_is_quiet) it is touch_layout.txt
beside config.toml. */

#define LAYOUT_FILE_NAME "touch_layout.txt"
#define MESSAGE_MS 4000

enum
{
	_file_idle,
	_file_asking,
	_file_chosen,
	_file_cancelled,
};

static struct
{
	SDL_AtomicInt state;
	BOOL exporting;
	char path[1024];
	/* a line saying what came of it, drawn for a while */
	char message[96];
	Uint64 message_until;
} layout_file;

static void file_message(const char *message)
{
	snprintf(layout_file.message, sizeof(layout_file.message), "%s", message);
	layout_file.message_until = SDL_GetTicks() + MESSAGE_MS;
	platform_log("touch: %s", message);
}

/* the layout, input.touch_sensitivity (Android's goes to 4) and gyro aim
(input.gyro_aim, on or on zoom) into the file */
static void layout_export(const char *path)
{
	static struct touch_layout_file file;
	static char text[TOUCH_LAYOUT_FILE_SIZE];
	const char *gyro = config_string("input.gyro_aim");
	unsigned long length;

	layout_read();
	memset(&file, 0, sizeof(file));
	memcpy(file.controls, overlay.controls, sizeof(overlay.controls[0]) * (size_t)overlay.count);
	file.count = overlay.count;
	file.sensitivity = fminf(TOUCH_LAYOUT_SENSITIVITY_MAXIMUM,
		setting_real("input.touch_sensitivity", 0.25f, 8.0f, 2.0f));
	file.has_flags = TRUE;
	file.rumble = TRUE;
	file.gyroscope = gyro && *gyro && strcmp(gyro, "false") != 0;
	length = touch_layout_file_format(&file, text);
	file_message(length && SDL_SaveFile(path, text, length) ? "Touch layout exported." :
		"The touch layout could not be exported.");
}

/* the file's layout and sensitivity into config.toml, as Android's app
takes one (its gyroscope flag stays the phone's: gyro aim here is
input.gyro_aim's, Controls Setup's GYRO page) */
static void layout_import(const char *path)
{
	static struct touch_layout_file file;
	char layout[TOUCH_LAYOUT_TEXT_SIZE], number[32];
	size_t size = 0;
	char *text = SDL_LoadFile(path, &size);
	int valid = text && touch_layout_file_parse(text, (unsigned long)size, &file);

	SDL_free(text);
	if (!valid)
	{
		file_message("That file is not a touch layout.");
		return;
	}
	touch_layout_format(file.controls, file.count, layout);
	snprintf(number, sizeof(number), "%g", (double)file.sensitivity);
	if (config_write("input.touch_layout", layout) && config_write("input.touch_sensitivity", number))
		file_message("Touch layout imported.");
	else
		file_message("The touch layout could not be saved.");
}

/* (the system's dialog answers on a thread of its own on some systems) */
static void SDLCALL file_chosen(void *userdata, const char *const *files, int filter)
{
	(void)userdata;
	(void)filter;
	if (files && files[0])
	{
		snprintf(layout_file.path, sizeof(layout_file.path), "%s", files[0]);
		SDL_SetAtomicInt(&layout_file.state, _file_chosen);
	}
	else
	{
		SDL_SetAtomicInt(&layout_file.state, _file_cancelled);
	}
}

static void file_begin(BOOL exporting)
{
	static const SDL_DialogFileFilter filters[] =
	{
		{ "Touch layouts", "txt" },
		{ "All files", "*" },
	};
	char folder[1024];

	if (SDL_GetAtomicInt(&layout_file.state) != _file_idle)
		return;
	layout_file.exporting = exporting;
	config_folder(folder, sizeof(folder));
	snprintf(layout_file.path, sizeof(layout_file.path), "%s%s", folder, LAYOUT_FILE_NAME);
	if (platform_run_is_quiet())
	{
		SDL_SetAtomicInt(&layout_file.state, _file_chosen);
		return;
	}
	SDL_SetAtomicInt(&layout_file.state, _file_asking);
	if (exporting)
		SDL_ShowSaveFileDialog(file_chosen, NULL, platform_sdl_window(), filters, 2, layout_file.path);
	else
		SDL_ShowOpenFileDialog(file_chosen, NULL, platform_sdl_window(), filters, 2, folder, false);
}

/* (on the game's thread, at every read of the controller) */
static void file_update(void)
{
	int state = SDL_GetAtomicInt(&layout_file.state);

	if (state == _file_chosen)
	{
		if (layout_file.exporting)
			layout_export(layout_file.path);
		else
			layout_import(layout_file.path);
	}
	if (state == _file_chosen || state == _file_cancelled)
		SDL_SetAtomicInt(&layout_file.state, _file_idle);
}

void touch_overlay_layout_export(void)
{
	file_begin(TRUE);
}

void touch_overlay_layout_import(void)
{
	file_begin(FALSE);
}


int touch_overlay_event(unsigned int type, const SDL_TouchFingerEvent *finger)
{
	struct view view;
	float x, y;

	if (overlay.editing)
		return edit_event(type, finger);
	if (type == SDL_EVENT_FINGER_CANCELED)
	{
		release_all();
		return overlay.shown;
	}
	/* (a finger that went down while the menus had the screen stays theirs:
	only a down decides, and a finger the controls do not hold is not
	theirs) */
	if (type == SDL_EVENT_FINGER_DOWN)
	{
		BOOL look_only = look_only_now();

		overlay.shown = shown_now();
		if (look_only != overlay.look_only)
			release_all();
		overlay.look_only = look_only;
		if (!overlay.shown && !overlay.look_only)
			return 0;
	}
	else if (!finger_find(finger->fingerID))
	{
		return 0;
	}
	if (!view_get(&view))
		return overlay.shown;
	layout_read();
	finger_place(&view, finger, &x, &y);
	switch (type)
	{
	case SDL_EVENT_FINGER_DOWN:
		finger_down(&view, finger->fingerID, x, y);
		break;
	case SDL_EVENT_FINGER_MOTION:
		finger_move(&view, finger->fingerID, x, y);
		break;
	case SDL_EVENT_FINGER_UP:
		finger_up(finger->fingerID);
		break;
	}
	return 1;
}

/* ---------- aiming with the tablet's gyroscope

The sensor is opened the first time it is used (the controls showing, not
put away, and input.touch_gyro_aim on) and stays open until
input.touch_gyro_aim is turned off: its readings are let go while a menu
is up. Closing Windows' sensor can keep the game's thread for seconds
(the window greyed as not responding), so a menu opening never closes
it. Its rates, about the device's axes, are
turned into the screen's by how the display is rotated from its natural
way, which gives gyro_aim.h's axes for a device held in front of you: x to
the right, y up, z towards you. On Windows the gyrometer is read at its
fastest (win32_gyro.c): SDL's reading of it comes ten times a second on a
Surface Pro 9, at gyro_aim.c's longest gap. */

/* (the readings a second, logged while it is used, every few seconds) */
#define GYRO_RATE_LOG_NS 5000000000ULL

static struct
{
	SDL_Sensor *sensor;
	/* (or Windows' own, win32_gyro.c) */
	BOOL windows;
	BOOL tried, subsystem;
	int rotation;
	struct gyro_filter filter;
	Uint64 last_reading;
	/* the turn since the last read (radians about the screen's axes) */
	float angle[3];
	struct gyro_aim_settings settings;
	unsigned long read_at;
	/* readings since the rate was last logged, and when */
	unsigned int readings;
	Uint64 counted_since;
} gyro = { .rotation = -1, .read_at = (unsigned long)-1 };

/* input.touch_gyro_*, as gyro_aim.c reads the controller's */
static void gyro_settings_read(void)
{
	if (gyro.read_at == config_changes())
		return;
	gyro.read_at = config_changes();
	gyro_aim_settings_parse(&gyro.settings, config_string("input.touch_gyro_aim"),
		config_string("input.touch_gyro_horizontal_axis"), config_real("input.touch_gyro_sensitivity_horizontal"),
		config_real("input.touch_gyro_sensitivity_vertical"), config_boolean("input.touch_gyro_invert_horizontal"),
		config_boolean("input.touch_gyro_invert_vertical"), config_real("input.touch_gyro_deadzone"));
}

/* quarter turns counterclockwise the display is from its natural way (0 to
3): portrait, landscape (its right side up), portrait upside down and
landscape flipped are a quarter turn apart */
static int display_rotation(void)
{
	SDL_Window *window = platform_sdl_window();
	SDL_DisplayID display = window ? SDL_GetDisplayForWindow(window) : 0;
	SDL_DisplayOrientation current, natural;
	static const int turns[5] = { -1, 1, 3, 0, 2 };

	if (!display)
		return 0;
	current = SDL_GetCurrentDisplayOrientation(display);
	natural = SDL_GetNaturalDisplayOrientation(display);
	if (current <= SDL_ORIENTATION_UNKNOWN || natural <= SDL_ORIENTATION_UNKNOWN ||
		current > SDL_ORIENTATION_PORTRAIT_FLIPPED || natural > SDL_ORIENTATION_PORTRAIT_FLIPPED)
	{
		return 0;
	}
	return (turns[current] - turns[natural] + 4) % 4;
}

static void gyro_reset(void)
{
	gyro_filter_reset(&gyro.filter);
	gyro.last_reading = 0;
	gyro.angle[0] = gyro.angle[1] = gyro.angle[2] = 0.0f;
	gyro.rotation = -1;
}

static BOOL gyro_wanted(void)
{
	gyro_settings_read();
	return overlay.shown && !overlay.hidden && !overlay.editing && gyro.settings.enabled;
}

/* opens the gyroscope when it is wanted (once, and only if there is one),
closes it when input.touch_gyro_aim is turned off; readings that come while
it is not wanted (a menu, the controls away) are let go */
static void gyro_take(void);

static void gyro_update(void)
{
	if (!gyro_wanted())
	{
		/* (open, but not used: the turn so far let go, and the next
		reading starts afresh) */
		if (gyro.settings.enabled)
		{
			gyro_take();
			if (gyro.last_reading)
				gyro_reset();
			return;
		}
		if (gyro.sensor)
		{
			SDL_CloseSensor(gyro.sensor);
			gyro.sensor = NULL;
		}
#ifdef _WIN32
		if (gyro.windows)
		{
			windows_gyro_close();
			gyro.windows = FALSE;
		}
#endif
		if (gyro.tried)
			gyro_reset();
		gyro.tried = FALSE;
		return;
	}
	if (gyro.sensor || gyro.windows || gyro.tried)
		return;
	gyro.tried = TRUE;
	gyro.readings = 0;
	gyro.counted_since = SDL_GetTicksNS();
	gyro_reset();
#ifdef _WIN32
	if ((gyro.windows = windows_gyro_open() != 0))
	{
		platform_log("touch: gyro aim on (Windows' gyrometer)");
		return;
	}
#endif
	if (!gyro.subsystem)
		gyro.subsystem = SDL_InitSubSystem(SDL_INIT_SENSOR);
	if (gyro.subsystem)
	{
		int count = 0, index;
		SDL_SensorID *sensors = SDL_GetSensors(&count);

		for (index = 0; sensors && index < count && !gyro.sensor; index++)
		{
			if (SDL_GetSensorTypeForID(sensors[index]) == SDL_SENSOR_GYRO)
				gyro.sensor = SDL_OpenSensor(sensors[index]);
		}
		SDL_free(sensors);
	}
	if (gyro.sensor)
		platform_log("touch: gyro aim on (%s)", SDL_GetSensorName(gyro.sensor));
	else
		platform_log("touch: gyro aim on, but there is no gyroscope");
}

/* a reading: rates about the device's axes (radians a second), on
SDL_GetTicksNS's clock */
static void gyro_reading(Uint64 timestamp, float x, float y, float z)
{
	float rate[3], dt;
	int rotation;

	if (!gyro_wanted())
		return;
	gyro.readings++;
	if (timestamp - gyro.counted_since >= GYRO_RATE_LOG_NS)
	{
		platform_log("touch: gyroscope, %.1f readings a second",
			(double)gyro.readings * 1e9 / (double)(timestamp - gyro.counted_since));
		gyro.readings = 0;
		gyro.counted_since = timestamp;
	}
	rotation = display_rotation();
	if (rotation != gyro.rotation)
	{
		gyro_reset();
		gyro.rotation = rotation;
	}
	/* (the rates about the screen's right and up, from the device's x and
	y, which are the screen's held its natural way; z is the same) */
	switch (rotation)
	{
	default:
		rate[0] = x;
		rate[1] = y;
		break;
	case 1:
		rate[0] = -y;
		rate[1] = x;
		break;
	case 2:
		rate[0] = -x;
		rate[1] = -y;
		break;
	case 3:
		rate[0] = y;
		rate[1] = -x;
		break;
	}
	rate[2] = z;
	dt = gyro.last_reading && timestamp > gyro.last_reading ? (float)(timestamp - gyro.last_reading) * 1e-9f : 0.0f;
	gyro.last_reading = timestamp;
	gyro_filter_sample(&gyro.filter, rate, NULL, dt, gyro.settings.deadzone, gyro.angle);
}

void touch_overlay_sensor(const SDL_SensorEvent *event)
{
	if (gyro.sensor && event->which == SDL_GetSensorID(gyro.sensor))
	{
		/* (on SDL_GetTicksNS's clock, as Windows' readings are: the sensor's
		own is not) */
		gyro_reading(event->timestamp, event->data[0], event->data[1], event->data[2]);
	}
}

/* Windows' readings since the last take, in their order */
static void gyro_take(void)
{
#ifdef _WIN32
	unsigned long long times[16];
	float rates[16][3];
	int count, index;

	if (!gyro.windows)
		return;
	do
	{
		count = windows_gyro_take(times, &rates[0][0], 16);
		for (index = 0; index < count; index++)
			gyro_reading(times[index], rates[index][0], rates[index][1], rates[index][2]);
	} while (count == 16);
#endif
}

int touch_overlay_gyro_look(float *yaw, float *pitch)
{
	*yaw = *pitch = 0.0f;
	gyro_take();
	if (!gyro_wanted())
	{
		gyro.angle[0] = gyro.angle[1] = gyro.angle[2] = 0.0f;
		return 0;
	}
	gyro_aim_look(&gyro.settings, gyro.angle, yaw, pitch);
	gyro.angle[0] = gyro.angle[1] = gyro.angle[2] = 0.0f;
	return *yaw != 0.0f || *pitch != 0.0f;
}

int touch_overlay_gyro_zoom_only(void)
{
	gyro_settings_read();
	return gyro.settings.zoom_only;
}

void touch_overlay_cancel(void)
{
	release_all();
}

void touch_overlay_scene(int scene)
{
	BOOL shown;

	overlay.scene = scene;
	shown = shown_now();
	/* (hidden: what the fingers held is let go, and a menu or cinematic
	that comes up takes them; a cinematic's look the same) */
	if ((overlay.shown && !shown) || overlay.look_only != look_only_now())
		release_all();
	overlay.shown = shown;
	overlay.look_only = look_only_now();
	gyro_update();
	file_update();
}

void touch_overlay_read(int *state)
{
	Uint64 now = SDL_GetTicks();
	int index;

	memcpy(state, overlay.axes, sizeof(overlay.axes));
	state[6] = (int)overlay.buttons;
	for (index = 0; index < NUMBER_OF_INPUTS; index++)
	{
		if (!overlay.pressed_ms[index] || now - overlay.pressed_ms[index] >= TAP_HOLD_MS)
			continue;
		if (index < NUMBER_OF_BUTTONS)
			state[6] |= 1 << index;
		else if (!state[4 + index - NUMBER_OF_BUTTONS])
			state[4 + index - NUMBER_OF_BUTTONS] = 32767;
	}
}

void touch_overlay_look_read(float *delta)
{
	/* (while a finger looks: how often the touchscreen moves it and the
	game reads it, and the turn a read, logged every few seconds) */
	{
		static Uint64 since;
		static unsigned int reads, moving_reads;
		static double turned;
		Uint64 now = SDL_GetTicksNS();

		if (looking())
		{
			reads++;
			if (overlay.look[0] != 0.0f || overlay.look[1] != 0.0f)
			{
				moving_reads++;
				turned += hypotf(overlay.look[0], overlay.look[1]);
			}
		}
		if (!since)
			since = now;
		if (now - since >= 5000000000ULL)
		{
			if (reads)
			{
				double seconds = (double)(now - since) * 1e-9;

				platform_log("touch: swipe, %.0f moves and %.0f reads a second while looking (%.0f of them "
					"moved), %.1f units a moving read", overlay.look_moves / seconds, reads / seconds,
					moving_reads / seconds, moving_reads ? turned / moving_reads : 0.0);
			}
			since = now;
			reads = moving_reads = 0;
			overlay.look_moves = 0;
			turned = 0.0;
		}
	}
	delta[0] = overlay.look[0];
	delta[1] = overlay.look[1];
	overlay.look[0] = overlay.look[1] = 0.0f;
}

/* ---------- drawing */

#ifdef HALO_GAME_BROWSER

/* a color's alpha scaled by input.touch_opacity (and by fraction: the
labels are drawn at 1 / 0.6, so that they are solid at the default opacity
and fade only below it) */
static unsigned int faded(unsigned int color, float fraction)
{
	/* (the editor shows the controls at the default opacity, so that they
	can be seen to be placed) */
	float opacity = overlay.editing ? 0.6f : setting_real("input.touch_opacity", 0.1f, 1.0f, 0.6f);
	unsigned int alpha = (unsigned int)lroundf((float)(color & 0xFF) * opacity * fraction * overlay.fade);

	return (color & 0xFFFFFF00u) | (alpha > 255 ? 255 : alpha);
}

static void circle_gradient(float x, float y, float radius, unsigned int top, unsigned int bottom)
{
	ui_overlay_gradient(x - radius, y - radius, radius * 2.0f, radius * 2.0f, radius, top, bottom);
}

static void ring(float x, float y, float radius, float thickness, unsigned int color)
{
	ui_overlay_outline(x - radius, y - radius, radius * 2.0f, radius * 2.0f, radius, thickness, color);
}

/* the stick: its ring, and the island the finger moves, lit from above */
/* a stick (its axes from axis: the left stick's 0, the right's 2) */
static void draw_stick(float x, float y, float radius, int axis)
{
	float island = radius * 0.45f;
	float island_x = x + (float)overlay.axes[axis] / 32767.0f * (radius - island * 0.5f);
	float island_y = y + (float)overlay.axes[axis + 1] / 32767.0f * (radius - island * 0.5f);

	circle_gradient(x, y, radius, faded(0x2A2E33A0, 1.0f), faded(0x0E1013A0, 1.0f));
	ring(x, y, radius, radius * 0.04f, faded(0xFFFFFF90, 1.0f));
	ring(x, y, radius * 0.62f, radius * 0.02f, faded(0xFFFFFF30, 1.0f));
	circle_gradient(island_x, island_y, island, faded(0xECEFF2E0, 1.0f), faded(0x8E959CE0, 1.0f));
	/* (the island's grip: a few faint rings) */
	ring(island_x, island_y, island * 0.72f, island * 0.06f, faded(0x00000030, 1.0f));
	ring(island_x, island_y, island * 0.44f, island * 0.06f, faded(0x00000024, 1.0f));
	ring(island_x, island_y, island, island * 0.06f, faded(0xFFFFFF60, 1.0f));
}

/* a circle and its label (if any), shrunk until it fits */
static void draw_labelled(float x, float y, float radius, const char *label, BOOL held)
{
	unsigned int fill_top = held ? 0xFFFFFF60 : 0x30343880, fill_bottom = held ? 0xC8CCD060 : 0x0C0E1080;
	float size = radius * 0.42f;
	float width = ui_overlay_text_width(UI_FONT_BOLD, size, label);

	circle_gradient(x, y, radius, faded(fill_top, 1.0f), faded(fill_bottom, 1.0f));
	ring(x, y, radius, radius * 0.06f, faded(held ? 0xFFFFFFF0 : 0xFFFFFFA0, 1.0f));
	if (width > radius * 1.7f)
		size *= radius * 1.7f / width;
	ui_overlay_text(UI_FONT_BOLD, size, x, y - size * 0.5f, UI_ALIGN_CENTER, faded(0xFFFFFFFF, 1.0f / 0.6f), label);
}

/* input.touch_style "buttons": the controller's button a control
presses, as the prompts draw it (input.button_style: the Duke's, an Xbox
pad's, a PlayStation's or a Switch's), or -1 for a control with no glyph
(the sticks' clicks, the d-pad), which keeps its label */
static int control_glyph(int kind)
{
	static const int glyphs[NUMBER_OF_KINDS] =
	{
		UI_BUTTON_A, UI_BUTTON_B, UI_BUTTON_X, UI_BUTTON_Y, UI_BUTTON_RIGHT_TRIGGER, UI_BUTTON_LEFT_TRIGGER,
		-1, -1, UI_BUTTON_LEFT_SHOULDER, UI_BUTTON_RIGHT_SHOULDER, UI_BUTTON_START, UI_BUTTON_BACK,
		-1, -1, -1, -1, -1, UI_BUTTON_RIGHT_TRIGGER,
	};
	static unsigned long read_at = (unsigned long)-1;
	static BOOL buttons;

	if (read_at != config_changes())
	{
		const char *style = config_string("input.touch_style");

		read_at = config_changes();
		buttons = style && !strcmp(style, "buttons");
	}
	return buttons ? glyphs[kind] : -1;
}

/* a button: its circle and its label (Android's), or its controller
button's glyph in the circle */
static void draw_button(int kind, float x, float y, float radius, BOOL held)
{
	int glyph = control_glyph(kind);
	float size, width;

	if (glyph < 0)
	{
		draw_labelled(x, y, radius, kinds[kind].label, held);
		return;
	}
	draw_labelled(x, y, radius, "", held);
	size = radius * 1.1f;
	width = ui_overlay_button_width(glyph, size);
	/* (a wide glyph, a trigger's or a bumper's, kept within the circle) */
	if (width > radius * 1.6f)
	{
		size *= radius * 1.6f / width;
		width = radius * 1.6f;
	}
	ui_overlay_button(glyph, size, x - width * 0.5f, y - size * 0.5f, faded(0xFFFFFFFF, 1.0f / 0.6f));
}


/* the editor: the screen dimmed, the panel, and every control, the hidden
ones faint and the chosen one ringed */
static void edit_render(const struct view *view)
{
	static const char *const labels[NUMBER_OF_TOOLS] =
		{ "SMALLER", "BIGGER", "HIDE", "COPY", "RESET", "CANCEL", "SAVE" };
	int index;

	ui_overlay_layer(2);
	ui_overlay_rect(view->left, 0.0f, view->width, LAYOUT_LINES, 0.0f, 0x000000B0);
	ui_overlay_panel(PANEL_X, PANEL_Y, PANEL_WIDTH, PANEL_HEIGHT, 1);
	ui_overlay_text(UI_FONT_MENU, 16.0f, PANEL_X + PANEL_WIDTH * 0.5f, PANEL_Y + 10.0f, UI_ALIGN_CENTER, 0xFFFFFFFF,
		"TOUCH CONTROLS LAYOUT");
	ui_overlay_text(UI_FONT_REGULAR, 11.0f, PANEL_X + PANEL_WIDTH * 0.5f, PANEL_Y + 34.0f, UI_ALIGN_CENTER,
		0xC8D8F0FF, "Drag a control to move it. Tap one to size, hide or copy it.");
	ui_overlay_text(UI_FONT_REGULAR, 9.0f, PANEL_X + PANEL_WIDTH * 0.5f, PANEL_Y + 50.0f, UI_ALIGN_CENTER,
		0x9FB4D0FF, "The mouse works too. Escape, or B on a controller, cancels.");
	for (index = 0; index < NUMBER_OF_TOOLS; index++)
	{
		float x, y;
		/* (the chosen control's buttons do nothing with none chosen, and the
		stick has no copy) */
		BOOL usable = index > _tool_copy || (overlay.chosen != NO_CONTROL &&
			(index != _tool_copy || overlay.edit[overlay.chosen].kind != _kind_stick));
		const char *label = labels[index];

		if (index == _tool_hide && overlay.chosen != NO_CONTROL && !overlay.edit[overlay.chosen].shown)
			label = "SHOW";
		tool_rect(index, &x, &y);
		ui_overlay_rect(x, y, TOOL_WIDTH, TOOL_HEIGHT, 4.0f, overlay.tool == index ? 0x3A6AA0F0 : 0x14243CE0);
		ui_overlay_outline(x, y, TOOL_WIDTH, TOOL_HEIGHT, 4.0f, 1.0f, usable ? 0x7FB2FFC0 : 0x7FB2FF40);
		ui_overlay_text(UI_FONT_BOLD, 10.0f, x + TOOL_WIDTH * 0.5f, y + 7.0f, UI_ALIGN_CENTER,
			usable ? 0xFFFFFFFF : 0xFFFFFF50, label);
	}
	ui_overlay_layer(3);
	for (index = 0; index < overlay.edit_count; index++)
	{
		const struct touch_layout_control *control = &overlay.edit[index];
		float x, y, radius;

		control_place(view, control, &x, &y, &radius);
		overlay.fade = control->shown ? 1.0f : 0.35f;
		if (control->kind == _kind_stick)
			draw_stick(x, y, radius, 0);
		else
			draw_button(control->kind, x, y, radius, index == overlay.chosen);
		overlay.fade = 1.0f;
		if (index == overlay.chosen)
			ring(x, y, radius + 3.0f, 2.5f, 0xFFD040FF);
	}
	ui_overlay_layer(0);
}

/* the layout file's line, over whatever is up */
static void message_render(void)
{
	float width;

	if (!layout_file.message[0] || SDL_GetTicks() >= layout_file.message_until)
		return;
	width = ui_overlay_text_width(UI_FONT_BOLD, 12.0f, layout_file.message) + 24.0f;
	ui_overlay_layer(3);
	ui_overlay_rect(320.0f - width * 0.5f, 372.0f, width, 24.0f, 6.0f, 0x0A1A30E8);
	ui_overlay_outline(320.0f - width * 0.5f, 372.0f, width, 24.0f, 6.0f, 1.0f, 0x4F9DFFFF);
	ui_overlay_text(UI_FONT_BOLD, 12.0f, 320.0f, 378.0f, UI_ALIGN_CENTER, 0xFFFFFFFF, layout_file.message);
	ui_overlay_layer(0);
}

void touch_overlay_render(void)
{
	struct view view;
	int index;

	message_render();
	if (overlay.editing && view_get(&view))
	{
		edit_render(&view);
		return;
	}

	if (!overlay.shown || !view_get(&view))
		return;
	layout_read();
	ui_overlay_layer(0);
	{
		float x, y, radius;

		toggle_place(&view, &x, &y, &radius);
		draw_labelled(x, y, radius, overlay.hidden ? "Touch" : "Hide", FALSE);
	}
	if (overlay.hidden)
		return;
	for (index = 0; index < overlay.count; index++)
	{
		const struct touch_layout_control *control = &overlay.controls[index];
		float x, y, radius;
		BOOL held = FALSE;
		int finger;

		if (!control->shown)
			continue;
		control_place(&view, control, &x, &y, &radius);
		for (finger = 0; finger < overlay.finger_count; finger++)
			held |= overlay.fingers[finger].control == index;
		/* (a toggled Crouch shows held while it is) */
		if (control->kind == _kind_crouch && setting_is("input.touch_crouch", "toggle"))
			held = overlay.crouched;
		if (control->kind == _kind_stick)
		{
			/* (a floating stick is where its finger went down) */
			struct finger const *move = stick_finger(STICK_MOVE);

			if (move)
			{
				x = move->origin_x;
				y = move->origin_y;
			}
			draw_stick(x, y, radius, 0);
		}
		else
		{
			draw_button(control->kind, x, y, radius, held);
		}
	}
	/* the floating sticks that have no place: the left one with the layout's
	stick hidden, and the look stick, where their fingers went down */
	{
		struct finger const *move = stick_finger(STICK_MOVE), *look = stick_finger(STICK_LOOK);
		float radius = stick_radius(&view);

		if (move && stick_control() == NO_CONTROL)
			draw_stick(move->origin_x, move->origin_y, radius, 0);
		if (look)
			draw_stick(look->origin_x, look->origin_y, radius, 2);
	}
}

#else

void touch_overlay_render(void)
{
}

#endif

#else

/* (Android, whose app draws its own controls, TouchControls.java, the
consoles and the dedicated server) */
int touch_overlay_event(unsigned int type, const SDL_TouchFingerEvent *finger)
{
	(void)type;
	(void)finger;
	return 0;
}

void touch_overlay_cancel(void)
{
}

void touch_overlay_scene(int scene)
{
	(void)scene;
}

void touch_overlay_read(int *state)
{
	memset(state, 0, sizeof(int) * 7);
}

void touch_overlay_look_read(float *delta)
{
	delta[0] = delta[1] = 0.0f;
}

void touch_overlay_render(void)
{
}

void touch_overlay_edit_begin(void)
{
}

int touch_overlay_editing(void)
{
	return 0;
}

void touch_overlay_edit_cancel(void)
{
}

void touch_overlay_edit_mouse(unsigned int type, float window_x, float window_y)
{
	(void)type;
	(void)window_x;
	(void)window_y;
}

void touch_overlay_layout_export(void)
{
}

void touch_overlay_layout_import(void)
{
}

void touch_overlay_sensor(const SDL_SensorEvent *event)
{
	(void)event;
}

int touch_overlay_gyro_look(float *yaw, float *pitch)
{
	*yaw = *pitch = 0.0f;
	return 0;
}

int touch_overlay_gyro_zoom_only(void)
{
	return 0;
}

#endif
