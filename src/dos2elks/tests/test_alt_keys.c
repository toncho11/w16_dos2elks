/* Host PTY regression test for the real ELKS terminal keyboard decoder.
 * Requires Linux/WSL, not an ELKS system. */
#define _XOPEN_SOURCE 600
#include "dos.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int master;
static u16 bios(u16 ax)
{
    struct dos_regs r={0};
    r.ax=ax;dos_interrupt(0x16,&r);
    return r.ax;
}
static void send_keys(const char *s)
{
    size_t n=strlen(s);
    assert(write(master,s,n)==(ssize_t)n);
}
static void expect(u16 want)
{
    u16 k;
    assert(dos_key(1,0,&k)&&k==want);
    assert(dos_key(0,0,&k)&&k==want);
    assert(dos_key(0,1,&k)&&k==want);
}
static void empty(void)
{
    u16 k;
    assert(!dos_key(0,0,&k));
}
int main(void)
{
    int slave,old,letter;
    char seq[3]={27,0,0};
    u8 c;
    /* XT scan codes for A through Z (independent of decoder table). */
    static const u8 scans[]={0x1e,0x30,0x2e,0x20,0x12,0x21,0x22,0x23,
        0x17,0x24,0x25,0x26,0x32,0x31,0x18,0x19,0x10,0x13,0x1f,
        0x14,0x16,0x2f,0x11,0x2d,0x15,0x2c};
    master=posix_openpt(O_RDWR|O_NOCTTY);assert(master>=0);
    assert(!grantpt(master)&&!unlockpt(master));
    slave=open(ptsname(master),O_RDWR|O_NOCTTY);assert(slave>=0);
    old=dup(0);assert(old>=0&&dup2(slave,0)==0);
    assert(!unsetenv("DOS2ELKS_MENU_KEYS"));
    assert(!dos_console_open());
    for(letter=0;letter<26;letter++){
        seq[1]='A'+letter;send_keys(seq);
        {u16 k;assert(dos_key(1,0,&k));}
        assert(bios(0x0200)==0x0008);
        assert(bios(0x1200)==0x0208);
        expect((u16)scans[letter]<<8);empty();
        assert(bios(0x0200)==0&&bios(0x1200)==0);
    }
    for(letter=0;letter<12;letter++){
        seq[1]='a'+letter;send_keys(seq);
        {u16 k;assert(dos_key(1,0,&k));}
        assert(!bios(0x0200));
        expect((u16)(letter<10?0x3b+letter:0x85+letter-10)<<8);empty();
    }
    send_keys("\033[A\033[B\033[C\033[D\033[H\033[F");
    expect(0x4800);expect(0x5000);expect(0x4d00);expect(0x4b00);
    expect(0x4700);expect(0x4f00);empty();
    send_keys("\033OP\033OQ\033OR\033OS\033OA\033[21~");
    expect(0x3b00);expect(0x3c00);expect(0x3d00);expect(0x3e00);
    expect(0x4800);expect(0x4400);empty();
    send_keys("\033Ox");expect(0x1800);expect(0x2d78);empty();
    send_keys("\033");expect(0x011b);empty();
    send_keys("\033!");expect(0x011b);expect(0x0021);empty();
    send_keys("Ff\r\177");expect(0x2146);expect(0x2166);expect(0x1c0d);
    expect(0x0e08);empty();
    /* The DOS byte interface returns a leading zero and then the scan. */
    send_keys("\033F");assert(dos_char(1,0,&c)&&!c);
    assert(dos_char(0,1,&c)&&!c);
    assert(dos_char(0,0,&c)&&c==0x21);
    assert(dos_char(0,1,&c)&&c==0x21);
    assert(!dos_char(0,0,&c));
    send_keys("\033F");assert(dos_char(1,0,&c)&&!c);dos_key_flush();empty();
    dos_console_close();
    assert(!setenv("DOS2ELKS_MENU_KEYS","1",1));
    assert(!dos_console_open());
    for(letter=0;letter<26;letter++){
        seq[1]='A'+letter;send_keys(seq);
        {u16 k;assert(dos_key(1,0,&k));}
        assert(!bios(0x0200));
        expect(0x4400);
        assert(!bios(0x0200));
        expect(((u16)scans[letter]<<8)|('a'+letter));empty();
    }
    send_keys("\033Ox");expect(0x4400);expect(0x186f);expect(0x2d78);empty();
    send_keys("\033F");expect(0x4400);dos_key_flush();empty();
    send_keys("\033j");expect(0x4400);empty();
    send_keys("\033OA");expect(0x4800);empty();
    dos_console_close();assert(dup2(old,0)==0);
    close(slave);close(old);close(master);
    puts("PASS: all 26 ELKS Alt letters, F1-F12, ANSI/SS3, Escape, DOS extended bytes, peek/flush, BIOS Alt status and optional menu accelerators");
    return 0;
}
