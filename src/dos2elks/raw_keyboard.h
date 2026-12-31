#ifndef DOS2ELKS_RAW_KEYBOARD_H
#define DOS2ELKS_RAW_KEYBOARD_H
#include "dos.h"

/* IBM PC XT/AT translated set-1 byte stream, independent of ELKS ioctls.
 * Keep held keys and lock states separately from the BIOS keystroke FIFO. */
void raw_keyboard_reset(void);
void raw_keyboard_feed(u8 byte);
int raw_keyboard_get(int consume,int enhanced,u16 *key);
u16 raw_keyboard_flags(void);
int raw_keyboard_down(u8 scan,int extended);
void raw_keyboard_clear(void);
#endif
