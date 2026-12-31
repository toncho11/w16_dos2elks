/* DOS compatibility regressions for EDIT and other CRT applications. */
#include "../dos.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>

static void call(struct dos_regs *r,u16 ax)
{
    r->ax=ax;assert(dos_interrupt(0x21,r)<0);
}
static void ok(struct dos_regs *r){assert(!(r->flags&DOS_CF));}
static void bad(struct dos_regs *r,u16 e){assert((r->flags&DOS_CF)&&r->ax==e);}
static u16 openfile(struct dos_regs *r,u16 psp,const char *name,u16 ax)
{
    fcopy_out(psp,0x300,name,strlen(name)+1);
    r->ds=psp;r->dx=0x300;r->cx=0;
    call(r,ax);ok(r);return r->ax;
}
static void seek(struct dos_regs *r,u16 h,u16 pos)
{
    r->bx=h;r->cx=0;r->dx=pos;call(r,0x4200);ok(r);
    assert(r->ax==pos&&r->dx==0);
}
static void zero_write(struct dos_regs *r,u16 h)
{
    /* CX=0: DS:DX need not refer to an actual buffer. */
    r->bx=h;r->cx=0;r->ds=0;r->dx=0xffff;call(r,0x4000);
}
static void closefile(struct dos_regs *r,u16 h){r->bx=h;call(r,0x3e00);ok(r);}
static long size(const char *p){struct stat st;assert(!stat(p,&st));return st.st_size;}
static void seed(const char *p)
{
    int fd=open(p,O_WRONLY|O_CREAT|O_TRUNC,0600);
    assert(fd>=0&&write(fd,"abcdef",6)==6&&!close(fd));
}
int main(int argc,char **argv)
{
    struct dos_image im;struct dos_regs r;
    char path[512],tmp[]="/tmp/dos2elks-compat-XXXXXX",b[8];
    const char *why;u16 psp,h,d,h2;
    assert(argc==2&&snprintf(path,sizeof(path),"%s/HELLO.COM",argv[1])<(int)sizeof(path));
    assert(!dos_load(path,0,0,128,&im,&why));
    psp=im.psp;assert(mkdtemp(tmp)&&!chdir(tmp));
    dos_services_init(psp);memset(&r,0,sizeof(r));

    r.ax=0;r.bx=0xffff;r.flags=0x0246;assert(dos_interrupt(0x33,&r)<0);
    assert(!r.ax&&!r.bx&&r.flags==0x0246);
    r.ax=3;r.bx=r.cx=r.dx=0xffff;assert(dos_interrupt(0x33,&r)<0);
    assert(!r.bx&&!r.cx&&!r.dx&&r.flags==0x0246);
    r.ax=6;r.bx=r.cx=r.dx=0xffff;assert(dos_interrupt(0x33,&r)<0);
    assert(!r.ax&&!r.bx&&!r.cx&&!r.dx);
    r.ax=0x1680;r.bx=0x1234;r.cx=0x5678;assert(dos_interrupt(0x2f,&r)<0);
    assert(r.ax==0x1600&&r.bx==0x1234&&r.cx==0x5678&&r.flags==0x0246);

    seed("TRUNC.TXT");
    h=openfile(&r,psp,"trunc.txt",0x3d02);
    h2=openfile(&r,psp,"TRUNC.TXT",0x3d00);
    r.bx=h;call(&r,0x4500);ok(&r);d=r.ax;
    /* Truncate through a duplicated handle; both existing open
       descriptions must still refer to the same (now empty) inode. */
    zero_write(&r,d);ok(&r);assert(!r.ax&&size("TRUNC.TXT")==0);
    r.ds=psp;r.dx=0x400;r.cx=3;r.bx=h;fcopy_out(psp,0x400,"xyz",3);
    call(&r,0x4000);ok(&r);assert(r.ax==3);
    r.bx=d;r.cx=r.dx=0;call(&r,0x4201);ok(&r);assert(r.ax==3);
    r.bx=h2;r.ds=psp;r.dx=0x500;r.cx=3;call(&r,0x3f00);ok(&r);
    fcopy_in(b,psp,0x500,3);assert(r.ax==3&&!memcmp(b,"xyz",3));
    zero_write(&r,h2);bad(&r,5);assert(size("TRUNC.TXT")==3);
    closefile(&r,d);closefile(&r,h2);
    /* At EOF: no-op. Past EOF: existing zero-fill behaviour unchanged. */
    seek(&r,h,3);zero_write(&r,h);ok(&r);assert(size("TRUNC.TXT")==3);
    seek(&r,h,6);zero_write(&r,h);ok(&r);assert(size("TRUNC.TXT")==6);
    seek(&r,h,1);zero_write(&r,h);
#ifdef DOS2ELKS_TEST_REOPEN_TRUNCATE
    bad(&r,5);assert(size("TRUNC.TXT")==6);
    /* File replaced while an old handle remains open: refuse to
       truncate the new inode or a link substituted at the old name. */
    seek(&r,h,0);assert(!rename("TRUNC.TXT","OLD.TXT"));
    seed("TRUNC.TXT");zero_write(&r,h);bad(&r,5);
    assert(size("TRUNC.TXT")==6&&size("OLD.TXT")==6);
    assert(!unlink("TRUNC.TXT")&&!symlink("OLD.TXT","TRUNC.TXT"));
    zero_write(&r,h);bad(&r,5);assert(size("OLD.TXT")==6);
    assert(!unlink("TRUNC.TXT")&&!rename("OLD.TXT","TRUNC.TXT"));
    assert(!chmod("TRUNC.TXT",0400));
    zero_write(&r,h);bad(&r,5);assert(size("TRUNC.TXT")==6);
    assert(!chmod("TRUNC.TXT",0600));
#else
    ok(&r);assert(size("TRUNC.TXT")==1);
#endif
    closefile(&r,h);zero_write(&r,h);bad(&r,6);
    assert(!unlink("TRUNC.TXT"));
    dos_services_close();dos_mem_release();assert(!chdir("/")&&!rmdir(tmp));
#ifdef DOS2ELKS_TEST_REOPEN_TRUNCATE
    puts("PASS: no mouse, idle, ELKS zero truncate path, dup/inode, extension, stale path/symlink/readonly and unsupported partial shrink");
#else
    puts("PASS: no mouse, idle, host ftruncate, dup/inode, extension and permissions");
#endif
    return 0;
}
