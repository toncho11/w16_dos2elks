/* dos2elks executable
*/
#include "dos.h"
#include "vga.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

static void usage(void)
{
    fputs("dos2elks v2.0 experimental\n"
          "usage: dos2elks [--backend=w16|kernel] [--arena-kb N] [--trace] [--vga] [--raw-keyboard] [--check] [--] PROGRAM.COM|EXE [args...]\n"
          "       dos2elks --help\n",stderr);
}
static void protect_hooks(void)
{
    /* Native signals cannot safely run a C handler on an arbitrary guest
     * SS/DS. SIGKILL and faults are still NOT safe with global IVT hooks. */
    signal(SIGHUP,SIG_IGN);signal(SIGINT,SIG_IGN);signal(SIGQUIT,SIG_IGN);
    signal(SIGTERM,SIG_IGN);signal(SIGPIPE,SIG_IGN);
#ifdef SIGTSTP
    signal(SIGTSTP,SIG_IGN);
#endif
#ifdef SIGALRM
    signal(SIGALRM,SIG_IGN);
#endif
#ifdef SIGUSR1
    signal(SIGUSR1,SIG_IGN);
#endif
#ifdef SIGUSR2
    signal(SIGUSR2,SIG_IGN);
#endif
}
int main(int argc,char **argv)
{
    struct dos_image im;const char *why;const struct dos_backend *backend=&backend_w16;
    int i,check=0,vga=-1,raw=0,rc=125;u16 kb=128;
    for(i=1;i<argc;i++){
        if(!strcmp(argv[i],"--")){i++;break;}
        if(!strcmp(argv[i],"--help")){usage();return 0;}
        if(!strcmp(argv[i],"--trace")){dos_trace=1;continue;}
        if(!strcmp(argv[i],"--vga")){vga=1;continue;}
        if(!strcmp(argv[i],"--raw-keyboard")){raw=1;continue;}
        if(!strcmp(argv[i],"--check")){check=1;continue;}
        if(!strcmp(argv[i],"--backend=w16")){backend=&backend_w16;continue;}
        if(!strcmp(argv[i],"--backend=kernel")){backend=&backend_kernel;continue;}
        if(!strcmp(argv[i],"--arena-kb")){
            char *end;long v;
            if(++i==argc){usage();return 2;}
            v=strtol(argv[i],&end,10);if(*end||v<16||v>608){usage();return 2;}kb=(u16)v;continue;
        }
        if(argv[i][0]=='-'){usage();return 2;}break;
    }
    if(i==argc){usage();return 2;}

	/* Enable VGA by default for the W16 backend only. */
	if(vga<0)vga=(backend==&backend_w16);

	if(vga&&backend!=&backend_w16){
		fputs("dos2elks: --vga requires the w16 backend\n",stderr);
		return 2;
	}
#ifndef W16_HOST
    if(check&&!backend_w16.available()){
        fputs("dos2elks: native loader requires real-mode ELKS even for --check\n",stderr);
        return 2;
    }
#endif
    if(!check&&!backend->available()){
        fprintf(stderr,"dos2elks: backend '%s' unavailable (kernel stub, host build, or protected mode)\n",backend->name);
        return 2;
    }
    if(dos_load(argv[i],argc-i-1,argv+i+1,kb,&im,&why)){
        fprintf(stderr,"dos2elks: %s: %s\n",argv[i],why);return 1;
    }
    if(check||dos_trace){
        fprintf(stderr,"%s: %s PSP=%04x env=%04x CS:IP=%04x:%04x SS:SP=%04x:%04x %u paras\n",
            argv[i],im.mz?"MZ":"COM",im.psp,im.env,im.regs[1],im.regs[0],im.regs[2],im.regs[3],dos_mem_size(im.psp));
    }
    if(check){dos_mem_release();return 0;}
    protect_hooks();
    if(dos_console_open()){fputs("dos2elks: cannot set terminal mode\n",stderr);goto end;}
    dos_services_init(im.psp);
    if(backend->open(&im)){fputs("dos2elks: cannot acquire interrupt router (another W16/DOS task?)\n",stderr);goto services;}
    if(vga)dos_vga_enable();
    if(raw){
        int k=dos_vga_raw_open();
        if(k==-2)goto video_close;
        if(k)fputs("dos2elks: raw keyboard unavailable; using terminal input\n",stderr);
    }
    rc=backend->run(&im);
video_close:
    if(dos_vga_close())rc=125;
    if(dos_vga_error()){
        if(dos_vga_active()){
            const char *why=dos_vga_error();
            dos_output(2,"dos2elks: ",10);
            dos_output(2,why,(u16)strlen(why));
            dos_output(2,"\r\n",2);
        }else fprintf(stderr,"dos2elks: %s\n",dos_vga_error());
    }
    backend->close(); /* MUST precede guest memory free and native process exit */
services:
    dos_services_close();dos_console_close();
end:
    dos_mem_release();return rc;
}
