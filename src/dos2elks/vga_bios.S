// Pointer-free BIOS INT 10h on the native W16 loader stack.
// The installed gate sees the foreign (loader) SS and chains to the
// original firmware handler. Never call this on the guest stack.
// Medium-model IA16 cdecl: far return, near pointer at BP+6.
// Save all callee-saved registers and segments even if BIOS trashes them.
.code16
.arch i8086, nojumps
.text
.global vga_hw_call
vga_hw_call:
    push %bp
    mov %sp,%bp
    push %bx
    push %si
    push %di
    push %ds
    push %es
    pushf
    mov 6(%bp),%si
    push %si
    mov 0(%si),%ax
    mov 2(%si),%bx
    mov 4(%si),%cx
    mov 6(%si),%dx
    cld
    int $0x10
    push %ax
    push %bx
    push %cx
    push %dx
    // Do not assume firmware preserved BP, SI, DS, ES or DF.
    mov %sp,%bp
    mov 14(%bp),%ds
    mov 8(%bp),%si
    mov 6(%bp),%ax
    mov %ax,0(%si)
    mov 4(%bp),%ax
    mov %ax,2(%si)
    mov 2(%bp),%ax
    mov %ax,4(%si)
    mov 0(%bp),%ax
    mov %ax,6(%si)
    add $10,%sp
    popf
    pop %es
    pop %ds
    pop %di
    pop %si
    pop %bx
    pop %bp
    lret
