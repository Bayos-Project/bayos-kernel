#include <interrupts.h>
#include <printk.h>
#include <io.h>
#include <apic.h>
#include <smp.h>
#include <vmm.h>
#include <apic.h>

static int panic_flag = 0;

__attribute__((interrupt))
void nmi_handler(iret_frame_t *frame) {
	(void)frame;

	// if the panic flag is set, we have to halt this core
	// since the nmi was caused by the exeception handler
	// of the panicing core
	if (__atomic_load_n(&panic_flag, __ATOMIC_SEQ_CST))
		asm volatile("cli; hlt");

	// ignore other nmis
}

__attribute__((interrupt))
void tlb_shootdown_handler(iret_frame_t *frame) {
	(void)frame;

	// call the function that handles the shootdown
	handle_tlb_shootdown();

	// ack the interrupt
	lapic_eoi();
}

// this function assumes
// 	the kernel is mapped
// 	percpu is setup correctly
// 	framebuffer is mapped
// 	lapic is mapped
// we should change that, at least for double faults
void exception_handler(uint64_t num, uint64_t err, iret_frame_t *frame) {
	asm volatile("cli");

	// set the panic flag
	// if it is already set, we halt
	if (__atomic_exchange_n(&panic_flag, 1, __ATOMIC_SEQ_CST))
		asm volatile("cli; hlt");

	// if an exception happens below here all cores just halt

	// halt all other cores
	all_cores_nmi();

	// print info about the system state
 	printk(QEMU_SERIAL | EARLY, "exception 0x%x occured on cpu 0x%x\nError: 0x%x\n", num, get_percpu()->id, err);

	uint64_t cr2;
	asm volatile("mov %%cr2, %0" : "=r"(cr2));
	printk(QEMU_SERIAL | EARLY,
	       "CR2: 0x%x\nRIP: 0x%x\nCS: 0x%x\nFLAGS: 0x%x\nRSP: 0x%x\nSS: 0x%x\n", cr2, frame->rip, frame->cs, frame->flags, frame->rsp, frame->ss);

	printk(QEMU_SERIAL | EARLY, "halting execution");

	// halt this core
	// the whole system is halted now
	asm volatile("cli; hlt");
}

typedef struct {
	uint16_t isr_low;
	uint16_t kernel_cs;
	uint8_t ist;
	uint8_t attr;
	uint16_t isr_mid;
	uint32_t isr_high;
	uint32_t reserved;
} __attribute__((packed)) idt_entry_t;

__attribute__((aligned(0x10)))
static idt_entry_t idt[0x100];

typedef struct {
	uint16_t size;
	idt_entry_t *idt;
} __attribute__((packed)) idtr_t;

void idt_set_descriptor(uint8_t entry, uint64_t isr, uint8_t flags, uint8_t ist) {
	idt[entry].isr_low = isr & 0xffff;
	idt[entry].kernel_cs = 0x8;
	idt[entry].ist = ist & 0x7;
	idt[entry].attr = flags;
	idt[entry].isr_mid = (isr >> 16) & 0xffff;
	idt[entry].isr_high = (isr >> 32) & 0xffffffff;
	idt[entry].reserved = 0;
}

extern uint64_t isr_stub_table[32];

__attribute__((interrupt))
void spurious_handler(iret_frame_t *frame) {
	(void)frame;
}

static volatile idtr_t idtr;

void load_idtr(void) {
	asm volatile("lidt %0" : : "m"(idtr) : "memory");
}

void exceptions_init(void) {
	idtr.size = sizeof(idt) - 1;
	idtr.idt = idt;

	for (int i = 0; i < 32; i++) {
		if (i == 0x8) {
			// we should probably use a different handler for double fault
			// since this one assumes the kernel is mapped into address space
			// corretly
			idt_set_descriptor(i, isr_stub_table[i], 0x8e, 1);
		} else if (i == 0x2) {
			// this is the nmi vector. for smp we have to use another handler
			// than the default one for this
			idt_set_descriptor(i, (uintptr_t)&nmi_handler, 0x2, 0);
		}
		else {
			idt_set_descriptor(i, isr_stub_table[i], 0x8e, 0);
		}
	}

	idt_set_descriptor(0xff, (uintptr_t)&spurious_handler, 0x8e, 0);
	idt_set_descriptor(0xa0, (uintptr_t)&tlb_shootdown_handler, 0x8e, 0);

	load_idtr();
}
