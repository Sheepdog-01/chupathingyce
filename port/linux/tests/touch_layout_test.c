/*
TOUCH_LAYOUT_TEST.C

Tests of input.touch_layout's reading and writing, and of Android's layout
file (port/linux/src/touch_layout.c), mostly with crafted text: config.toml
and the file are the player's, so the parsers take nothing but a whole,
valid layout. Built and run by tools/test_c_units.py;
exits nonzero on a failure.
*/

#include "../src/touch_layout.h"

#include <stdio.h>
#include <stdlib.h>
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

static void test_format(void)
{
	struct touch_layout_control controls[TOUCH_LAYOUT_MAXIMUM], back[TOUCH_LAYOUT_MAXIMUM];
	char text[TOUCH_LAYOUT_TEXT_SIZE];
	int count = touch_layout_defaults(controls), index;

	/* the usual layout is written as none */
	CHECK(count == TOUCH_LAYOUT_KINDS);
	CHECK(!touch_layout_format(controls, count, text) && text[0] == '\0');
	/* a changed one round trips */
	controls[0].x = 123.45f;
	controls[3].shown = 0;
	controls[4].size = 1.37f;
	CHECK(touch_layout_format(controls, count, text) && text[0]);
	CHECK(touch_layout_parse(text, back) == count);
	CHECK(back[0].x > 123.3f && back[0].x < 123.6f && back[3].shown == 0 && back[4].size > 1.36f);
	/* 64 controls at their longest still fit, and round trip */
	for (index = TOUCH_LAYOUT_KINDS; index < TOUCH_LAYOUT_MAXIMUM; index++)
	{
		controls[index].kind = 17;
		controls[index].x = 959.99f;
		controls[index].y = 539.99f;
		controls[index].size = 1.99f;
		controls[index].shown = 1;
	}
	CHECK(touch_layout_format(controls, TOUCH_LAYOUT_MAXIMUM, text));
	CHECK(strlen(text) < 2048);
	CHECK(touch_layout_parse(text, back) == TOUCH_LAYOUT_MAXIMUM);
}

/* Android's export (Properties.store: a comment, a date, keys in any order) */
static const char android_file[] =
	"#Halo Android touch layout\n#Fri Nov 27 14:02:11 CST 2026\n"
	"control.0.type=0\ncontrol.0.x=856.0\ncontrol.0.y=447.0\ncontrol.0.visible=true\ncontrol.0.size=1.0\n"
	"sensitivity=1.5\nformat=halo-touch-layout\nversion=2\nrumble=true\ngyroscope=false\ncount=18\n";

static void android_text(char *text, size_t size, const char *head)
{
	size_t used = (size_t)snprintf(text, size, "%s", head);
	int index;

	for (index = 1; index < TOUCH_LAYOUT_KINDS; index++)
	{
		used += (size_t)snprintf(text + used, size - used,
			"control.%d.type=%d\r\ncontrol.%d.x = %.1f\ncontrol.%d.y: %.1f\ncontrol.%d.visible=%s\ncontrol.%d.size=1.0\n",
			index, index, index, usual[index][0], index, usual[index][1], index, index == 5 ? "false" : "true", index);
	}
}

static void test_file(void)
{
	struct touch_layout_file file, back;
	char text[TOUCH_LAYOUT_FILE_SIZE], written[TOUCH_LAYOUT_FILE_SIZE];
	unsigned long length;

	android_text(text, sizeof(text), android_file);
	CHECK(touch_layout_file_parse(text, (unsigned long)strlen(text), &file));
	CHECK(file.count == TOUCH_LAYOUT_KINDS && file.sensitivity == 1.5f && file.has_flags && file.rumble &&
		!file.gyroscope);
	CHECK(file.controls[5].shown == 0 && file.controls[16].x == 115.0f);
	/* written, it reads back the same */
	length = touch_layout_file_format(&file, written);
	CHECK(length > 0 && length < sizeof(written));
	CHECK(touch_layout_file_parse(written, length, &back));
	CHECK(back.count == file.count && back.controls[5].shown == 0 && back.sensitivity == 1.5f);
	/* version 1: no sizes, no flags */
	{
		char one[TOUCH_LAYOUT_FILE_SIZE];
		size_t used = (size_t)snprintf(one, sizeof(one), "format=halo-touch-layout\nversion=1\ncount=18\nsensitivity=1\n");
		int index;

		for (index = 0; index < TOUCH_LAYOUT_KINDS; index++)
			used += (size_t)snprintf(one + used, sizeof(one) - used, "control.%d.type=%d\ncontrol.%d.x=%.1f\n"
				"control.%d.y=%.1f\ncontrol.%d.visible=true\n", index, index, index, usual[index][0], index,
				usual[index][1], index);
		CHECK(touch_layout_file_parse(one, (unsigned long)used, &file));
		CHECK(!file.has_flags && file.controls[3].size == 1.0f);
	}
	/* the size counts: a file is not read past it (no end, no NUL) */
	CHECK(!touch_layout_file_parse(text, 40, &file));
	CHECK(!touch_layout_file_parse(NULL, 0, &file));
	CHECK(!touch_layout_file_parse(text, TOUCH_LAYOUT_FILE_LIMIT + 1, &file));
}

/* the Android file with one line replaced (or, with to NULL, left out) */
static int file_with(const char *from, const char *to)
{
	struct touch_layout_file file;
	char text[TOUCH_LAYOUT_FILE_SIZE], changed[TOUCH_LAYOUT_FILE_SIZE + 256];
	char *at;

	android_text(text, sizeof(text), android_file);
	at = strstr(text, from);
	if (!at)
	{
		printf("no %s\n", from);
		return -1;
	}
	snprintf(changed, sizeof(changed), "%.*s%s%s", (int)(at - text), text, to ? to : "", at + strlen(from));
	return touch_layout_file_parse(changed, (unsigned long)strlen(changed), &file);
}

static void test_file_mistakes(void)
{
	static const char *const replaced[][2] =
	{
		{ "format=halo-touch-layout\n", "format=halo-touch-layouts\n" },
		{ "format=halo-touch-layout\n", "#format=halo-touch-layout\n" },
		{ "version=2\n", "version=3\n" },
		{ "version=2\n", "version=2.0\n" },
		{ "count=18\n", "count=17\n" },
		{ "count=18\n", "count=65\n" },
		{ "count=18\n", "count=19\n" },
		{ "count=18\n", "count=1e1\n" },
		{ "count=18\n", "count=99999999999999999999\n" },
		{ "sensitivity=1.5\n", "sensitivity=0.2\n" },
		{ "sensitivity=1.5\n", "sensitivity=4.5\n" },
		{ "sensitivity=1.5\n", "sensitivity=NaN\n" },
		{ "sensitivity=1.5\n", "sensitivity=Infinity\n" },
		{ "sensitivity=1.5\n", "sensitivity=0x1p0\n" },
		{ "sensitivity=1.5\n", "sensitivity=\n" },
		{ "rumble=true\n", "rumble=yes\n" },
		{ "gyroscope=false\n", "gyroscope=FALSE\n" },
		{ "control.0.type=0\n", "control.0.type=1\n" },
		{ "control.0.type=0\n", "control.0.type=-1\n" },
		{ "control.0.x=856.0\n", "control.0.x=960.5\n" },
		{ "control.0.x=856.0\n", "control.0.x=-0.1\n" },
		{ "control.0.x=856.0\n", "control.0.x=1e300\n" },
		{ "control.0.x=856.0\n", "control.0.x=--1\n" },
		{ "control.0.y=447.0\n", "control.0.y=540.1\n" },
		{ "control.0.visible=true\n", "control.0.visible=1\n" },
		{ "control.0.size=1.0\n", "control.0.size=0.4\n" },
		{ "control.0.size=1.0\n", "control.0.size=2.1\n" },
	};
	static const char *const removed[] =
	{
		"format=halo-touch-layout\n", "version=2\n", "count=18\n", "sensitivity=1.5\n", "rumble=true\n",
		"gyroscope=false\n", "control.0.type=0\n", "control.0.x=856.0\n", "control.0.y=447.0\n",
		"control.0.visible=true\n", "control.0.size=1.0\n",
	};
	size_t index;

	for (index = 0; index < sizeof(replaced) / sizeof(replaced[0]); index++)
	{
		int taken = file_with(replaced[index][0], replaced[index][1]);

		if (taken)
			printf("taken: %s", replaced[index][1]);
		CHECK(taken == 0);
	}
	for (index = 0; index < sizeof(removed) / sizeof(removed[0]); index++)
	{
		int taken = file_with(removed[index], NULL);

		if (taken)
			printf("taken without: %s", removed[index]);
		CHECK(taken == 0);
	}
	/* a copy of the stick past the eighteen */
	CHECK(file_with("count=18\n", "count=19\ncontrol.18.type=16\ncontrol.18.x=1\ncontrol.18.y=1\n"
		"control.18.visible=true\ncontrol.18.size=1\n") == 0);
	CHECK(file_with("count=18\n", "count=19\ncontrol.18.type=4\ncontrol.18.x=1\ncontrol.18.y=1\n"
		"control.18.visible=true\ncontrol.18.size=1\n") == 1);
	/* bytes of every kind, at random, never taken and never read past */
	{
		char noise[512];
		struct touch_layout_file file;
		int round, at;

		srand(7);
		for (round = 0; round < 2000; round++)
		{
			for (at = 0; at < (int)sizeof(noise); at++)
				noise[at] = (char)(rand() & 0xFF);
			CHECK(!touch_layout_file_parse(noise, (unsigned long)(rand() % (int)sizeof(noise)), &file));
		}
	}
}

int main(void)
{
	test_usual();
	test_copies();
	test_mistakes();
	test_format();
	test_file();
	test_file_mistakes();
	if (failures)
		printf("%d failed\n", failures);
	return failures != 0;
}
