// =============================================================================
// interrupt.cpp — IDT, PIC, and Interrupt Dispatch
// =============================================================================
// The x86 CPU handles interrupts by indexing into the Interrupt Descriptor
// Table (IDT).  Each IDT entry points to an ISR (Interrupt Service Routine).
// When an interrupt fires the CPU:
//   1. Looks up entry [interrupt_number] in the IDT
//   2. Saves EFLAGS, CS, and EIP on the stack (automatically)
//   3. Jumps to the ISR specified in the IDT entry
//
// There are three categories of interrupts:
//   0–31  : CPU exceptions (divide by zero, page fault, etc.)
//   32–47 : Hardware IRQs remapped from the PIC (timer, keyboard, ...)
//   48+   : Software interrupts (syscalls in a full OS)
//
// 8259 PIC remapping:
//   By default the PIC maps IRQs 0–7 to interrupt vectors 8–15 — the same
//   vectors as CPU exceptions!  We remap them to 32–47 to avoid the clash.
// =============================================================================

#include "interrupt.h"
#include "driver/screen.h"

// ─── IDT entry structure ──────────────────────────────────────────────────────
// Each IDT entry (gate descriptor) is 8 bytes:
//   [15:0]  offset_low  — low 16 bits of handler address
//   [31:16] selector    — GDT code segment selector (0x08)
//   [39:32] zero        — reserved
//   [47:40] type_attr   — gate type + DPL + present bit
//   [63:48] offset_high — high 16 bits of handler address
struct __attribute__((packed)) IDTEntry {
    u16 offset_low;
    u16 selector;
    u8  zero;
    u8  type_attr;  // 0x8E = interrupt gate, ring 0, present
    u16 offset_high;
};

// IDT pointer structure loaded by the LIDT instruction
struct __attribute__((packed)) IDTPointer {
    u16 limit;      // Size of IDT in bytes minus 1
    u32 base;       // Linear address of IDT
};

// The IDT itself — 256 entries
static IDTEntry idt_table[256];
static IDTPointer idt_ptr;

// Per-IRQ handler table (for hardware IRQs 0–15)
static InterruptHandler irq_handlers[16] = {};

// Timer tick counter — incremented once per timer IRQ
u32 g_tick_count = 0;

// ─── 8259 PIC ports ───────────────────────────────────────────────────────────
// The system has two PIC chips (master and slave) daisy-chained.
constexpr u16 PIC1_CMD  = 0x20;
constexpr u16 PIC1_DATA = 0x21;
constexpr u16 PIC2_CMD  = 0xA0;
constexpr u16 PIC2_DATA = 0xA1;
constexpr u8  PIC_EOI   = 0x20;   // End-Of-Interrupt command byte

// ICW = Initialization Command Word (byte sequence to program the PIC)
constexpr u8  ICW1_ICW4 = 0x01;   // ICW4 will follow
constexpr u8  ICW1_INIT = 0x10;   // Start initialisation sequence
constexpr u8  ICW4_8086 = 0x01;   // 8086 mode (not MCS-80)

// ─── IDT helpers ──────────────────────────────────────────────────────────────
// Encode a handler function pointer into an IDT gate descriptor.
static void idt_set_gate(u8 num, u32 base, u16 selector, u8 flags) {
    idt_table[num].offset_low  = base & 0xFFFF;
    idt_table[num].offset_high = (base >> 16) & 0xFFFF;
    idt_table[num].selector    = selector;
    idt_table[num].zero        = 0;
    idt_table[num].type_attr   = flags;
}

// ─── PIC remapping ────────────────────────────────────────────────────────────
// Remap PIC so IRQ0 → vector 32, IRQ8 → vector 40.
static void pic_remap() {
    // Read and discard current masks (resets the PIC data port state)
    (void)inb(PIC1_DATA);
    (void)inb(PIC2_DATA);

    // Start initialisation (cascade mode)
    outb(PIC1_CMD, ICW1_INIT | ICW1_ICW4);  io_wait();
    outb(PIC2_CMD, ICW1_INIT | ICW1_ICW4);  io_wait();

    // ICW2: Set vector offsets
    outb(PIC1_DATA, 32);   io_wait();   // Master: IRQ0 → int 32
    outb(PIC2_DATA, 40);   io_wait();   // Slave:  IRQ8 → int 40

    // ICW3: Tell master about slave on IR2, tell slave its cascade identity
    outb(PIC1_DATA, 4);    io_wait();   // Master: slave on IRQ2 (bit mask)
    outb(PIC2_DATA, 2);    io_wait();   // Slave: cascade identity = 2

    // ICW4: Set 8086 mode
    outb(PIC1_DATA, ICW4_8086);  io_wait();
    outb(PIC2_DATA, ICW4_8086);  io_wait();

    // Restore masks (mask everything except IRQ0 timer and IRQ1 keyboard)
    outb(PIC1_DATA, 0xFC);  // Enable IRQ0 (timer) and IRQ1 (keyboard) only
    outb(PIC2_DATA, 0xFF);  // Disable all slave IRQs for now
}

// ─── irq_send_eoi ─────────────────────────────────────────────────────────────
void irq_send_eoi(u32 irq_num) {
    if (irq_num >= 8)
        outb(PIC2_CMD, PIC_EOI);    // ACK slave for IRQs 8–15
    outb(PIC1_CMD, PIC_EOI);        // ACK master for all IRQs
}

// ─── irq_register_handler ─────────────────────────────────────────────────────
void irq_register_handler(u32 irq_num, InterruptHandler handler) {
    if (irq_num < 16)
        irq_handlers[irq_num] = handler;
}

// ─── Common C++ exception handler ─────────────────────────────────────────────
// Called by all the CPU exception stubs below.
// In a real OS this would deliver a signal to the faulting process.
extern "C" void exception_handler_common(u32 num) {
    const char* names[] = {
        "Divide by Zero", "Debug", "NMI", "Breakpoint",
        "Overflow", "Bound Range", "Invalid Opcode", "Device Not Available",
        "Double Fault", "Coprocessor Overrun", "Invalid TSS", "Segment Not Present",
        "Stack Fault", "General Protection", "Page Fault", "Reserved"
    };
    screen_set_color(VGA_COLOR_WHITE, VGA_COLOR_RED);
    screen_puts("\n*** CPU EXCEPTION ");
    if (num < 16) screen_puts(names[num]);
    screen_puts(" ***\n");
    kernel_panic("Unhandled CPU exception");
}

// ─── Common IRQ handler ────────────────────────────────────────────────────────
// Called by all hardware IRQ stubs.  Dispatches to the registered C++ handler.
extern "C" void irq_handler_common(u32 irq_num) {
    // Dispatch to the registered handler (if any)
    u32 local = irq_num - 32;           // Convert vector → IRQ line 0–15
    if (local < 16 && irq_handlers[local])
        irq_handlers[local](local);

    // If no handler is registered, just acknowledge and move on
    irq_send_eoi(local);
}

// ─── ISR stubs ────────────────────────────────────────────────────────────────
// These tiny assembly trampolines are necessary because C++ calling conventions
// don't match the state the CPU expects when entering an ISR.  Each stub:
//   1. Pushes its interrupt number onto the stack
//   2. Calls the C++ handler
//   3. Cleans up and returns with IRET
//
// We use GCC's asm() to generate them inline.  The "interrupt" attribute on a
// function would work in some compilers, but the manual stub approach is more
// portable and educational.

// Macro to generate an exception stub (no error code pushed by CPU)
#define EXCEPTION_STUB(num) \
    extern "C" void __attribute__((naked)) isr##num() { \
        asm volatile( \
            "pushal\n"                   \
            "push $" #num "\n"           \
            "call exception_handler_common\n" \
            "add $4, %%esp\n"            \
            "popal\n"                    \
            "iret\n"                     \
            : : : "memory"); \
    }

// Macro for an IRQ stub (hardware interrupt, vector = 32 + irq_line)
#define IRQ_STUB(irq, vector) \
    extern "C" void __attribute__((naked)) irq_stub##irq() { \
        asm volatile( \
            "pushal\n"                   \
            "push $" #vector "\n"        \
            "call irq_handler_common\n"  \
            "add $4, %%esp\n"            \
            "popal\n"                    \
            "iret\n"                     \
            : : : "memory"); \
    }

// Generate exception stubs for vectors 0–15 (CPU exceptions)
EXCEPTION_STUB(0)   // Divide by Zero
EXCEPTION_STUB(1)   // Debug
EXCEPTION_STUB(2)   // Non-maskable Interrupt
EXCEPTION_STUB(3)   // Breakpoint
EXCEPTION_STUB(4)   // Overflow
EXCEPTION_STUB(5)   // Bound Range Exceeded
EXCEPTION_STUB(6)   // Invalid Opcode
EXCEPTION_STUB(7)   // Device Not Available
EXCEPTION_STUB(8)   // Double Fault
EXCEPTION_STUB(9)   // Coprocessor Segment Overrun
EXCEPTION_STUB(10)  // Invalid TSS
EXCEPTION_STUB(11)  // Segment Not Present
EXCEPTION_STUB(12)  // Stack Fault
EXCEPTION_STUB(13)  // General Protection Fault
EXCEPTION_STUB(14)  // Page Fault
EXCEPTION_STUB(15)  // Reserved

// Generate IRQ stubs for IRQ0–IRQ7 (mapped to vectors 32–39)
IRQ_STUB(0, 32)   // Timer
IRQ_STUB(1, 33)   // Keyboard
IRQ_STUB(2, 34)
IRQ_STUB(3, 35)
IRQ_STUB(4, 36)
IRQ_STUB(5, 37)
IRQ_STUB(6, 38)
IRQ_STUB(7, 39)

// ─── interrupt_init ───────────────────────────────────────────────────────────
void interrupt_init() {
    // Set up the IDT pointer structure
    idt_ptr.limit = sizeof(IDTEntry) * 256 - 1;
    idt_ptr.base  = (u32)&idt_table;

    // Zero out the IDT
    memset(&idt_table, 0, sizeof(idt_table));

    // Install exception handlers (vectors 0–15)
    idt_set_gate(0,  (u32)isr0,  0x08, 0x8E);
    idt_set_gate(1,  (u32)isr1,  0x08, 0x8E);
    idt_set_gate(2,  (u32)isr2,  0x08, 0x8E);
    idt_set_gate(3,  (u32)isr3,  0x08, 0x8E);
    idt_set_gate(4,  (u32)isr4,  0x08, 0x8E);
    idt_set_gate(5,  (u32)isr5,  0x08, 0x8E);
    idt_set_gate(6,  (u32)isr6,  0x08, 0x8E);
    idt_set_gate(7,  (u32)isr7,  0x08, 0x8E);
    idt_set_gate(8,  (u32)isr8,  0x08, 0x8E);
    idt_set_gate(9,  (u32)isr9,  0x08, 0x8E);
    idt_set_gate(10, (u32)isr10, 0x08, 0x8E);
    idt_set_gate(11, (u32)isr11, 0x08, 0x8E);
    idt_set_gate(12, (u32)isr12, 0x08, 0x8E);
    idt_set_gate(13, (u32)isr13, 0x08, 0x8E);
    idt_set_gate(14, (u32)isr14, 0x08, 0x8E);
    idt_set_gate(15, (u32)isr15, 0x08, 0x8E);

    // Install IRQ handlers (vectors 32–39)
    idt_set_gate(32, (u32)irq_stub0, 0x08, 0x8E);
    idt_set_gate(33, (u32)irq_stub1, 0x08, 0x8E);
    idt_set_gate(34, (u32)irq_stub2, 0x08, 0x8E);
    idt_set_gate(35, (u32)irq_stub3, 0x08, 0x8E);
    idt_set_gate(36, (u32)irq_stub4, 0x08, 0x8E);
    idt_set_gate(37, (u32)irq_stub5, 0x08, 0x8E);
    idt_set_gate(38, (u32)irq_stub6, 0x08, 0x8E);
    idt_set_gate(39, (u32)irq_stub7, 0x08, 0x8E);

    // Remap the PIC and load the IDT
    pic_remap();
    asm volatile ("lidt [%0]" : : "m"(idt_ptr));
}