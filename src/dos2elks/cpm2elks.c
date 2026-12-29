/* Native CP/M-86 1.x command compatibility for ELKS; no Z80/8080 CPU
 * emulator, DOS PSP, or kernel modifications. */
#include "cpm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
static void usage(void)
{
    fputs("cpm2elks v0.1 experimental CP/M-86\n"
          "usage: cpm2elks [--check] [--trace] [--arena-kb N] [--] PROGRAM.CMD [args...]\n",stderr);
}
static void protect(void)
{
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
    struct cpm_image im;const char *why;u16 kb=128;int i,check=0,rc=125;
    for(i=1;i<argc;i++){
        if(!strcmp(argv[i],"--help")){usage();return 0;}
        if(!strcmp(argv[i],"--")){i++;break;}
        if(!strcmp(argv[i],"--check")){check=1;continue;}
        if(!strcmp(argv[i],"--trace")){cpm_trace=1;continue;}
        if(!strcmp(argv[i],"--arena-kb")){
            char *end;long v;
            if(++i==argc){usage();return 2;}
            v=strtol(argv[i],&end,10);if(*end||v<16||v>608){usage();return 2;}kb=(u16)v;continue;
        }
        if(argv[i][0]=='-'){usage();return 2;}break;
    }
    if(i==argc){usage();return 2;}
#ifndef W16_HOST
    if(!cpm_backend_available()){fputs("cpm2elks: real-mode ELKS required\n",stderr);return 2;}
#else
    if(!check){fputs("cpm2elks: host build cannot execute guest instructions\n",stderr);return 2;}
#endif
    if(cpm_load(argv[i],argc-i-1,argv+i+1,kb,&im,&why)){
        fprintf(stderr,"cpm2elks: %s: %s\n",argv[i],why);return 1;
    }
    if(check||cpm_trace)
        fprintf(stderr,"%s: CP/M-86 %s base=%04x CS:IP=%04x:%04x SS:SP=%04x:%04x arena=%u paras\n",
            argv[i],im.model80?"8080 model (8086 code)":"segmented",im.base,
            im.regs[1],im.regs[0],im.regs[2],im.regs[3],im.end-im.arena);
    if(check){cpm_mem_close();return 0;}
    protect();cpm_init(&im);
    if(dos_console_open()){fputs("cpm2elks: terminal setup failed\n",stderr);goto end;}
    rc=cpm_backend_run(&im);
    dos_console_close();
end:
    cpm_files_reset();cpm_mem_close();return rc;
}
