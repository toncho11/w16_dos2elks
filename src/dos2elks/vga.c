/* Native VGA personality (standard planar modes + packed mode 13h).
 * No software framebuffer on ELKS: the
 * real A000:0000 aperture and VGA ports are accessible to native guests.
 * BIOS calls are allowlisted; no guest DS/ES/BP is passed into firmware. */
#include "vga.h"
#include <unistd.h>
#define LO(x) ((u8)(x))
#define HI(x) ((u8)((x)>>8))

/* Standard VGA with 256 KiB video memory. Dimensions/pages are used to
 * bound firmware calls; actual graphics memory and registers are hardware. */
struct video_mode {
    u16 width,height;
    u8 mode,cols,rows,pages,planar;
};
static const struct video_mode modes[]={
    {320,200,0x0d,40,25,8,1},
    {640,200,0x0e,80,25,4,1},
    {640,350,0x10,80,25,2,1},
    {640,480,0x12,80,30,1,1},
    {320,200,0x13,40,25,1,0}
};
static const struct video_mode *lookup(u8 mode)
{
    unsigned i;
    for(i=0;i<sizeof(modes)/sizeof(modes[0]);i++)
        if(modes[i].mode==(mode&0x7f))return &modes[i];
    return 0;
}
static const struct video_mode *current;
static u8 page;
static int enabled,locked,raw_locked;

static const char *failure;
void dos_vga_enable(void){enabled=1;failure=0;}
int dos_vga_active(void){return locked;}
const char *dos_vga_error(void){return failure;}
static struct vga_regs bios(u16 ax,u16 bx,u16 cx,u16 dx)
{
    struct vga_regs r;
    r.ax=ax;r.bx=bx;r.cx=cx;r.dx=dx;vga_hw_call(&r);return r;
}
/* Do not release the ELKS lock before resetting text mode. */
static int restore(void)
{
    int bad=0;
    if(locked){
        if(current){
            bios(0x0003,0,0,0);
            if(LO(bios(0x0f00,0,0,0).ax)!=3){
                failure="VGA BIOS did not restore text mode";bad=1;
            }
        }
        current=0;page=0;
        /* Raw keyboard input owns the same lock through mode switches. */
        if(!raw_locked){
            if(vga_hw_release()){failure="cannot release ELKS graphics lock";bad=1;}
            else locked=0;
        }
    }
    return bad?-1:0;
}
int dos_vga_raw_open(void)
{
    struct vga_regs r;
    if(locked||!vga_hw_raw_suitable()||vga_hw_acquire())return -1;
    locked=1;
    r=bios(0x0f00,0,0,0);
    dos_console_discard_input();
    if(LO(r.ax)!=3||HI(r.ax)!=80||HI(r.bx)!=0||vga_hw_raw_on()){
        if(vga_hw_release()){
            failure="cannot roll back ELKS graphics lock";return -2;
        }
        locked=0;return -1;
    }
    raw_locked=1;
    dos_console_raw_set(1);
    /* With the lock held, the ELKS text console may render into its saved
     * backing page. Firmware mode 03h gives the guest a visible page 0. */
    bios(0x0003,0,0,0);
    return 0;
}
int dos_vga_close(void)
{
    int rc=restore();
    if(raw_locked){
        /* Turn off raw delivery while the graphics lock is still ours.
         * Do not release that lock first: ELKS requires it for DCREL_KRAW. */
        if(vga_hw_raw_off()){
            failure="cannot release ELKS raw keyboard (reboot may be required)";
            return -1;
        }
        dos_console_discard_input();dos_console_raw_set(0);
        raw_locked=0;
        bios(0x0003,0,0,0);
        if(vga_hw_release()){failure="cannot release ELKS graphics lock";rc=-1;}
        else locked=0;
    }
    enabled=0;return rc;
}
static int start(u8 mode,const struct video_mode *info)
{
    struct vga_regs r;
    if(!locked){
        if(vga_hw_acquire()){
            failure="cannot acquire ELKS console graphics lock (use foreground VGA tty)";
            return -1;
        }
        locked=1;
        r=bios(0x0f00,0,0,0);
        if(LO(r.ax)!=3||HI(r.ax)!=80){
            failure="VGA requires standard mode 03h (80-column color text)";
            restore();return -1;
        }
    }
    /* A raw text session shares the lock, not the VGA capability check. */
    if(!current){
        r=bios(0x1a00,0,0,0);
        if(LO(r.ax)!=0x1a){
            failure="VGA-compatible BIOS not detected";
            restore();return -1;
        }
    }
    /* Keep the same console lock through transitions between graphics
     * modes. Record the requested mode before calling firmware so failure
     * after a partial switch still resets text. */
    current=info;page=0;
    bios(mode,0,0,0);
    r=bios(0x0f00,0,0,0);
    if((LO(r.ax)&0x7f)!=info->mode||HI(r.bx)>=info->pages){
        failure="VGA BIOS failed to enter requested graphics mode";
        restore();return -1;
    }
    page=HI(r.bx);
    return 1;
}
static int reject(struct dos_regs *r)
{
    /* Local failure convention for this subset (not standard for every
     * BIOS function). Never claim an unsupported mode was selected. */
    r->ax=(r->ax&0xff)|0x8600; r->flags|=DOS_CF;return 1;
}
static int success(struct dos_regs *r){r->flags&=~DOS_CF;return 1;}
static int forward(struct dos_regs *r)
{
    struct vga_regs s=bios(r->ax,r->bx,r->cx,r->dx);
    r->ax=s.ax;r->bx=s.bx;r->cx=s.cx;r->dx=s.dx;
    return success(r);
}
/* EGA/VGA attribute palette (16 logical colors plus overscan).
 * Implement block calls via pointer-free BIOS operations; the guest's
 * ES:DX never reaches firmware. */
static int attribute_block(struct dos_regs *r)
{
    u8 values[17];unsigned i;u16 o=r->dx;
    if(!current->planar||!dos_guest_range(r->es,o,sizeof(values)))
        return reject(r);
    if(LO(r->ax)==2){
        if(dos_guest_read(values,r->es,o,sizeof(values)))return reject(r);
        for(i=0;i<sizeof(values);i++)if(values[i]>63)return reject(r);
        for(i=0;i<16;i++)bios(0x1000,((u16)values[i]<<8)|i,0,0);
        bios(0x1001,(u16)values[16]<<8,0,0);
    }else{
        for(i=0;i<16;i++)values[i]=HI(bios(0x1007,i,0,0).bx);
        values[16]=HI(bios(0x1008,0,0,0).bx);
        if(dos_guest_write(r->es,o,values,sizeof(values)))return reject(r);
    }
    return success(r);
}
static int palette(struct dos_regs *r)
{
    u16 i,n=r->cx,first=r->bx,o=r->dx;
    u8 p[3];
    switch(LO(r->ax)){
    case 0x00: /* Set attribute palette entry (BL index, BH value). */
        if(!current->planar||LO(first)>15||HI(first)>63)return reject(r);
        return forward(r);
    case 0x01: /* Set overscan. */
        if(!current->planar||HI(first)>63)return reject(r);
        return forward(r);
    case 0x02:case 0x09:return attribute_block(r);
    case 0x07: /* Read attribute palette entry. */
        if(!current->planar||LO(first)>15)return reject(r);
        return forward(r);
    case 0x08: /* Read overscan. */
        if(!current->planar)return reject(r);
        return forward(r);
    case 0x13: /* DAC color page selection (planar modes). */
        if(!current->planar||LO(first)>1||
           (LO(first)==0?HI(first)>1:HI(first)>15))return reject(r);
        return forward(r);
    case 0x1a: /* Query DAC color paging. */
        if(!current->planar)return reject(r);
        return forward(r);
    case 0x18:case 0x19: /* Set/read DAC pixel mask. */
        return forward(r);
    case 0x10: /* Set individual DAC (DH red, CH green, CL blue). */
        if(first>255||HI(o)>63||HI(n)>63||LO(n)>63)return reject(r);
        return forward(r);
    case 0x15: /* Read individual DAC. */
        if(first>255)return reject(r);
        return forward(r);
    case 0x12:case 0x17: /* Set/read DAC block, ES:DX = RGB triples. */
        if(first>255||n>256-first||(n&&!dos_guest_range(r->es,o,3*n)))
            return reject(r);
        /* Validate the whole input before touching any DAC register. */
        if(LO(r->ax)==0x12){
            for(i=0;i<n;i++){
                dos_guest_read(p,r->es,o+3*i,3);
                if(p[0]>63||p[1]>63||p[2]>63)return reject(r);
            }
            for(i=0;i<n;i++){
                dos_guest_read(p,r->es,o+3*i,3);
                bios(0x1010,first+i,((u16)p[1]<<8)|p[2],(u16)p[0]<<8);
            }
        }else{
            for(i=0;i<n;i++){
                struct vga_regs d=bios(0x1015,first+i,0,0);
                p[0]=HI(d.dx);p[1]=HI(d.cx);p[2]=LO(d.cx);
                dos_guest_write(r->es,o+3*i,p,3);
            }
        }
        return success(r);
    default:return reject(r);
    }
}
/* With a raw keyboard session ELKS has set aside the console's text
 * page, so BIOS text services must draw on the actual visible page.
 * Restrict firmware calls to pointer-free page-zero operations. */
static int raw_text(struct dos_regs *r)
{
    u8 ah=HI(r->ax),al=LO(r->ax),bh=HI(r->bx);
    switch(ah){
    case 0x00:
        if((al&0x7f)!=2&&(al&0x7f)!=3)return reject(r);
        r->bx=r->cx=r->dx=0;return forward(r);
    case 0x01:return forward(r);
    case 0x02:
        if(bh||HI(r->dx)>=25||LO(r->dx)>=80)return reject(r);
        return forward(r);
    case 0x03:case 0x08:case 0x0e:
        if(bh)return reject(r);
        return forward(r);
    case 0x05:
        if(al)return reject(r);
        return forward(r);
    case 0x06:case 0x07:
        if(HI(r->cx)>HI(r->dx)||LO(r->cx)>LO(r->dx)||
           HI(r->dx)>=25||LO(r->dx)>=80)return reject(r);
        return forward(r);
    case 0x09:case 0x0a:
        if(bh||r->cx>2000)return reject(r);
        return forward(r);
    case 0x0f:return forward(r);
    case 0x1a:if(!al)return forward(r);break;
    case 0x12:if(LO(r->bx)==0x10)return forward(r);break;
    }
    return reject(r);
}
int dos_vga_interrupt(struct dos_regs *r)
{
    u8 ah=HI(r->ax),al=LO(r->ax);
    if(!enabled)return raw_locked?raw_text(r):0;
    if(!ah){
        const struct video_mode *info=lookup(al);
        if(info){
            if(start(al,info)<0)return -1;
            return success(r);
        }
        if(al==3||al==0x83){
            if(current||(!raw_locked&&locked)){
                if(restore())return -1;
                return success(r);
            }
            if(raw_locked)return raw_text(r);
            r->ax=3;return 0;
        }
        /* Existing ANSI mode 02h is allowed only outside VGA mode. */
        if(!current&&(al&0x7f)==2)return raw_locked?raw_text(r):0;
        return reject(r);
    }
    /* EGA/VGA detection is often performed before setting a mode (BGI).
     * Both are read-only, pointer-free firmware queries. */
    if((ah==0x1a&&al==0)||(ah==0x12&&LO(r->bx)==0x10))
        return forward(r);
    if(!current){
        u16 cell;
        if(raw_locked)return raw_text(r);
        if(ah==8&&!HI(r->bx)&&!vga_hw_text_cell(dos_text_cursor(),&cell)){
            r->ax=cell;return success(r);
        }
        return 0;
    }
    switch(ah){
    case 0x0f: /* Query actual mode, columns, active page. */
        forward(r);
        if(HI(r->bx)<current->pages)page=HI(r->bx);
        return 1;
    case 0x05: /* Select display page, without releasing graphics lock. */
        if(al>=current->pages)return reject(r);
        bios(r->ax,0,0,0);
        if(HI(bios(0x0f00,0,0,0).bx)!=al)return reject(r);
        page=al;
        return success(r);
    case 0x0c:case 0x0d: /* Pixel write/read, actual BIOS planar semantics. */
        if(HI(r->bx)>=current->pages||r->cx>=current->width||
           r->dx>=current->height)return reject(r);
        /* In 16-color modes AL's bit 7 requests XOR instead of replace. */
        if(ah==0x0c&&current->planar&&(al&0x70))return reject(r);
        return forward(r);
    case 0x02:case 0x03:case 0x0e: /* Cursor and BIOS teletype. */
        if(HI(r->bx)>=current->pages)return reject(r);
        if(ah==2&&(HI(r->dx)>=current->rows||LO(r->dx)>=current->cols))
            return reject(r);
        return forward(r);
    case 0x09:case 0x0a: /* Character output on a graphics page. */
        if(HI(r->bx)>=current->pages||r->cx>(u16)current->cols*current->rows)
            return reject(r);
        return forward(r);
    case 0x10:return palette(r);
    default:return reject(r);
    }
}
/* DOS stdout/stderr must not block on ELKS console output in graphics mode.
 * tty output uses BIOS text rendering; redirected files keep their normal
 * semantics. Keyboard still uses the shared ELKS tty buffer. */
int dos_output(int fd,const void *data,u16 n)
{
    if(locked&&isatty(fd)){
        const u8 *p=data;u16 i;
        for(i=0;i<n;i++)bios(0x0e00|p[i],((u16)page<<8)|15,0,0);
        return n;
    }
    if(fd==1)return dos_console_write(data,n);
    return write(fd,data,n);
}
