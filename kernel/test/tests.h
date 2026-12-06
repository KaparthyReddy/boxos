#ifndef BOXOS_TEST_TESTS_H
#define BOXOS_TEST_TESTS_H

#define TEST_LIST(X)            \
    X(test_string)              \
    X(test_printf)              \
    X(test_bootinfo)            \
    X(test_gdt)                 \
    X(test_isr_table)           \
    X(test_pic)                 \
    X(test_exceptions)          \
    X(test_timer)               \
    X(test_keyboard)            \
    X(test_pmm)                 \
    X(test_vmm)                 \
    X(test_vmm_copy)            \
    X(test_page_fault)          \
    X(test_heap)                \
    X(test_heap_stress)         \
    X(test_proc_begin)          \
    X(test_user_hello)          \
    X(test_user_crash)          \
    X(test_user_preempt)        \
    X(test_user_sleep)          \
    X(test_user_spawn)          \
    X(test_user_sbrk)           \
    X(test_user_badcall)        \
    X(test_kthread)             \
    X(test_proc_errors)         \
    X(test_proc_end)            \
    X(test_crc32)               \
    X(test_fs_path)             \
    X(test_ramfs)               \
    X(test_ramfs_limit)         \
    X(test_image_validate)      \
    X(test_imagefs)             \
    X(test_overlay_basic)       \
    X(test_overlay_delete)      \
    X(test_overlay_layers)      \
    X(test_overlay_limits)      \
    X(test_fs_leaks)

#endif
