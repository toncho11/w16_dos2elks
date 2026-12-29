.code16
.intel_syntax noprefix
.org 0
start:
    push cs
    pop ds
    push cs
    pop es
    mov si,0x100+name-start
    mov di,0x100+fcb-start
    mov ax,0x2901
    int 0x21
    cmp al,1
    jne bad_fcb
    cmp si,0x100+name_end-start
    jne bad_fcb
    cmp byte ptr [0x100+fcb-start],3
    jne bad_fcb
    cmp word ptr [0x101+fcb-start],0x3f41
    jne bad_fcb
    cmp word ptr [0x109+fcb-start],0x5854
    jne bad_fcb
    mov dx,3
    mov ah,0x36
    int 0x21
    cmp ax,0xffff
    je bad_disk
    cmp cx,512
    jne bad_disk
    or dx,dx
    jz bad_disk
    cmp bx,dx
    ja bad_disk
    mov dx,1
    mov ah,0x36
    int 0x21
    cmp ax,0xffff
    jne bad_disk
    mov ax,3
    int 0x10
    mov bx,0
    mov dx,0x0506
    mov ah,2
    int 0x10
    mov ax,0x095a
    mov bx,7
    mov cx,1
    int 0x10
    mov ax,0x0800
    xor bx,bx
    int 0x10
    cmp ax,0x075a
    jne bad_video
    mov ax,0x4c00
    int 0x21
bad_fcb:
    mov ax,0x4c0b
    int 0x21
bad_disk:
    mov ax,0x4c0c
    int 0x21
bad_video:
    mov ax,0x4c0d
    int 0x21
name:
    .ascii "C:A*.TXT"
name_end:
    .byte 0
fcb:
    .space 37
