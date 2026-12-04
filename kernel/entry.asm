bits 32

extern kernel_main
extern __bss_start
extern __bss_end

section .text.start
global _start
_start:
    cld
    mov esp, 0x90000
    xor ebp, ebp
    mov edi, __bss_start
    mov ecx, __bss_end
    sub ecx, edi
    xor eax, eax
    rep stosb
    call kernel_main
.halt:
    cli
    hlt
    jmp .halt

section .note.GNU-stack noalloc noexec nowrite progbits
