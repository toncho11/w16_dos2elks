#include "vga.h"
#ifdef W16_HOST
/* Host CLI can load a VGA guest, but never access hardware. */
int vga_hw_acquire(void){return -1;}
int vga_hw_release(void){return -1;}
int vga_hw_text_cell(u16 position,u16 *cell){(void)position;(void)cell;return -1;}
void W16_CDECL vga_hw_call(struct vga_regs *r){(void)r;}
#else
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/stat.h>

/* Page zero on the foreground IBM PC color console. ELKS does not keep
 * BIOS cursor/page state up to date; use our logical cursor. The caller
 * must be on foreground tty1 (we cannot detect VC switches). On other
 * devices fall back to the DOS text shadow, not arbitrary video memory. */
int vga_hw_text_cell(u16 position,u16 *cell)
{
    struct stat in,out;u8 row=position>>8,col=(u8)position;
    u8 mode=rd8(0x40,0x49);
    if(row>=25||col>=80||(mode!=2&&mode!=3)||rd16(0x40,0x4a)!=80||
       rd8(0x40,0x62)!=0||fstat(0,&in)||fstat(1,&out)||
       !S_ISCHR(in.st_mode)||!S_ISCHR(out.st_mode)||
       in.st_rdev!=0x0400||out.st_rdev!=0x0400)return -1;
    *cell=rd16(0xb800,2*((u16)row*80+col));
    return 0;
}
#include <linuxmt/ntty.h>

/* Existing stock ELKS console graphics lock. Not memory protection.
 * Require the console tty; serial and pty devices reject this ioctl.
 * Do not enable raw keyboard IRQ delivery: retain ELKS tty input. */
int vga_hw_acquire(void)
{
    if(!isatty(0))return -1;
    if(ioctl(0,DCGET_GRAPH,0))return -1;
    w16_graphics_active(1);
    return 0;
}
int vga_hw_release(void)
{
    int rc=ioctl(0,DCREL_GRAPH,0);
    w16_graphics_active(0);
    return rc;
}
#endif
