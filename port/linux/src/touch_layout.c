/*
TOUCH_LAYOUT.C

input.touch_layout read (touch_layout.h). The text is the player's
config.toml, so anything may be in it: a number is read only in plain
decimal (no infinities, no NaN, no hexadecimal), every control is checked
against what Android's layout takes, and a layout with any mistake in it is
none at all.
*/

#include "touch_layout.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

/* (the C locale's: the game never sets another) */
static int is_space(char c)
{
	return c == ' ' || c == '\t';
}

static const char *spaces(const char *text)
{
	while (is_space(*text))
		text++;
	return text;
}

/* a whole number, at most three digits (a kind or a flag); NULL if none */
static const char *read_whole(const char *text, int *value)
{
	int digits = 0, number = 0;

	text = spaces(text);
	while (*text >= '0' && *text <= '9')
	{
		if (++digits > 3)
			return NULL;
		number = number * 10 + (*text++ - '0');
	}
	if (!digits)
		return NULL;
	*value = number;
	return text;
}

/* a plain decimal, digits with at most one point among them and an
optional minus before; NULL if none */
static const char *read_decimal(const char *text, float *value)
{
	const char *start, *end;
	char copy[32];
	int digits = 0, points = 0;
	double number;

	text = spaces(text);
	start = text;
	if (*text == '-')
		text++;
	while ((*text >= '0' && *text <= '9') || *text == '.')
	{
		if (*text == '.')
			points++;
		else
			digits++;
		text++;
	}
	if (!digits || points > 1 || (size_t)(text - start) >= sizeof(copy))
		return NULL;
	memcpy(copy, start, (size_t)(text - start));
	copy[text - start] = '\0';
	errno = 0;
	number = strtod(copy, (char **)&end);
	if (errno || *end)
		return NULL;
	*value = (float)number;
	return text;
}

static const char *comma(const char *text)
{
	text = spaces(text);
	return *text == ',' ? text + 1 : NULL;
}

/* whether a layout's control is one Android's would take: the eighteen in
their order, then copies of any but the stick, each on the grid and between
half and twice its size */
static int control_valid(const struct touch_layout_control *control, int index)
{
	return control->kind >= 0 && control->kind < TOUCH_LAYOUT_KINDS &&
		(index < TOUCH_LAYOUT_KINDS ? control->kind == index : control->kind != TOUCH_LAYOUT_STICK) &&
		control->x >= 0.0f && control->x <= TOUCH_LAYOUT_GRID_WIDTH && control->y >= 0.0f &&
		control->y <= TOUCH_LAYOUT_GRID_HEIGHT && control->size >= TOUCH_LAYOUT_SMALLEST &&
		control->size <= TOUCH_LAYOUT_BIGGEST && (control->shown == 0 || control->shown == 1);
}

int touch_layout_parse(const char *text, struct touch_layout_control *controls)
{
	struct touch_layout_control parsed[TOUCH_LAYOUT_MAXIMUM];
	int count = 0;

	if (!text)
		return 0;
	text = spaces(text);
	while (*text)
	{
		struct touch_layout_control *control;

		if (count == TOUCH_LAYOUT_MAXIMUM)
			return 0;
		control = &parsed[count];
		if (!(text = read_whole(text, &control->kind)) || !(text = comma(text)) ||
			!(text = read_decimal(text, &control->x)) || !(text = comma(text)) ||
			!(text = read_decimal(text, &control->y)) || !(text = comma(text)) ||
			!(text = read_decimal(text, &control->size)) || !(text = comma(text)) ||
			!(text = read_whole(text, &control->shown)))
		{
			return 0;
		}
		if (!control_valid(control, count))
			return 0;
		count++;
		text = spaces(text);
		if (*text == ';')
			text = spaces(text + 1);
		else if (*text)
			return 0;
	}
	if (count < TOUCH_LAYOUT_KINDS)
		return 0;
	memcpy(controls, parsed, sizeof(parsed[0]) * (size_t)count);
	return count;
}
