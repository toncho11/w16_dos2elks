// CP/M-86 INT E0h owner gate; the entire allocated paragraph range
// can contain guest SS values. No near jump to a different segment:
// w16_int21 is linked into this same native near text segment.
.code16
.arch i8086, nojumps
.text
.Lbase: .word 0
.Lend: .word 0
.Lold: .word 0,0
.Lgate:
    pushf
    push %ax
    mov %ss,%ax
    cmp %cs:.Lbase,%ax
    jb .Lchain
    cmp %cs:.Lend,%ax
    jae .Lchain
    pop %ax
    popf
    jmp w16_int21
.Lchain:
    cmpw $0,%cs:.Lold
    jne 1f
    cmpw $0,%cs:.Lold+2
    jne 1f
    pop %ax
    popf
    iret
1:
    pop %ax
    popf
    ljmpw *%cs:.Lold

// Far C ABI, arguments at BP+6/8. Install and capture atomically.
.global cpm_hooks_install
cpm_hooks_install:
    push %bp
    mov %sp,%bp
    push %es
    pushf
    cli
    xor %ax,%ax
    mov %ax,%es
    cmpw $0,%cs:.Lbase
    jne .Linstall_fail
    mov 6(%bp),%ax
    or %ax,%ax
    jz .Linstall_fail
    cmp 8(%bp),%ax
    jae .Linstall_fail
    mov %ax,%cs:.Lbase
    mov 8(%bp),%ax
    mov %ax,%cs:.Lend
    mov %es:0x380,%ax
    mov %ax,%cs:.Lold
    mov %es:0x382,%ax
    mov %ax,%cs:.Lold+2
    movw $.Lgate,%es:0x380
    mov %cs,%ax
    mov %ax,%es:0x382
    xor %ax,%ax
    jmp .Linstall_done
.Linstall_fail:
    mov $-1,%ax
.Linstall_done:
    popf
    pop %es
    pop %bp
    lret

.global cpm_hooks_remove
cpm_hooks_remove:
    push %es
    pushf
    cli
    xor %ax,%ax
    mov %ax,%es
    mov $.Lgate,%ax
    cmp %ax,%es:0x380
    jne .Lremove_fail
    mov %cs,%ax
    cmp %ax,%es:0x382
    jne .Lremove_fail
    mov %cs:.Lold,%ax
    mov %ax,%es:0x380
    mov %cs:.Lold+2,%ax
    mov %ax,%es:0x382
    movw $0,%cs:.Lbase
    movw $0,%cs:.Lend
    xor %ax,%ax
    jmp .Lremove_done
.Lremove_fail:
    mov $-1,%ax
.Lremove_done:
    popf
    pop %es
    lret
