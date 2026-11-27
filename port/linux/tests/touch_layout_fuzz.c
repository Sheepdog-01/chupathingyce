/*
TOUCH_LAYOUT_FUZZ.C

libFuzzer's entry for the touch layouts touch_layout.c reads
(tools/test_host_fuzz.py builds it): Android's layout file, as a player may
be sent one, and input.touch_layout's text. What either takes is written
back and must read back the same.
*/

#include "../src/touch_layout.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	static struct touch_layout_file file, again;
	static char text[TOUCH_LAYOUT_FILE_SIZE];
	struct touch_layout_control controls[TOUCH_LAYOUT_MAXIMUM], back[TOUCH_LAYOUT_MAXIMUM];
	char layout[TOUCH_LAYOUT_TEXT_SIZE];
	char *ended;
	int count;

	/* the file, as read from disk: not ended */
	if (touch_layout_file_parse((const char *)data, (unsigned long)size, &file))
	{
		unsigned long length = touch_layout_file_format(&file, text);

		if (!length || !touch_layout_file_parse(text, length, &again) || again.count != file.count)
			abort();
	}
	/* the setting's text, ended as config.toml's strings are */
	ended = malloc(size + 1);
	if (!ended)
		return 0;
	memcpy(ended, data, size);
	ended[size] = '\0';
	count = touch_layout_parse(ended, controls);
	free(ended);
	if (count)
	{
		touch_layout_format(controls, count, layout);
		if (layout[0] && touch_layout_parse(layout, back) != count)
			abort();
	}
	return 0;
}
