/* One non-consuming key buffer for DOS and BIOS, with ZF for polling.
 * No IRQ1 hook: ELKS retains physical keyboard ownership. 
 */
#include "dos.h"
#include "raw_keyboard.h"
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <termios.h>
#include <sys/select.h>
#include <sys/time.h>
static struct termios saved;
static int tty_saved,menu_keys,raw_input;
static int pending,extended,pushed=-1;
static u16 menu_letter;
static u16 keybuf;
static u8 row,col;
static u16 *text;
static void text_fill(u16 first,u16 count,u16 cell)
{
    if(text)while(count--)text[first++]=cell;
}
void dos_text_init(u16 *cells)
{
    text=cells;row=col=0;text_fill(0,2000,0x0720);
}
u16 dos_text_cursor(void){return ((u16)row<<8)|col;}
static void next_row(void)
{
    if(row<24){row++;return;}
    if(text){memmove(text,text+80,1920*sizeof(*text));text_fill(1920,80,0x0720);}
}

static int byte_read(int block,int millis,u8 *c)
{
    int n;fd_set set;struct timeval t;
    if(!block){
        FD_ZERO(&set);FD_SET(0,&set);t.tv_sec=0;t.tv_usec=(long)millis*1000;
        if(select(1,&set,0,0,&t)<=0)return 0;
    }
    do{n=read(0,c,1);}while(n<0&&errno==EINTR);
    return n==1;
}
int dos_console_open(void)
{
    struct termios t;const char *mode=getenv("DOS2ELKS_MENU_KEYS");
    menu_keys=mode&&mode[0]=='1'&&!mode[1];
    raw_input=0;raw_keyboard_reset();
    row=col=0;pending=extended=0;pushed=-1;menu_letter=0;tty_saved=0;
    if(!isatty(0))return 0;
    if(tcgetattr(0,&saved))return -1;
    t=saved;t.c_lflag&=~(ECHO|ICANON|ISIG|IEXTEN);
    t.c_iflag&=~(ICRNL|INLCR|IGNCR|IXON|IXOFF|ISTRIP|PARMRK|INPCK|IGNPAR|BRKINT|IGNBRK);
    t.c_cc[VMIN]=1;t.c_cc[VTIME]=0;
    if(tcsetattr(0,TCSANOW,&t))return -1;
    tty_saved=1;return 0;
}
void dos_console_close(void)
{
    if(tty_saved)tcsetattr(0,TCSANOW,&saved);
    tty_saved=0;dos_console_raw_set(0);
}
static u8 scancode(u8 c)
{
    static const char keys[]="1234567890-=qwertyuiop[]asdfghjkl;'`\\zxcvbnm,./";
    static const u8 scans[]={2,3,4,5,6,7,8,9,10,11,12,13,16,17,18,19,20,21,22,23,24,25,26,27,
        30,31,32,33,34,35,36,37,38,39,40,41,43,44,45,46,47,48,49,50,51,52,53};
    const char *p;
    if(c==13||c==10)return 0x1c;
    if(c==8||c==127)return 0x0e;
    if(c==9)return 0x0f;
    if(c==27)return 1;
    if(c==' ')return 0x39;
    if(c>=1&&c<=26)c+='a'-1;
    if(c>='A'&&c<='Z')c+='a'-'A';
    if(c&&(p=strchr(keys,c))!=0)return scans[p-keys];
    return 0;
}
static u8 arrow(u8 c)
{
    switch(c){case 'A':return 0x48;case 'B':return 0x50;case 'C':return 0x4d;case 'D':return 0x4b;
    case 'H':return 0x47;case 'F':return 0x4f;default:return 0;}
}
static u8 tilde(unsigned n)
{
    switch(n){case 1:case 7:return 0x47;case 2:return 0x52;case 3:return 0x53;case 4:case 8:return 0x4f;
    case 5:return 0x49;case 6:return 0x51;case 11:return 0x3b;case 12:return 0x3c;case 13:return 0x3d;
    case 14:return 0x3e;case 15:return 0x3f;case 17:return 0x40;case 18:return 0x41;case 19:return 0x42;
    case 20:return 0x43;case 21:return 0x44;case 23:return 0x85;case 24:return 0x86;default:return 0;}
}
/* ELKS's scan-code keyboard driver sends F1..F12 as ESC a..l,
 * and Alt+A..Z as ESC A..Z (uppercase even for unshifted letters).
 * Decode the distinct representations without aliasing Alt+F to F6.
 * ESC O is also the ANSI SS3 prefix; give complete, recognized SS3
 * keys precedence and treat a standalone ESC O as Alt+O. */
static int new_key(int block,u16 *out)
{
    u8 c,b,s=0,alt=0;unsigned n;
    if(menu_letter){*out=menu_letter;menu_letter=0;return 1;}
    if(pushed>=0){c=(u8)pushed;pushed=-1;}
    else if(!byte_read(block,0,&c))return 0;
    if(c==27&&tty_saved&&byte_read(0,30,&b)){
        if(b>='a'&&b<='l')s=b<='j'?(u8)(0x3b+b-'a'):(u8)(0x85+b-'k');
        else if(b=='O'){
            /* SS3 arrows/F1-F4 must not become Alt+O. If a third
             * byte is not a recognized SS3 key, preserve it. */
            if(byte_read(0,30,&b)){
                s=arrow(b);
                if(!s&&b>='P'&&b<='S')s=0x3b+b-'P';
                if(!s){pushed=b;alt='O';s=scancode(alt);}
            }else{alt='O';s=scancode(alt);}
        }else if(b=='['){
            if(byte_read(0,30,&b)){
                s=arrow(b);
                if(!s&&b>='P'&&b<='S')s=0x3b+b-'P';
                if(!s&&b>='0'&&b<='9'){
                    n=b-'0';
                    while(byte_read(0,30,&b)&&b>='0'&&b<='9'&&n<100)n=n*10+b-'0';
                    if(b=='~')s=tilde(n);
                }
            }
        }else if(b>='A'&&b<='Z'){
            /* DOS extended Alt-letter key: AL=0, AH=XT scan code. */
            alt=b;s=scancode(b);
        }else pushed=b;
        /* Optional menu accelerator compatibility: F10 then ordinary
         * lowercase letter. Do not impersonate physical Alt state in
         * editors whose menu closes on an inferred Alt release. */
        if(alt&&menu_keys){
            menu_letter=((u16)s<<8)|(alt+'a'-'A');
            *out=0x4400;return 1;
        }
        if(s){*out=(u16)s<<8;return 1;}
    }
    if(tty_saved&&c==10)c=13;
    if(tty_saved&&c==127)c=8;
    *out=((u16)scancode(c)<<8)|c;return 1;
}
/* Drain available scan bytes to sample real held-key state. Reading
 * one byte at a time matches the terminal's VMIN=1 configuration.
 * Bound the nonblocking loop even for a continuously busy keyboard. */
static void raw_poll(void)
{
    u8 b;unsigned i;
    for(i=0;i<256&&byte_read(0,0,&b);i++)raw_keyboard_feed(b);
}
void dos_console_raw_set(int on)
{
    raw_input=!!on;
    raw_keyboard_reset();
    pending=extended=0;pushed=-1;menu_letter=0;
}
int dos_console_raw_active(void){return raw_input;}
/* No dependency on tcflush(), which isn't implemented by all ELKS tty
 * drivers. Drain old bytes around a kernel keyboard-mode transition. */
void dos_console_discard_input(void)
{
    u8 b;unsigned i;
    for(i=0;i<512&&byte_read(0,0,&b);i++);
    pending=extended=0;pushed=-1;menu_letter=0;
    raw_keyboard_clear();
}
int dos_bios_key(int block,int consume,int enhanced_key,u16 *key)
{
    if(raw_input){
        u8 b;
        raw_poll();
        while(!raw_keyboard_get(consume,enhanced_key,key)){
            if(!block||!byte_read(1,0,&b))return 0;
            raw_keyboard_feed(b);
        }
        return 1;
    }
    if(!pending){if(!new_key(block,&keybuf))return 0;pending=1;}
    *key=keybuf;if(consume)pending=0;return 1;
}
int dos_key(int block,int consume,u16 *key){return dos_bios_key(block,consume,0,key);}
u16 dos_key_status(int enhanced_key)
{
    u16 key;
    if(raw_input){
        raw_poll();
        key=raw_keyboard_flags();
        return enhanced_key?key:(u8)key;
    }
    /* Legacy tty fallback: only infer Alt from a pending extended event. */
    if(dos_key(0,0,&key)&&!(key&0xff)&&
       ((key>=0x1000&&key<=0x1900)||
        (key>=0x1e00&&key<=0x2600)||
        (key>=0x2c00&&key<=0x3200)))
        return enhanced_key?0x0208:0x0008;
    return 0;
}
int dos_char(int block,int consume,u8 *ch)
{
    u16 key;
    if(extended){*ch=(u8)extended;if(consume)extended=0;return 1;}
    if(!dos_key(block,consume,&key))return 0;
    *ch=(u8)key;if(!*ch&&consume)extended=key>>8;
    return 1;
}
void dos_key_flush(void)
{
    u16 k;
    extended=0;pending=0;pushed=-1;menu_letter=0;
    if(raw_input){raw_poll();raw_keyboard_clear();return;}
    while(dos_key(0,1,&k));
}
static int output(const void *p,u16 n)
{
    int rc;u16 done=0;
    while(done<n){
        rc=write(1,(const u8 *)p+done,n-done);
        if(rc<0&&errno==EINTR)continue;
        if(rc<=0)return done?(int)done:rc;
        done+=(u16)rc;
    }
    return done;
}
int dos_console_write(const void *data,u16 n)
{
    const u8 *p=data;u16 i;u8 c;
    int sent=output(data,n);
    if(sent<=0)return sent;
    for(i=0;i<(u16)sent;i++){
        c=p[i];
        if(c==13)col=0;
        else if(c==10)next_row();
        else if(c==8){if(col)col--;}
        else if(c==9){col=(col+8)&~7;if(col>=80){col=0;next_row();}}
        else if(c>=32&&c!=127){
            text_fill((u16)row*80+col,1,0x0700|c);
            if(++col>=80){col=0;next_row();}
        }
    }
    return sent;
}
static void cursor(u8 r,u8 c)
{
    char cmd[20];row=r<25?r:24;col=c<80?c:79;
    sprintf(cmd,"\033[%u;%uH",(unsigned)row+1,(unsigned)col+1);
    output(cmd,strlen(cmd));
}
/* ANSI approximates DOS color attributes on a compatible terminal. */
static void text_attr(u8 attr)
{
    static const u8 ansi[]={0,4,2,6,1,5,3,7};
    char cmd[24];
    sprintf(cmd,"\033[0;%u;%u%s%sm",30u+ansi[attr&7],40u+ansi[(attr>>4)&7],
        attr&8?";1":"",attr&128?";5":"");
    output(cmd,strlen(cmd));
}
void dos_video(struct dos_regs *r)
{
    u8 ah=r->ax>>8,al=r->ax,bh=r->bx>>8;
    u8 oldrow=row,oldcol=col,attr,previous=7;u16 n,pos,cell;
    switch(ah){
    case 0x00:if(al==2||al==3){text_attr(7);output("\033[2J\033[H",7);row=col=0;text_fill(0,2000,0x0720);}break;
    case 0x01:break; /* cursor shape not represented */
    case 0x02:if(!bh)cursor(r->dx>>8,r->dx);break;
    case 0x03:r->dx=((u16)row<<8)|col;r->cx=0x0607;break;
    case 0x05:break; /* only page 0 */
    case 0x06:case 0x07:
        if(!al&&!r->cx&&r->dx==0x184f){
            text_attr(bh);output("\033[2J",4);text_attr(7);
            text_fill(0,2000,((u16)bh<<8)|' ');cursor(oldrow,oldcol);
        }break;
    case 0x08: /* Character and attribute at cursor on page zero. */
        if(bh||!text){r->ax=0x8600;r->flags|=DOS_CF;}
        else {r->ax=text[(u16)row*80+col];r->flags&=~DOS_CF;}
        break;
    case 0x09:case 0x0a:
        /* BIOS repeat writes do not advance the logical cursor. */
        if(!bh){
            pos=(u16)row*80+col;n=r->cx;
            if(n>2000-pos)n=2000-pos;
            if(n)text_attr(7);
            while(n--){
                cell=text?text[pos]:0x0720;
                attr=ah==9?(u8)r->bx:(u8)(cell>>8);
                text_fill(pos,1,((u16)attr<<8)|al);
                if(attr!=previous){text_attr(attr);previous=attr;}
                output(&al,1);
                ++pos;
            }
            if(previous!=7)text_attr(7);
            cursor(oldrow,oldcol);
        }break;
    case 0x0e:dos_console_write(&al,1);break;
    case 0x0f:r->ax=0x5003;r->bx&=0xff;break;
    default:break;
    }
}
