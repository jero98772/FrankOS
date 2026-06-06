// =============================================================================
// kernel.h — Shared Kernel Types, Constants, and Forward Declarations
// =============================================================================
// Every kernel component includes this header. It defines:
//   - Fundamental integer types (no standard library available in a bare kernel)
//   - Key constants (addresses, sizes)
//   - Shared data structures used across subsystems
//   - Inline utility functions used everywhere (port I/O, string ops)
// =============================================================================
#pragma once

// ─── Primitive types ──────────────────────────────────────────────────────────
// We have no libc, so define our own sized types.
using u8  = unsigned char;
using u16 = unsigned short;
using u32 = unsigned int;
using u64 = unsigned long long;
using i8  = signed char;
using i16 = signed short;
using i32 = signed int;
using i64 = signed long long;
using usize = u32;             // Platform pointer size (32-bit)
using uintptr_t = u32;

// ─── Memory layout constants ──────────────────────────────────────────────────
constexpr u32 KERNEL_VIRTUAL_BASE = 0x00100000; // 1 MB — where kernel is loaded
constexpr u32 HEAP_START          = 0x00200000; // 2 MB — kernel heap start
constexpr u32 HEAP_END            = 0x00400000; // 4 MB — kernel heap end (2MB heap)
constexpr u32 KERNEL_STACK_TOP    = 0x00090000; // Stack top (set in boot.asm)

// ─── Port I/O inline functions ────────────────────────────────────────────────
// The x86 has a separate I/O address space accessed with IN/OUT instructions.
// These inline wrappers make port I/O look like function calls in C++.

// Write a byte to an I/O port
inline void outb(u16 port, u8 value) {
    asm volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

// Write a 16-bit word to an I/O port
inline void outw(u16 port, u16 value) {
    asm volatile ("outw %0, %1" : : "a"(value), "Nd"(port));
}

// Read a byte from an I/O port
inline u8 inb(u16 port) {
    u8 value;
    asm volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

// Read a 16-bit word from an I/O port
inline u16 inw(u16 port) {
    u16 value;
    asm volatile ("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

// A short I/O delay — used after sending commands to slow hardware like the PIC
inline void io_wait() {
    outb(0x80, 0);              // Write to "POST" port — always safe, causes delay
}

// Enable/disable CPU interrupts
inline void sti() { asm volatile ("sti"); }
inline void cli() { asm volatile ("cli"); }

// Halt the CPU until the next interrupt
inline void hlt() { asm volatile ("hlt"); }

// ─── String utility functions ─────────────────────────────────────────────────
// Minimal implementations of common string functions (no libc available)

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

// ─── Kernel panic ─────────────────────────────────────────────────────────────
// Declared here, defined in kernel.cpp. Prints a message and halts forever.
[[noreturn]] void kernel_panic(const char* message);

// ─── Forward declarations of subsystem init functions ────────────────────────
// Each subsystem exposes an init() function called in order from kernel_main().
void memory_init();
void interrupt_init();
void scheduler_init();
void keyboard_init();
void screen_init();
void filesystem_init();
