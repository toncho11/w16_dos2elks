/* Host model of the hardware boundary; validates policy, dispatch, guest
 * buffers and restore ordering. Does NOT emulate CPU or real VGA hardware. */
#include "../vga.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static u8 fb[64000],dac[256][3];
static int mode=3,owned,deny,fail_mode,acquires,releases,sets,dac_sets;
int vga_hw_acquire(void)
{
    if(deny)return -1;
    assert(!owned);owned=1;++acquires;return 0;
}
int vga_hw_release(void)
{
    assert(owned&&mode==3);owned=0;++releases;return 0;
}
void W16_CDECL vga_hw_call(struct vga_regs *r)
{
    if(r->ax==0x1a00){r->ax=0x001a;r->bx=8;return;}
    assert(owned);
    switch(r->ax>>8){
    case 0:
        ++sets;
        if(!fail_mode||((r->ax&0x7f)==3))mode=r->ax&0x7f;
        if(mode==0x13&&!(r->ax&0x80))memset(fb,0,sizeof(fb));
        break;
    case 0x0f:r->ax=(mode==3?0x5000:0x2800)|mode;r->bx=0;break;
    case 0x0c:assert(mode==0x13&&r->cx<320&&r->dx<200);
        fb[r->dx*320+r->cx]=r->ax&255;break;
    case 0x0d:assert(mode==0x13&&r->cx<320&&r->dx<200);
        r->ax=(r->ax&0xff00)|fb[r->dx*320+r->cx];break;
    case 0x10:
        assert(mode==0x13&&r->bx<256);
        if(r->ax==0x1010){
            dac[r->bx][0]=r->dx>>8;dac[r->bx][1]=r->cx>>8;
            dac[r->bx][2]=r->cx&255;++dac_sets;
        }else if(r->ax==0x1015){
            r->dx=(u16)dac[r->bx][0]<<8;
            r->cx=((u16)dac[r->bx][1]<<8)|dac[r->bx][2];
        }else assert(0);
        break;
    default:assert(0);
    }
}
static int video(struct dos_regs *r,u16 ax)
{
    r->ax=ax;r->flags=0;return dos_interrupt(0x10,r);
}
int main(void)
{
    struct dos_regs r;
    u16 psp,env;
    u8 p[6]={1,2,3,61,62,63},q[6];
    int old;
    memset(&r,0,sizeof(r));
    assert(!dos_mem_start(0x1000,0x1000,0x1000,&psp,&env));
    dos_services_init(psp);
    r.es=psp;
    /* Default ANSI path does not acquire lock or call hardware. */
    assert(video(&r,0x0013)<0&&!owned&&mode==3);
    assert(video(&r,0x0f00)<0&&r.ax==0x5003);
    dos_vga_enable();
    assert(video(&r,0x1a00)<0&&(r.ax&255)==0x1a&&!owned);
    assert(video(&r,0x0012)<0&&(r.flags&DOS_CF)&&!owned);
    assert(video(&r,0x0013)<0&&owned&&dos_vga_active()&&mode==0x13);
    assert(video(&r,0x0f00)<0&&r.ax==0x2813);
    r.bx=0;r.cx=319;r.dx=199;
    assert(video(&r,0x0c85)<0&&fb[63999]==0x85);
    assert(video(&r,0x0d00)<0&&(r.ax&255)==0x85);
    r.cx=320;assert(video(&r,0x0c00)<0&&(r.flags&DOS_CF)&&fb[63999]==0x85);
    r.bx=1;r.cx=0x203f;r.dx=0x1000;
    assert(video(&r,0x1010)<0&&!(r.flags&DOS_CF));
    r.cx=r.dx=0;assert(video(&r,0x1015)<0&&r.cx==0x203f&&r.dx==0x1000);
    assert(!dos_guest_write(psp,0x300,p,6));
    r.bx=254;r.cx=2;r.dx=0x300;
    assert(video(&r,0x1012)<0&&!(r.flags&DOS_CF));
    r.dx=0x400;assert(video(&r,0x1017)<0&&!(r.flags&DOS_CF));
    assert(!dos_guest_read(q,psp,0x400,6)&&!memcmp(p,q,6));
    old=dac_sets;r.cx=3;assert(video(&r,0x1012)<0&&(r.flags&DOS_CF)&&dac_sets==old);
    r.cx=2;r.dx=0xfffe;assert(video(&r,0x1012)<0&&(r.flags&DOS_CF)&&dac_sets==old);
    r.es=0;r.dx=0;assert(video(&r,0x1017)<0&&(r.flags&DOS_CF));
    r.es=psp;r.dx=0x300;p[5]=64;assert(!dos_guest_write(psp,0x300,p,6));
    assert(video(&r,0x1012)<0&&(r.flags&DOS_CF)&&dac_sets==old);
    assert(video(&r,0x0093)<0&&acquires==1&&fb[63999]==0x85);
    assert(video(&r,0x0003)<0&&!owned&&!dos_vga_active()&&releases==1);
    assert(video(&r,0x0013)<0&&owned);
    assert(!dos_vga_close()&&!owned&&mode==3&&releases==2);
    /* Unavailable console must abort without attempting any mode change. */
    dos_vga_enable();deny=1;old=sets;
    assert(video(&r,0x0013)==125&&!owned&&sets==old&&dos_vga_error());
    assert(!dos_vga_close());deny=0;
    /* Failed BIOS mode switch must still reset and release. */
    dos_vga_enable();fail_mode=1;old=releases;
    assert(video(&r,0x0013)==125&&!owned&&mode==3&&releases==old+1);
    assert(dos_vga_error()&&!dos_vga_close());
    dos_services_close();dos_mem_release();
    puts("PASS: VGA mode 13h lock/restore, pixels, DAC, guest buffer bounds, failure unwind (mock BIOS)");
    return 0;
}
