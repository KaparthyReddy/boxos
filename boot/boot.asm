bits 16
org 0x7C00

STAGE2_ADDR     equ 0x7E00
STAGE2_LBA      equ 1
STAGE2_SECTORS  equ 8
KERNEL_LBA      equ 9
KERNEL_SECTORS  equ 896
KERNEL_SEGMENT  equ 0x1000
CHUNK_SECTORS   equ 64

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti
    mov [boot_drive], dl

    mov si, msg_boot
    call print

    mov ah, 0x41
    mov bx, 0x55AA
    mov dl, [boot_drive]
    int 0x13
    jc no_lba
    cmp bx, 0xAA55
    jne no_lba

    mov word [dap_count], STAGE2_SECTORS
    mov word [dap_offset], STAGE2_ADDR
    mov word [dap_segment], 0
    mov dword [dap_lba], STAGE2_LBA
    call read_sectors

    mov word [dap_segment], KERNEL_SEGMENT
    mov word [dap_offset], 0
    mov dword [dap_lba], KERNEL_LBA
    mov cx, KERNEL_SECTORS / CHUNK_SECTORS
.chunk:
    push cx
    mov word [dap_count], CHUNK_SECTORS
    call read_sectors
    pop cx
    add dword [dap_lba], CHUNK_SECTORS
    add word [dap_segment], CHUNK_SECTORS * 512 / 16
    loop .chunk

    mov dl, [boot_drive]
    jmp 0x0000:STAGE2_ADDR

read_sectors:
    mov si, dap
    mov dl, [boot_drive]
    mov ah, 0x42
    int 0x13
    jc disk_error
    ret

disk_error:
    mov si, msg_disk
    call print
    jmp halt

no_lba:
    mov si, msg_lba
    call print

halt:
    cli
    hlt
    jmp halt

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

dap:
    db 0x10
    db 0
dap_count:   dw 0
dap_offset:  dw 0
dap_segment: dw 0
dap_lba:     dq 0

boot_drive: db 0
msg_boot:   db "boxos: boot", 13, 10, 0
msg_disk:   db "boxos: disk read error", 13, 10, 0
msg_lba:    db "boxos: BIOS lacks LBA support", 13, 10, 0

times 510 - ($ - $$) db 0
dw 0xAA55
