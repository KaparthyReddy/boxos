bits 16
org 0x7E00

BOOTINFO        equ 0x5000
KERNEL_ENTRY    equ 0x10000
CODE_SEL        equ 0x08
DATA_SEL        equ 0x10

stage2:
    xor ax, ax
    mov ds, ax
    mov es, ax
    movzx eax, dl
    mov [BOOTINFO + 4], eax
    mov dword [BOOTINFO + 8], 0
    mov dword [BOOTINFO + 12], 0

    mov si, msg_stage2
    call print

    call detect_memory
    call enable_a20

    cli
    lgdt [gdt_descriptor]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp CODE_SEL:protected_mode

detect_memory:
    xor ebx, ebx
    xor bp, bp
    mov di, BOOTINFO + 16
.next:
    mov eax, 0xE820
    mov edx, 0x534D4150
    mov ecx, 24
    mov dword [di + 20], 1
    int 0x15
    jc .done
    cmp eax, 0x534D4150
    jne .done
    mov ecx, [di + 8]
    or ecx, [di + 12]
    jz .skip
    inc bp
    add di, 24
.skip:
    test ebx, ebx
    jz .done
    cmp bp, 64
    jb .next
.done:
    movzx eax, bp
    mov [BOOTINFO], eax
    ret

enable_a20:
    in al, 0x92
    test al, 2
    jnz .done
    or al, 2
    and al, 0xFE
    out 0x92, al
.done:
    ret

print:
    lodsb
    test al, al
    jz .done
    mov ah, 0x0E
    mov bx, 0x0007
    int 0x10
    jmp print
.done:
    ret

msg_stage2: db "boxos: stage2", 13, 10, 0

align 8
gdt_start:
    dq 0
gdt_code:
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 10011010b
    db 11001111b
    db 0x00
gdt_data:
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 10010010b
    db 11001111b
    db 0x00
gdt_end:

gdt_descriptor:
    dw gdt_end - gdt_start - 1
    dd gdt_start

bits 32
protected_mode:
    mov ax, DATA_SEL
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x90000
    mov eax, KERNEL_ENTRY
    jmp eax
