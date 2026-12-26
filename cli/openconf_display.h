#ifndef OPENCONF_DISPLAY_H
#define OPENCONF_DISPLAY_H

/*
 * Internal display encoding for file names in openconf-check diagnostics. A
 * name that is plain is printed unchanged. Any other name is printed in double
 * quotes with C-style escapes, so a name cannot add lines or terminal control
 * sequences to the output. This header is not installed.
 */

#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/*
 * Writes the display form of name into out, always terminated when out_size
 * is not zero, and truncated to fit. Returns the full length of the display
 * form, excluding the terminator, as snprintf does. Call with out == NULL and
 * out_size == 0 to get the length.
 *
 * A name is plain when it is not empty, does not start with a double quote,
 * and contains no ASCII control byte (below 0x20 or 0x7F), no UTF-8 encoded C1
 * control (C2 80 to C2 9F), no Unicode format character (general category Cf)
 * or line and paragraph separator, and no byte outside well-formed UTF-8. A
 * plain name is copied unchanged, including backslashes.
 *
 * Any other name is written in double quotes. Inside the quotes, a double quote
 * is \" , a backslash is \\ , LF is \n , CR is \r , TAB is \t , and every other
 * control byte, C1 control, format character, line or paragraph separator, and
 * invalid byte is \xHH with two uppercase digits.
 * Well-formed non-control UTF-8 is copied unchanged.
 */
size_t openconf_display_name_format(const char *name, char *out,
				    size_t out_size);

/*
 * Writes the display form of name to stream in full, with the same escaping
 * rules as openconf_display_name_format. Returns 0, or -1 when stream is NULL
 * or the write failed. A failed write is also visible in the stream's error
 * indicator.
 */
int openconf_display_name_write(FILE *stream, const char *name);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* OPENCONF_DISPLAY_H */
