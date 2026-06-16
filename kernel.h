#pragma once

using size_t = __SIZE_TYPE__;

using u8  = unsigned char;
using u16 = unsigned short;
using u32 = unsigned int;
using u64 = unsigned long long;
using i8  = signed char;
using i16 = signed short;
using i32 = signed int;
using i64 = signed long long;
using usize = u32;
using uintptr_t = u32;

constexpr u32 HEAP_START          = 0x80200000;
constexpr u32 HEAP_END            = 0x80800000;

/* RISC-V CSR read/write helpers */
inline void csr_set_bits(u32 csr, u32 bits) {
    asm volatile ("csrs %0, %1" : : "i"(csr), "r"(bits));
}
inline void csr_clear_bits(u32 csr, u32 bits) {
    asm volatile ("csrc %0, %1" : : "i"(csr), "r"(bits));
}

inline void wfi() { asm volatile ("wfi"); }

inline usize strlen(const char* s) {
    usize len = 0;
    while (s[len]) ++len;
    return len;
}

inline void memset(void* dest, u8 val, usize n) {
    u8* d = (u8*)dest;
    for (usize i = 0; i < n; ++i) d[i] = val;
}

inline bool streq(const char* a, const char* b) {
    while (*a && *b) {
        if (*a != *b) return false;
        ++a; ++b;
    }
    return *a == *b;
}

[[noreturn]] void kernel_panic(const char* message);

void memory_init();
void interrupt_init();
void scheduler_init();
void keyboard_init();
void screen_init();
void filesystem_init();
