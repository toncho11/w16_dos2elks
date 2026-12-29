/* CP/M memory control blocks live in caller memory, not DOS MCB headers.
 * A single W16 far allocation is partitioned into contiguous regions. */
#include "cpm.h"
#include <string.h>
#define REGIONS 24
struct region {u16 base,n;u8 used;}; /* used: 0 free, 1 heap, 2 pinned image */
static struct region regn[REGIONS];
static unsigned count;
static u16 arena,arena_n;
u16 cpm_frame_ss,cpm_frame_sp;
void cpm_zero(u16 s,u32 bytes)
{
    while(bytes){u16 n=bytes>1024?1024:(u16)bytes;fzero(s,0,n);s+=n/16;bytes-=n;}
}
int cpm_mem_start(u16 min,u16 preferred,u16 *base,u16 *end)
{
    u16 n=preferred<min?min:preferred;
    if(arena||!min||n>0x9fff)return -1;
    for(;;){
        if(!seg_alloc(n,&arena))break;
        arena=0;if(n==min)return -1;n=n-min>256?n-256:min;
    }
    if(!arena||(u32)arena+n>0xa000UL){if(arena)seg_free(arena);arena=0;return -1;}
    arena_n=n;count=1;regn[0].base=arena;regn[0].n=n;regn[0].used=0;
    cpm_zero(arena,(u32)n*16);*base=arena;*end=arena+n;return 0;
}
void cpm_mem_close(void)
{
    if(arena)seg_free(arena);
    arena=arena_n=0;count=0;cpm_frame_ss=cpm_frame_sp=0;
}
static void insert(unsigned i,struct region r)
{
    memmove(regn+i+1,regn+i,(count-i)*sizeof(*regn));regn[i]=r;count++;
}
static void merge(void)
{
    unsigned i=0;
    while(i+1<count){
        if(!regn[i].used&&!regn[i+1].used){
            regn[i].n+=regn[i+1].n;count--;
            memmove(regn+i+1,regn+i+2,(count-i-1)*sizeof(*regn));
        }else i++;
    }
}
static int reserve(unsigned i,u16 b,u16 n,u8 type)
{
    struct region old=regn[i],v;
    unsigned split=(b>old.base)+((u32)b+n<(u32)old.base+old.n);
    if(!n||old.used||b<old.base||(u32)b+n>(u32)old.base+old.n||count+split>REGIONS)return -1;
    if(b>old.base){
        regn[i].n=b-old.base;v.base=b;v.n=old.n-regn[i].n;v.used=0;insert(++i,v);
    }
    if(regn[i].n>n){
        v.base=b+n;v.n=regn[i].n-n;v.used=0;insert(i+1,v);
    }
    regn[i].n=n;regn[i].used=type;return 0;
}
int cpm_mem_pin(u16 paras){return count==1?reserve(0,arena,paras,2):-1;}
int cpm_range(u16 s,u16 o,u16 n)
{
    u32 start=((u32)s<<4)+o,end=start+n;unsigned i;
    if((u32)o+n>65536UL)return 0;
    for(i=0;i<count;i++)if(regn[i].used){
        u32 lo=(u32)regn[i].base<<4,hi=lo+((u32)regn[i].n<<4);
        if(start>=lo&&start<hi&&end<=hi)return 1;
    }
    return 0;
}
int cpm_read(void *dst,u16 s,u16 o,u16 n)
{if(!cpm_range(s,o,n))return -1;fcopy_in(dst,s,o,n);return 0;}
int cpm_write(u16 s,u16 o,const void *src,u16 n)
{if(!cpm_range(s,o,n))return -1;fcopy_out(s,o,src,n);return 0;}
/* 53/54 query, 55/56 allocate, 57 release. Pin image/CCP so a guest
 * cannot free the active program via BDOS. Only additional heap is freed. */
int cpm_mem_call(u8 fn,u16 ds,u16 dx)
{
    u8 m[5];u16 b,n,best=0,bs=0;unsigned i,slot=0,more=0;
    u32 f=((u32)cpm_frame_ss<<4)+cpm_frame_sp;
    if(cpm_read(m,ds,dx,5))return CPM_ERR;
    b=cpm_le16(m);n=cpm_le16(m+2);
    if(fn==57){
        u32 lo=(u32)b<<4,hi=lo+((u32)n<<4),mp=((u32)ds<<4)+dx;
        if(m[4]||!n||(cpm_frame_ss&&f<hi&&f+24>lo)||(mp<hi&&mp+5>lo))return CPM_ERR;
        for(i=0;i<count;i++)if(regn[i].used==1&&b>=regn[i].base&&(u32)b+n<=(u32)regn[i].base+regn[i].n){
            struct region v;
            if(b!=regn[i].base&&(u32)b+n!=(u32)regn[i].base+regn[i].n)return CPM_ERR;
            if(n==regn[i].n)regn[i].used=0;
            else{
                if(count==REGIONS)return CPM_ERR;
                v.base=b;v.n=n;v.used=0;
                if(b==regn[i].base){regn[i].base+=n;regn[i].n-=n;insert(i,v);}
                else {regn[i].n-=n;insert(i+1,v);}
            }
            merge();return 0;
        }
        return CPM_ERR;
    }
    if(!n)return CPM_ERR;
    for(i=0;i<count;i++)if(!regn[i].used){
        u16 start=regn[i].base,avail=regn[i].n,k;
        if(fn==54||fn==56){
            if(b<start||(u32)b>=(u32)start+avail)continue;
            avail-=b-start;start=b;
        }
        if((fn==55||fn==56)&&avail<n)continue;
        k=avail<n?avail:n;
        if(k>best){best=k;bs=start;slot=i;}
        if(fn==55||fn==56)break;
    }
    if(!best)return CPM_ERR;
    if(fn==55||fn==56){
        if(reserve(slot,bs,n,1))return CPM_ERR;
        cpm_zero(bs,(u32)n<<4);
    }
    for(i=0;i<count;i++)if(!regn[i].used&&
        (i!=slot||regn[i].n>best||regn[i].base!=bs))more=1;
    cpm_put16(m,bs);cpm_put16(m+2,best);m[4]=(u8)((fn==53||fn==54)?more:0);
    return cpm_write(ds,dx,m,5)?CPM_ERR:0;
}
