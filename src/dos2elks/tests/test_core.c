#include "../dos.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
static void path(char *out,const char *dir,const char *name){sprintf(out,"%s/%s",dir,name);}
static void call(struct dos_regs *r,u16 ax){r->ax=ax;assert(dos_interrupt(0x21,r)<0);}
static void video(struct dos_regs *r,u16 ax){r->ax=ax;assert(dos_interrupt(0x10,r)<0);}
static void good(struct dos_regs *r){assert(!(r->flags&DOS_CF));}
static void bad(struct dos_regs *r,u16 err){assert((r->flags&DOS_CF)&&r->ax==err);}
int main(int argc,char **argv)
{
    struct dos_image im;struct dos_regs r;
    const char *why;char p[512],tmp[]="/tmp/dos2elks-test-XXXXXX",buf[64];
    char *args[]={"hello world","arg"};
    u16 psp,seg,n,largest,h,first,old,lo,hi;
    int fd,saved_stdin,pipes[2];u8 b;
    assert(argc==2);
    path(p,argv[1],"HELLO.COM");assert(!dos_load(p,2,args,128,&im,&why));
    psp=im.psp;assert(!im.mz&&im.regs[0]==0x100&&im.regs[1]==psp&&im.regs[2]==psp&&im.regs[3]==0xfffe);
    assert(rd16(psp,0)==0x20cd&&rd16(psp,0xfffe)==0&&rd16(psp,0x2c)==im.env);
    assert(rd8(psp,0x80)==18);
    fcopy_in(buf,psp,0x81,18);assert(!memcmp(buf," \"hello world\" arg",18));
    assert(rd8(psp,0x93)==13&&rd8(psp,0x100)==0xba);
    assert(rd16(psp-1,1)==psp&&rd8(psp-1,0)=='Z');
    assert(dos_guest_range(psp+1,0,10)&&!dos_guest_range(psp,0xfffe,4));
    old=dos_mem_size(psp);
    assert(dos_mem_alloc(1,&seg,&largest)==8&&largest==0);
    assert(!dos_mem_resize(psp,0x1000,&largest));
    assert(rd16(psp,2)==psp+0x1000);
    assert(!dos_mem_alloc(100,&seg,&largest));
    assert(dos_guest_range(seg,0,100));
    dos_frame_ss=seg+1;dos_frame_sp=0x300;
    assert(dos_guest_range(dos_frame_ss,dos_frame_sp-2,26));
    assert(dos_mem_free(seg)==9);
    assert(dos_mem_resize(seg,10,&largest)==8);
    dos_frame_ss=0;
    assert(!dos_mem_resize(seg,50,&largest));
    assert(!dos_mem_free(seg)&&!dos_guest_range(seg,0,1));
    assert(!dos_mem_resize(psp,old,&largest));
    dos_mem_release();

    path(p,argv[1],"HELLO.EXE");assert(!dos_load(p,0,0,128,&im,&why));
    psp=im.psp;assert(im.mz&&im.regs[1]==psp+16&&im.regs[2]==psp+18);
    assert(im.regs[4]==psp&&im.regs[5]==psp&&im.regs[3]==0x100);
    assert(rd16(psp+16,1)==psp+16);
    assert(!dos_mem_alloc(64,&seg,&largest));assert(!dos_mem_free(seg));
    dos_mem_release();
    path(p,argv[1],"BIG.EXE");assert(!dos_load(p,0,0,128,&im,&why));
    assert(dos_linear_rd16(im.psp+16,0x10002UL)==im.psp+16+5);dos_mem_release();
    /* The stack can require more than the header's MINALLOC. */
    path(p,argv[1],"ZSTACK.EXE");assert(!dos_load(p,0,0,16,&im,&why));
    assert(im.regs[2]==im.psp+16&&im.regs[3]==0);
    assert(dos_mem_size(im.psp)>=16+4096);
    assert(dos_guest_range(im.regs[2],0xffe6,26));
    assert(!dos_mem_bounds(&lo,&hi)&&lo<im.psp&&hi>=im.psp+dos_mem_size(im.psp));
    assert(dos_guest_range(im.psp+17,0x100,26)); /* physical SS alias */
    dos_mem_release();assert(dos_mem_bounds(&lo,&hi)<0);
    path(p,argv[1],"HISTACK.EXE");assert(!dos_load(p,0,0,16,&im,&why));
    assert(im.regs[2]==im.psp+16+0x20&&im.regs[3]==0x800);
    assert(dos_mem_size(im.psp)>=16+0xa0);
    assert(dos_guest_range(im.regs[2],0x800-26,26));dos_mem_release();
    path(p,argv[1],"PSPBASE.EXE");assert(!dos_load(p,0,0,16,&im,&why));
    assert(im.regs[1]==im.psp&&im.regs[2]==im.psp&&im.regs[0]==0x100);
    assert(dos_guest_range(im.regs[2],0xfffe - 26,26));dos_mem_release();
    path(p,argv[1],"BADMAX.EXE");assert(dos_load(p,0,0,128,&im,&why)<0);
    path(p,argv[1],"BADSS.EXE");assert(dos_load(p,0,0,128,&im,&why)<0);
    path(p,argv[1],"BADPSP.EXE");assert(dos_load(p,0,0,128,&im,&why)<0);
    path(p,argv[1],"BADREL.EXE");assert(dos_load(p,0,0,64,&im,&why)<0);
    path(p,argv[1],"HELLO.COM");assert(!dos_load(p,0,0,128,&im,&why));
    psp=im.psp;assert(mkdtemp(tmp));assert(!chdir(tmp));
    dos_services_init(psp);memset(&r,0,sizeof(r));r.ds=r.es=psp;r.dx=0x300;
    /* File services use the actual W16 filesystem and far Guest buffers. */
    fcopy_out(psp,0x300,"test.txt",9);r.cx=0;call(&r,0x3c00);good(&r);h=r.ax;assert(h>=5);
    fcopy_out(psp,0x400,"abc",3);r.bx=h;r.dx=0x400;r.cx=3;call(&r,0x4000);good(&r);assert(r.ax==3);
    r.bx=h;r.cx=r.dx=0;call(&r,0x4200);good(&r);
    r.bx=h;r.cx=3;r.dx=0x500;call(&r,0x3f00);good(&r);assert(r.ax==3);
    fcopy_in(buf,psp,0x500,3);assert(!memcmp(buf,"abc",3));
    r.bx=h;call(&r,0x4500);good(&r);n=r.ax;assert(n!=h);
    r.bx=n;call(&r,0x3e00);good(&r);
    r.bx=h;call(&r,0x3e00);good(&r);
    r.bx=h;call(&r,0x3e00);bad(&r,6);
    r.dx=0x300;fcopy_out(psp,0x300,"TEST.TXT",9);call(&r,0x3d00);good(&r);h=r.ax;
    r.bx=h;r.cx=4;r.dx=0xfffe;call(&r,0x3f00);bad(&r,87);
    r.bx=h;call(&r,0x3e00);good(&r);
    r.dx=0x300;r.di=0x340;fcopy_out(psp,0x340,"NEXT.TXT",9);call(&r,0x5600);good(&r);
    assert(!access("NEXT.TXT",F_OK)&&access("test.txt",F_OK)<0);
    r.dx=0x600;call(&r,0x1a00);good(&r);
    r.dx=0x300;r.cx=0;fcopy_out(psp,0x300,"*.TXT",6);call(&r,0x4e00);good(&r);
    fcopy_in(buf,psp,0x600+30,13);assert(!strcmp(buf,"NEXT.TXT"));
    call(&r,0x4f00);bad(&r,18);
    call(&r,0x2f00);assert(r.bx==0x600&&r.es==psp);
    r.ds=psp;r.dx=0x300;fcopy_out(psp,0x300,"DIR",4);call(&r,0x3900);good(&r);
    call(&r,0x3b00);good(&r);r.si=0x500;r.dx=0;call(&r,0x4700);good(&r);
    fcopy_in(buf,psp,0x500,4);assert(!strcmp(buf,"DIR"));
    fcopy_out(psp,0x300,"C:\\",4);r.dx=0x300;call(&r,0x3b00);good(&r);
    fcopy_out(psp,0x300,"DIR",4);call(&r,0x3a00);good(&r);
    fcopy_out(psp,0x300,"NEXT.TXT",9);call(&r,0x4100);good(&r);
    /* AH=29h normal FCB: 8.3, drive, uppercase, exact SI and no overwrite. */
    memset(buf,0x55,sizeof(buf));fcopy_out(psp,0x700,buf,37);
    fcopy_out(psp,0x300,"  ,c:foo.txt;next",17);
    r.ds=r.es=psp;r.si=0x300;r.di=0x700;call(&r,0x2901);good(&r);
    assert((r.ax&255)==0&&r.si==0x30c);
    fcopy_in(buf,psp,0x700,37);
    assert(buf[0]==3&&!memcmp(buf+1,"FOO     TXT",11));
    assert(!memcmp(buf+12,"\0\0\0\0",4)&&buf[16]==0x55&&buf[36]==0x55);
    fcopy_out(psp,0x300,"a*.?x ",7);r.si=0x300;call(&r,0x2900);good(&r);
    assert((r.ax&255)==1&&r.si==0x305);
    fcopy_in(buf,psp,0x700,12);assert(!buf[0]&&!memcmp(buf+1,"A????????X ",11));
    fcopy_out(psp,0x300,"C:KEEP.DAT",11);r.si=0x300;call(&r,0x2900);good(&r);
    fcopy_out(psp,0x300,"other",6);r.si=0x300;call(&r,0x290a);good(&r);
    fcopy_in(buf,psp,0x700,12);assert(buf[0]==3&&!memcmp(buf+1,"OTHER   DAT",11));
    fcopy_out(psp,0x300,";A:FILE",8);r.si=0x300;call(&r,0x2901);good(&r);
    assert((r.ax&255)==0xff&&r.si==0x307&&rd8(psp,0x700)==1);
    /* Unmapped or wrapping pointers fail without a partial FCB write. */
    wr8(psp,0xffff,'X');r.si=0xffff;call(&r,0x2900);
    assert((r.ax&255)==0xff&&r.si==0xffff&&rd8(psp,0x700)==1);
    r.si=0x300;r.di=0xfff8;call(&r,0x2900);
    assert((r.ax&255)==0xff&&r.si==0x300);
    /* AH=36h uses the real C: filesystem, never an invented free count. */
    r.dx=3;call(&r,0x3600);good(&r);
    assert(r.ax>=2&&r.ax<=64&&!(r.ax&(r.ax-1))&&r.cx==512&&r.dx&&r.bx<=r.dx);
    r.dx=0;call(&r,0x3600);good(&r);assert(r.ax!=0xffff&&r.dx);
    r.dx=1;call(&r,0x3600);good(&r);assert(r.ax==0xffff);
    /* INT 10h/08 returns the cell, including the attribute, not AX=0800. */
    r.bx=0;video(&r,0x0003);r.dx=0x0203;video(&r,0x0200);
    video(&r,0x0800);good(&r);assert(r.ax==0x0720);
    r.bx=0x1e;r.cx=2;video(&r,0x095a);
    r.bx=0;video(&r,0x0800);good(&r);assert(r.ax==0x1e5a);
    video(&r,0x0300);assert(r.dx==0x0203);
    r.cx=1;video(&r,0x0a51);video(&r,0x0800);assert(r.ax==0x1e51);
    r.dx=0x0204;video(&r,0x0200);video(&r,0x0800);assert(r.ax==0x1e5a);
    r.bx=0x100;video(&r,0x0800);assert(r.flags&DOS_CF);
    r.bx=0;video(&r,0x0003);
    r.dx=0x184f;video(&r,0x0200);r.cx=2;r.bx=7;video(&r,0x0958);
    video(&r,0x0800);good(&r);assert(r.ax==0x0758);
    r.dx=0; r.bx=0;video(&r,0x0200);video(&r,0x0800);assert(r.ax==0x0720);
    r.bx=0;video(&r,0x0003);
    /* DTA and register/error semantics, memory resize, allocation. */
    r.es=psp;r.bx=0x1000;call(&r,0x4a00);good(&r);
    r.bx=64;call(&r,0x4800);good(&r);first=r.ax;
    r.es=first;call(&r,0x4900);good(&r);
    call(&r,0x6200);assert(r.bx==psp);
    call(&r,0x3000);assert(r.ax==0x1e03);
    call(&r,0xff00);bad(&r,1);
    /* DOS and BIOS peek share one buffer, ZF is set only when empty. */
    assert(!pipe(pipes));saved_stdin=dup(0);assert(saved_stdin>=0);assert(dup2(pipes[0],0)==0);close(pipes[0]);
    assert(write(pipes[1],"A",1)==1);
    r.ax=0x0100;r.flags=DOS_ZF|DOS_CF;dos_interrupt(0x16,&r);
    assert(r.ax==0x1e41&&!(r.flags&DOS_ZF)&&(r.flags&DOS_CF));
    call(&r,0x0b00);assert((r.ax&255)==0xff);
    r.ax=0x0100;dos_interrupt(0x16,&r);assert(r.ax==0x1e41);
    r.dx=0xff;call(&r,0x0600);assert((r.ax&255)=='A'&&!(r.flags&DOS_ZF));
    call(&r,0x0600);assert((r.ax&255)==0&&(r.flags&DOS_ZF));
    close(pipes[1]);dup2(saved_stdin,0);close(saved_stdin);
    b=0;fd=open("empty",O_CREAT|O_WRONLY,0600);assert(fd>=0);assert(write(fd,&b,1)==1);close(fd);unlink("empty");
    r.ax=0x4c2a;assert(dos_interrupt(0x21,&r)==42);
    assert(dos_interrupt(0x20,&r)==0);
    dos_services_close();dos_mem_release();assert(!chdir("/"));assert(!rmdir(tmp));
    puts("PASS: COM/MZ, relocations across 64K, MCBs, W16 files, DTA, FCB parse, free disk space, BIOS text cells, keyboard flags, exit");
    return 0;
}
