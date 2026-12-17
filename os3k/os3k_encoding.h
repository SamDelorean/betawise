#ifndef OS3K_ENCODING_H
#define OS3K_ENCODING_H

#include <stdint.h>

/** @file
 * Strict UTF-8 and Windows-1252 conversion for plain text. These helpers
 * preserve control characters and line endings. Callers decide which
 * bytes their editor or file format permits. Fonts can assign glyphs to
 * slots that have no Windows-1252 character.
 */

/** Zero-initialize one decoder per stream. Keep it across input chunks. */
typedef struct {
    uint32_t code, minimum;
    uint8_t remaining;
} Utf8Decoder_t;

enum { UTF8_INCOMPLETE = -1, UTF8_INVALID = -2 };

/** Consume one byte and return a Unicode scalar, UTF8_INCOMPLETE while
 * awaiting continuation bytes, or UTF8_INVALID on a malformed sequence.
 * Reject a nonzero remaining count at end of input. On error the offending
 * byte is consumed and the decoder is ready for a new sequence.
 */
int32_t Utf8DecodeByte(Utf8Decoder_t* decoder, uint8_t byte);

/** Return a Windows-1252 byte in 0..255, or -1 for an unrepresentable scalar. */
int16_t Windows1252FromUnicode(uint32_t code);

/** Write a single character without a terminator. Return the number of
 * bytes written (1..3), or zero for an undefined Windows-1252 byte.
 */
uint8_t Windows1252ToUtf8(uint8_t byte, uint8_t output[3]);

#endif
