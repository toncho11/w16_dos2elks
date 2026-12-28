// Additional real-mode gates. Use W16's original INT frame/stack switch.
// Foreign SS always chains to the previously saved BIOS/DOS vector.
// All IVT compare/restore operations are atomic with IF=0 (8086 only).
.code16
.arch i8086, nojumps
.text
.Lguest_ss: .word 0
.Lvector: .word 0x21
.Lold20: .word 0,0
.Lold10: .word 0,0
.Lold16: .word 0,0
.Lold1a: .word 0,0

.macro GATE tag, num
.Lgate\tag:
    pushf
    push %ax
    mov %ss,%ax
    cmp %cs:.Lguest_ss,%ax
    jne 1f
    movw $\num,%cs:.Lvector
    pop %ax
    popf
    jmp w16_int21
1:
    cmpw $0,%cs:.Lold\tag
    jne 2f
    cmpw $0,%cs:.Lold\tag+2
    jne 2f
    pop %ax
    popf
    iret
2:
    pop %ax
    popf
    ljmpw *%cs:.Lold\tag
.endm

GATE 20,0x20
GATE 10,0x10
GATE 16,0x16
GATE 1a,0x1a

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
    cmpw $0,%cs:.Lguest_ss
    je 1f
    jmp .Linstall_fail
1:
    mov 6(%bp),%ax
    or %ax,%ax
    jne 2f
    jmp .Linstall_fail
2:
    mov %ax,%cs:.Lguest_ss
    INSTALL 20,0x80
    INSTALL 10,0x40
    INSTALL 16,0x58
    INSTALL 1a,0x68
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
    RESTORE 20,0x80
    RESTORE 10,0x40
    RESTORE 16,0x58
    RESTORE 1a,0x68
    movw $0,%cs:.Lguest_ss
    xor %ax,%ax
    jmp .Lremove_done
.Lremove_fail:
    mov $-1,%ax
.Lremove_done:
    popf
    pop %es
    lret
