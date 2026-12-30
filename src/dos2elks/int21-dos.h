/* DOS-only extension of W16's unchanged shared router ABI. */
#ifndef DOS2ELKS_INT21_DOS_H
#define DOS2ELKS_INT21_DOS_H
#include "../int21.h"
/* Same signature/layout but no cross-process attachment to a DOS root. */
#define W16_INT21_DOS_RANGE_VERSION 0x8003
#endif
