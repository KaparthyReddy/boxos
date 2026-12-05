#ifndef BOXOS_ARCH_ISR_H
#define BOXOS_ARCH_ISR_H

#include <stdbool.h>
#include <stdint.h>

typedef struct TrapFrame {
    uint32_t gs, fs, es, ds;
    uint32_t edi, esi, ebp, esp_unused, ebx, edx, ecx, eax;
    uint32_t vector, error;
    uint32_t eip, cs, eflags;
    uint32_t user_esp, user_ss;
} TrapFrame;

typedef void (*IrqHandler)(TrapFrame *tf);
typedef bool (*ExceptionHook)(TrapFrame *tf);
typedef void (*SyscallHandler)(TrapFrame *tf);
typedef void (*UserFaultHandler)(TrapFrame *tf);

extern const uint32_t isr_stub_table[48];
void isr_syscall(void);

void irq_register(int irq, IrqHandler fn);
void trap_set_exception_hook(ExceptionHook hook);
void trap_set_syscall_handler(SyscallHandler fn);
void trap_set_user_fault_handler(UserFaultHandler fn);
void trap_handler(TrapFrame *tf);

#endif
