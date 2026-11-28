# Design

This document describes how openconf reads input, what it accepts, where it
reports errors, and how memory is owned. The grammar below is normative. It
matches the implementation and records the decisions that the design left
open.

## Input and lines

- Input is an explicit pointer and byte length. It does not need a terminating
  NUL and is not modified.
- A UTF-8 byte order mark (`EF BB BF`) at offset 0 is skipped. It does not
  count as a character on line 1.
- Lines end with LF or CRLF. The final line may end at end of input.
- A CR that is not followed by LF is a syntax error (`OC_ERROR_LINE_ENDING`).
- Whitespace is space (`0x20`) and tab (`0x09`).
- Empty and whitespace-only lines are ignored.
- A comment line has `;` or `#` as its first non-whitespace byte. Inline
  comments are not recognized.
- Bytes `0x80` through `0xFF` are raw content bytes. No UTF-8 validation and no
  normalization is performed.

### Validation order

Input is processed in one pass over lines. Each line is validated before it is
parsed:

1. Every content byte of the line is checked. NUL, DEL and control bytes other
   than tab are invalid (`OC_ERROR_INVALID_BYTE`).
2. The byte that ends the line is checked. A CR without LF is
   `OC_ERROR_LINE_ENDING`.
3. The line is parsed.

Because validation runs per line, the first error in the input is always the
one on the earliest line. An invalid byte on line 9 is not reported while line
1 still has a grammar error.

## Grammar

```text
file        = [BOM] *(line)
line        = ws [ comment | section | entry ] ws EOL
comment     = (";" / "#") *ANY
section     = "[" section-name "]"
section-name= 1*( ALPHA / DIGIT / "_" / "." / "-" )
entry       = key ws "=" ws value
key         = 1*( ALPHA / DIGIT / "_" / "." / "-" )
value       = quoted / unquoted
unquoted    = *( printable / 0x80-0xFF ) minus leading/trailing ws
              (0x22 is not allowed; 0x09 is not allowed inside)
quoted      = DQUOTE *( raw / escape ) DQUOTE ws
raw         = printable (0x20-0x7E except DQUOTE and backslash) / 0x80-0xFF
escape      = "\\" / "\"" / "\n" / "\r" / "\t" / "\x" HEXDIG HEXDIG
```

Notes on the rules:

- A section header may have leading and trailing whitespace. `[]` is invalid.
- A key cannot contain `=`. A line with an extra `=` inside the key part fails
  at the first byte that is not a key character.
- An unquoted value is trimmed of leading and trailing space and tab. `key =`
  yields the empty string.
- Semicolons and hash signs inside a value are literal.
- Backslash is literal in an unquoted value. No escapes are decoded there.
- A quoted value must start at its first non-whitespace byte and end at a
  matching quote. Only whitespace may follow the closing quote.
- Escapes are `\\`, `\"`, `\n`, `\r`, `\t`, and `\xHH` with exactly two hex
  digits in either case. Any other backslash sequence is an error.
- `\x00` is an error because embedded NUL is not supported.
- A raw tab, control byte, DEL, or NUL inside quotes is an error.

## Sections and keys

- Keys before the first section belong to the global section, whose name is
  the empty string.
- A repeated section header merges into the same section.
- Section names and key names are compared byte for byte.

## Diagnostics and columns

Line and column numbers are 1-based and count bytes. Column 1 is the first byte
of the line. On line 1 the column counts from the byte after a BOM.

| Condition | Code | Position reported |
| --- | --- | --- |
| NUL, DEL or control byte (not tab) | `OC_ERROR_INVALID_BYTE` | The invalid byte. |
| CR not followed by LF | `OC_ERROR_LINE_ENDING` | The CR. |
| Bad character in a section name | `OC_ERROR_SECTION_NAME` | The offending character. |
| Empty section name `[]` | `OC_ERROR_SECTION_NAME` | The `]`. |
| `[` with nothing after it on the line | `OC_ERROR_SECTION_NAME` | One byte past the `[`, which is the end of the line. |
| Name runs to end of line with no `]` | `OC_ERROR_SECTION_NAME` | One byte past the end of the line. |
| Text after `]` other than whitespace | `OC_ERROR_SECTION_NAME` | The first such byte. |
| Missing `=` | `OC_ERROR_MISSING_EQUALS` | The first non-space byte after the key, or one byte past the end of the line if the line ends there. |
| Empty or invalid key | `OC_ERROR_INVALID_KEY` | The first byte of the key, or the offending byte. |
| Invalid unquoted value byte (for example `"` or tab) | `OC_ERROR_INVALID_VALUE` | The offending byte. |
| Unterminated quoted value | `OC_ERROR_INVALID_VALUE` | The opening quote. |
| Text after a closing quote | `OC_ERROR_INVALID_VALUE` | The first byte after the closing quote that is not whitespace. |
| Bad escape (unknown form, bad hex, or `\x00`) | `OC_ERROR_INVALID_ESCAPE` | The backslash that starts the escape. |
| Duplicate key under the default policy | `OC_DUPLICATE_KEY` (`OC_ERROR_DUPLICATE_KEY`) | The first byte of the duplicate key. |

The duplicate check runs after the value on the same line has been parsed.
A line that has both a bad value and a duplicate key reports the bad value.

The message field of `struct openconf_error` is a short fixed string for each case.
The message text is not part of the stable interface. The code, line and
column are.

## Duplicate policy

- `OPENCONF_DUPLICATES_ERROR` (default): a second key with the same section and
  name is `OC_DUPLICATE_KEY`.
- `OPENCONF_DUPLICATES_LAST_WINS`: the value of the existing entry is replaced
  in place, so the entry keeps its position in iteration order. Lookup returns
  the later value. No duplicate error is produced.
- Keys in different sections never conflict.

## Status and exit behavior of the library

- `openconf_parse` returns `OC_OK`, `OC_SYNTAX_ERROR`, `OC_DUPLICATE_KEY`,
  `OC_INVALID_ARGUMENT` or `OC_OUT_OF_MEMORY`.
- `out_document` may be `NULL`. The input is then validated and the document
  is discarded. This is validate-only mode.
- On any error, `*out_document` is set to `NULL` and everything allocated during
  the parse is freed.
- `out_error` may be `NULL`. When it is not, it is cleared on entry.
- The entry count is limited to `INT_MAX`. Going past that limit returns
  `OC_OUT_OF_MEMORY` with the message "entry count limit exceeded".

## Lookups

- `openconf_get` takes a `NULL` or non-empty section. `NULL` means the global
  section. An empty string is `OC_INVALID_ARGUMENT`.
- An empty key is `OC_INVALID_ARGUMENT`.
- `openconf_get` returns `OC_NOT_FOUND` for a missing entry.
- `openconf_foreach` visits entries in document order. The global section is
  passed as `""`.

## Ownership

- The document owns copies of all section names, key names and values. Each
  value is NUL-terminated. Values never point into the caller's buffer.
- Pointers from `openconf_get` and from the `openconf_foreach` callback are valid
  until `openconf_destroy`.
- `openconf_destroy` accepts `NULL` and frees the document, its entries and its
  openhash index.

## Index

Lookups use an openhash map keyed by section and key. The lookup key is the
section, then the byte `0x1F`, then the key. Section and key names are limited
to `[A-Za-z0-9_.-]`, so `0x1F` cannot appear inside either name and different
section and key pairs cannot produce the same lookup key. The global section
is the empty string. Lookup keys up to 256 bytes are built in a stack buffer
and do not allocate.

## CLI exit precedence

`openconf-check` returns the highest-priority status over all inputs:

1. Usage errors: exit 2 immediately, with usage printed.
2. I/O or allocation failure on any input: exit 2, even when other inputs
   have syntax errors.
3. Syntax or duplicate errors without any I/O failure: exit 1.
4. Otherwise: exit 0.

Remaining inputs are still checked after an I/O failure.

## Non-goals

Out of scope: no includes, no typed values, no interpolation, no
inline comments, no multi-line values, no Unicode normalization, and no writer.
