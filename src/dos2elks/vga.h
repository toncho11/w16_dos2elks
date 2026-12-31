#ifndef DOS2ELKS_VGA_H
#define DOS2ELKS_VGA_H
#include "dos.h"

/* Opt-in native VGA. Only the four register BIOS calling convention is
 * exposed to hardware: guest pointers are handled by the DOS layer. */
struct vga_regs { u16 ax,bx,cx,dx; };
int vga_hw_acquire(void);
int vga_hw_release(void);
/* Raw keyboard delivery is tied to the same ELKS graphics lock. */
int vga_hw_raw_suitable(void);
int vga_hw_raw_on(void);
int vga_hw_raw_off(void);
int vga_hw_text_cell(u16 position,u16 *cell);
void W16_CDECL vga_hw_call(struct vga_regs *);

void dos_vga_enable(void);
/* -1: refused, safe to fall back; -2: graphics rollback failed. */
int dos_vga_raw_open(void);
int dos_vga_active(void);
const char *dos_vga_error(void);
int dos_vga_close(void);
/* 0: use existing ANSI video service; 1: handled; -1: abort guest. */
int dos_vga_interrupt(struct dos_regs *);
int dos_output(int fd,const void *,u16);
#endif
