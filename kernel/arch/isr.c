#include "arch/isr.h"

#include "arch/io.h"
#include "arch/pic.h"
#include "lib/printf.h"
#include "panic.h"

static IrqHandler irq_handlers[16];
static ExceptionHook exception_hook;
static SyscallHandler syscall_handler;
static UserFaultHandler user_fault_handler;

static const char *const exception_names[32] = {
    "divide error",
    "debug",
    "non-maskable interrupt",
    "breakpoint",
    "overflow",
    "bound range exceeded",
    "invalid opcode",
    "device not available",
    "double fault",
    "coprocessor segment overrun",
    "invalid TSS",
    "segment not present",
    "stack-segment fault",
    "general protection fault",
    "page fault",
    "reserved",
    "x87 floating-point error",
    "alignment check",
    "machine check",
    "SIMD floating-point error",
    "virtualization error",
    "control protection error",
    "reserved",
    "reserved",
    "reserved",
    "reserved",
    "reserved",
    "reserved",
    "reserved",
    "reserved",
    "reserved",
    "reserved",
};

void irq_register(int irq, IrqHandler fn) {
    if (irq >= 0 && irq < 16) {
        irq_handlers[irq] = fn;
    }
}

void trap_set_exception_hook(ExceptionHook hook) {
    exception_hook = hook;
}

void trap_set_syscall_handler(SyscallHandler fn) {
    syscall_handler = fn;
}

void trap_set_user_fault_handler(UserFaultHandler fn) {
    user_fault_handler = fn;
}

static __attribute__((noreturn)) void exception_panic(const TrapFrame *tf) {
    uint32_t cr2 = 0;
    __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
    const char *name = tf->vector < 32 ? exception_names[tf->vector] : "unexpected vector";
    kprintf("\nEXCEPTION %u: %s (error code %08x)\n", tf->vector, name, tf->error);
    kprintf("eip=%08x cs=%04x eflags=%08x ring=%u\n", tf->eip, tf->cs, tf->eflags, tf->cs & 3u);
    kprintf("eax=%08x ebx=%08x ecx=%08x edx=%08x\n", tf->eax, tf->ebx, tf->ecx, tf->edx);
    kprintf("esi=%08x edi=%08x ebp=%08x\n", tf->esi, tf->edi, tf->ebp);
    if (tf->vector == 14) {
        kprintf("cr2=%08x\n", cr2);
    }
    kpanic("unhandled exception");
}

void trap_handler(TrapFrame *tf) {
    uint32_t v = tf->vector;
    if (v < 32) {
        if ((tf->cs & 3u) == 3u && user_fault_handler != NULL) {
            user_fault_handler(tf);
        }
        if (exception_hook != NULL && exception_hook(tf)) {
            return;
        }
        exception_panic(tf);
    }
    if (v < 48) {
        int irq = (int)v - 32;
        if (pic_handle_spurious(irq)) {
            return;
        }
        pic_eoi(irq);
        if (irq_handlers[irq] != NULL) {
            irq_handlers[irq](tf);
        }
        return;
    }
    if (v == 0x80) {
        if (syscall_handler != NULL) {
            syscall_handler(tf);
        } else {
            tf->eax = (uint32_t)-1;
        }
        return;
    }
    exception_panic(tf);
}
