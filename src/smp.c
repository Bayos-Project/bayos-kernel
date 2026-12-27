#include <smp.h>
#include <io.h>
#include <kheap.h>
#include <stdint.h>
#include <printk.h>
#include <gdt.h>
#include <interrupts.h>
#include <syscall.h>
#include <fpu.h>
#include <apic.h>
#include <bootl.h>
#include <memory.h>
#include <spinlock.h>

#define GS_BASE 0xC0000101

void init_percpu_here(percpu_t *pc) {
	pc->self = pc;
	wrmsr(GS_BASE, (uint64_t)pc);
}

percpu_t *get_percpu(void) {
	percpu_t *pc;
	asm volatile("movq %%gs:0, %0" : "=r"(pc));
	return pc;
}

extern process_t init_process;

static void run_on_all_bsp(struct limine_mp_info *cpu) {
	// first reload the gdt
	load_gdt();
	reload_segments();

	// then init the percpu struct
	init_percpu_here((percpu_t*)cpu->extra_argument);

	// next add a tss entry
	add_tss_and_load(get_percpu()->id);
	
	// then load the idt
	// every core gets the same idt for now
	load_idtr();

	// reload the pml4
	uint64_t cr3 = init_process.cr3;
	asm volatile("mov %0, %%cr3" :: "r"(cr3) : "memory");

	// some things for userspace
	fpu_init();
	syscall_init();

	// init the lapic timer
	lapic_timer_start();
	get_percpu()->current = NULL;

	// switch the stack
	asm volatile("sti");
#define STACK_SIZE 0x2000
	heap_t *al = NULL;
	while (!al) {
		al = MUTEX_TRY_LOCK(g_kheap);
		asm volatile("pause");
	}
	uint8_t *stack = heap_alloc(al, STACK_SIZE);
	MUTEX_UNLOCK(g_kheap);
	stack += STACK_SIZE;
	asm volatile(
		"mov %0, %%rsp;"
		"xor %%ebp, %%ebp;"
		"mov %0, %%rdi;"
		"call *%1;"
		"ud2"
		:: "r"(stack), "r"(idle_loop) : "memory");
	__builtin_unreachable();
}

static void run_on_main_cpu(struct limine_mp_info *cpu) {
	get_percpu()->id = 0;
}

static volatile uint64_t num_of_cores_v;

void bring_up_cores(struct limine_mp_response *lmp) {
	if (!lmp) {
		// this basically means we only have on core
		printk(QEMU_SERIAL | FB, "ERROR: no smp info\n");
		asm volatile("cli; hlt");
		return;
	}

	uint64_t cpu_count = lmp->cpu_count;
	printk(QEMU_SERIAL, "Number of CPUs: 0x%x\n", cpu_count);

	num_of_cores_v = cpu_count;

	percpu_t *bsp_percpu = kmalloc(sizeof(percpu_t) * cpu_count);
	int res = allocate_gdt_structures(cpu_count);
	if (res || !bsp_percpu) {
		printk(QEMU_SERIAL | FB, "ERROR: could not allocate structures for cpus\n");
		asm volatile("cli; hlt");
		return;
	}

	for (uint64_t i = 0, id = 0; i < cpu_count; i++) {
		struct limine_mp_info *cpu = lmp->cpus[i];

		if (cpu->lapic_id == lmp->bsp_lapic_id) {
			run_on_main_cpu(cpu);
			continue;
		}

		bsp_percpu[i].id = ++id;

		cpu->extra_argument = (uint64_t)&bsp_percpu[i];
		__atomic_store_n(&cpu->goto_address, run_on_all_bsp, __ATOMIC_SEQ_CST);
	}
}

uint64_t num_of_cores(void) {
	return num_of_cores_v;
}
