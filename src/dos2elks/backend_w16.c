/* Native real-mode backend. Reuse W16 mem.c, thunk.S and int21.c.
 * The local int21-route-dos.S is compiled in DOS-only range mode; BIOS gates share
 * the same physical-arena test (bios_hooks.S). 
 */
#include "dos.h"
#include <stdio.h>
#include <unistd.h>
#ifndef W16_HOST
#include "../int21.h"
extern int W16_CDECL w16_is_pm(void);
extern void W16_CDECL w16_thunk_done(void);
extern u16 W16_CDECL w16_start16(const u16 *);
extern int W16_CDECL dos_hooks_install(void);
extern int W16_CDECL dos_range_set(u16 lo,u16 hi);
extern int W16_CDECL dos_hooks_remove(void);
extern u16 W16_CDECL dos_take_vector(void);
static int thunk_live,router_live,hooks_live,range_live;

/* W16's mem.c has optional metrics logging; no GUI is linked. */
int opt_metrics;
u32 w16_t0;
u32 now_ms(void)
{
    /* No timing instrumentation in the native DOS target. */
    return 0;
}
static int available(void){return !w16_is_pm();}
static void close_backend(void)
{
    /* A foreign vector owner may still chain to our code. Do NOT exit or
     * free memory in this case. Match upstream W16's resident-owner rule. */
    if(hooks_live){
        if(dos_hooks_remove()){
            fputs("dos2elks: BIOS vector ownership changed; staying resident\n",stderr);
            while(dos_hooks_remove())sleep(1);
        }
        hooks_live=0;
    }
    if(router_live){
        int rc=int21_router_close();
        if(rc){fputs("dos2elks: INT21 router still owned/in use; staying resident\n",stderr);
            while(rc){sleep(1);rc=int21_router_close();}}
        router_live=0;
    }
    if(range_live){dos_range_set(0,0);range_live=0;}
    if(thunk_live){w16_thunk_done();thunk_live=0;}
}
static int open_backend(const struct dos_image *im)
{
    u16 lo,hi;
    if(!available()||dos_mem_bounds(&lo,&hi))return -1;
    if(w16_thunk_init())return -1;
    thunk_live=1;
    if(dos_range_set(lo,hi))goto fail;
    range_live=1;
    if(int21_router_open(im->regs[2]))goto fail;
    router_live=1;
    if(dos_hooks_install())goto fail;
    hooks_live=1;return 0;
fail:
    close_backend();return -1;
}
static int run_backend(const struct dos_image *im){return w16_start16(im->regs)&255;}

/* Called by the upstream common INT entry after it switches to loader SS/DS.
 * Edit the interrupt's actual IRET frame, not a second PUSHF copy. */
void W16_CDECL w16_int21_dispatch(void)
{
    struct dos_regs r;
    u16 ss=w16_app_ss,sp=w16_app_sp,vector=dos_take_vector(),words[12];unsigned i;int status;
    dos_frame_ss=ss;dos_frame_sp=sp;
    /* Assembly guards the whole physical allocation. Verify one logical
     * owned block as well, including the near context helper's scratch. */
    if(sp<2||!dos_guest_range(ss,(u16)(sp-2),26)){
        dos_frame_ss=0;w16_exit16(125);return;
    }
    for(i=0;i<12;i++)words[i]=rd16(ss,(u16)(sp+i*2));
    r.ax=words[0];r.bx=words[1];r.cx=words[2];r.dx=words[3];r.si=words[4];r.di=words[5];
    r.es=words[6];r.ds=words[7];r.bp=words[8];r.ip=words[9];r.cs=words[10];r.flags=words[11];
    status=dos_interrupt(vector,&r);
    if(status>=0){dos_frame_ss=0;w16_exit16((u16)status);return;}
    words[0]=r.ax;words[1]=r.bx;words[2]=r.cx;words[3]=r.dx;words[4]=r.si;words[5]=r.di;
    words[6]=r.es;words[7]=r.ds;words[8]=r.bp;words[9]=r.ip;words[10]=r.cs;words[11]=r.flags;
    for(i=0;i<12;i++)wr16(ss,(u16)(sp+i*2),words[i]);
    dos_frame_ss=0;
}
/* Parent thunk.S also exports Windows API stubs; no NE/Win16 imports in
 * dos2elks. An unexpected call terminates through the normal unwind. */
u32 W16_CDECL w16_api_dispatch(u16 index){(void)index;w16_exit16(125);return 0;}
#else
static int available(void){return 0;}
static int open_backend(const struct dos_image *im){(void)im;return -1;}
static int run_backend(const struct dos_image *im){(void)im;return 125;}
static void close_backend(void){}
#endif
const struct dos_backend backend_w16={"w16",available,open_backend,run_backend,close_backend};
