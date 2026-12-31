#ifndef DOS2ELKS_H
#define DOS2ELKS_H
#include "../w16.h"

/* Identical to the W16 interrupt frame, plus host-only return control. */
struct dos_regs { u16 ax,bx,cx,dx,si,di,es,ds,bp,ip,cs,flags; };
enum { D_AX,D_BX,D_CX,D_DX,D_SI,D_DI,D_ES,D_DS,D_BP,D_IP,D_CS,D_FLAGS };
#define DOS_CF 1u
#define DOS_ZF 0x40u
#define DOS_PATH 124
struct dos_image {
    u16 psp, env, regs[13]; /* W16 start16 register order */
    int mz;
};
struct dos_backend {
    const char *name;
    int (*available)(void);
    int (*open)(const struct dos_image *);
    int (*run)(const struct dos_image *);
    void (*close)(void);
};
extern const struct dos_backend backend_w16,backend_kernel;
extern u16 dos_psp;
extern int dos_trace;
extern u16 dos_frame_ss,dos_frame_sp;
int dos_load(const char *,int,char **,u16,struct dos_image *,const char **);
void dos_mem_release(void);
/* Physical arena bounds in paragraphs: inclusive start, exclusive end. */
int dos_mem_bounds(u16 *lo,u16 *hi);
int dos_mem_start(u16 minimum,u16 preferred,u16 program_max,u16 *psp,u16 *env);
u16 dos_mem_alloc(u16 n,u16 *seg,u16 *largest);
u16 dos_mem_free(u16 seg);
u16 dos_mem_resize(u16 seg,u16 n,u16 *largest);
u16 dos_mem_size(u16 seg);
int dos_guest_range(u16 s,u16 o,u16 n);
int dos_guest_read(void *,u16,u16,u16);
int dos_guest_write(u16,u16,const void *,u16);
int dos_guest_string(char *,u16,u16,u16);
void dos_linear_write(u16 base,u32 off,const void *src,u16 n);
void dos_linear_zero(u16 base,u32 off,u32 n);
u16 dos_linear_rd16(u16 base,u32 off);
void dos_linear_wr16(u16 base,u32 off,u16 value);
void dos_services_init(u16 psp);
void dos_services_close(void);
/* Return -1 to resume, otherwise DOS exit status (0..255). */
int dos_interrupt(u16 vector,struct dos_regs *r);
int dos_console_open(void);
void dos_console_close(void);
int dos_key(int block,int consume,u16 *key);
int dos_bios_key(int block,int consume,int enhanced_key,u16 *key);
u16 dos_key_status(int enhanced_key);
void dos_console_raw_set(int on);
int dos_console_raw_active(void);
void dos_console_discard_input(void);
int dos_char(int block,int consume,u8 *ch);
void dos_key_flush(void);
int dos_console_write(const void *,u16);
void dos_video(struct dos_regs *);
void dos_text_init(u16 *cells); /* 80x25 shadow owned by DOS, not CP/M */
u16 dos_text_cursor(void);
int dos_disk_space(u8 drive,u16 *sectors,u16 *available,u16 *bytes,u16 *total);
u16 dos_file_open(u16,u16,u16,u16,u16 *);
u16 dos_file_transfer(u16 handle,u16 seg,u16 off,u16 count,int writing,u16 *done);
u16 dos_file_dir(u16,u16,int);
u16 dos_find(u16,u16,u16,u16,u16,int);
void dos_find_close(void);
u16 dos_file_dup(u16 from,u16 to,int force,u16 *out);
u16 dos_file_stamp(u16 handle,u16 *date,u16 *time);
void files_shutdown(void);
u16 files_unlink(u16,u16);
u16 files_rename(u16,u16,u16,u16);
#endif
