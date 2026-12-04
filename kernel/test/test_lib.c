#include "bootinfo.h"
#include "lib/printf.h"
#include "lib/string.h"
#include "test/check.h"

void test_string(void) {
    char a[16];
    memset(a, 'x', sizeof a);
    CHECK(a[0] == 'x' && a[15] == 'x');
    memcpy(a, "hello", 6);
    CHECK_STR(a, "hello");
    CHECK_INT(strlen(a), 5);

    char b[16] = "abcdefgh";
    memmove(b + 2, b, 6);
    CHECK(memcmp(b, "ababcdef", 8) == 0);
    char c[16] = "abcdefgh";
    memmove(c, c + 2, 6);
    CHECK(memcmp(c, "cdefghgh", 8) == 0);

    CHECK(memcmp("abc", "abd", 3) < 0);
    CHECK(memcmp("abc", "abc", 3) == 0);
    CHECK(strcmp("abc", "abc") == 0);
    CHECK(strcmp("abc", "abd") < 0);
    CHECK(strcmp("b", "abc") > 0);
    CHECK(strncmp("abcdef", "abcxyz", 3) == 0);
    CHECK(strncmp("abcdef", "abcxyz", 4) != 0);

    const char *s = "hello";
    CHECK(strchr(s, 'l') == s + 2);
    CHECK(strchr(s, 'z') == NULL);
    CHECK(strchr(s, '\0') == s + 5);

    char d[8];
    memset(d, 'q', sizeof d);
    strncpy(d, "hi", sizeof d);
    CHECK(d[0] == 'h' && d[1] == 'i' && d[2] == '\0' && d[7] == '\0');
}

void test_printf(void) {
    char buf[64];
    ksnprintf(buf, sizeof buf, "%d", 42);
    CHECK_STR(buf, "42");
    ksnprintf(buf, sizeof buf, "%d", -7);
    CHECK_STR(buf, "-7");
    ksnprintf(buf, sizeof buf, "%u", 4000000000u);
    CHECK_STR(buf, "4000000000");
    ksnprintf(buf, sizeof buf, "%x", 255);
    CHECK_STR(buf, "ff");
    ksnprintf(buf, sizeof buf, "%X", 255);
    CHECK_STR(buf, "FF");
    ksnprintf(buf, sizeof buf, "%08x", 0xBEEFu);
    CHECK_STR(buf, "0000beef");
    ksnprintf(buf, sizeof buf, "%5d", 42);
    CHECK_STR(buf, "   42");
    ksnprintf(buf, sizeof buf, "%-5d|", 42);
    CHECK_STR(buf, "42   |");
    ksnprintf(buf, sizeof buf, "%05d", -42);
    CHECK_STR(buf, "-0042");
    ksnprintf(buf, sizeof buf, "%s", "hi");
    CHECK_STR(buf, "hi");
    ksnprintf(buf, sizeof buf, "%5s", "hi");
    CHECK_STR(buf, "   hi");
    ksnprintf(buf, sizeof buf, "%-5s|", "hi");
    CHECK_STR(buf, "hi   |");
    ksnprintf(buf, sizeof buf, "%c%c", 'o', 'k');
    CHECK_STR(buf, "ok");
    ksnprintf(buf, sizeof buf, "100%%");
    CHECK_STR(buf, "100%");
    ksnprintf(buf, sizeof buf, "%p", (void *)0x1000);
    CHECK_STR(buf, "0x00001000");
    ksnprintf(buf, sizeof buf, "%lu %zu", 7ul, (size_t)9);
    CHECK_STR(buf, "7 9");
    ksnprintf(buf, sizeof buf, "%d", 0);
    CHECK_STR(buf, "0");
    ksnprintf(buf, sizeof buf, "%d", -2147483647 - 1);
    CHECK_STR(buf, "-2147483648");

    const char *nothing = NULL;
    ksnprintf(buf, sizeof buf, "%s", nothing);
    CHECK_STR(buf, "(null)");

    char small[4];
    int n = ksnprintf(small, sizeof small, "abcdef");
    CHECK_INT(n, 6);
    CHECK_STR(small, "abc");
}

void test_bootinfo(void) {
    const BootInfo *bi = bootinfo();
    CHECK(bi->e820_count > 0);
    CHECK(bi->e820_count <= BOOTINFO_MAX_ENTRIES);
    CHECK(bootinfo_usable_kb() >= 16 * 1024);
    CHECK_INT(bi->boot_drive, 0x80);
}
