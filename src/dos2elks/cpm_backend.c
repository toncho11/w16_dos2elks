/* CP/M native backend: reuse W16's original far stack switch and IRET
 * frame, with a separate user-space INT E0h IVT gate. No kernel changes. */
#include "cpm.h"
#include <stdio.h>
#include <unistd.h>
#ifndef W16_HOST
extern int W16_CDECL w16_is_pm(void);
extern void W16_CDECL w16_thunk_done(void);
extern u16 W16_CDECL w16_start16(const u16 *);
extern int W16_CDECL cpm_hooks_install(u16 base,u16 end);
extern int W16_CDECL cpm_hooks_remove(void);
int opt_metrics;
u32 w16_t0;
u32 now_ms(void){return 0;}
int cpm_backend_available(void){return !w16_is_pm();}
int cpm_backend_run(const struct cpm_image *im)
{
    int rc;
    if(!cpm_backend_available()||w16_thunk_init())return 125;
    if(cpm_hooks_install(im->arena,im->end)){w16_thunk_done();return 125;}
    rc=w16_start16(im->regs)&255;
    if(cpm_hooks_remove()){
        fputs("cpm2elks: INT E0h vector ownership changed; staying resident\n",stderr);
        while(cpm_hooks_remove())sleep(1);
    }
    w16_thunk_done();return rc;
}
/* W16 pushes AX BX CX DX SI DI ES DS BP IP CS FLAGS, then switches to
 * the loader's stack. The symbol name is inherited from thunk.S. */
void W16_CDECL w16_int21_dispatch(void)
{
    struct dos_regs r;
    u16 ss=w16_app_ss,sp=w16_app_sp;int status;
    cpm_frame_ss=ss;cpm_frame_sp=sp;
    if(!cpm_range(ss,sp,24)){cpm_frame_ss=0;w16_exit16(125);return;}
    r.ax=rd16(ss,sp);r.bx=rd16(ss,sp+2);r.cx=rd16(ss,sp+4);r.dx=rd16(ss,sp+6);
    r.si=rd16(ss,sp+8);r.di=rd16(ss,sp+10);r.es=rd16(ss,sp+12);r.ds=rd16(ss,sp+14);
    r.bp=rd16(ss,sp+16);r.ip=rd16(ss,sp+18);r.cs=rd16(ss,sp+20);r.flags=rd16(ss,sp+22);
    status=cpm_interrupt(&r);
    if(status>=0){cpm_frame_ss=0;w16_exit16((u16)status);return;}
    wr16(ss,sp,r.ax);wr16(ss,sp+2,r.bx);wr16(ss,sp+4,r.cx);wr16(ss,sp+6,r.dx);
    wr16(ss,sp+8,r.si);wr16(ss,sp+10,r.di);wr16(ss,sp+12,r.es);wr16(ss,sp+14,r.ds);
    wr16(ss,sp+16,r.bp);wr16(ss,sp+18,r.ip);wr16(ss,sp+20,r.cs);wr16(ss,sp+22,r.flags);
    cpm_frame_ss=0;
}
u32 W16_CDECL w16_api_dispatch(u16 index){(void)index;w16_exit16(125);return 0;}
#else
int cpm_backend_available(void){return 0;}
int cpm_backend_run(const struct cpm_image *im){(void)im;return 125;}
#endif
