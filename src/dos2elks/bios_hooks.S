// Additional real-mode gates. Use W16's original INT frame/stack switch.
// Foreign stack frames chain to the previously saved BIOS/DOS vector.
// All IVT compare/restore operations are atomic with IF=0 (8086 only).
.code16
.arch i8086, nojumps
.text
.Lrange_lo: .word 0
.Lrange_hi: .word 0
.Linstalled: .word 0
.Lvector: .word 0x21
.Lold20: .word 0,0
.Lold10: .word 0,0
.Lold16: .word 0,0
.Lold1a: .word 0,0
.Lold33: .word 0,0

// dos_range_set(lo, hi): physical paragraph bounds, hi exclusive.
// Set before making any IVT entry live. Clear only after all hooks removed.
.global dos_range_set
dos_range_set:
    push %bp
    mov %sp,%bp
    push %bx
    pushf
    cli
    mov 6(%bp),%ax
    mov 8(%bp),%bx
    or %ax,%ax
    jnz .Lrange_nonzero
    or %bx,%bx
    jnz .Lrange_fail
    jmp .Lrange_store
.Lrange_nonzero:
    cmp %ax,%bx
    jbe .Lrange_fail
    cmp $0xa000,%bx
    ja .Lrange_fail
.Lrange_store:
    mov %ax,%cs:.Lrange_lo
    mov %bx,%cs:.Lrange_hi
    xor %ax,%ax
    jmp .Lrange_done
.Lrange_fail:
    mov $-1,%ax
.Lrange_done:
    popf
    pop %bx
    pop %bp
    lret

// Near-call predicate shared by INT21/2F and all BIOS gates.
// Caller has pushed FLAGS once, then CALL (two words below the hardware
// frame). Keep registers intact; CF=1 match. Test all 26 bytes: 6 hardware,
// 18 W16 saved regs, 2 context-helper scratch. No 16-bit offset wrap or
// 20-bit physical address wrap. The C dispatcher checks DOS block ownership.
.global dos_irq_match
dos_irq_match:
    push %ax
    push %bx
    push %cx
    cmpw $0,%cs:.Lrange_lo
    je .Lmatch_no
    mov %sp,%ax
    add $10,%ax             // offset Q of original IP word
    cmp $20,%ax             // Q-20 is bottom of all thunk scratch
    jb .Lmatch_no
    cmp $0xfffa,%ax         // last byte Q+5 must not wrap
    ja .Lmatch_no
    mov %ax,%bx
    sub $20,%ax
    mov $4,%cl
    shr %cl,%ax             // normalize first byte to a paragraph
    mov %ss,%cx
    or %cx,%cx              // zero SS is reserved by active-frame bookkeeping
    jz .Lmatch_no
    add %cx,%ax
    jc .Lmatch_no
    cmp %cs:.Lrange_lo,%ax
    jb .Lmatch_no
    mov %bx,%ax
    add $5,%ax
    mov $4,%cl
    shr %cl,%ax             // normalize last byte to a paragraph
    mov %ss,%cx
    add %cx,%ax
    jc .Lmatch_no
    cmp %cs:.Lrange_hi,%ax
    jae .Lmatch_no
    stc
    jmp .Lmatch_done
.Lmatch_no:
    clc
.Lmatch_done:
    pop %cx
    pop %bx
    pop %ax
    ret

.macro GATE tag, num
.Lgate\tag:
    pushf
    call dos_irq_match
    jnc 1f
    movw $\num,%cs:.Lvector
    popf
    jmp w16_int21
1:
    cmpw $0,%cs:.Lold\tag
    jne 2f
    cmpw $0,%cs:.Lold\tag+2
    jne 2f
    popf
    iret
2:
    popf
    ljmpw *%cs:.Lold\tag
.endm

GATE 20,0x20
GATE 10,0x10
GATE 16,0x16
GATE 1a,0x1a
GATE 33,0x33

// INT 2Fh/1680h reaches this entry only after the DOS-local mux router
// has matched the entire guest interrupt frame. Never chain an accepted
// guest idle request into a foreign multitasker.
.global dos_idle_gate
dos_idle_gate:
    movw $0x2f,%cs:.Lvector
    jmp w16_int21

// Take the pending vector before doing any service or syscall. Plain W16
// INT21 reaches the same dispatcher with the default vector value.
.global dos_take_vector
dos_take_vector:
    mov %cs:.Lvector,%ax
    movw $0x21,%cs:.Lvector
    lret

.macro INSTALL tag, at
    mov %es:\at,%ax
    mov %ax,%cs:.Lold\tag
    mov %es:\at+2,%ax
    mov %ax,%cs:.Lold\tag+2
    movw $.Lgate\tag,%es:\at
    mov %cs,%ax
    mov %ax,%es:\at+2
.endm
.macro CHECK tag, at
    mov $.Lgate\tag,%ax
    cmp %ax,%es:\at
    je 1f
    jmp .Lremove_fail
1:
    mov %cs,%ax
    cmp %ax,%es:\at+2
    je 2f
    jmp .Lremove_fail
2:
.endm
.macro RESTORE tag, at
    mov %cs:.Lold\tag,%ax
    mov %ax,%es:\at
    mov %cs:.Lold\tag+2,%ax
    mov %ax,%es:\at+2
.endm

.global dos_hooks_install
dos_hooks_install:
    push %bp
    mov %sp,%bp
    push %es
    pushf
    cli
    xor %ax,%ax
    mov %ax,%es
    cmpw $0,%cs:.Linstalled
    je 1f
    jmp .Linstall_fail
1:
    cmpw $0,%cs:.Lrange_lo
    jne 2f
    jmp .Linstall_fail
2:
    INSTALL 20,0x80
    INSTALL 10,0x40
    INSTALL 16,0x58
    INSTALL 1a,0x68
    INSTALL 33,0xcc
    movw $1,%cs:.Linstalled
    xor %ax,%ax
    jmp .Linstall_done
.Linstall_fail:
    mov $-1,%ax
.Linstall_done:
    popf
    pop %es
    pop %bp
    lret

.global dos_hooks_remove
dos_hooks_remove:
    push %es
    pushf
    cli
    xor %ax,%ax
    mov %ax,%es
    CHECK 20,0x80
    CHECK 10,0x40
    CHECK 16,0x58
    CHECK 1a,0x68
    CHECK 33,0xcc
    RESTORE 20,0x80
    RESTORE 10,0x40
    RESTORE 16,0x58
    RESTORE 1a,0x68
    RESTORE 33,0xcc
    movw $0,%cs:.Linstalled
    xor %ax,%ax
    jmp .Lremove_done
.Lremove_fail:
    mov $-1,%ax
.Lremove_done:
    popf
    pop %es
    lret
