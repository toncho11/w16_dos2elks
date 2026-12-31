/* Native DOS personality
 * Unsupported operations fail visibly rather than pretending success. 
 */
#include "dos.h"
#include "vga.h"
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>
#include <errno.h>
#include <sys/stat.h>
#define LO(x) ((u8)(x))
#define HI(x) ((u8)((x)>>8))
#define ALSET(r,v) ((r)->ax=((r)->ax&0xff00u)|(u8)(v))
#define FLAG(r,f,on) ((r)->flags=(on)?((r)->flags|(f)):((r)->flags&~(f)))
static u16 dta_seg,dta_off;
static u8 break_check;
static u8 std_open[3];
static u16 text_cells[80*25];
static struct {u16 off,seg;u8 vec,used;} vectors[16];
u16 dos_frame_ss,dos_frame_sp;
int dos_trace;

void dos_services_init(u16 psp)
{
    dta_seg=psp;dta_off=0x80;break_check=0;
    memset(vectors,0,sizeof(vectors));memset(std_open,1,sizeof(std_open));
    files_reset_dos_error();dos_text_init(text_cells);
}
void dos_services_close(void){dos_text_init(0);dos_find_close();files_shutdown();}
static void error(struct dos_regs *r,u16 e)
{
    r->ax=e;FLAG(r,DOS_CF,1);files_record_dos_error(e,2);
}
static u16 native_error(void)
{
    switch(errno){case ENOENT:return 2;case ENOTDIR:return 3;case EACCES:case EPERM:return 5;
    case EBADF:return 6;case ENOMEM:return 8;case ENOSPC:return 112;default:return 31;}
}
static u16 std_transfer(u16 handle,u16 s,u16 off,u16 n,int writing,u16 *done)
{
    u8 b[128];u16 k,j;int rc;
    *done=0;
    if(handle>2||!std_open[handle]||(writing?!handle:handle!=0))return 6;
    if(n&&!dos_guest_range(s,off,n))return 87;
    while(*done<n){
        k=(u16)(n-*done)>(u16)sizeof(b)?(u16)sizeof(b):(u16)(n-*done);
        if(writing){
            fcopy_in(b,s,off+*done,k);
            rc=dos_output(handle,b,k);
        }else{
            for(j=0;j<k;j++){if(!dos_char(!*done&&!j,1,&b[j]))break;}
            rc=j;if(rc>0)fcopy_out(s,off+*done,b,(u16)rc);
        }
        if(rc<0)return *done?0:native_error();
        if(!rc)break;
        *done+=(u16)rc;
        if((u16)rc<k)break;
    }
    return 0;
}
static void psp_jft(u16 h,u8 v)
{
    if(h<20&&dos_guest_range(dos_psp,0x18+h,1))wr8(dos_psp,0x18+h,v);
}
static int filename(u16 s,u16 o)
{
    char name[DOS_PATH];return !dos_guest_string(name,s,o,sizeof(name));
}
/* AH=29h parses a command-tail token, not a path and not a file open.
 * Keep all writes transactional and never wrap a guest's 16-bit offset. */
static int fcb_char(u16 seg,u32 pos)
{
    if(pos>0xffffUL||!dos_guest_range(seg,(u16)pos,1))return -1;
    return rd8(seg,(u16)pos);
}
static int fcb_separator(int c)
{
    return (c>=0&&c<=32)||c==';'||c==','||c=='='||c=='+';
}
static int fcb_end(int c)
{
    return fcb_separator(c)||c==':'||c=='/'||c=='\\'||c=='"'||
           c=='['||c==']'||c=='<'||c=='>'||c=='|'||c==127;
}
static u8 fcb_upper(int c){return c>='a'&&c<='z'?(u8)(c-'a'+'A'):(u8)c;}
static void parse_fcb(struct dos_regs *r,u8 flags)
{
    u8 fcb[16],field,wild=0,invalid=0;
    u32 pos=r->si;int c,next;unsigned n;
    if(dos_guest_read(fcb,r->es,r->di,sizeof(fcb)))goto fail;
    c=fcb_char(r->ds,pos);
    /* Skip optional leading command separators, including spaces/tabs. */
    if(flags&1)while(c==' '||c==9||c==';'||c==','||c=='='||c=='+')
        c=fcb_char(r->ds,++pos);
    while(c==' '||c==9)c=fcb_char(r->ds,++pos);
    if(c<0)goto fail;
    next=fcb_end(c)?0:fcb_char(r->ds,pos+1);
    if(next==':'){
        fcb[0]=(u8)(fcb_upper(c)-'A'+1);
        if(fcb[0]!=3)invalid=1;
        pos+=2;c=fcb_char(r->ds,pos);
    }else if(!(flags&2))fcb[0]=0;
    for(field=0;field<2;field++){
        unsigned start=field?9:1,len=field?3:8;
        if(field&&c=='.'){c=fcb_char(r->ds,++pos);
            /* Explicit dot with no extension means clear it. */
            memset(fcb+start,' ',len);
        }else if(field||c=='.'||fcb_end(c)){
            if(!(flags&(field?8:4)))memset(fcb+start,' ',len);
            continue;
        }
        if(c<0)goto fail;
        memset(fcb+start,' ',len);
        n=0;
        while(c>=0&&c!='.'&&!fcb_end(c)){
            if(c=='*'){
                wild=1;while(n<len)fcb[start+n++]='?';
            }else{
                if(c=='?')wild=1;
                if(n<len)fcb[start+n++]=fcb_upper(c);
            }
            c=fcb_char(r->ds,++pos);
        }
        if(c<0)goto fail;
    }
    if(c<0||pos>0xffffUL)goto fail;
    r->si=(u16)pos;
    memset(fcb+12,0,4); /* current block and record size */
    dos_guest_write(r->es,r->di,fcb,sizeof(fcb));
    ALSET(r,invalid?0xff:wild);
    return;
fail:
    ALSET(r,0xff);
}
static int console_input(struct dos_regs *r,u8 ah)
{
    u8 c,b,max,n=0;
    u16 s=r->ds,o=r->dx;
    switch(ah){
    case 1:case 7:case 8:
        if(!std_open[0]||!dos_char(1,1,&c)){ALSET(r,0);return -1;}
        if(ah==1&&std_open[1])dos_output(1,&c,1);
        ALSET(r,c);return -1;
    case 6:
        if(LO(r->dx)==0xff){
            b=std_open[0]&&dos_char(0,1,&c);
            FLAG(r,DOS_ZF,!b);ALSET(r,b?c:0);
        }else{c=LO(r->dx);if(std_open[1])dos_output(1,&c,1);ALSET(r,c);}
        return -1;
    case 0x0b:
        ALSET(r,std_open[0]&&dos_char(0,0,&c)?0xff:0);return -1;
    case 0x0a:
        if(!dos_guest_range(s,o,2)){error(r,87);return -1;}
        max=rd8(s,o);
        if(!max){wr8(s,o+1,0);return -1;}
        if(!dos_guest_range(s,o,(u16)max+2)){error(r,87);return -1;}
        /* Count excludes CR; max includes it. Never overrun DOS buffer. */
        while(std_open[0]&&dos_char(1,1,&c)){
            if(c==13){if(std_open[1])dos_output(1,"\r\n",2);break;}
            if(c==8){if(n){--n;if(std_open[1])dos_output(1,"\b \b",3);}continue;}
            if(!c){dos_char(1,1,&b);continue;}
            if(n<max-1){wr8(s,o+2+n,c);++n;if(std_open[1])dos_output(1,&c,1);}
        }
        wr8(s,o+1,n);wr8(s,o+2+n,13);return -1;
    default:error(r,1);return -1;
    }
}
static int int21(struct dos_regs *r)
{
    u8 ah=HI(r->ax),al=LO(r->ax),c;u16 e=0,n,v,largest;
    u32 pos;int i;struct timeval tv;time_t t;struct tm *tm;
    FLAG(r,DOS_CF,0);
    switch(ah){
    case 0x00:return 0;
    case 0x4c:return al;
    case 0x01:case 0x06:case 0x07:case 0x08:case 0x0a:case 0x0b:
        return console_input(r,ah);
    case 0x02:
        c=LO(r->dx);if(std_open[1])dos_output(1,&c,1);ALSET(r,c);break;
    case 0x09: /* $-terminated stdout string (original dos2elks) */
        if(!std_open[1]){e=6;break;}
        for(pos=0;pos<=65535UL-r->dx;pos++){
            if(!dos_guest_range(r->ds,(u16)(r->dx+pos),1)){e=87;break;}
            c=rd8(r->ds,(u16)(r->dx+pos));if(c=='$')break;
            if(dos_output(1,&c,1)!=1){e=native_error();break;}
        }
        if(pos>65535UL-r->dx)e=87;
        ALSET(r,'$');break;
    case 0x0c:
        dos_key_flush();
        if(al==1||al==6||al==7||al==8||al==0x0a)return console_input(r,al);
        break;
    case 0x0d:sync();break;
    case 0x0e:ALSET(r,3);break; /* C: only; limit is drive index+1 */
    case 0x19:ALSET(r,2);break;
    case 0x1a:
        if(!dos_guest_range(r->ds,r->dx,43)){e=87;break;}
        dta_seg=r->ds;dta_off=r->dx;break;
    case 0x2f:r->es=dta_seg;r->bx=dta_off;break;
    case 0x25: /* shadow only; no physical guest IRQ handlers */
        for(i=0;i<16&&vectors[i].used&&vectors[i].vec!=al;i++);
        if(i==16){e=8;break;}
        vectors[i].used=1;vectors[i].vec=al;vectors[i].off=r->dx;vectors[i].seg=r->ds;break;
    case 0x35:
        for(i=0;i<16&&vectors[i].used&&vectors[i].vec!=al;i++);
        r->bx=i<16&&vectors[i].used?vectors[i].off:0;
        r->es=i<16&&vectors[i].used?vectors[i].seg:0;break;
    case 0x29:parse_fcb(r,al);break;
    case 0x2a:case 0x2c:
        gettimeofday(&tv,0);t=(time_t)tv.tv_sec;tm=localtime(&t);
        if(!tm){e=1;break;}
        if(ah==0x2a){r->cx=tm->tm_year+1900;r->dx=((u16)(tm->tm_mon+1)<<8)|tm->tm_mday;ALSET(r,tm->tm_wday);}
        else{r->cx=((u16)tm->tm_hour<<8)|tm->tm_min;r->dx=((u16)tm->tm_sec<<8)|(u16)(tv.tv_usec/10000);}
        break;
    case 0x30:r->ax=0x1e03;r->bx=r->cx=0;break; /* DOS 3.30 subset */
    case 0x33:
        if(al==0)r->dx=(r->dx&0xff00u)|break_check;
        else if(al==1)break_check=LO(r->dx)!=0;
        else e=1;
        break;
    case 0x36:
        if(dos_disk_space(LO(r->dx),&r->ax,&r->bx,&r->cx,&r->dx))r->ax=0xffff;
        break;
    case 0x39:case 0x3a:e=dos_file_dir(r->ds,r->dx,ah==0x39);break;
    case 0x3b:
        e=filename(r->ds,r->dx)?files_chdir(r->ds,r->dx):87;break;
    case 0x3c:case 0x3d:case 0x5b:
        e=dos_file_open(r->ds,r->dx,ah==0x3d?al:r->cx,ah==0x3d?0:ah==0x5b?2:1,&v);
        if(!e){r->ax=v;psp_jft(v,(u8)v);}break;
    case 0x3e:
        if(r->bx<3){if(!std_open[r->bx])e=6;else std_open[r->bx]=0;}
        else e=files_close(r->bx);
        if(!e)psp_jft(r->bx,0xff);
        break;
    case 0x3f:case 0x40:
        if(r->cx&&!dos_guest_range(r->ds,r->dx,r->cx)){e=87;break;}
        if(r->bx<3)e=std_transfer(r->bx,r->ds,r->dx,r->cx,ah==0x40,&n);
        else e=dos_file_transfer(r->bx,r->ds,r->dx,r->cx,ah==0x40,&n);
        if(!e)r->ax=n;
        break;
    case 0x41:e=filename(r->ds,r->dx)?files_unlink(r->ds,r->dx):87;break;
    case 0x42:
        e=files_seek(r->bx,(i32)(((u32)r->cx<<16)|r->dx),al,&pos);
        if(!e){r->ax=(u16)pos;r->dx=(u16)(pos>>16);}break;
    case 0x43:
        v=r->cx;e=filename(r->ds,r->dx)?files_attributes(r->ds,r->dx,al,&v):87;
        if(!e&&!al)r->cx=v;
        break;
    case 0x44:
        if(al!=0){e=1;break;}
        if(r->bx<3){
            if(!std_open[r->bx]){e=6;break;}
            r->dx=isatty(r->bx)?(r->bx?0x82:0x81):2;
        }else e=files_device_info(r->bx,&r->dx);
        break;
    case 0x45:case 0x46:
        if(r->bx<3&&!std_open[r->bx]){e=6;break;}
        e=dos_file_dup(r->bx,r->cx,ah==0x46,&v);if(!e){r->ax=v;psp_jft(v,(u8)v);}break;
    case 0x47:
        e=dos_guest_range(r->ds,r->si,64)?files_getcwd(LO(r->dx),r->ds,r->si):87;
        if(!e)r->ax=0x0100;
        break;
    case 0x48:
        e=dos_mem_alloc(r->bx,&v,&largest);if(e)r->bx=largest;else r->ax=v;break;
    case 0x49:e=dos_mem_free(r->es);break;
    case 0x4a:
        largest=0;e=dos_mem_resize(r->es,r->bx,&largest);if(e==8)r->bx=largest;break;
    case 0x4e:case 0x4f:e=dos_find(r->ds,r->dx,r->cx,dta_seg,dta_off,ah==0x4e);break;
    case 0x51:case 0x62:r->bx=dos_psp;break;
    case 0x56:
        e=filename(r->ds,r->dx)&&filename(r->es,r->di)?files_rename(r->ds,r->dx,r->es,r->di):87;break;
    case 0x57:
        if(al)e=1;else e=dos_file_stamp(r->bx,&r->dx,&r->cx);
        break;
    case 0x59:r->ax=files_extended_error(&r->bx,&r->cx);break;
    case 0x68:
        if(r->bx<3){if(!std_open[r->bx])e=6;}else e=files_device_info(r->bx,&v);
        if(!e)sync();
        break;
    default:e=1;if(dos_trace&&!dos_vga_active())fprintf(stderr,"dos2elks: unsupported INT 21 AH=%02x\n",ah);break;
    }
    if(e)error(r,e);
    return -1;
}
int dos_interrupt(u16 vector,struct dos_regs *r)
{
    u16 key;u8 ah=HI(r->ax);time_t t;struct tm *tm;struct timeval tv;u32 ticks,sec;
    if(dos_trace&&!dos_vga_active())fprintf(stderr,"dos2elks: INT %02x AX=%04x\n",vector,r->ax);
    switch(vector){
    case 0x20:return 0;
    case 0x21:return int21(r);
    case 0x10:{
        int v=dos_vga_interrupt(r);
        if(v<0)return 125;
        if(!v)dos_video(r);
        break;
    }
    case 0x16:
        switch(ah){
        case 0:case 0x10:r->ax=dos_key(1,1,&key)?key:0;break;
        case 1:case 0x11:
            if(dos_key(0,0,&key)){r->ax=key;FLAG(r,DOS_ZF,0);}
            else FLAG(r,DOS_ZF,1);
            break;
        case 2:case 0x12:
            /* A terminal cannot report physical modifier state. Infer Alt
             * from a queued, non-consuming extended Alt-letter event.
             * Report it until that key is consumed, not as a latched key. */
            r->ax=0;
            if(dos_key(0,0,&key)&&!(key&0xff)&&
               ((key>=0x1000&&key<=0x1900)||
                (key>=0x1e00&&key<=0x2600)||
                (key>=0x2c00&&key<=0x3200)))
                r->ax=ah==0x12?0x0208:0x0008;
            break;
        default:break;
        }break;
    case 0x1a:
        if(ah==0){
            gettimeofday(&tv,0);t=(time_t)tv.tv_sec;tm=localtime(&t);
            if(!tm){FLAG(r,DOS_CF,1);break;}
            sec=(u32)tm->tm_hour*3600UL+(u32)tm->tm_min*60+tm->tm_sec;
            ticks=(sec*182UL)/10+(u32)(tv.tv_usec/54945L);
            r->cx=(u16)(ticks>>16);r->dx=(u16)ticks;ALSET(r,0);FLAG(r,DOS_CF,0);
        }else FLAG(r,DOS_CF,1);
        break;
    case 0x2f:
        if(r->ax==0x1680){
            /* The thunk has switched to the loader stack and enabled IF.
             * Yield for a short interval rather than executing guest HLT.
             * Host tests are deterministic and never need to sleep. */
#ifndef W16_HOST
            (void)usleep(10000UL);
#endif
            ALSET(r,0); /* multiplex idle request accepted */
        } /* only 1680h is dispatched here by the native mux gate */
        break;
    case 0x33:
        /* No guest mouse driver. A program that inspects the IVT directly
         * may still see our gate and poll. Report no buttons/motion and
         * ignore display/range requests; always preserve FLAGS. */
        switch(r->ax){
        case 0x0000:case 0x0021: /* reset / software reset */
            r->ax=r->bx=0;break;
        case 0x0003: /* position / buttons */
            r->bx=r->cx=r->dx=0;break;
        case 0x0005:case 0x0006: /* press/release counts */
            r->ax=r->bx=r->cx=r->dx=0;break;
        case 0x000b:r->cx=r->dx=0;break; /* motion counters */
        case 0x0015:r->bx=0;break; /* no driver-state buffer */
        case 0x0024:r->bx=r->cx=0;break; /* driver version/type */
        default:break; /* no real mouse hardware, callbacks or ISR hooks */
        }
        break;
    default:error(r,1);break;
    }
    return -1;
}
