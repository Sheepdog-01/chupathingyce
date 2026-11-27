/*
TOUCH_LAYOUT.H

The desktop on-screen touch controls' layout as input.touch_layout keeps
it (touch_layout.c), apart from SDL and the game so that its tests build on
their own (port/linux/tests/touch_layout_test.c). The controls are
Android's (port/android/app/.../TouchLayout.java): the eighteen kinds in
its order, placed on its 960x540 grid, each between half and twice its
usual size, then up to 46 copies of any but the stick.
*/

#ifndef TOUCH_LAYOUT_H
#define TOUCH_LAYOUT_H

/* Android's kinds, as many, and the stick's */
#define TOUCH_LAYOUT_KINDS 18
#define TOUCH_LAYOUT_STICK 16
#define TOUCH_LAYOUT_MAXIMUM 64
#define TOUCH_LAYOUT_GRID_WIDTH 960.0f
#define TOUCH_LAYOUT_GRID_HEIGHT 540.0f
#define TOUCH_LAYOUT_SMALLEST 0.5f
#define TOUCH_LAYOUT_BIGGEST 2.0f

/* a control: its kind, its center on the grid, its size (a scale of its
kind's) and whether it shows */
struct touch_layout_control
{
	int kind;
	float x, y, size;
	int shown;
};

/* a layout as input.touch_layout has it ("kind,x,y,size,shown" for each
control, between semicolons) into controls (TOUCH_LAYOUT_MAXIMUM of
them); how many it has, or 0 for an empty layout or any mistake in it, when
controls is left as it was */
int touch_layout_parse(const char *text, struct touch_layout_control *controls);

/* Android's usual layout (TouchLayout.java's DEFAULTS) into controls; how
many (TOUCH_LAYOUT_KINDS) */
int touch_layout_defaults(struct touch_layout_control *controls);

/* the longest text touch_layout_format writes, its end too */
#define TOUCH_LAYOUT_TEXT_SIZE (TOUCH_LAYOUT_MAXIMUM * 24 + 1)

/* a layout as input.touch_layout has it into text (TOUCH_LAYOUT_TEXT_SIZE),
empty for the usual one; whether it is not the usual one. Every control is
written as touch_layout_parse takes it back: a control's place to a tenth,
its size to a hundredth */
int touch_layout_format(const struct touch_layout_control *controls, int count, char *text);

/* ---------- Android's layout file

TouchLayout.java's exportConfiguration: a Java properties file,
"halo-touch-layout" version 2 (or 1, without sizes, rumble or gyroscope),
so that a layout goes from the phone to the computer and back: the
controls on the same grid, the look's sensitivity (0.25 to 4, by its length
on the screen, as the desktop's is), rumble and gyroscope aim. */

#define TOUCH_LAYOUT_FILE_LIMIT 65536
#define TOUCH_LAYOUT_FILE_SIZE (TOUCH_LAYOUT_MAXIMUM * 160 + 256)
#define TOUCH_LAYOUT_SENSITIVITY_MINIMUM 0.25f
#define TOUCH_LAYOUT_SENSITIVITY_MAXIMUM 4.0f

struct touch_layout_file
{
	struct touch_layout_control controls[TOUCH_LAYOUT_MAXIMUM];
	int count;
	float sensitivity;
	/* (version 1 has neither: 0 then) */
	int has_flags;
	int rumble, gyroscope;
};

/* a file's text (size bytes, not ended: it may hold anything) into file, as
importConfiguration takes one: version 1 or 2, 18 to 64 controls, every one
valid; whether it is one */
int touch_layout_file_parse(const char *text, unsigned long size, struct touch_layout_file *file);

/* file as version 2 into text (TOUCH_LAYOUT_FILE_SIZE); its length, or 0 if
it does not fit */
unsigned long touch_layout_file_format(const struct touch_layout_file *file, char *text);

#endif
