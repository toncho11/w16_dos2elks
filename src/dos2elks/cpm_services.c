/* CP/M-86 BDOS dispatcher (CL function, DS:DX pointer or DL value).
 * Return conventions: AL byte, AX/BX word, ES:BX far pointer. */
#include "cpm.h"
#include <stdio.h>
#include <string.h>
u16 cpm_dma_seg,cpm_dma_off;
unsigned cpm_ro,cpm_user;
int cpm_trace;
static u16 default_dma;
static u8 iobyte;
static u8 pending[4],pending_n,pending_pos;
static int key(int block,int consume,u8 *ch)
{
    u16 k;u8 seq=0;
    if(pending_pos<pending_n){*ch=pending[pending_pos];if(consume)pending_pos++;return 1;}
    if(!dos_key(block,consume,&k))return 0;
    if(k&255){*ch=(u8)k;return 1;}
    switch(k>>8){case 0x48:seq='A';break;case 0x50:seq='B';break;
    case 0x4d:seq='C';break;case 0x4b:seq='D';break;case 0x47:seq='H';break;case 0x4f:seq='F';break;}
    *ch=27;
    if(consume&&seq){pending[0]='[';pending[1]=seq;pending_n=2;pending_pos=0;}
    return 1;
}
static void out(u8 c){dos_console_write(&c,1);}
static void reset_disk(void){cpm_files_reset();cpm_ro=0;cpm_dma_seg=default_dma;cpm_dma_off=0x80;}
void cpm_init(const struct cpm_image *im)
{
    default_dma=im->base;cpm_user=0;iobyte=0;pending_n=pending_pos=0;
    reset_disk();
}
static int string_out(u16 ds,u16 dx)
{
    u32 pos;u8 c;
    /* Validate the end marker before displaying anything. */
    for(pos=dx;pos<65536UL;pos++){
        if(cpm_read(&c,ds,(u16)pos,1))return CPM_ERR;
        if(c=='$')break;
    }
    if(pos==65536UL)return CPM_ERR;
    while((u32)dx<pos){c=rd8(ds,dx++);out(c);}
    return 0;
}
static int line_read(u16 ds,u16 dx)
{
    u8 b[257],c;unsigned n=0,cap;
    if(cpm_read(b,ds,dx,1))return CPM_ERR;
    cap=b[0]?b[0]:1;
    if(!cpm_range(ds,dx,(u16)(cap+2)))return CPM_ERR;
    while(n<cap){
        if(!key(1,1,&c))break;
        if(c==13||c==10){out(13);out(10);break;}
        if(c==3&&!n)return -2;
        if(c==8||c==127){if(n){n--;dos_console_write("\b \b",3);}continue;}
        if(c==21||c==24){while(n){n--;dos_console_write("\b \b",3);}continue;}
        if(c==18){out(13);out(10);dos_console_write(b+2,(u16)n);continue;}
        if(c==5){out(13);out(10);continue;}
        b[2+n++]=c;out(c);
    }
    b[1]=(u8)n;
    return cpm_write(ds,dx,b,(u16)(n+2))?CPM_ERR:0;
}
static int bios(u16 ds,u16 dx)
{
    u8 b[5],c;
    if(cpm_read(b,ds,dx,5))return CPM_ERR;
    switch(b[0]){
    case 1:return -2; /* warm boot -> return to ELKS */
    case 2:return key(0,0,&c)?255:0;
    case 3:return key(1,1,&c)?c:0x1a;
    case 4:out(b[1]);return 0; /* CX low byte */
    default:if(cpm_trace)fprintf(stderr,"cpm2elks: unsupported BIOS function %u\n",b[0]);return CPM_ERR;
    }
}
int cpm_interrupt(struct dos_regs *r)
{
    u8 fn=(u8)r->cx,dl=(u8)r->dx,c;int result=0;
    if(cpm_trace)fprintf(stderr,"cpm2elks: BDOS %u DS:DX=%04x:%04x\n",fn,r->ds,r->dx);
    switch(fn){
    case 0:return dl==1?125:0; /* terminate-and-stay-resident not implemented */
    case 1:if(!key(1,1,&c))c=0x1a;out(c);result=c;break;
    case 2:out(dl);break;
    case 3:result=0x1a;break; /* no reader device */
    case 4:case 5:result=CPM_ERR;break; /* no punch/list */
    case 6:
        if(dl==255)result=key(0,1,&c)?c:0;
        else if(dl==254)result=key(0,0,&c)?255:0;
        else out(dl);
        break;
    case 7:result=iobyte;break;
    case 8:iobyte=dl;break; /* shadow only */
    case 9:result=string_out(r->ds,r->dx);break;
    case 10:result=line_read(r->ds,r->dx);if(result==-2)return 0;break;
    case 11:result=key(0,0,&c)?1:0;break;
    case 12:r->ax=r->bx=0x22;return -1; /* CP/M-86 1.x BDOS reports 2.2 */
    case 13:reset_disk();break;
    case 14:result=dl==0?0:CPM_ERR;break;
    case 15:case 16:case 17:case 18:case 19:case 20:case 21:case 22:case 23:
    case 30:case 33:case 34:case 35:case 36:case 40:
        result=cpm_file_call(fn,r->ds,r->dx);break;
    case 24:r->ax=r->bx=1;return -1; /* A: */
    case 25:result=0;break;
    case 26:cpm_dma_off=r->dx;break;
    case 27:case 31: /* raw allocation vector and disk parameter block absent */
        if(cpm_trace)fprintf(stderr,"cpm2elks: raw disk structure unavailable (BDOS %u)\n",fn);
        r->es=r->bx=r->ax=0;return -1;
    case 28:cpm_ro=1;break;
    case 29:r->ax=r->bx=(u16)cpm_ro;return -1;
    case 32:result=(dl==255||dl==0)?(int)cpm_user:CPM_ERR;break; /* only user 0 */
    case 37:if(r->dx&1)reset_disk();break;
    case 50:result=bios(r->ds,r->dx);if(result==-2)return 0;break;
    case 51:cpm_dma_seg=r->dx;break;
    case 52:r->es=cpm_dma_seg;r->bx=r->ax=cpm_dma_off;return -1;
    case 53:case 54:case 55:case 56:case 57:
        result=cpm_mem_call(fn,r->ds,r->dx);break;
    case 58:case 59:result=CPM_ERR;break; /* no global free or nested program load */
    default:if(cpm_trace)fprintf(stderr,"cpm2elks: unsupported BDOS %u\n",fn);result=CPM_ERR;break;
    }
    r->ax=r->bx=(u16)result;return -1;
}
