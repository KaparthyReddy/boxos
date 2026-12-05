bits 32

section .text

global enter_user
enter_user:
    mov eax, [esp + 4]
    mov ecx, [esp + 8]
    mov dx, 0x23
    mov ds, dx
    mov es, dx
    mov fs, dx
    mov gs, dx
    push dword 0x23
    push ecx
    push dword 0x202
    push dword 0x1B
    push eax
    iret

section .note.GNU-stack noalloc noexec nowrite progbits
