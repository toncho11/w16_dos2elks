/* Translate IBM PC scan-code set 1 into DOS BIOS key values.
 * The ELKS IRQ driver owns IRQ1; no direct port/IRQ handling here.
 * US keyboard layout, ordinary/extended keys, modifiers and lock keys. */
#include "raw_keyboard.h"
#include <string.h>

#define FIFO_SIZE 32
static u8 down[32],head,count,e0,pause_left,locks;
static u16 fifo[FIFO_SIZE];

/* Index by unprefixed scan (00..39h). Nonprinting keys are zero. */
static const u8 normal[0x3a]={
    0,27,'1','2','3','4','5','6','7','8','9','0','-','=',8,9,
    'q','w','e','r','t','y','u','i','o','p','[',']',13,0,'a','s',
    'd','f','g','h','j','k','l',';',39,96,0,92,'z','x','c','v',
    'b','n','m',',','.','/',0,'*',0,' '
};
static const u8 shifted[0x3a]={
    0,27,'!','@','#','$','%','^','&','*','(',')','_','+',8,9,
    'Q','W','E','R','T','Y','U','I','O','P','{','}',13,0,'A','S',
    'D','F','G','H','J','K','L',':','"','~',0,'|','Z','X','C','V',
    'B','N','M','<','>','?',0,'*',0,' '
};
static unsigned index_of(u8 scan,int ext){return (scan&0x7f)+(ext?128:0);}
int raw_keyboard_down(u8 scan,int ext)
{
    unsigned i=index_of(scan,ext);
    return !!(down[i>>3]&(1u<<(i&7)));
}
static void set_down(u8 scan,int ext,int pressed)
{
    unsigned i=index_of(scan,ext);u8 mask=1u<<(i&7);
    if(pressed)down[i>>3]|=mask;else down[i>>3]&=(u8)~mask;
}
void raw_keyboard_clear(void){head=count=0;}
void raw_keyboard_reset(void)
{
    memset(down,0,sizeof(down));head=count=e0=pause_left=locks=0;
}
u16 raw_keyboard_flags(void)
{
    u16 a=locks,b=0;
    if(raw_keyboard_down(0x36,0))a|=1;
    if(raw_keyboard_down(0x2a,0))a|=2;
    if(raw_keyboard_down(0x1d,0))b|=1;
    if(raw_keyboard_down(0x38,0))b|=2;
    if(raw_keyboard_down(0x1d,1))b|=4;
    if(raw_keyboard_down(0x38,1))b|=8;
    if(b&5)a|=4;
    if(b&10)a|=8;
    if(raw_keyboard_down(0x46,0))b|=0x10;
    if(raw_keyboard_down(0x45,0))b|=0x20;
    if(raw_keyboard_down(0x3a,0))b|=0x40;
    return a|(b<<8);
}
static void enqueue(u8 scan,u8 ascii)
{
    if(count==FIFO_SIZE)return; /* like a full BIOS buffer, drop new key */
    fifo[(head+count)&(FIFO_SIZE-1)]=((u16)scan<<8)|ascii;
    ++count;
}
int raw_keyboard_get(int consume,int enhanced,u16 *key)
{
    if(!count)return 0;
    *key=fifo[head];
    if(!enhanced){
        if((u8)*key==0xe0)*key&=0xff00;
        else if((*key>>8)==0xe0)*key=((u16)(((u8)*key==13||(u8)*key==10)?0x1c:0x35)<<8)|(u8)*key;
    }
    if(consume){head=(head+1)&(FIFO_SIZE-1);--count;}
    return 1;
}
static void function_key(u8 code,u8 flags)
{
    u8 result;
    if(code>=0x3b&&code<=0x44){
        result=code;
        if(flags&8)result+=0x2d;
        else if(flags&4)result+=0x23;
        else if(flags&3)result+=0x19;
    }else{
        result=0x85+(code-0x57);
        if(flags&8)result+=6;
        else if(flags&4)result+=4;
        else if(flags&3)result+=2;
    }
    enqueue(result,0);
}
static void navigation(u8 code,int ext,u8 flags)
{
    /* Cursor/keypad scan codes 47..53h, including minus/plus. */
    static const u8 digits[]={ '7','8','9','-','4','5','6','+','1','2','3','0','.' };
    static const u8 ctrls[]={0x77,0x8d,0x84,0x8e,0x73,0x8f,0x74,0x90,0x75,0x91,0x76,0x92,0x93};
    if(flags&8){
        if(ext&&code!=0x4a&&code!=0x4e)enqueue(code+0x50,0);
        else if(code==0x4a||code==0x4e)enqueue(code,0);
        /* Alt+numpad composition not implemented. */
        return;
    }
    if(flags&4){enqueue(ctrls[code-0x47],0);return;}
    if(!ext&&(code==0x4a||code==0x4e||
        (!!(flags&0x20)!=!!(flags&3)))){
        enqueue(code,digits[code-0x47]);return;
    }
    enqueue(code,ext?0xe0:0);
}
void raw_keyboard_feed(u8 byte)
{
    u8 code,a,flags;int ext,was,pressed;
    if(pause_left){--pause_left;return;}
    if(byte==0xe1){pause_left=5;e0=0;return;}
    if(byte==0xe0){e0=1;return;}
    if(byte==0xfa||byte==0xfe||byte==0xff||byte==0){e0=0;return;}
    ext=e0;e0=0;code=byte&0x7f;pressed=!(byte&0x80);
    /* Print Screen has fake extended Shift bytes. Do not latch them. */
    if(ext&&(code==0x2a||code==0x36||code==0x37))return;
    was=raw_keyboard_down(code,ext);
    set_down(code,ext,pressed);
    if(!pressed)return;
    if(code==0x1d||code==0x38||(!ext&&(code==0x2a||code==0x36)))return;
    if(!ext){
        if(code==0x3a){if(!was)locks^=0x40;return;}
        if(code==0x45){if(!was)locks^=0x20;return;}
        if(code==0x46){if(!was)locks^=0x10;return;}
    }
    flags=(u8)raw_keyboard_flags();
    if(!ext&&((code>=0x3b&&code<=0x44)||code==0x57||code==0x58)){
        function_key(code,flags);return;
    }
    if(code>=0x47&&code<=0x53){
        if(code==0x52&&(ext||!!(flags&0x20)==!!(flags&3))&&
           !was&&!(flags&12))locks^=0x80;
        navigation(code,ext,flags);return;
    }
    if(ext){
        if(code==0x1c){
            if(flags&8)enqueue(0xa6,0);
            else enqueue(0xe0,flags&4?10:13);
        }else if(code==0x35){
            if(flags&8)enqueue(0xa4,0);
            else if(flags&4)enqueue(0x95,0);
            else enqueue(0xe0,'/');
        }
        return;
    }
    if(code>=sizeof(normal)||!(a=normal[code]))return;
    if(flags&8){
        if(code>=2&&code<=13)code=0x78+code-2;
        enqueue(code,0);return;
    }
    if(flags&4){
        if(a>='a'&&a<='z')a-='a'-1;
        else if(a=='[')a=27;
        else if(a==92)a=28;
        else if(a==']')a=29;
        else if(a==13)a=10;
        else if(a==8)a=127;
        else if(a==' '||a=='2')a=0;
        else if(a=='6')a=30;
        else if(a=='-')a=31;
        else if(a==9){enqueue(0x94,0);return;}
        else if(a!=27)return;
    }else if(a>='a'&&a<='z'){
        if(!!(flags&3)!=!!(flags&0x40))a=shifted[code];
    }else if(flags&3){
        if(code==0x0f){enqueue(0x0f,0);return;}
        a=shifted[code];
    }
    enqueue(code,a);
}
