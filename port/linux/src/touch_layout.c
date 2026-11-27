/*
TOUCH_LAYOUT.C

input.touch_layout read and written, and Android's layout file
(touch_layout.h). The text is the player's config.toml, or a file they
chose, so anything may be in it: a number is read only in plain
decimal (no infinities, no NaN, no hexadecimal), every control is checked
against what Android's layout takes, and a layout with any mistake in it is
none at all.
*/

#include "touch_layout.h"

#include <errno.h>
#include <stdio.h>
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

/* ---------- the usual layout, and writing one */

static const float usual_places[TOUCH_LAYOUT_KINDS][2] =
{
	{ 856, 447 }, { 913, 377 }, { 794, 377 }, { 850, 312 }, { 915, 239 }, { 802, 239 },
	{ 236, 449 }, { 691, 449 }, { 360, 490 }, { 438, 490 }, { 570, 36 }, { 390, 36 },
	{ 100, 237 }, { 100, 335 }, { 51, 286 }, { 149, 286 }, { 115, 440 }, { 255, 239 },
};

int touch_layout_defaults(struct touch_layout_control *controls)
{
	int kind;

	for (kind = 0; kind < TOUCH_LAYOUT_KINDS; kind++)
	{
		controls[kind].kind = kind;
		controls[kind].x = usual_places[kind][0];
		controls[kind].y = usual_places[kind][1];
		controls[kind].size = 1.0f;
		controls[kind].shown = 1;
	}
	return TOUCH_LAYOUT_KINDS;
}

static float absolute(float value)
{
	return value < 0.0f ? -value : value;
}

int touch_layout_format(const struct touch_layout_control *controls, int count, char *text)
{
	struct touch_layout_control usual[TOUCH_LAYOUT_MAXIMUM];
	int usual_count = touch_layout_defaults(usual);
	size_t used = 0;
	int changed = count != usual_count;
	int index;

	text[0] = '\0';
	for (index = 0; index < count && index < TOUCH_LAYOUT_MAXIMUM; index++)
	{
		const struct touch_layout_control *control = &controls[index];
		int written = snprintf(text + used, TOUCH_LAYOUT_TEXT_SIZE - used, "%d,%.1f,%.1f,%.2f,%d;", control->kind,
			(double)control->x, (double)control->y, (double)control->size, control->shown ? 1 : 0);

		if (written < 0 || (size_t)written >= TOUCH_LAYOUT_TEXT_SIZE - used)
			break;
		used += (size_t)written;
		changed |= index >= usual_count || control->kind != usual[index].kind ||
			absolute(control->x - usual[index].x) > 0.05f || absolute(control->y - usual[index].y) > 0.05f ||
			absolute(control->size - usual[index].size) > 0.001f || (control->shown != 0) != usual[index].shown;
	}
	if (!changed)
		text[0] = '\0';
	return changed;
}

/* ---------- Android's layout file */

/* a property's value in a properties file's text (size bytes), or NULL: the
first line whose key is key, "key=value" or "key: value", at most
value_size long with its end. Comments (# and !) are skipped; a line that
goes on to the next (a backslash at its end) is none of Android's, whose
values are numbers and words, and its value is taken as it is */
static const char *property(const char *text, unsigned long size, const char *key, char *value, size_t value_size)
{
	size_t length = strlen(key);
	unsigned long at = 0;

	while (at < size)
	{
		unsigned long end = at, start;

		while (end < size && text[end] != '\n' && text[end] != '\r')
			end++;
		start = at;
		while (start < end && (text[start] == ' ' || text[start] == '\t' || text[start] == '\f'))
			start++;
		if (start < end && text[start] != '#' && text[start] != '!' && end - start > length &&
			!memcmp(text + start, key, length))
		{
			unsigned long cursor = start + length, stop = end;

			while (cursor < end && (text[cursor] == ' ' || text[cursor] == '\t'))
				cursor++;
			if (cursor < end && (text[cursor] == '=' || text[cursor] == ':'))
			{
				cursor++;
				while (cursor < end && (text[cursor] == ' ' || text[cursor] == '\t'))
					cursor++;
				while (stop > cursor && (text[stop - 1] == ' ' || text[stop - 1] == '\t'))
					stop--;
				if (stop - cursor >= value_size)
					return NULL;
				memcpy(value, text + cursor, stop - cursor);
				value[stop - cursor] = '\0';
				return value;
			}
		}
		at = end + 1;
	}
	return NULL;
}

/* a number as Java's Float.toString writes one ("856.0", "1.0E-4"), with
a sign before it too: digits, a point and an exponent, nothing else (no
NaN, infinities or hexadecimal), and finite */
static int property_number(const char *text, unsigned long size, const char *key, float *number)
{
	char value[40], *end;
	const char *at;
	double parsed;

	if (!property(text, size, key, value, sizeof(value)) || !value[0])
		return 0;
	for (at = value; *at; at++)
	{
		if (!((*at >= '0' && *at <= '9') || *at == '.' || *at == '-' || *at == '+' || *at == 'e' || *at == 'E'))
			return 0;
	}
	errno = 0;
	parsed = strtod(value, &end);
	if (errno || *end || parsed != parsed || parsed > 1e30 || parsed < -1e30)
		return 0;
	*number = (float)parsed;
	return 1;
}

/* a whole number as Integer.parseInt takes one: digits, a sign before */
static int property_whole(const char *text, unsigned long size, const char *key, int *number)
{
	char value[16];
	const char *at;
	long parsed = 0;
	int negative = 0;

	if (!property(text, size, key, value, sizeof(value)))
		return 0;
	at = value;
	if (*at == '-' || *at == '+')
		negative = *at++ == '-';
	if (!*at)
		return 0;
	for (; *at; at++)
	{
		if (*at < '0' || *at > '9' || parsed > 100000)
			return 0;
		parsed = parsed * 10 + (*at - '0');
	}
	*number = (int)(negative ? -parsed : parsed);
	return 1;
}

/* "true" or "false" */
static int property_boolean(const char *text, unsigned long size, const char *key, int *flag)
{
	char value[8];

	if (!property(text, size, key, value, sizeof(value)) || (strcmp(value, "true") && strcmp(value, "false")))
		return 0;
	*flag = !strcmp(value, "true");
	return 1;
}

int touch_layout_file_parse(const char *text, unsigned long size, struct touch_layout_file *file)
{
	char value[32];
	int version_2, index;

	memset(file, 0, sizeof(*file));
	if (!text || size > TOUCH_LAYOUT_FILE_LIMIT || !property(text, size, "format", value, sizeof(value)) ||
		strcmp(value, "halo-touch-layout") || !property(text, size, "version", value, sizeof(value)) ||
		(strcmp(value, "1") && strcmp(value, "2")))
	{
		return 0;
	}
	version_2 = !strcmp(value, "2");
	if (!property_whole(text, size, "count", &file->count) || file->count < TOUCH_LAYOUT_KINDS ||
		file->count > TOUCH_LAYOUT_MAXIMUM || !property_number(text, size, "sensitivity", &file->sensitivity) ||
		!(file->sensitivity >= TOUCH_LAYOUT_SENSITIVITY_MINIMUM) ||
		!(file->sensitivity <= TOUCH_LAYOUT_SENSITIVITY_MAXIMUM))
	{
		return 0;
	}
	if (version_2)
	{
		file->has_flags = 1;
		if (!property_boolean(text, size, "rumble", &file->rumble) ||
			!property_boolean(text, size, "gyroscope", &file->gyroscope))
		{
			return 0;
		}
	}
	for (index = 0; index < file->count; index++)
	{
		struct touch_layout_control *control = &file->controls[index];
		char key[40];

		snprintf(key, sizeof(key), "control.%d.type", index);
		if (!property_whole(text, size, key, &control->kind))
			return 0;
		snprintf(key, sizeof(key), "control.%d.x", index);
		if (!property_number(text, size, key, &control->x))
			return 0;
		snprintf(key, sizeof(key), "control.%d.y", index);
		if (!property_number(text, size, key, &control->y))
			return 0;
		snprintf(key, sizeof(key), "control.%d.visible", index);
		if (!property_boolean(text, size, key, &control->shown))
			return 0;
		control->size = 1.0f;
		snprintf(key, sizeof(key), "control.%d.size", index);
		if (version_2 && !property_number(text, size, key, &control->size))
			return 0;
		if (!control_valid(control, index))
			return 0;
	}
	return 1;
}

unsigned long touch_layout_file_format(const struct touch_layout_file *file, char *text)
{
	size_t used;
	int index, written;

	written = snprintf(text, TOUCH_LAYOUT_FILE_SIZE,
		"#Halo touch layout\nformat=halo-touch-layout\nversion=2\nrumble=%s\ngyroscope=%s\ncount=%d\n"
		"sensitivity=%g\n", file->rumble ? "true" : "false", file->gyroscope ? "true" : "false", file->count,
		(double)file->sensitivity);
	if (written < 0 || written >= TOUCH_LAYOUT_FILE_SIZE || file->count > TOUCH_LAYOUT_MAXIMUM)
		return 0;
	used = (size_t)written;
	for (index = 0; index < file->count; index++)
	{
		const struct touch_layout_control *control = &file->controls[index];

		written = snprintf(text + used, TOUCH_LAYOUT_FILE_SIZE - used,
			"control.%d.type=%d\ncontrol.%d.x=%.1f\ncontrol.%d.y=%.1f\ncontrol.%d.visible=%s\ncontrol.%d.size=%.2f\n",
			index, control->kind, index, (double)control->x, index, (double)control->y, index,
			control->shown ? "true" : "false", index, (double)control->size);
		if (written < 0 || (size_t)written >= TOUCH_LAYOUT_FILE_SIZE - used)
			return 0;
		used += (size_t)written;
	}
	return (unsigned long)used;
}
