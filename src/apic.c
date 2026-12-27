#include <apic.h>
#include <io.h>
#include <vmm.h>

#define LAPIC_ID 0x20
#define LAPIC_EOI 0xb0
#define LAPIC_SVR 0xf0
#define LAPIC_LVT_TMR 0x320
#define LAPIC_TMR_INIT 0x380
#define LAPIC_TMR_CUR 0x390
#define LAPIC_TMR_DIV 0x3e0

// we just assume this
// we could also query this using limine
#define LAPIC_PHYS (0xfee00000)
#define IOAPIC_PHYS (0xfec00000)

static volatile uint8_t *lapic;
static volatile uint32_t *ioapic;

static uint32_t lapic_ticks_per_10ms;

static inline void lapic_write(uint32_t r, uint32_t v) {
	*(volatile uint32_t *)(lapic + r) = v;
}

static inline uint32_t lapic_read(uint32_t r) {
	return *(volatile uint32_t *)(lapic + r);
}

void lapic_timer_calibrate(void) {
	lapic_write(LAPIC_TMR_DIV, 0x3);
	outb(0x61, (inb(0x61) & ~0x02) | 0x01);
	outb(0x43, 0xB0);
	outb(0x42, 11932 & 0xFF);
	outb(0x42, 11932 >> 8);
	lapic_write(LAPIC_TMR_INIT, 0xFFFFFFFF);
	while (!(inb(0x61) & 0x20)) { }
	lapic_write(LAPIC_LVT_TMR, 1 << 16);
	lapic_ticks_per_10ms = 0xFFFFFFFF - lapic_read(LAPIC_TMR_CUR);
}

// has to run on every bsp
void lapic_timer_start(void) {
	lapic_write(LAPIC_TMR_DIV, 0x3);
	lapic_write(LAPIC_LVT_TMR, 0x20 | (1 << 17));
	lapic_write(LAPIC_TMR_INIT, lapic_ticks_per_10ms);
}

static void ioapic_write(uint8_t r, uint32_t v) {
	ioapic[0] = r;
	ioapic[4] = v;
}

void ioapic_init_keyboard(void) {
	uint32_t dest = lapic_read(LAPIC_ID) >> 24;
	ioapic_write(0x10 + 2 * 1 + 1, dest << 24);
	ioapic_write(0x10 + 2 * 1, 0x21);
}

void apic_init() {
	lapic = phys_to_virt(LAPIC_PHYS);
	ioapic = phys_to_virt(IOAPIC_PHYS);

	uint64_t pml4;
	__asm__ volatile("mov %%cr3, %0" : "=r"(pml4) : : "memory");

	bitmap_allocator_t *ba = MUTEX_LOCK(g_ba);
	vmm_map(ba, pml4, (uint64_t)lapic, LAPIC_PHYS, VMM_PRESENT | VMM_RW | VMM_PCD | VMM_PWT | VMM_XD);
	vmm_map(ba, pml4, (uint64_t)ioapic, IOAPIC_PHYS, VMM_PRESENT | VMM_RW | VMM_PCD | VMM_PWT | VMM_XD);
	MUTEX_UNLOCK(g_ba);

	lapic_timer_calibrate();
	lapic_timer_start();
	ioapic_init_keyboard();
}

void lapic_eoi(void) {
	lapic_write(LAPIC_EOI, 0);
}

// cause a nmi on all cores but the current one
void all_cores_nmi(void) {
	lapic_write(0x300, 0xc4400);
	while (lapic_read(0x300) & (1u << 12))
		asm volatile("pause");
}

// cause a ipi on all cores but the current one
void all_cores_ipi(uint8_t vector) {
	// wait if still pending
	while (lapic_read(0x300) & (1u << 12))
		asm volatile("pause");
	// send the ipi
	lapic_write(0x300, vector | (0b11 << 18));
	// wait till finished
	while (lapic_read(0x300) & (1u << 12))
		asm volatile("pause");
}
