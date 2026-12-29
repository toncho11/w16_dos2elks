#include "../cpm.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <fcntl.h>
static struct dos_regs r;
static u16 ds;
static int call(u8 fn,u16 dx)
{
    r.cx=fn;r.dx=dx;r.ds=ds;
    assert(cpm_interrupt(&r)==-1);return r.ax;
}
static void fcb(const char *name,u16 where)
{
    u8 f[36];assert(!cpm_parse_fcb(name,f));assert(!cpm_write(ds,where,f,36));
}
static void load(const char *folder,const char *name,struct cpm_image *im)
{
    char path[512];const char *why=0;char *args[]={"FOO.TXT","B:*.ASM"};
    snprintf(path,sizeof(path),"%s/%s",folder,name);
    if(cpm_load(path,2,args,128,im,&why)){fprintf(stderr,"%s: %s\n",name,why);abort();}
}
int main(int argc,char **argv)
{
    struct cpm_image im;u8 b[128],m[5],f[36];u16 heap,base;int fd,pipes[2],saved;
    char tmp[]="/tmp/cpm2elks-test-XXXXXX",cwd[1024];
    assert(argc==2);assert(getcwd(cwd,sizeof(cwd)));
    load(argv[1],"CPHELLO.CMD",&im);ds=im.base;
    assert(im.model80&&im.regs[0]==0x100&&im.regs[1]==ds);
    assert(rd8(ds,0x100)==0x8c&&rd8(ds,5)==1&&rd16(ds,3)==ds&&rd16(ds,9)==ds);
    assert(rd16(im.ccp,im.regs[3])==0&&rd16(im.ccp,im.regs[3]+2)==im.ccp);
    assert(!cpm_read(b,ds,0x80,16)&&b[0]==16&&!memcmp(b+1," FOO.TXT B:*.ASM",15));
    assert(!cpm_read(f,ds,0x5c,36)&&!memcmp(f+1,"FOO     TXT",11)&&f[16]==2);
    assert(!cpm_range(0,0,1)&&!cpm_range(ds,0xffff,2));
    cpm_mem_close();
    load(argv[1],"CPSMALL.CMD",&im);assert(!im.model80&&im.regs[0]==0&&im.base!=im.regs[1]);
    assert(rd8(im.regs[1],0)==0xb1&&rd8(im.base,0x100)=='S');cpm_mem_close();
    load(argv[1],"CPSTACK.CMD",&im);assert(im.group[3].seg&&rd16(im.base,0x15)==im.group[3].seg);
    assert(cpm_range(im.group[3].seg,32,24));cpm_mem_close();
    load(argv[1],"CPFILES.CMD",&im);ds=im.base;cpm_init(&im);
    assert(call(12,0)==0x22&&r.bx==0x22);
    assert(call(24,0)==1&&call(25,0)==0&&call(14,1)==255);
    assert(call(26,0x400)==0&&call(51,ds)==0);
    assert(call(52,0)==0x400&&r.es==ds&&r.bx==0x400);
    /* Heap: query, absolute allocation, release, invalid range rejection. */
    memset(m,0,5);cpm_put16(m+2,32);assert(!cpm_write(ds,0x500,m,5));
    assert(call(53,0x500)==0&&!cpm_read(m,ds,0x500,5));
    heap=cpm_le16(m);assert(cpm_le16(m+2)==32&&!cpm_range(heap,0,1));
    assert(call(56,0x500)==0&&cpm_range(heap,0,512));
    wr8(ds,0x504,0);assert(call(57,0x500)==0&&!cpm_range(heap,0,1));
    assert(call(57,0x500)==255);
    cpm_put16(m,im.arena);cpm_put16(m+2,1);m[4]=0;assert(!cpm_write(ds,0x500,m,5));
    assert(call(57,0x500)==255);
    assert(call(55,0x500)==0&&!cpm_read(m,ds,0x500,5));base=cpm_le16(m);
    assert(cpm_range(base,0,16));
    wr8(ds,0x504,0);assert(call(57,0x500)==0&&!cpm_range(base,0,1));
    /* Console status must not consume input; exercise the direct BIOS descriptor. */
    saved=dup(0);assert(saved>=0&&!pipe(pipes));
    assert(write(pipes[1],"KQ",2)==2&&!close(pipes[1])&&dup2(pipes[0],0)==0&&!close(pipes[0]));
    assert(!dos_console_open());
    assert(call(11,0)==1&&call(6,254)==255&&call(6,255)=='K');
    memset(m,0,5);m[0]=2;assert(!cpm_write(ds,0x500,m,5));
    assert(call(50,0x500)==255);m[0]=3;assert(!cpm_write(ds,0x500,m,5));
    assert(call(50,0x500)=='Q'&&call(6,255)==0);
    dos_console_close();assert(dup2(saved,0)==0&&!close(saved));
    /* Real filesystem bridge, not a mock. */
    assert(mkdtemp(tmp)&&!chdir(tmp));
    fcb("Test.Dat",0x300);assert(call(22,0x300)==0);
    memset(b,0x41,128);assert(!cpm_write(ds,0x400,b,128));assert(call(21,0x300)==0);
    assert(!cpm_read(f,ds,0x300,36)&&f[32]==1);
    memset(b,0x42,128);assert(!cpm_write(ds,0x400,b,128));assert(call(21,0x300)==0);
    assert(call(16,0x300)==0);
    fcb("test.dat",0x300);assert(call(15,0x300)==0);
    assert(call(20,0x300)==0&&!cpm_read(b,ds,0x400,128)&&b[0]=='A'&&b[127]=='A');
    assert(call(20,0x300)==0&&!cpm_read(b,ds,0x400,128)&&b[0]=='B');
    assert(call(20,0x300)==1);
    assert(call(35,0x300)==0&&rd16(ds,0x321)==2);
    wr16(ds,0x321,0);assert(call(33,0x300)==0&&rd8(ds,0x400)=='A'&&rd8(ds,0x320)==0);
    assert(call(36,0x300)==0&&rd16(ds,0x321)==0);
    wr16(ds,0x321,4);memset(b,0x5a,128);assert(!cpm_write(ds,0x400,b,128));
    assert(call(40,0x300)==0);wr16(ds,0x321,3);
    assert(call(33,0x300)==0&&rd8(ds,0x400)==0&&rd8(ds,0x47f)==0);
    assert(call(28,0)==0&&call(29,0)==1&&call(21,0x300)==255);
    assert(call(37,1)==0&&call(29,0)==0);assert(call(26,0x400)==0);
    assert(call(16,0x300)==0);
    fcb("*.DAT",0x300);assert(call(17,0x300)==0&&!cpm_read(b,ds,0x400,128));
    assert(!memcmp(b+1,"TEST    DAT",11)&&b[15]==5);
    assert(call(18,0)==255);
    fcb("TEST.DAT",0x300);assert(!cpm_read(f,ds,0x300,36));
    {u8 target[36];assert(!cpm_parse_fcb("NEW.DAT",target));memcpy(f+16,target,16);}
    assert(!cpm_write(ds,0x300,f,36)&&call(23,0x300)==0);
    assert(access("NEW.DAT",F_OK)==0&&access("TEST.DAT",F_OK)<0);
    fcb("NEW.DAT",0x300);assert(call(19,0x300)==0);
    fd=open("lower.txt",O_CREAT|O_WRONLY,0600);assert(fd>=0&&write(fd,"Hi",2)==2&&!close(fd));
    fcb("LOWER.TXT",0x300);assert(call(15,0x300)==0&&call(20,0x300)==0);
    assert(rd8(ds,0x400)=='H'&&rd8(ds,0x402)==0x1a);
    assert(call(16,0x300)==0&&call(19,0x300)==0);
    assert(!symlink("/etc/passwd","LINK.TXT"));fcb("LINK.TXT",0x300);
    assert(call(15,0x300)==255&&call(19,0x300)==255&&!unlink("LINK.TXT"));
    fcb("B:NOT.DAT",0x300);assert(call(22,0x300)==255);
    assert(call(51,0)==0&&call(17,0x300)==255);
    assert(call(51,ds)==0);
    assert(call(59,0)==255);assert(call(31,0)==0&&r.es==0&&r.bx==0);
    cpm_files_reset();cpm_mem_close();assert(!chdir(cwd)&&!rmdir(tmp));
    puts("PASS: CP/M loader (8080/small/compact), base page, DMA, region allocation, FCB sequential/random/search/rename/delete, readonly and confined paths");
    return 0;
}
