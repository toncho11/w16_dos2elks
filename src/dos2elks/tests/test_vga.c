/* Host model of the hardware boundary; validates policy, dispatch, guest
 * buffers and restore ordering. Does NOT emulate CPU or real VGA hardware. */
#include "../vga.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static u8 fb[8][640*480],dac[256][3],attr[17],mask=255;
static int mode=3,owned,deny,fail_mode,acquires,releases,sets,dac_sets;
static int attr_sets,page,paging_mode,paging_number;
static int raw_allowed,raw_denied,mock_raw,raw_on,raw_off;
static u16 cursor[8];
static const struct {u16 mode,w,h,cols,rows,pages;} specs[]={
    {0x0d,320,200,40,25,8},{0x0e,640,200,80,25,4},
    {0x10,640,350,80,25,2},{0x12,640,480,80,30,1},
    {0x13,320,200,40,25,1}
};
static unsigned spec(void)
{
    unsigned i;
    for(i=0;i<sizeof(specs)/sizeof(specs[0]);i++)
        if(specs[i].mode==mode)return i;
    assert(0);return 0;
}
static int text_read;
int vga_hw_text_cell(u16 position,u16 *cell)
{
    if(!text_read)return -1;
    assert(!owned&&mode==3&&position==0x0304);
    *cell=0x1e58;return 0;
}
int vga_hw_acquire(void)
{
    if(deny)return -1;
    assert(!owned);owned=1;++acquires;return 0;
}
int vga_hw_release(void)
{
    assert(owned&&mode==3&&!mock_raw);owned=0;++releases;return 0;
}
int vga_hw_raw_suitable(void){return raw_allowed&&mode==3;}
int vga_hw_raw_on(void)
{
    assert(owned&&!mock_raw);
    if(raw_denied)return -1;
    mock_raw=1;++raw_on;return 0;
}
int vga_hw_raw_off(void){assert(owned&&mock_raw&&mode==3);mock_raw=0;++raw_off;return 0;}
void W16_CDECL vga_hw_call(struct vga_regs *r)
{
    unsigned i,p;
    u8 *pixel;
    if(r->ax==0x1a00){r->ax=0x001a;r->bx=8;return;}
    if((r->ax>>8)==0x12&&(r->bx&255)==0x10){r->bx=3;return;}
    assert(owned);
    switch(r->ax>>8){
    case 0:
        ++sets;
        if(!fail_mode||((r->ax&0x7f)==3)){
            mode=r->ax&0x7f;page=0;memset(cursor,0,sizeof(cursor));
            if(!(r->ax&0x80))memset(fb,0,sizeof(fb));
        }
        break;
    case 0x0f:
        r->ax=((mode==3?80:specs[spec()].cols)<<8)|mode;
        r->bx=page<<8;break;
    case 0x05:
        assert((r->ax&255)<(mode==3?1:specs[spec()].pages));
        page=r->ax&255;break;
    case 0x02:case 0x03:
        p=r->bx>>8;assert(p<(mode==3?1:specs[spec()].pages));
        if((r->ax>>8)==2){
            assert((r->dx>>8)<(mode==3?25:specs[spec()].rows)&&(r->dx&255)<(mode==3?80:specs[spec()].cols));
            cursor[p]=r->dx;
        }else r->dx=cursor[p];
        break;
    case 0x09:case 0x0a:case 0x0e:
        assert((r->bx>>8)<(mode==3?1:specs[spec()].pages));break;
    case 0x01:case 0x06:case 0x07:assert(mode==3);break;
    case 0x08:assert(mode==3);r->ax=0x0741;break;
    case 0x0c:case 0x0d:
        i=spec();p=r->bx>>8;
        assert(p<specs[i].pages&&r->cx<specs[i].w&&r->dx<specs[i].h);
        pixel=&fb[p][(unsigned)r->dx*specs[i].w+r->cx];
        if((r->ax>>8)==0x0d)r->ax=(r->ax&0xff00)|*pixel;
        else if(mode!=0x13&&(r->ax&0x80))*pixel^=r->ax&15;
        else *pixel=r->ax&255;
        break;
    case 0x10:
        switch(r->ax){
        case 0x1000:
            assert(mode!=0x13&&(r->bx&255)<16&&(r->bx>>8)<64);
            attr[r->bx&255]=r->bx>>8;++attr_sets;break;
        case 0x1001:attr[16]=r->bx>>8;++attr_sets;break;
        case 0x1007:
            assert((r->bx&255)<16);r->bx=(r->bx&255)|((u16)attr[r->bx&255]<<8);break;
        case 0x1008:r->bx=(u16)attr[16]<<8;break;
        case 0x1010:
            assert(r->bx<256);
            dac[r->bx][0]=r->dx>>8;dac[r->bx][1]=r->cx>>8;
            dac[r->bx][2]=r->cx&255;++dac_sets;break;
        case 0x1015:
            assert(r->bx<256);
            r->dx=(u16)dac[r->bx][0]<<8;
            r->cx=((u16)dac[r->bx][1]<<8)|dac[r->bx][2];break;
        case 0x1013:
            if(r->bx&255)paging_number=r->bx>>8;else paging_mode=r->bx>>8;break;
        case 0x101a:r->bx=(paging_number<<8)|paging_mode;break;
        case 0x1018:mask=r->bx&255;break;
        case 0x1019:r->bx=mask;break;
        default:assert(0);
        }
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
    u8 p[6]={1,2,3,61,62,63},q[6],ap[17],aq[17];
    unsigned j,k;
    int old;
    memset(&r,0,sizeof(r));
    assert(!dos_mem_start(0x1000,0x1000,0x1000,&psp,&env));
    dos_services_init(psp);
    r.es=psp;
    /* Default ANSI path does not acquire lock or call hardware. */
    assert(video(&r,0x0013)<0&&!owned&&mode==3);
    assert(video(&r,0x0f00)<0&&r.ax==0x5003);
    dos_vga_enable();
    r.bx=0;r.dx=0x0304;assert(video(&r,0x0200)<0);
    text_read=1;assert(video(&r,0x0800)<0&&r.ax==0x1e58&&!(r.flags&DOS_CF));
    text_read=0;assert(video(&r,0x0800)<0&&r.ax==0x0720);
    assert(video(&r,0x1a00)<0&&(r.ax&255)==0x1a&&!owned);
    r.bx=0x10;assert(video(&r,0x1200)<0&&r.bx==3&&!owned);
    assert(video(&r,0x0011)<0&&(r.flags&DOS_CF)&&!owned);
    assert(video(&r,0x0013)<0&&owned&&dos_vga_active()&&mode==0x13);
    assert(video(&r,0x0f00)<0&&r.ax==0x2813);
    r.bx=0;r.cx=319;r.dx=199;
    assert(video(&r,0x0c85)<0&&fb[0][63999]==0x85);
    assert(video(&r,0x0d00)<0&&(r.ax&255)==0x85);
    r.cx=320;assert(video(&r,0x0c00)<0&&(r.flags&DOS_CF)&&fb[0][63999]==0x85);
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
    assert(video(&r,0x0093)<0&&acquires==1&&fb[0][63999]==0x85);
    /* Switch between all standard modes without releasing the lock.
     * Each mode has distinct pixel bounds and page capacity. */
    for(j=0;j<4;j++){
        assert(video(&r,specs[j].mode)<0&&!(r.flags&DOS_CF)&&owned&&acquires==1);
        assert(video(&r,0x0f00)<0&&r.ax==((specs[j].cols<<8)|specs[j].mode));
        r.bx=(specs[j].pages-1)<<8;
        r.cx=specs[j].w-1;r.dx=specs[j].h-1;
        assert(video(&r,0x0c05)<0&&!(r.flags&DOS_CF));
        assert(video(&r,0x0c83)<0&&!(r.flags&DOS_CF)); /* XOR */
        assert(video(&r,0x0d00)<0&&(r.ax&255)==6);
        r.cx=specs[j].w;
        assert(video(&r,0x0d00)<0&&(r.flags&DOS_CF));
        r.cx=0;r.dx=specs[j].h;
        assert(video(&r,0x0c00)<0&&(r.flags&DOS_CF));
        r.dx=0;r.bx=specs[j].pages<<8;
        assert(video(&r,0x0c00)<0&&(r.flags&DOS_CF));
        r.bx=0;assert(video(&r,0x0c10)<0&&(r.flags&DOS_CF));
        assert(video(&r,0x0500|specs[j].pages)<0&&(r.flags&DOS_CF));
        assert(video(&r,0x0500|(specs[j].pages-1))<0&&!(r.flags&DOS_CF));
        assert(video(&r,0x0f00)<0&&(r.bx>>8)==specs[j].pages-1);
        r.bx=(specs[j].pages-1)<<8;
        r.dx=((specs[j].rows-1)<<8)|(specs[j].cols-1);
        assert(video(&r,0x0200)<0&&!(r.flags&DOS_CF));
        assert(video(&r,0x0300)<0&&r.dx==(((specs[j].rows-1)<<8)|(specs[j].cols-1)));
        r.dx=specs[j].rows<<8;assert(video(&r,0x0200)<0&&(r.flags&DOS_CF));
        r.cx=specs[j].rows*specs[j].cols;
        assert(video(&r,0x0941)<0&&!(r.flags&DOS_CF));
        ++r.cx;assert(video(&r,0x0941)<0&&(r.flags&DOS_CF));
        if(specs[j].pages>1){
            r.bx=0;r.cx=specs[j].w-1;r.dx=specs[j].h-1;
            assert(video(&r,0x0d00)<0&&(r.ax&255)==0); /* pages isolated */
        }
        assert(video(&r,0x0500)<0&&!(r.flags&DOS_CF));
    }
    /* Attribute palette single/block/overscan with guest range checks. */
    for(k=0;k<17;k++)ap[k]=(u8)(k+16);
    r.es=psp;r.dx=0x700;
    assert(!dos_guest_write(psp,r.dx,ap,sizeof(ap)));
    assert(video(&r,0x1002)<0&&!(r.flags&DOS_CF)&&attr_sets==17);
    r.dx=0x800;
    assert(video(&r,0x1009)<0&&!(r.flags&DOS_CF));
    assert(!dos_guest_read(aq,psp,r.dx,sizeof(aq))&&!memcmp(ap,aq,sizeof(ap)));
    r.bx=0x3f0f;assert(video(&r,0x1000)<0&&!(r.flags&DOS_CF));
    r.bx=15;assert(video(&r,0x1007)<0&&r.bx==0x3f0f);
    r.bx=0x2000;assert(video(&r,0x1001)<0&&!(r.flags&DOS_CF));
    assert(video(&r,0x1008)<0&&r.bx==0x2000);
    old=attr_sets;r.dx=0xfff0;
    assert(video(&r,0x1002)<0&&(r.flags&DOS_CF)&&attr_sets==old);
    r.es=0;r.dx=0;assert(video(&r,0x1009)<0&&(r.flags&DOS_CF));
    r.es=psp;r.dx=0x700;ap[16]=64;
    assert(!dos_guest_write(psp,r.dx,ap,sizeof(ap)));
    assert(video(&r,0x1002)<0&&(r.flags&DOS_CF)&&attr_sets==old);
    r.bx=0x4010;assert(video(&r,0x1000)<0&&(r.flags&DOS_CF)&&attr_sets==old);
    r.bx=0x0100;assert(video(&r,0x1013)<0&&!(r.flags&DOS_CF));
    r.bx=0x0e01;assert(video(&r,0x1013)<0&&!(r.flags&DOS_CF));
    assert(video(&r,0x101a)<0&&r.bx==0x0e01);
    r.bx=0x7f;assert(video(&r,0x1018)<0&&!(r.flags&DOS_CF));
    assert(video(&r,0x1019)<0&&r.bx==0x7f);
    assert(video(&r,0x0003)<0&&!owned&&!dos_vga_active()&&releases==1);
    assert(video(&r,0x0013)<0&&owned);
    assert(!dos_vga_close()&&!owned&&mode==3&&releases==2);
    /* Unavailable console must abort without attempting any mode change. */
    dos_vga_enable();deny=1;old=sets;
    assert(video(&r,0x0013)==125&&!owned&&sets==old&&dos_vga_error());
    assert(!dos_vga_close());deny=0;
    /* Failed BIOS mode switch must still reset and release. */
    dos_vga_enable();fail_mode=1;old=releases;
    assert(video(&r,0x0012)==125&&!owned&&mode==3&&releases==old+1);
    assert(dos_vga_error()&&!dos_vga_close());
    /* Raw keyboard shares one graphics lock across text/VGA transitions. */
    fail_mode=0;dos_vga_enable();
    assert(dos_vga_raw_open()==-1&&!owned&&!mock_raw);
    raw_allowed=raw_denied=1;old=releases;
    assert(dos_vga_raw_open()==-1&&!owned&&!mock_raw&&releases==old+1);
    raw_denied=0;old=acquires;
    assert(!dos_vga_raw_open()&&owned&&mock_raw&&dos_console_raw_active());
    assert(acquires==old+1&&raw_on==1&&mode==3);
    r.bx=0;r.dx=0x0304;assert(video(&r,0x0200)<0&&!(r.flags&DOS_CF));
    assert(video(&r,0x0300)<0&&r.dx==0x0304);
    assert(video(&r,0x0800)<0&&r.ax==0x0741);
    assert(video(&r,0x0f00)<0&&r.ax==0x5003);
    assert(video(&r,0x0013)<0&&owned&&mock_raw&&mode==0x13&&acquires==old+1);
    assert(video(&r,0x0003)<0&&owned&&mock_raw&&mode==3);
    assert(dos_console_raw_active()&&raw_off==0);
    assert(video(&r,0x0012)<0&&owned&&mock_raw&&mode==0x12&&acquires==old+1);
    assert(!dos_vga_close()&&!owned&&!mock_raw&&mode==3&&raw_off==1);
    assert(!dos_console_raw_active()&&!dos_vga_active());
    puts("PASS: optional raw mode acquires graph lock once, draws BIOS text, reuses lock through VGA and disables raw before release");
    dos_services_close();dos_mem_release();
    puts("PASS: VGA 0D/0E/10/12/13h transitions, pixels/XOR, pages, text-cell read, cursors, DAC/attribute palettes, bounds and restore (mock BIOS)");
    return 0;
}
