/* Native mode 13h personality. No software framebuffer on ELKS: the
 * real A000:0000 aperture and VGA ports are accessible to native guests.
 * BIOS calls are allowlisted; no guest DS/ES/BP is passed into firmware. */
#include "vga.h"
#include <unistd.h>
#define LO(x) ((u8)(x))
#define HI(x) ((u8)((x)>>8))

static int enabled,locked,active;
static const char *failure;
void dos_vga_enable(void){enabled=1;failure=0;}
int dos_vga_active(void){return active;}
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
        if(active){
            bios(0x0003,0,0,0);
            if(LO(bios(0x0f00,0,0,0).ax)!=3){
                failure="VGA BIOS did not restore text mode";bad=1;
            }
        }
        active=0;
        if(vga_hw_release()){failure="cannot release ELKS graphics lock";bad=1;}
        locked=0;
    }
    return bad?-1:0;
}
int dos_vga_close(void){int rc=restore();enabled=0;return rc;}
static int start(u8 mode)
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
        /* VGA/MCGA Display Combination Code support. */
        r=bios(0x1a00,0,0,0);
        if(LO(r.ax)!=0x1a){
            failure="VGA-compatible BIOS not detected";
            restore();return -1;
        }
    }
    /* Mark active before the mode call so failure still resets text. */
    active=1;
    bios(mode,0,0,0);
    if((LO(bios(0x0f00,0,0,0).ax)&0x7f)!=0x13){
        failure="VGA BIOS failed to enter mode 13h";
        restore();return -1;
    }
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
static int palette(struct dos_regs *r)
{
    u16 i,n=r->cx,first=r->bx,o=r->dx;
    u8 p[3];
    switch(LO(r->ax)){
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
int dos_vga_interrupt(struct dos_regs *r)
{
    u8 ah=HI(r->ax),al=LO(r->ax);
    if(!enabled)return 0;
    if(!ah){
        if(al==0x13||al==0x93){
            if(start(al)<0)return -1;
            return success(r);
        }
        if(al==3||al==0x83){
            if(locked){
                if(restore())return -1;
                return success(r);
            }
            r->ax=3;return 0;
        }
        /* Existing ANSI mode 02h is allowed only outside VGA mode. */
        if(!active&&al==2)return 0;
        return reject(r);
    }
    /* VGA detection is often performed before setting a mode. */
    if(ah==0x1a&&al==0)return forward(r);
    if(!active)return 0;
    switch(ah){
    case 0x0f: /* Query real mode, columns, page. */
    case 0x1a: /* VGA display combination query. */
        if(ah==0x1a&&al!=0)return reject(r);
        return forward(r);
    case 0x0c:case 0x0d: /* Pixel write/read. Mode 13h: page 0. */
        if(HI(r->bx)||r->cx>=320||r->dx>=200)return reject(r);
        return forward(r);
    case 0x02:case 0x03:case 0x0e: /* Cursor and BIOS teletype. */
        if(HI(r->bx))return reject(r);
        if(ah==2&&(HI(r->dx)>=25||LO(r->dx)>=40))return reject(r);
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
    if(active&&isatty(fd)){
        const u8 *p=data;u16 i;
        for(i=0;i<n;i++)bios(0x0e00|p[i],15,0,0);
        return n;
    }
    if(fd==1)return dos_console_write(data,n);
    return write(fd,data,n);
}
