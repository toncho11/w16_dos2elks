#include "vga.h"
#ifdef W16_HOST
/* Host CLI can load a VGA guest, but never access hardware. */
int vga_hw_acquire(void){return -1;}
int vga_hw_release(void){return -1;}
void W16_CDECL vga_hw_call(struct vga_regs *r){(void)r;}
#else
#include <unistd.h>
#include <sys/ioctl.h>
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
