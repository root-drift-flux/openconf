#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "openconf_display.h"

static const char display_hex_digits[] = "0123456789ABCDEF";

struct display_sink {
	char *out;
	size_t out_size;
	size_t length;
	FILE *stream; /* when set, bytes go to the stream instead of out */
};

enum display_piece {
	PIECE_RAW,     /* copied unchanged */
	PIECE_CONTROL, /* one ASCII control byte or DEL */
	PIECE_BYTES    /* one or two bytes that are escaped one by one */
};

static void sink_put(struct display_sink *sink, const char *text, size_t count)
{
	if (sink->stream != NULL) {
		/* A failed write stays in the stream's error indicator. */
		fwrite(text, 1u, count, sink->stream);
		sink->length += count;
		return;
	}
	for (size_t i = 0; i < count; i++) {
		if (sink->out != NULL && sink->length + 1u < sink->out_size)
			sink->out[sink->length] = text[i];
		sink->length++;
	}
}

static void sink_put_hex(struct display_sink *sink, unsigned char byte)
{
	char text[4];
	text[0] = '\\';
	text[1] = 'x';
	text[2] = display_hex_digits[byte >> 4u];
	text[3] = display_hex_digits[byte & 0x0Fu];
	sink_put(sink, text, sizeof(text));
}

/*
 * Returns the length of the well-formed UTF-8 sequence that starts at p, or 0
 * when the bytes at p do not form one. Overlong forms, surrogates and values
 * above U+10FFFF are rejected.
 */
static size_t utf8_sequence_length(const unsigned char *p, size_t remaining)
{
	unsigned char lead = p[0];
	unsigned char low = 0x80u;
	unsigned char high = 0xBFu;
	size_t length;

	if (lead >= 0xC2u && lead <= 0xDFu) {
		length = 2u;
	} else if (lead >= 0xE0u && lead <= 0xEFu) {
		length = 3u;
		if (lead == 0xE0u) {
			low = 0xA0u;
		} else if (lead == 0xEDu) {
			high = 0x9Fu;
		}
	} else if (lead >= 0xF0u && lead <= 0xF4u) {
		length = 4u;
		if (lead == 0xF0u) {
			low = 0x90u;
		} else if (lead == 0xF4u) {
			high = 0x8Fu;
		}
	} else {
		return 0u;
	}

	if (remaining < length || p[1] < low || p[1] > high)
		return 0u;
	for (size_t i = 2u; i < length; i++) {
		if (p[i] < 0x80u || p[i] > 0xBFu)
			return 0u;
	}
	return length;
}

/* Decodes a validated UTF-8 sequence of 2 to 4 bytes. */
static uint32_t sequence_code_point(const unsigned char *p, size_t length)
{
	if (length == 2u)
		return ((uint32_t)(p[0] & 0x1Fu) << 6) |
		       (uint32_t)(p[1] & 0x3Fu);
	if (length == 3u)
		return ((uint32_t)(p[0] & 0x0Fu) << 12) |
		       ((uint32_t)(p[1] & 0x3Fu) << 6) |
		       (uint32_t)(p[2] & 0x3Fu);
	return ((uint32_t)(p[0] & 0x07u) << 18) |
	       ((uint32_t)(p[1] & 0x3Fu) << 12) |
	       ((uint32_t)(p[2] & 0x3Fu) << 6) | (uint32_t)(p[3] & 0x3Fu);
}

/*
 * Unicode format characters (general category Cf) and the line and paragraph
 * separators can hide or reorder text in a file name, so every byte of their
 * UTF-8 sequence is escaped like a C1 control. The ranges come from the
 * Unicode character database.
 */
static int is_format_control(uint32_t code_point)
{
	static const struct {
		uint32_t first;
		uint32_t last;
	} ranges[] = {
		{0x00ADu, 0x00ADu},   {0x0600u, 0x0605u},
		{0x061Cu, 0x061Cu},   {0x06DDu, 0x06DDu},
		{0x070Fu, 0x070Fu},   {0x0890u, 0x0891u},
		{0x08E2u, 0x08E2u},   {0x180Eu, 0x180Eu},
		{0x200Bu, 0x200Fu},   {0x2028u, 0x202Eu},
		{0x2060u, 0x2064u},   {0x2066u, 0x206Fu},
		{0xFEFFu, 0xFEFFu},   {0xFFF9u, 0xFFFBu},
		{0x110BDu, 0x110BDu}, {0x110CDu, 0x110CDu},
		{0x13430u, 0x1343Fu}, {0x1BCA0u, 0x1BCA3u},
		{0x1D173u, 0x1D17Au}, {0xE0001u, 0xE0001u},
		{0xE0020u, 0xE007Fu},
	};

	for (size_t i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++) {
		if (code_point >= ranges[i].first &&
		    code_point <= ranges[i].last)
			return 1;
	}
	return 0;
}

/* Classifies the piece at p and stores its byte count in *count. */
static enum display_piece classify_piece(const unsigned char *p,
					 size_t remaining, size_t *count)
{
	if (p[0] < 0x80u) {
		*count = 1u;
		return (p[0] < 0x20u || p[0] == 0x7Fu) ? PIECE_CONTROL
						       : PIECE_RAW;
	}

	size_t length = utf8_sequence_length(p, remaining);
	if (length == 0u) {
		*count = 1u;
		return PIECE_BYTES;
	}
	if (length == 2u && p[0] == 0xC2u && p[1] <= 0x9Fu) {
		*count = 2u;
		return PIECE_BYTES;
	}
	if (is_format_control(sequence_code_point(p, length))) {
		*count = length;
		return PIECE_BYTES;
	}
	*count = length;
	return PIECE_RAW;
}

static int name_is_plain(const char *name)
{
	if (name[0] == '\0' || name[0] == '"')
		return 0;
	const unsigned char *p = (const unsigned char *)name;
	size_t total = strlen(name);
	size_t i = 0;
	while (i < total) {
		size_t count = 0;
		if (classify_piece(p + i, total - i, &count) != PIECE_RAW)
			return 0;
		i += count;
	}
	return 1;
}

static void write_quoted(struct display_sink *sink, const char *name)
{
	const unsigned char *p = (const unsigned char *)name;
	size_t total = strlen(name);
	size_t i = 0;

	sink_put(sink, "\"", 1u);
	while (i < total) {
		size_t count = 0;
		enum display_piece kind =
			classify_piece(p + i, total - i, &count);
		unsigned char byte = p[i];

		if (kind == PIECE_BYTES) {
			for (size_t k = 0; k < count; k++)
				sink_put_hex(sink, p[i + k]);
		} else if (kind == PIECE_CONTROL || byte == '"' ||
			   byte == '\\') {
			switch (byte) {
			case '"':
				sink_put(sink, "\\\"", 2u);
				break;
			case '\\':
				sink_put(sink, "\\\\", 2u);
				break;
			case '\n':
				sink_put(sink, "\\n", 2u);
				break;
			case '\r':
				sink_put(sink, "\\r", 2u);
				break;
			case '\t':
				sink_put(sink, "\\t", 2u);
				break;
			default:
				sink_put_hex(sink, byte);
				break;
			}
		} else {
			sink_put(sink, (const char *)(p + i), count);
		}
		i += count;
	}
	sink_put(sink, "\"", 1u);
}

/* Runs the shared classification and escaping into sink. */
static size_t display_format(const char *name, struct display_sink *sink)
{
	if (name_is_plain(name))
		sink_put(sink, name, strlen(name));
	else
		write_quoted(sink, name);
	return sink->length;
}

size_t openconf_display_name_format(const char *name, char *out,
				    size_t out_size)
{
	struct display_sink sink;

	sink.out = out;
	sink.out_size = out_size;
	sink.length = 0u;
	sink.stream = NULL;

	display_format(name, &sink);

	if (out != NULL && out_size > 0u) {
		size_t end =
			sink.length < out_size ? sink.length : out_size - 1u;
		out[end] = '\0';
	}
	return sink.length;
}

int openconf_display_name_write(FILE *stream, const char *name)
{
	struct display_sink sink;

	if (stream == NULL)
		return -1;
	sink.out = NULL;
	sink.out_size = 0u;
	sink.length = 0u;
	sink.stream = stream;

	display_format(name, &sink);
	return ferror(stream) ? -1 : 0;
}
