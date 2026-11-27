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
*/

#include "touch_overlay.h"
#include "touch_layout.h"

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
	/* Android's place on its 960x540 grid, and size in its logical pixels */
	float x, y, radius;
} kinds[NUMBER_OF_KINDS] =
{
	{ "A / Jump", 0, -1, 856, 447, 36 },
	{ "B / Melee", 1, -1, 913, 377, 32 },
	{ "X / Reload", 2, -1, 794, 377, 34 },
	{ "Y / Weapon", 3, -1, 850, 312, 32 },
	{ "Fire", -1, 5, 915, 239, 39 },
	{ "Grenade", -1, 4, 802, 239, 35 },
	{ "Crouch", 7, -1, 236, 449, 32 },
	{ "Zoom", 8, -1, 691, 449, 32 },
	{ "Light", 9, -1, 360, 490, 27 },
	{ "Gren. type", 10, -1, 438, 490, 29 },
	{ "Pause", 6, -1, 570, 36, 28 },
	{ "Back", 4, -1, 390, 36, 28 },
	{ "Up", 11, -1, 100, 237, 25 },
	{ "Down", 12, -1, 100, 335, 25 },
	{ "Left", 13, -1, 51, 286, 25 },
	{ "Right", 14, -1, 149, 286, 25 },
	{ "Move", -1, -1, 115, 440, 64 },
	{ "Fire", -1, 5, 255, 239, 39 },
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
	/* the Hide button's: the controls put away, until Touch is pressed
	(TouchControls.java's visible, for this run) */
	BOOL hidden;
} overlay = { .layout_read_at = (unsigned long)-1 };

/* ---------- the layout */

static void release_all(void);

/* Android's usual layout */
static void layout_defaults(void)
{
	int kind;

	for (kind = 0; kind < NUMBER_OF_KINDS; kind++)
	{
		overlay.controls[kind].kind = kind;
		overlay.controls[kind].x = kinds[kind].x;
		overlay.controls[kind].y = kinds[kind].y;
		overlay.controls[kind].size = 1.0f;
		overlay.controls[kind].shown = TRUE;
	}
	overlay.count = NUMBER_OF_KINDS;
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
		if (kinds[kind].button >= 0)
			overlay.buttons |= 1u << kinds[kind].button;
		if (kinds[kind].trigger >= 0)
			overlay.axes[kinds[kind].trigger] = 32767;
	}
	after = input_bits(overlay.axes, overlay.buttons);
	for (index = 0; index < NUMBER_OF_INPUTS; index++)
	{
		if ((after & ~before) & (1 << index))
			overlay.pressed_ms[index] = now;
	}
}

static void stick_move(const struct view *view, int control, float x, float y)
{
	float center_x, center_y, radius, dx, dy, length;

	control_place(view, &overlay.controls[control], &center_x, &center_y, &radius);
	dx = (x - center_x) / radius;
	dy = (y - center_y) / radius;
	length = sqrtf(dx * dx + dy * dy);
	if (length < STICK_DEAD_ZONE)
		dx = dy = 0.0f;
	else if (length > 1.0f)
	{
		dx /= length;
		dy /= length;
	}
	overlay.axes[0] = (int)lroundf(dx * 32767.0f);
	overlay.axes[1] = (int)lroundf(dy * 32767.0f);
}

/* every finger let go: the stick back to its center, nothing held */
static void release_all(void)
{
	overlay.finger_count = 0;
	memset(overlay.axes, 0, sizeof(overlay.axes));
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
			if (overlay.fingers[index].control == stick)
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
	/* (away from the controls, one finger turns the view; another does
	nothing) */
	if (control == NO_CONTROL && looking())
		return;
	finger = &overlay.fingers[overlay.finger_count++];
	finger->id = id;
	finger->control = control;
	finger->looks = control == NO_CONTROL;
	finger->down_x = finger->last_x = x;
	finger->down_y = finger->last_y = y;
	if (control != NO_CONTROL && overlay.controls[control].kind == _kind_stick)
		stick_move(view, control, x, y);
	publish();
}

static void finger_move(const struct view *view, SDL_FingerID id, float x, float y)
{
	struct finger *finger = finger_find(id);

	if (!finger)
		return;
	if (finger->control != NO_CONTROL && overlay.controls[finger->control].kind == _kind_stick)
	{
		stick_move(view, finger->control, x, y);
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
	if (finger->control != NO_CONTROL && overlay.controls[finger->control].kind == _kind_stick)
		overlay.axes[0] = overlay.axes[1] = 0;
	*finger = overlay.fingers[--overlay.finger_count];
	publish();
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

int touch_overlay_event(unsigned int type, const SDL_TouchFingerEvent *finger)
{
	struct view view;
	float x, y;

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
		overlay.shown = shown_now();
		if (!overlay.shown)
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
	that comes up takes them) */
	if (overlay.shown && !shown)
		release_all();
	overlay.shown = shown;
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
	float opacity = setting_real("input.touch_opacity", 0.1f, 1.0f, 0.6f);
	unsigned int alpha = (unsigned int)lroundf((float)(color & 0xFF) * opacity * fraction);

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
static void draw_stick(float x, float y, float radius)
{
	float island = radius * 0.45f;
	float island_x = x + (float)overlay.axes[0] / 32767.0f * (radius - island * 0.5f);
	float island_y = y + (float)overlay.axes[1] / 32767.0f * (radius - island * 0.5f);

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


void touch_overlay_render(void)
{
	struct view view;
	int index;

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
		if (control->kind == _kind_stick)
			draw_stick(x, y, radius);
		else
			draw_button(control->kind, x, y, radius, held);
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

#endif
