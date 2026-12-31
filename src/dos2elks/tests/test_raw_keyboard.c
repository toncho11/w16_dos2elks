/* Host tests for the XT set-1 decoder and actual INT16/DOS input services.
 * PTY emulates the ELKS raw-byte interface; no hardware access on Linux. */
#define _XOPEN_SOURCE 600
#include "../raw_keyboard.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/select.h>

static int master;
static void wait_input(void)
{
    fd_set fs;struct timeval t={1,0};
    FD_ZERO(&fs);FD_SET(0,&fs);assert(select(1,&fs,0,0,&t)==1);
}
static void send_byte(u8 b)
{
    assert(write(master,&b,1)==1);wait_input();
}
static u16 bios(u16 ax,u16 *flags)
{
    struct dos_regs r={0};
    r.ax=ax;dos_interrupt(0x16,&r);
    if(flags)*flags=r.flags;
    return r.ax;
}
static void unit(void)
{
    u16 k;unsigned c;
    raw_keyboard_reset();
    raw_keyboard_feed(0x38);assert(raw_keyboard_flags()==0x0208);
    raw_keyboard_feed(0x21);assert(raw_keyboard_down(0x21,0));
    assert(raw_keyboard_get(0,0,&k)&&k==0x2100);
    assert(raw_keyboard_get(1,1,&k)&&k==0x2100);
    raw_keyboard_feed(0xa1);assert(!raw_keyboard_down(0x21,0));
    assert(raw_keyboard_flags()==0x0208);
    raw_keyboard_feed(0xb8);assert(!raw_keyboard_flags());
    assert(!raw_keyboard_get(1,0,&k));
    raw_keyboard_feed(0x38);raw_keyboard_feed(0x21);
    raw_keyboard_feed(0xa1);raw_keyboard_feed(0xb8);
    assert(!raw_keyboard_flags());
    assert(raw_keyboard_get(1,0,&k)&&k==0x2100);
    /* Left/right shift independently, Ctrl and simultaneous ordinary keys. */
    raw_keyboard_feed(0x2a);raw_keyboard_feed(0x36);
    assert((raw_keyboard_flags()&3)==3);
    raw_keyboard_feed(0x1e);raw_keyboard_feed(0x20);
    assert(raw_keyboard_down(0x1e,0)&&raw_keyboard_down(0x20,0));
    assert(raw_keyboard_get(1,0,&k)&&k==0x1e41);
    assert(raw_keyboard_get(1,0,&k)&&k==0x2044);
    raw_keyboard_feed(0x9e);assert(!raw_keyboard_down(0x1e,0)&&raw_keyboard_down(0x20,0));
    raw_keyboard_feed(0xa0);raw_keyboard_feed(0xaa);
    assert((raw_keyboard_flags()&3)==1);raw_keyboard_feed(0xb6);
    raw_keyboard_feed(0xe0);raw_keyboard_feed(0x1d);
    assert(raw_keyboard_flags()==0x0404);
    raw_keyboard_feed(0x2e);assert(raw_keyboard_get(1,0,&k)&&k==0x2e03);
    raw_keyboard_feed(0xe0);raw_keyboard_feed(0x9d);assert(!raw_keyboard_flags());
    raw_keyboard_feed(0xe0);raw_keyboard_feed(0x48);
    assert(raw_keyboard_get(0,1,&k)&&k==0x48e0);
    assert(raw_keyboard_get(1,0,&k)&&k==0x4800);
    raw_keyboard_feed(0xe0);raw_keyboard_feed(0xc8);
    assert(!raw_keyboard_down(0x48,1));
    raw_keyboard_feed(0xe0);raw_keyboard_feed(0x1c);
    assert(raw_keyboard_get(0,1,&k)&&k==0xe00d);
    assert(raw_keyboard_get(1,0,&k)&&k==0x1c0d);
    /* Caps toggle only once across repeats; Num toggles keypad digits. */
    raw_keyboard_feed(0x3a);raw_keyboard_feed(0x3a);raw_keyboard_feed(0xba);
    assert(raw_keyboard_flags()==0x40);
    raw_keyboard_feed(0x1e);assert(raw_keyboard_get(1,0,&k)&&k==0x1e41);
    raw_keyboard_feed(0x2a);raw_keyboard_feed(0x1e);
    assert(raw_keyboard_get(1,0,&k)&&k==0x1e61);
    raw_keyboard_feed(0xaa);raw_keyboard_feed(0x45);raw_keyboard_feed(0xc5);
    raw_keyboard_feed(0x47);assert(raw_keyboard_get(1,0,&k)&&k==0x4737);
    raw_keyboard_feed(0x3a);raw_keyboard_feed(0xba);
    /* Function key modifiers and extended F11/F12. */
    raw_keyboard_feed(0x3b);assert(raw_keyboard_get(1,0,&k)&&k==0x3b00);
    raw_keyboard_feed(0x38);raw_keyboard_feed(0x44);
    assert(raw_keyboard_get(1,0,&k)&&k==0x7100);
    raw_keyboard_feed(0xb8);raw_keyboard_feed(0x58);
    assert(raw_keyboard_get(1,0,&k)&&k==0x8600);
    /* Pause and Print Screen do not latch synthetic Shift/Ctrl. */
    raw_keyboard_reset();
    raw_keyboard_feed(0xe1);raw_keyboard_feed(0x1d);raw_keyboard_feed(0x45);
    raw_keyboard_feed(0xe1);raw_keyboard_feed(0x9d);raw_keyboard_feed(0xc5);
    raw_keyboard_feed(0xe0);raw_keyboard_feed(0x2a);
    raw_keyboard_feed(0xe0);raw_keyboard_feed(0x37);
    assert(!raw_keyboard_flags()&&!raw_keyboard_get(1,0,&k));
    for(c=0;c<64;c++)raw_keyboard_feed(0x1e);
    for(c=0;c<32;c++)assert(raw_keyboard_get(1,0,&k)&&k==0x1e61);
    assert(!raw_keyboard_get(1,0,&k));
}
int main(void)
{
    int slave,old;u16 f,k;u8 ch;
    unit();
    master=posix_openpt(O_RDWR|O_NOCTTY);assert(master>=0);
    assert(!grantpt(master)&&!unlockpt(master));
    slave=open(ptsname(master),O_RDWR|O_NOCTTY);assert(slave>=0);
    old=dup(0);assert(old>=0&&dup2(slave,0)==0);
    assert(!dos_console_open());dos_console_raw_set(1);
    assert(bios(0x0200,0)==0);
    send_byte(0x38);assert(bios(0x0200,0)==8&&bios(0x1200,0)==0x0208);
    bios(0x0100,&f);assert(f&DOS_ZF); /* modifier alone is not a character */
    send_byte(0x21);assert(bios(0x0100,&f)==0x2100&&!(f&DOS_ZF));
    assert(bios(0x1100,&f)==0x2100&&!(f&DOS_ZF));
    assert(bios(0x0000,0)==0x2100&&bios(0x0200,0)==8);
    send_byte(0xa1);assert(bios(0x0200,0)==8);
    send_byte(0xb8);assert(bios(0x0200,0)==0);
    bios(0x0100,&f);assert(f&DOS_ZF);
    send_byte(0xe0);assert(bios(0x0200,0)==0);
    send_byte(0x48);assert(bios(0x1100,&f)==0x48e0&&!(f&DOS_ZF));
    assert(bios(0x0100,&f)==0x4800&&!(f&DOS_ZF));
    assert(bios(0x1000,0)==0x48e0);
    send_byte(0x38);assert(bios(0x0200,0)==8);
    send_byte(0x21);assert(dos_char(1,0,&ch)&&!ch);
    assert(dos_char(0,1,&ch)&&!ch);
    assert(dos_char(0,1,&ch)&&ch==0x21);
    send_byte(0x1e);dos_key_flush();assert(bios(0x0200,0)==8);
    assert(!dos_key(0,0,&k));
    send_byte(0xb8);assert(bios(0x0200,0)==0);
    /* No synthetic modifier latch when no key is held. */
    dos_console_raw_set(0);
    dos_console_close();assert(dup2(old,0)==0);
    close(slave);close(old);close(master);
    puts("PASS: raw make/break, simultaneous keys, live BIOS modifiers, Alt letters, function keys, keypad, enhanced BIOS peek/read, FIFO, DOS extended bytes and flush");
    return 0;
}
