/* Original 8086 smoke test: no mouse, idle, zero-length write to shrink.
 * The temporary file is created exclusively; never overwrite existing
 * files. Exit 0 on success; 21=mouse, 22=idle, 23=file API. */
.code16
.arch i8086
.text
.global _start
_start:
    push %cs
    pop %ds
    xor %ax,%ax
    mov $0xffff,%bx
    int $0x33
    or %ax,%ax
    je 1f
    jmp mouse_error
1:
    or %bx,%bx
    je 1f
    jmp mouse_error
1:
    mov $0x1680,%ax
    int $0x2f
    cmp $0x1600,%ax
    je 1f
    jmp idle_error
1:
    xor %cx,%cx
    mov $filename,%dx
    mov $0x5b00,%ax
    int $0x21
    jnc created
    jmp file_error
created:
    mov %ax,%si
    mov %si,%bx
    mov $data,%dx
    mov $3,%cx
    mov $0x4000,%ax
    int $0x21
    jc cleanup_error
    cmp $3,%ax
    jne cleanup_error
    mov %si,%bx
    xor %cx,%cx
    xor %dx,%dx
    mov $0x4200,%ax
    int $0x21
    jc cleanup_error
    mov %si,%bx
    xor %cx,%cx
    mov $0x4000,%ax
    int $0x21
    jc cleanup_error
    or %ax,%ax
    jne cleanup_error
    mov %si,%bx
    xor %cx,%cx
    xor %dx,%dx
    mov $0x4202,%ax
    int $0x21
    jc cleanup_error
    or %ax,%dx
    jne cleanup_error
    mov %si,%bx
    mov $data,%dx
    mov $2,%cx
    mov $0x4000,%ax
    int $0x21
    jc cleanup_error
    cmp $2,%ax
    jne cleanup_error
    mov %si,%bx
    mov $0x3e00,%ax
    int $0x21
    jc remove_error
    mov $filename,%dx
    mov $0x4100,%ax
    int $0x21
    jc file_error
    mov $0x4c00,%ax
    int $0x21
cleanup_error:
    mov %si,%bx
    mov $0x3e00,%ax
    int $0x21
remove_error:
    mov $filename,%dx
    mov $0x4100,%ax
    int $0x21
file_error:
    mov $0x4c17,%ax
    int $0x21
mouse_error:
    mov $0x4c15,%ax
    int $0x21
idle_error:
    mov $0x4c16,%ax
    int $0x21
filename: .asciz "D2ETEST.TMP"
data: .ascii "abc"
