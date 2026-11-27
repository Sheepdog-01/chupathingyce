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

#endif
