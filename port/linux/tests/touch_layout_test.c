/*
TOUCH_LAYOUT_TEST.C

Tests of input.touch_layout's reading (port/linux/src/touch_layout.c),
mostly with crafted text: config.toml is the player's, so the parser takes
nothing but a whole, valid layout. Built and run by tools/test_c_units.py;
exits nonzero on a failure.
*/

#include "../src/touch_layout.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition) \
	do \
	{ \
		if (!(condition)) \
		{ \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
			failures++; \
		} \
	} while (0)

/* Android's usual places (TouchLayout.java's DEFAULTS) */
static const float usual[TOUCH_LAYOUT_KINDS][2] =
{
	{ 856, 447 }, { 913, 377 }, { 794, 377 }, { 850, 312 }, { 915, 239 }, { 802, 239 },
	{ 236, 449 }, { 691, 449 }, { 360, 490 }, { 438, 490 }, { 570, 36 }, { 390, 36 },
	{ 100, 237 }, { 100, 335 }, { 51, 286 }, { 149, 286 }, { 115, 440 }, { 255, 239 },
};

/* the usual layout as the editor writes one, then extra */
static void usual_text(char *text, size_t size, const char *extra)
{
	size_t used = 0;
	int kind;

	text[0] = '\0';
	for (kind = 0; kind < TOUCH_LAYOUT_KINDS; kind++)
	{
		used += (size_t)snprintf(text + used, size - used, "%d,%.1f,%.1f,%.2f,%d;", kind, usual[kind][0],
			usual[kind][1], 1.0, 1);
	}
	snprintf(text + used, size - used, "%s", extra);
}

/* a layout of one control's text in place of kind's (the rest usual) */
static int parse_with(int kind, const char *control)
{
	struct touch_layout_control controls[TOUCH_LAYOUT_MAXIMUM];
	char text[4096];
	size_t used = 0;
	int index;

	for (index = 0; index < TOUCH_LAYOUT_KINDS; index++)
	{
		if (index == kind)
			used += (size_t)snprintf(text + used, sizeof(text) - used, "%s;", control);
		else
			used += (size_t)snprintf(text + used, sizeof(text) - used, "%d,%.1f,%.1f,1.00,1;", index,
				usual[index][0], usual[index][1]);
	}
	return touch_layout_parse(text, controls);
}

static void test_usual(void)
{
	struct touch_layout_control controls[TOUCH_LAYOUT_MAXIMUM];
	char text[4096];
	int kind, count;

	usual_text(text, sizeof(text), "");
	count = touch_layout_parse(text, controls);
	CHECK(count == TOUCH_LAYOUT_KINDS);
	for (kind = 0; kind < count; kind++)
	{
		CHECK(controls[kind].kind == kind);
		CHECK(controls[kind].x == usual[kind][0] && controls[kind].y == usual[kind][1]);
		CHECK(controls[kind].size == 1.0f && controls[kind].shown == 1);
	}
	/* without the last semicolon, and with spaces about everything */
	text[strlen(text) - 1] = '\0';
	CHECK(touch_layout_parse(text, controls) == TOUCH_LAYOUT_KINDS);
	CHECK(parse_with(3, " 3 , 850 , 312.5 , 1.5 , 0 ") == TOUCH_LAYOUT_KINDS);
	/* the edges of the grid and of the sizes */
	CHECK(parse_with(0, "0,0,0,0.5,1") == TOUCH_LAYOUT_KINDS);
	CHECK(parse_with(0, "0,960,540,2,1") == TOUCH_LAYOUT_KINDS);
	CHECK(parse_with(0, "0,960.0,540.00,2.000,0") == TOUCH_LAYOUT_KINDS);
}

static void test_copies(void)
{
	struct touch_layout_control controls[TOUCH_LAYOUT_MAXIMUM];
	char text[8192], extra[4096];
	size_t used = 0;
	int index;

	usual_text(text, sizeof(text), "4,500,100,1.2,1;");
	CHECK(touch_layout_parse(text, controls) == TOUCH_LAYOUT_KINDS + 1);
	CHECK(controls[TOUCH_LAYOUT_KINDS].kind == 4 && controls[TOUCH_LAYOUT_KINDS].size > 1.19f);
	/* no copies of the stick */
	usual_text(text, sizeof(text), "16,500,100,1,1;");
	CHECK(touch_layout_parse(text, controls) == 0);
	/* as many as TOUCH_LAYOUT_MAXIMUM, and no more */
	extra[0] = '\0';
	for (index = TOUCH_LAYOUT_KINDS; index < TOUCH_LAYOUT_MAXIMUM; index++)
		used += (size_t)snprintf(extra + used, sizeof(extra) - used, "0,100,100,1,1;");
	usual_text(text, sizeof(text), extra);
	CHECK(touch_layout_parse(text, controls) == TOUCH_LAYOUT_MAXIMUM);
	strcat(extra, "0,100,100,1,1;");
	usual_text(text, sizeof(text), extra);
	CHECK(touch_layout_parse(text, controls) == 0);
}

static void test_mistakes(void)
{
	static const char *const bad[] =
	{
		/* out of the grid, or of the sizes */
		"0,-1,447,1,1", "0,960.1,447,1,1", "0,856,540.5,1,1", "0,856,-0.5,1,1", "0,856,447,0.49,1",
		"0,856,447,2.01,1", "0,856,447,0,1", "0,856,447,-1,1",
		/* a flag that is neither */
		"0,856,447,1,2", "0,856,447,1,-1", "0,856,447,1,yes",
		/* the wrong kind in its place, or none */
		"1,856,447,1,1", "18,856,447,1,1", "-0,856,447,1,1", "999,856,447,1,1", "1000,856,447,1,1",
		"4294967296,856,447,1,1",
		/* what strtod alone would take */
		"0,nan,447,1,1", "0,inf,447,1,1", "0,856,447,infinity,1", "0,0x10,447,1,1", "0,856,4.4e2,1,1",
		"0,8.5.6,447,1,1", "0,.,447,1,1", "0,-,447,1,1", "0,+856,447,1,1", "0,856,447,1e0,1",
		"0,1234567890123456789012345678901234567890,447,1,1",
		/* too few or too many fields, or other separators */
		"0,856,447,1", "0,856,447,1,1,1", "0;856;447;1;1", "0 856 447 1 1", "0,,447,1,1",
		"0,856,447,1,1 x", "0,856,447,1,1\n", "0,856,447,1,1\t,",
	};
	struct touch_layout_control controls[TOUCH_LAYOUT_MAXIMUM];
	char text[4096];
	size_t index;

	for (index = 0; index < sizeof(bad) / sizeof(bad[0]); index++)
	{
		int count = parse_with(0, bad[index]);

		if (count)
			printf("taken: %s\n", bad[index]);
		CHECK(count == 0);
	}
	/* empty, nothing, short, two semicolons, garbage */
	CHECK(touch_layout_parse("", controls) == 0);
	CHECK(touch_layout_parse("   ", controls) == 0);
	CHECK(touch_layout_parse(NULL, controls) == 0);
	CHECK(touch_layout_parse("0,856,447,1,1;", controls) == 0);
	CHECK(touch_layout_parse(";", controls) == 0);
	CHECK(touch_layout_parse("\xff\xfe garbage", controls) == 0);
	usual_text(text, sizeof(text), ";");
	CHECK(touch_layout_parse(text, controls) == 0);
	/* a mistake leaves what was there */
	memset(controls, 0x5A, sizeof(controls));
	CHECK(touch_layout_parse("0,856,447,1,1;bad", controls) == 0);
	CHECK(controls[0].kind == 0x5A5A5A5A);
}

int main(void)
{
	test_usual();
	test_copies();
	test_mistakes();
	if (failures)
		printf("%d failed\n", failures);
	return failures != 0;
}
