/* Host-only real-mode linear memory model. Unlike W16's NE segment-base
 * host model, DOS deliberately uses many equivalent segment:offset aliases.
 * Poison freed memory and abort on every unallocated access. */
#include "../dos.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
u8 host_mem[0x110000];
static u16 base=0x2000,paras;
static int live;
int seg_alloc(u16 n,u16 *seg)
{
    if(live||!n||(u32)base+n>0xa000UL)return -1;
    live=1;paras=n;*seg=base;memset(host_mem+((u32)base<<4),0xcc,(u32)n<<4);
    return 0;
}
void seg_free(u16 seg)
{
    if(!live||seg!=base)abort();
    memset(host_mem+((u32)base<<4),0xdd,(u32)paras<<4);live=0;paras=0;
}
u8 *host_ptr(u16 seg,u16 off,u16 n)
{
    u32 p=((u32)seg<<4)+off,lo=(u32)base<<4,hi=lo+((u32)paras<<4);
    if(!live||p<lo||p+n>hi||(u32)off+n>65536UL){
        fprintf(stderr,"invalid host memory %04x:%04x + %u\n",seg,off,n);abort();
    }
    return host_mem+p;
}
void fcopy_in(void *dst,u16 seg,u16 off,u16 n){if(n)memcpy(dst,host_ptr(seg,off,n),n);}
void fcopy_out(u16 seg,u16 off,const void *src,u16 n){if(n)memcpy(host_ptr(seg,off,n),src,n);}
void fzero(u16 seg,u16 off,u16 n){if(n)memset(host_ptr(seg,off,n),0,n);}
