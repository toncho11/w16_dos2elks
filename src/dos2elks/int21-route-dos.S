// DOS-local adaptation of ../int21-route.S, based on Git f527330.
// Keep upstream router unchanged; the conditional range implementation
// is structured to make a later upstream contribution straightforward.
#include "int21-dos.h"
// 8086 only. No C calls or scheduling while the registry/IVT lock (IF=0)
// is held. The original INT frame and all registers reach the task handler.
.arch i8086, nojumps
.code16
.text
.global w16_int21_router
w16_int21_router:
 .byte 0xeb, .Ldispatch-w16_int21_router-2
#ifdef DOS2ELKS_RANGE_ROUTER
 .word W16_INT21_MAGIC0, W16_INT21_MAGIC1, W16_INT21_DOS_RANGE_VERSION
#else
 .word W16_INT21_MAGIC0, W16_INT21_MAGIC1, W16_INT21_VERSION
#endif
.Ltable: .word 0
.Lold: .word 0,0
.Ltarget: .word 0,0
 .word .Lmux_entry // W16_INT2F_ENTRY_AT, private children have different CS
.Loldmux: .word 0,0
.Ldispatch:
#ifdef DOS2ELKS_RANGE_ROUTER
 // Gate before the normal registry scan. The private DOS root is the
 // only entry; never fall back to exact SS after a rejected range.
 pushf
 call dos_irq_match
 jc .Ldos_range_yes
 popf
 jmp .Ldos_range_miss
.Ldos_range_yes:
 popf
#endif
 push %bp
 push %ds
 push %si
 push %cx
 push %ax
 push %bx
 mov %ss,%bx
 mov %cs:.Ltable,%ax
 mov %ax,%ds
 mov $2,%si
#ifdef DOS2ELKS_RANGE_ROUTER
 // A DOS root owns a fresh registry, slot 0, and accepts no W16 peers.
 cmpw $0,(%si)
 jne .Lfound
#else
 mov $W16_INT21_TASKS,%cx
.Lscan:
 cmp %bx,(%si)
 je .Lfound
 add $8,%si
 loop .Lscan
#endif
 mov %cs:.Lold,%ax
 or %cs:.Lold+2,%ax
 jz .Lunknown
 pop %bx
 pop %ax
 pop %cx
 pop %si
 pop %ds
 pop %bp
 ljmpw *%cs:.Lold
.Lfound:
 mov 2(%si),%ax
 mov %ax,%cs:.Ltarget
 mov 4(%si),%ax
 mov %ax,%cs:.Ltarget+2
 pop %bx
 pop %ax
 pop %cx
 pop %si
 pop %ds
 pop %bp
 ljmpw *%cs:.Ltarget
.Lunknown:
 pop %bx
 pop %ax
 pop %cx
 pop %si
 pop %ds
 pop %bp
 // No old vector: unsupported DOS function, rather than jumping to 0:0.
 push %bp
 mov %sp,%bp
 orw $1,6(%bp)
 pop %bp
 mov $1,%ax
 iret

#ifdef DOS2ELKS_RANGE_ROUTER
.Ldos_range_miss:
 // No registry lookup and no stack switch for a foreign/invalid frame.
 cmpw $0,%cs:.Lold
 jne .Ldos_range_chain
 cmpw $0,%cs:.Lold+2
 jne .Ldos_range_chain
 push %bp
 mov %sp,%bp
 orw $1,6(%bp)
 pop %bp
 mov $1,%ax
 iret
.Ldos_range_chain:
 ljmpw *%cs:.Lold
#endif

// Handle the exact Windows enhanced-mode readiness query. A DOS-local
// range-owned guest can also release its timeslice (AX=1680h), through
// the common validated C/thunk path. Foreign requests still chain.
.Lmux_entry:
 pushf
#ifdef DOS2ELKS_RANGE_ROUTER
 cmp $0x1680,%ax
 jne .Lmux_version
 call dos_irq_match
 jnc .Lmux_other
 popf
 jmp dos_idle_gate
.Lmux_version:
#endif
 cmp $0x1600,%ax
 jne .Lmux_other
#ifdef DOS2ELKS_RANGE_ROUTER
 call dos_irq_match
 jnc .Lmux_other
#endif
 push %ds
 push %si
 push %cx
 push %ax
 push %bx
 mov %cs:.Ltable,%ax
 or %ax,%ax
 jz .Lmux_miss
 mov %ax,%ds
 mov %ss,%bx
 mov $2,%si
#ifdef DOS2ELKS_RANGE_ROUTER
 cmpw $0,(%si)
 jne .Lmux_answer
#else
 mov $W16_INT21_TASKS,%cx
.Lmux_scan:
 cmp %bx,(%si)
 je .Lmux_answer
 add $8,%si
 loop .Lmux_scan
#endif
.Lmux_miss:
 pop %bx
 pop %ax
 pop %cx
 pop %si
 pop %ds
.Lmux_other:
 cmpw $0,%cs:.Loldmux
 jne .Lmux_chain
 cmpw $0,%cs:.Loldmux+2
 jne .Lmux_chain
 popf
 iret
.Lmux_chain:
 popf
 ljmpw *%cs:.Loldmux
.Lmux_answer:
 pop %bx
 pop %ax
 pop %cx
 pop %si
 pop %ds
 popf
 iret

// begin(table, old DOS offset/CS, old multiplex offset/CS) -> installed.

.global w16_route_begin
w16_route_begin:
 push %bp
 mov %sp,%bp
 push %es
 push %bx
 pushf
 cli
 xor %ax,%ax
 mov %ax,%es
 mov 8(%bp),%bx
 cmp %bx,%es:0x84
 jne .Lbegin_fail
 mov 10(%bp),%bx
 cmp %bx,%es:0x86
 jne .Lbegin_fail
 mov 12(%bp),%bx
 cmp %bx,%es:0xbc
 jne .Lbegin_fail
 mov 14(%bp),%bx
 cmp %bx,%es:0xbe
 jne .Lbegin_fail
 mov %bx,%cs:.Loldmux+2
 mov 12(%bp),%bx
 mov %bx,%cs:.Loldmux
 mov 10(%bp),%bx
 mov %bx,%cs:.Lold+2
 mov 8(%bp),%bx
 mov %bx,%cs:.Lold
 mov 6(%bp),%bx
 mov %bx,%cs:.Ltable
 mov $w16_int21_router,%bx
 mov %bx,%es:0x84
 mov %cs,%bx
 mov %bx,%es:0x86
 mov %bx,%es:0xbe
 mov $.Lmux_entry,%bx
 mov %bx,%es:0xbc
 mov $1,%ax
 jmp .Lbegin_done
.Lbegin_fail:
 xor %ax,%ax
.Lbegin_done:
 popf
 pop %bx
 pop %es
 pop %bp
 lret

// add(table,key,handler offset,handler CS,router offset,router CS,loader DS)
// -> table byte offset + 1, or 0. Check IVT before dereferencing the table.
.global w16_route_add
w16_route_add:
 push %bp
 mov %sp,%bp
 push %ds
 push %es
 push %si
 push %bx
 push %cx
 push %dx
 pushf
 cli
 xor %ax,%ax
 mov %ax,%es
 mov 14(%bp),%ax
 cmp %ax,%es:0x84
 jne .Ladd_fail
 mov 16(%bp),%ax
 cmp %ax,%es:0x86
 jne .Ladd_fail
 cmp %ax,%es:0xbe
 jne .Ladd_fail
 mov %ax,%ds
 mov 14(%bp),%bx
 mov W16_INT2F_ENTRY_AT(%bx),%ax
 cmp %ax,%es:0xbc
 jne .Ladd_fail
 mov 6(%bp),%ds
 cmpw $1,0
 jne .Ladd_fail
 mov 8(%bp),%dx
 mov $2,%si
 mov $W16_INT21_TASKS,%cx
 mov $0xffff,%bx
.Ladd_scan:
 mov (%si),%ax
 cmp %dx,%ax
 je .Ladd_fail
 or %ax,%ax
 jnz .Ladd_next
 cmp $0xffff,%bx
 jne .Ladd_next
 mov %si,%bx
.Ladd_next:
 add $8,%si
 loop .Ladd_scan
 cmp $0xffff,%bx
 je .Ladd_fail
 mov 10(%bp),%ax
 mov %ax,2(%bx)
 mov 12(%bp),%ax
 mov %ax,4(%bx)
 mov 18(%bp),%ax
 mov %ax,6(%bx)
 mov %dx,(%bx)
 mov %bx,%ax
 inc %ax
 jmp .Ladd_done
.Ladd_fail:
 xor %ax,%ax
.Ladd_done:
 popf
 pop %dx
 pop %cx
 pop %bx
 pop %si
 pop %es
 pop %ds
 pop %bp
 lret

// finish() -> 1 restored, 0 peers active, -1 IVT ownership changed.
// Close registration and restore the original vector in ONE critical section.
.global w16_route_finish
w16_route_finish:
 push %ds
 push %es
 push %si
 push %cx
 pushf
 cli
 xor %ax,%ax
 mov %ax,%es
 mov $w16_int21_router,%ax
 cmp %ax,%es:0x84
 jne .Lfinish_foreign
 mov %cs,%ax
 cmp %ax,%es:0x86
 jne .Lfinish_foreign
 cmp %ax,%es:0xbe
 jne .Lfinish_foreign
 mov $.Lmux_entry,%ax
 cmp %ax,%es:0xbc
 jne .Lfinish_foreign
 mov %cs:.Ltable,%ax
 mov %ax,%ds
 mov $2,%si
 mov $W16_INT21_TASKS,%cx
.Lfinish_scan:
 cmpw $0,(%si)
 jne .Lfinish_busy
 add $8,%si
 loop .Lfinish_scan
 movw $0,0
 mov %cs:.Lold,%ax
 mov %ax,%es:0x84
 mov %cs:.Lold+2,%ax
 mov %ax,%es:0x86
 mov %cs:.Loldmux,%ax
 mov %ax,%es:0xbc
 mov %cs:.Loldmux+2,%ax
 mov %ax,%es:0xbe
 movw $0,%cs:.Ltable
 mov $1,%ax
 jmp .Lfinish_done
.Lfinish_foreign:
 mov $-1,%ax
 jmp .Lfinish_done
.Lfinish_busy:
 xor %ax,%ax
.Lfinish_done:
 popf
 pop %cx
 pop %si
 pop %es
 pop %ds
 lret
