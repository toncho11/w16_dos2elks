/* Relocatable CP/M-86 1.x CMD: 128-byte header, paragraph groups, a
 * 256-byte base page in code (8080 model) or data (small/compact).
 * Absolute groups, RSXs and later fixup-bearing formats are rejected. */
#include "cpm.h"
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <string.h>
#include <errno.h>
#define CCP_PARAS 64
static u8 buf[512];
static int exact(int fd,void *p,u16 n)
{
    u16 got=0;int k;
    while(got<n){k=read(fd,(u8 *)p+got,n-got);if(k<0&&errno==EINTR)continue;if(k<=0)return -1;got+=k;}
    return 0;
}
static void page_group(u8 *p,const struct cpm_group *g)
{
    u32 last;if(!g->paras)return;
    last=((u32)g->paras<<4)-1;
    cpm_put16(p,(u16)last);p[2]=(u8)(last>>16);cpm_put16(p+3,g->seg);
}
static u8 up(u8 c){return c>='a'&&c<='z'?c-32:c;}
int cpm_parse_fcb(const char *str,u8 *f)
{
    unsigned i=1,limit=9,ext=0,n=0;u8 c;
    memset(f,0,CPM_FCB);memset(f+1,' ',11);
    if(str[0]&&str[1]==':'){c=up((u8)str[0]);if(c<'A'||c>'P')return -1;f[0]=c-'A'+1;str+=2;}
    while((c=up((u8)*str++))){
        if(c=='.'){if(ext||!n)return -1;ext=1;i=9;limit=12;continue;}
        if(c=='*'){while(i<limit)f[i++]='?';while(*str&&*str!='.')str++;n++;continue;}
        if(i==limit||c<=32||c>=127||strchr("/\\:;,+[]=<>|\"",(char)c))return -1;
        f[i++]=c;n++;
    }
    return n?0:-1;
}
static int build_page(struct cpm_image *im,int argc,char **argv)
{
    u8 p[256],f[CPM_FCB];unsigned i,n=0;const char *s;
    memset(p,0,sizeof(p));
    for(i=0;i<8;i++)page_group(p+6*i,&im->group[i]);
    if(im->model80){page_group(p+6,&im->group[0]);p[5]=1;}
    memset(p+0x5d,' ',11);memset(p+0x6d,' ',11);
    for(i=0;i<(unsigned)argc;i++){
        if(i<2&&!cpm_parse_fcb(argv[i],f))memcpy(p+0x5c+16*i,f,16);
        if(n>=126)return -1;
        p[0x81+n++]=' ';
        for(s=argv[i];*s;s++){if(n>=126)return -1;p[0x81+n++]=up((u8)*s);}
    }
    p[0x80]=(u8)n;p[0x81+n]=13;
    return cpm_write(im->base,0,p,256);
}
int cpm_load(const char *path,int argc,char **argv,u16 kb,struct cpm_image *im,const char **err)
{
    struct stat st;u8 h[128],order[8];u16 max[8],min[8];
    u32 file,stored=128,need=CCP_PARAS,want,pos;unsigned i,j,n=0;int fd=-1,rc=-1;
    u16 extra,seg,k;const char *dot=strrchr(path,'.');
    static const u8 terminate[]={0xb1,0,0x31,0xd2,0xcd,0xe0,0xeb,0xfe}; /* CL=0, DX=0, INT E0 */
    memset(im,0,sizeof(*im));memset(max,0,sizeof(max));memset(min,0,sizeof(min));
    *err="not a CP/M-86 .CMD file";
    if(!dot||strlen(dot)!=4||up(dot[1])!='C'||up(dot[2])!='M'||up(dot[3])!='D')return -1;
    *err="cannot read CMD header";fd=open(path,O_RDONLY);if(fd<0)goto done;
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<128||st.st_size>1048576L||exact(fd,h,128))goto done;
    file=(u32)st.st_size;*err="unsupported or malformed CMD header";
    if(h[0]!=1&&h[0]!=9)goto done;
    if(h[0x7b]||h[0x7c]||h[0x7d]||h[0x7e]||h[0x7f])goto done;
    for(i=0;i<8;i++){
        u8 *d=h+i*9;unsigned t=d[0];
        u16 len,lo,hi;
        if(!t)break;
        if(t==9)t=1;
        if(t<1||t>8||min[t-1]||cpm_le16(d+3))goto done;
        j=t-1;len=cpm_le16(d+1);lo=cpm_le16(d+5);hi=cpm_le16(d+7);
        if(lo<len)lo=len;
        if(!hi)hi=lo;
        if(!lo||hi<lo)goto done;
        min[j]=lo;max[j]=hi;im->group[j].stored=len;order[n++]=(u8)j;
        stored+=(u32)len*16;need+=lo;
    }
    if(!n||!min[0]||!im->group[0].stored||stored>file||need>0x9fffUL)goto done;
    /* CP/M copies in 128-byte records; permit only final-record padding. */
    if(file-stored>127)goto done;
    /* Additional groups require a distinct data group. */
    im->model80=!min[1];
    if(im->model80&&n!=1)goto done;
    j=im->model80?0:1;
    if(min[j]<16||(im->model80&&(im->group[0].stored<=16||min[0]>4096)))goto done;
    if(im->model80&&max[0]>4096)max[0]=4096;
    want=(u32)kb*64;if(want<need)want=need;if(want>0x9fffUL)goto done;
    *err="not enough conventional memory";
    if(cpm_mem_start((u16)need,(u16)want,&im->arena,&im->end))goto done;
    im->ccp=im->arena;seg=im->arena+CCP_PARAS;extra=(u16)((u32)im->end-im->arena-need);
    for(i=0;i<n;i++){
        j=order[i];k=max[j]-min[j];if(k>extra)k=extra;extra-=k;
        im->group[j].paras=min[j]+k;
        im->group[j].seg=seg;seg+=im->group[j].paras;
    }
    if(cpm_mem_pin(seg-im->arena))goto done;
    *err="truncated CMD group";
    for(i=0;i<n;i++){
        struct cpm_group *g=&im->group[order[i]];
        for(pos=0;pos<(u32)g->stored*16;pos+=k){
            u32 remain=(u32)g->stored*16-pos;k=remain>sizeof(buf)?sizeof(buf):(u16)remain;
            if(exact(fd,buf,k))goto done;
            fcopy_out(g->seg+(u16)(pos>>4),(u16)(pos&15),buf,k);
        }
    }
    im->base=im->model80?im->group[0].seg:im->group[1].seg;
    *err="command tail too long";if(build_page(im,argc,argv))goto done;
    /* Emulate the CCP far call: RETF reaches a guest-owned termination stub.
     * Reserve a larger private stack than the historical 96 bytes. */
    fcopy_out(im->ccp,0,terminate,sizeof(terminate));
    wr16(im->ccp,CCP_PARAS*16-4,0);wr16(im->ccp,CCP_PARAS*16-2,im->ccp);
    im->regs[0]=im->model80?0x100:0;im->regs[1]=im->group[0].seg;
    im->regs[2]=im->ccp;im->regs[3]=CCP_PARAS*16-4;
    im->regs[4]=im->base;im->regs[5]=im->group[2].seg?im->group[2].seg:im->base;
    *err=0;rc=0;
done:
    if(fd>=0)close(fd);
    if(rc)cpm_mem_close();
    return rc;
}
