/* DOS COM / real-mode MZ loader. All file arithmetic is explicitly 32-bit. */
#include "dos.h"
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#define ENV_BYTES 512u
static u8 buffer[512];
static u16 le16(const u8 *p){return (u16)(p[0]|((u16)p[1]<<8));}
static u32 le32(const u8 *p){return le16(p)|((u32)le16(p+2)<<16);}
static int exact(int fd,void *dst,u16 n)
{
    u16 got=0;int k;
    while(got<n){k=read(fd,(u8 *)dst+got,n-got);if(k<0&&errno==EINTR)continue;if(k<=0)return -1;got+=k;}
    return 0;
}
static int at(int fd,u32 pos,void *dst,u16 n)
{
    return pos>0x7fffffffUL||lseek(fd,(long)pos,SEEK_SET)!=(long)pos||exact(fd,dst,n);
}
static int com_name(const char *p)
{
    const char *dot=strrchr(p,'.');return dot&&strlen(dot)==4&&
        (dot[1]|32)=='c'&&(dot[2]|32)=='o'&&(dot[3]|32)=='m';
}
static int build_psp(struct dos_image *im,const char *path,int argc,char **argv)
{
    u8 p[256];u16 j=0,k,n;int i,q;const char *name=path,*s;
    memset(p,0,sizeof(p));p[0]=0xcd;p[1]=0x20;
    n=im->psp+dos_mem_size(im->psp);p[2]=n;p[3]=n>>8;
    p[0x16]=im->psp;p[0x17]=im->psp>>8;
    memset(p+0x18,0xff,20);p[0x18]=0;p[0x19]=1;p[0x1a]=2;
    p[0x2c]=im->env;p[0x2d]=im->env>>8;
    p[0x32]=20;p[0x34]=0x18;p[0x36]=im->psp;p[0x37]=im->psp>>8;
    p[0x50]=0xcd;p[0x51]=0x21;p[0x52]=0xcb;
    memset(p+0x5d,' ',11);memset(p+0x6d,' ',11);
    for(i=0;i<argc;i++){
        s=argv[i];q=!*s||strchr(s,' ')||strchr(s,'\t');
        if(strchr(s,'"'))return -1; /* avoid ambiguous DOS quoting */
        if(j>=126)return -1;
        p[0x81+j++]=' ';
        if(q){if(j>=126)return -1;p[0x81+j++]='"';}
        while(*s){if(j>=126)return -1;p[0x81+j++]=*s++;}
        if(q){if(j>=126)return -1;p[0x81+j++]='"';}
    }
    p[0x80]=j;p[0x81+j]=13;fcopy_out(im->psp,0,p,256);
    /* Environment: double NUL, word count 1, executable name. No false
     * claim that COMMAND.COM exists. Use the launched basename on C:. */
    for(s=path;*s;s++)if(*s=='/'||*s=='\\')name=s+1;
    memset(buffer,0,ENV_BYTES);
    memcpy(buffer,"PATH=C:\\",8);j=10;buffer[j++]=1;buffer[j++]=0;
    buffer[j++]='C';buffer[j++]=':';buffer[j++]='\\';
    k=strlen(name);if((u32)j+k+1>ENV_BYTES)return -1;
    memcpy(buffer+j,name,k+1);fcopy_out(im->env,0,buffer,ENV_BYTES);
    return 0;
}
int dos_load(const char *path,int argc,char **argv,u16 arena_kb,struct dos_image *im,const char **err)
{
    struct stat st;int fd=-1,rc=-1;
    u8 h[64],rel[4],sig[4];u32 file,header=0,image=0,logical=0,pos,off,stacktop,entry,need,preferred,maxprogram;
    u16 pages,last,nrel=0,relat=0,minalloc,maxalloc,cs=0,ip=0,ss=0,sp=0,loadseg,k,i;
    memset(im,0,sizeof(*im));memset(h,0,sizeof(h));*err="cannot open executable";
    fd=open(path,O_RDONLY);if(fd<0)goto done;
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<=0){*err="not a nonempty regular file";goto done;}
    file=(u32)st.st_size;k=file<sizeof(h)?(u16)file:sizeof(h);
    if(at(fd,0,h,k)){*err="cannot read header";goto done;}
    im->mz=k>=2&&h[0]=='M'&&h[1]=='Z';
    if(im->mz){
        *err="invalid or unsupported MZ header";
        if(k<28)goto done;
        last=le16(h+2);pages=le16(h+4);nrel=le16(h+6);header=(u32)le16(h+8)*16;
        minalloc=le16(h+10);maxalloc=le16(h+12);ss=le16(h+14);sp=le16(h+16);
        ip=le16(h+20);cs=le16(h+22);relat=le16(h+24);
        if(!pages||last>511||le16(h+26)||maxalloc<minalloc||header<28)goto done;
        logical=(u32)(pages-1)*512+(last?last:512);
        if(logical>file||logical<=header||((u32)relat+4UL*nrel>header)||(nrel&&relat<28))goto done;
        /* Avoid loading a Windows NE/PE or LE/LX executable's DOS stub. */
        if(k==64&&header>=64){
            pos=le32(h+60);
            if(pos>=64&&pos<=file-4&&!at(fd,pos,sig,4)&&
               ((sig[0]=='N'&&sig[1]=='E')||(sig[0]=='P'&&sig[1]=='E'&&!sig[2]&&!sig[3])||
                (sig[0]=='L'&&(sig[1]=='E'||sig[1]=='X')))){
                *err="Windows/OS2 executable; use w16 for supported NE files";goto done;
            }
        }
        image=logical-header;entry=(u32)cs*16+ip;
        stacktop=(u32)ss*16+(sp?(u32)sp:65536UL);
        /* Some older DOS EXEs use PSP-relative CS/SS (e.g. FFF0h).
         * DOS adds the load segment modulo 16 bits. Allow these aliases
         * only within the PSP and keep the entry/initial stack in the
         * load image or its allocated extension, never before it. */
        if(cs>=0xfff0u){
            u32 back=(0x10000UL-cs)*16;
            if((u32)ip<back)goto done;
            entry=(u32)ip-back;
        }
        if(ss>=0xfff0u){
            u32 back=(0x10000UL-ss)*16,top=sp?(u32)sp:65536UL;
            if(top<back+26)goto done;
            stacktop=top-back;
        }
        need=16+(image+15)/16+minalloc;
        maxprogram=16+(image+15)/16+maxalloc;
        /* SP=0 is the conventional top of a 64 KiB stack window.
         * The declared minimum is a floor, not the initial allocation size.
         * A stack beyond MINALLOC is valid if MAXALLOC permits it.
         * Reserve space for the actual 22-byte entry frame and the
         * 26-byte interrupt/thunk frame, without crossing offset zero. */
        if(maxprogram>0x9fffUL)maxprogram=0x9fffUL;
        if(entry>=image||stacktop<26|| (sp&&sp<26) ||
           maxprogram<16 || stacktop>(maxprogram-16)*16)goto done;
        if(need<16+(stacktop+15)/16)need=16+(stacktop+15)/16;
    }else{
        *err="not a COM or MZ DOS executable";
        if(!com_name(path)||file>0xfefeUL)goto done;
        image=file;need=4096;maxprogram=0x9fffUL;ip=0x100;sp=0xfffe;
    }
    preferred=(u32)arena_kb*64;
    if(preferred<need)preferred=need;
    if(preferred>0x9fffUL)preferred=0x9fffUL;
    *err="not enough conventional memory";
    if(need>0x9fffUL||need>maxprogram||dos_mem_start((u16)need,(u16)preferred,(u16)maxprogram,&im->psp,&im->env))goto done;
    loadseg=im->mz?im->psp+16:im->psp;
    *err="cannot read executable image";
    if(lseek(fd,(long)header,SEEK_SET)!=(long)header)goto done;
    for(pos=0;pos<image;pos+=k){
        k=image-pos>sizeof(buffer)?sizeof(buffer):(u16)(image-pos);
        if(exact(fd,buffer,k))goto done;
        dos_linear_write(loadseg,pos+(im->mz?0:0x100),buffer,k);
    }
    if(im->mz){
        *err="invalid MZ relocation";
        for(i=0;i<nrel;i++){
            if(at(fd,(u32)relat+4UL*i,rel,4))goto done;
            off=(u32)le16(rel+2)*16+le16(rel);
            if(off+2>image)goto done;
            dos_linear_wr16(loadseg,off,(u16)(dos_linear_rd16(loadseg,off)+loadseg));
        }
    }else wr16(im->psp,0xfffe,0);
    *err="command tail or environment too long (or contains a quote)";
    if(build_psp(im,path,argc,argv))goto done;
    im->regs[0]=ip;im->regs[1]=loadseg+cs;im->regs[2]=loadseg+ss;im->regs[3]=sp;
    im->regs[4]=im->regs[5]=im->psp; /* DOS DS=ES=PSP, not EXE data segment */
    im->regs[6]=0; /* both default FCB drives valid */
    /* Check the actual allocation, not only the unrelocated header. */
    if(!dos_guest_range(im->regs[2],(u16)(im->regs[3]-26),26)){
        *err="initial stack outside program allocation";goto done;
    }
    *err=0;rc=0;
done:
    if(fd>=0)close(fd);
    if(rc)dos_mem_release();
    return rc;
}
