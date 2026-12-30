/* One owned far allocation, not a 640-KB near malloc. DOS MCBs partition it.
 * The ELKS allocation stays resident until the interrupt hooks are removed. 
 */
#include "dos.h"
#include <string.h>
#define BLOCKS 48
#define ENV_PARAS 32u
struct block { u16 seg,n,owner; };
static struct block blk[BLOCKS];
static unsigned used;
static u16 arena,arena_n;
u16 dos_psp;

void dos_linear_write(u16 base,u32 off,const void *src,u16 n)
{
    /* Callers split writes to small chunks; offset is normalized to 0..15. */
    fcopy_out((u16)(base+(off>>4)),(u16)(off&15),src,n);
}
void dos_linear_zero(u16 base,u32 off,u32 n)
{
    while(n){u16 k=n>1024?1024:(u16)n;fzero((u16)(base+(off>>4)),(u16)(off&15),k);off+=k;n-=k;}
}
u16 dos_linear_rd16(u16 base,u32 off)
{
    return rd16((u16)(base+(off>>4)),(u16)(off&15));
}
void dos_linear_wr16(u16 base,u32 off,u16 value)
{
    wr16((u16)(base+(off>>4)),(u16)(off&15),value);
}
static void sync_mcb(void)
{
    unsigned i;
    for(i=0;i<used;i++){
        u16 h=blk[i].seg-1;
        fzero(h,0,16);wr8(h,0,i+1==used?'Z':'M');
        wr16(h,1,blk[i].owner);wr16(h,3,blk[i].n);
        if(blk[i].seg==dos_psp)fcopy_out(h,8,"DOS2ELKS",8);
    }
    if(dos_psp) {
        for(i=0;i<used;i++)if(blk[i].seg==dos_psp&&blk[i].owner){
            wr16(dos_psp,2,(u16)(dos_psp+blk[i].n));break;
        }
    }
}
static void insert(unsigned i,struct block b)
{
    memmove(blk+i+1,blk+i,(used-i)*sizeof(*blk));blk[i]=b;used++;
}
static void remove_at(unsigned i)
{
    --used;memmove(blk+i,blk+i+1,(used-i)*sizeof(*blk));
}
static void merge(void)
{
    unsigned i=0;
    while(i+1<used) {
        if(!blk[i].owner&&!blk[i+1].owner){
            blk[i].n+=1+blk[i+1].n;remove_at(i+1);
        } else i++;
    }
}
void dos_mem_release(void)
{
    if(arena)seg_free(arena);
    arena=arena_n=dos_psp=0;used=0;
}
int dos_mem_bounds(u16 *lo,u16 *hi)
{
    if(!arena||!arena_n)return -1;
    *lo=arena;*hi=arena+arena_n;
    return 0;
}
int dos_mem_start(u16 minimum,u16 preferred,u16 program_max,u16 *psp,u16 *env)
{
    u32 need=(u32)minimum+ENV_PARAS+2, want=(u32)preferred+ENV_PARAS+2;
    u16 available,initial;
    if(arena||!minimum||program_max<minimum||need>0x9fffUL)return -1;
    if(want<need)want=need;
    if(want>0x9fffUL)want=0x9fffUL;
    for(;;) {
        if(!seg_alloc((u16)want,&arena))break;
        arena=0;
        if(want==need)return -1;
        want=want-need>256?want-256:need;
    }
    if(!arena||(u32)arena+want>0xa000UL){if(arena)seg_free(arena);arena=0;return -1;}
    arena_n=(u16)want;
    dos_linear_zero(arena,0,want<<4);
    *env=arena+1;*psp=dos_psp=arena+ENV_PARAS+2;
    available=arena_n-ENV_PARAS-2;
    initial=available>program_max?program_max:available;
    blk[0].seg=*env;blk[0].n=ENV_PARAS;blk[0].owner=dos_psp;
    blk[1].seg=*psp;blk[1].n=initial;blk[1].owner=dos_psp;
    used=2;
    if(initial<available) {
        blk[2].seg=*psp+initial+1;blk[2].n=available-initial-1;
        blk[2].owner=0;used=3;
    }
    sync_mcb();return 0;
}
static int index_of(u16 seg)
{
    unsigned i;for(i=0;i<used;i++)if(blk[i].seg==seg&&blk[i].owner)return (int)i;return -1;
}
u16 dos_mem_size(u16 seg){int i=index_of(seg);return i<0?0:blk[i].n;}
static u16 largest_free(void)
{
    unsigned i;u16 n=0;
    for(i=0;i<used;i++)if(!blk[i].owner&&blk[i].n>n)n=blk[i].n;
    return n;
}
u16 dos_mem_alloc(u16 n,u16 *seg,u16 *largest)
{
    unsigned i;struct block b;
    *largest=largest_free();
    if(!n)return 8;
    for(i=0;i<used;i++)if(!blk[i].owner&&blk[i].n>=n){
        if(blk[i].n>n){
            if(used==BLOCKS)continue;
            b.seg=blk[i].seg+n+1;b.n=blk[i].n-n-1;b.owner=0;
            insert(i+1,b);blk[i].n=n;
        }
        blk[i].owner=dos_psp;*seg=blk[i].seg;sync_mcb();return 0;
    }
    return 8;
}
u16 dos_mem_free(u16 seg)
{
    int i=index_of(seg);
    if(i<0||seg==dos_psp)return 9; /* do not free live program block */
    if(dos_frame_ss){
        u32 f=((u32)dos_frame_ss<<4)+dos_frame_sp,lo=(u32)seg<<4;
        if(f>=lo&&f<lo+((u32)blk[i].n<<4))return 9;
    }
    blk[i].owner=0;merge();sync_mcb();return 0;
}
u16 dos_mem_resize(u16 seg,u16 n,u16 *largest)
{
    int i=index_of(seg);u16 old,max;struct block b;
    if(i<0)return 9;
    old=blk[i].n;max=old;
    if((unsigned)(i+1)<used&&!blk[i+1].owner)max+=1+blk[i+1].n;
    *largest=max;
    if(!n||n>max||(seg==dos_psp&&n<16))return 8;
    if(n==old)return 0;
    /* Don't release the active INT frame from its current allocation. */
    if(n<old&&dos_frame_ss){
        u32 f=((u32)dos_frame_ss<<4)+dos_frame_sp;
        u32 start=(u32)seg<<4;
        if(f>=start&&f<start+((u32)old<<4)&&f+24>start+((u32)n<<4))return 8;
    }
    if(n<old){
        if(used==BLOCKS)return 8;
        b.seg=seg+n+1;b.n=old-n-1;b.owner=0;
        blk[i].n=n;insert(i+1,b);merge();
    }else{
        remove_at(i+1);blk[i].n=n;
        if(n<max){b.seg=seg+n+1;b.n=max-n-1;b.owner=0;insert(i+1,b);}
    }
    sync_mcb();return 0;
}
/* DOS syscall pointers must fit in one owned block and one 16-bit offset
 * range. Aliased segments are valid. This is not hardware isolation. */
int dos_guest_range(u16 s,u16 o,u16 n)
{
    u32 p=((u32)s<<4)+o,e=p+n;unsigned i;
    if((u32)o+n>0x10000UL)return 0;
    for(i=0;i<used;i++)if(blk[i].owner){
        u32 start=(u32)blk[i].seg<<4,end=start+((u32)blk[i].n<<4);
        if(p>=start&&e<=end&&p<end)return 1;
    }
    return 0;
}
int dos_guest_read(void *dst,u16 s,u16 o,u16 n)
{
    if(!n)return 0;
    if(!dos_guest_range(s,o,n))return -1;
    fcopy_in(dst,s,o,n);return 0;
}
int dos_guest_write(u16 s,u16 o,const void *src,u16 n)
{
    if(!n)return 0;
    if(!dos_guest_range(s,o,n))return -1;
    fcopy_out(s,o,src,n);return 0;
}
int dos_guest_string(char *dst,u16 s,u16 o,u16 cap)
{
    u16 i;
    for(i=0;i<cap;i++){
        if((u32)o+i>65535UL||!dos_guest_range(s,o+i,1))return -1;
        dst[i]=rd8(s,o+i);if(!dst[i])return 0;
    }
    return -1;
}
