#ifndef OS3K_DANA_SCREEN_H
#define OS3K_DANA_SCREEN_H

/** @file os3k_dana_screen.h
 * @brief Menus, messages and questions in the OS3K Dana screen standard.
 *
 * On OS3K Dana all screens share one format: a bold title centered on the first
 * row, one centered block of text or options, the current option in inverse
 * video, and the key hints on the last row (Enter at the left when both are
 * shown, esc at the right). The keyboard and the pen always both work: a tap on
 * an option selects it, a second tap opens it, and a tap on a hint presses its
 * key.
 *
 * An applet writes plain rows and uses the System 3 list dialog, and OS3K Dana
 * lays them out (DanaScreenSet()), so nothing here handles pixels or the pen.
 * On other models, and before interface version 6, the same calls draw plain
 * rows and use the keyboard.
 *
 * These calls clear the screen. They use the system font; do not mix them on
 * one screen with console output that uses a terminal font.
 */
#include <stdbool.h>

/** @brief Rows, from 1, that these screens use on OS3K Dana. */
#define DANA_SCREEN_ROWS 10

/** @brief Clear the screen, start a standard one and write its title.
 *
 * For an applet's own screen: leave row 2 empty (row 1 is then a title), write
 * the text from row 3 on with SetCursor() and PutString(), and wait for a key.
 * A last row such as "(Press esc key to exit)" becomes a key hint.
 * @param title NUL-terminated title.
 */
void DanaScreenBegin(const char* title);

/** @brief Show a title and up to two lines, and return at once.
 * @param title NUL-terminated title.
 * @param line1 First line, at most 90 characters on the Dana.
 * @param line2 Second line, or NULL. It continues line1 when line1 ends in a
 * period and both fit in one row of the Dana.
 */
void DanaScreenProgress(const char* title, const char* line1, const char* line2);

/** @brief Show a message as DanaScreenProgress() does and wait for Enter or esc. */
void DanaScreenMessage(const char* title, const char* line1, const char* line2);

/** @brief Ask a question answered with Enter or esc.
 * @param title NUL-terminated title.
 * @param line1 First line.
 * @param line2 Second line, or NULL.
 * @param verb What Enter does, in lower case, such as "copy".
 * @return True for Enter, false for esc.
 */
bool DanaScreenConfirm(const char* title, const char* line1, const char* line2,
                       const char* verb);

/** @brief Ask before something that cannot be undone.
 *
 * As DanaScreenConfirm(), but answered with S instead of Enter. With the pen,
 * the first tap on that hint only marks it and the second one accepts.
 */
bool DanaScreenConfirmErase(const char* title, const char* line1, const char* line2,
                            const char* verb);

/** @brief Let the user pick from a list, which scrolls if it does not fit.
 *
 * Uses the shared System 3 list dialog. Items longer than the row are cut.
 * @param title NUL-terminated title.
 * @param items Array of NUL-terminated items, valid during the call.
 * @param count Number of items, from 1 to 64.
 * @param choice Zero-based index of the item selected at first.
 * @return Zero-based index of the item, or -1 for esc.
 */
int DanaScreenMenu(const char* title, const char* const* items, int count, int choice);

#endif
