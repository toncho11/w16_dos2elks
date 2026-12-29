#ifndef CPM2ELKS_H
#define CPM2ELKS_H
/* CP/M-86 1.x personality: guest registers reuse W16/DOS frame layout,
 * but the base page, DMA and memory regions are not DOS structures. */
#include "dos.h"
#define CPM_FCB 36
#define CPM_RECORD 128
#define CPM_ERR 255
struct cpm_group { u16 seg,paras,stored; };
struct cpm_image {
    struct cpm_group group[8];
    u16 regs[13],base,arena,end,ccp;
    int model80;
};
extern u16 cpm_dma_seg,cpm_dma_off,cpm_frame_ss,cpm_frame_sp;
extern unsigned cpm_ro,cpm_user;
extern int cpm_trace;
static inline u16 cpm_le16(const u8 *p){return (u16)(p[0]|((u16)p[1]<<8));}
static inline void cpm_put16(u8 *p,u16 v){p[0]=(u8)v;p[1]=(u8)(v>>8);}
int cpm_mem_start(u16 minimum,u16 preferred,u16 *base,u16 *end);
void cpm_mem_close(void);
int cpm_mem_pin(u16 paras);
int cpm_range(u16 s,u16 o,u16 n);
int cpm_read(void *dst,u16 s,u16 o,u16 n);
int cpm_write(u16 s,u16 o,const void *src,u16 n);
void cpm_zero(u16 s,u32 bytes);
int cpm_mem_call(u8 fn,u16 ds,u16 dx);
int cpm_load(const char *path,int argc,char **argv,u16 kb,struct cpm_image *im,const char **err);
int cpm_parse_fcb(const char *name,u8 *fcb);
int cpm_file_call(u8 fn,u16 ds,u16 dx);
void cpm_files_reset(void);
void cpm_init(const struct cpm_image *im);
int cpm_interrupt(struct dos_regs *r);
int cpm_backend_available(void);
int cpm_backend_run(const struct cpm_image *im);
#endif
