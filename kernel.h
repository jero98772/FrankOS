#pragma once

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

constexpr u32 KERNEL_BASE         = 0x80000000;
constexpr u32 HEAP_START          = 0x80200000;
constexpr u32 HEAP_END            = 0x80800000;

/* Memory-mapped read/write helpers (for UART, CLINT, etc.) */
inline u32 mmio_read32(volatile void* addr) {
    return *(volatile u32*)addr;
}
inline void mmio_write32(volatile void* addr, u32 val) {
    *(volatile u32*)addr = val;
}
inline u8 mmio_read8(volatile void* addr) {
    return *(volatile u8*)addr;
}
inline void mmio_write8(volatile void* addr, u8 val) {
    *(volatile u8*)addr = val;
}

/* RISC-V CSR read/write helpers */
inline u32 csr_read(u32 csr) {
    u32 val;
    asm volatile ("csrr %0, %1" : "=r"(val) : "i"(csr));
    return val;
}
inline void csr_write(u32 csr, u32 val) {
    asm volatile ("csrw %0, %1" : : "i"(csr), "r"(val));
}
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

inline void memcpy(void* dest, const void* src, usize n) {
    u8* d = (u8*)dest;
    const u8* s = (const u8*)src;
    for (usize i = 0; i < n; ++i) d[i] = s[i];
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
