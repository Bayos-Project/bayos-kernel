#include <stdint.h>
#include <stddef.h>
#include <fpu.h>
#include <stdbool.h>
#include <framebuffer.h>
#include <bootl.h>
#include <printk.h>
#include <interrupts.h>
#include <gdt.h>
#include <pmm.h>
#include <vmm.h>
#include <kheap.h>
#include <sched.h>
#include <pipe.h>
#include <initramfs.h>
#include <elf.h>
#include <memory.h>
#include <io.h>
#include <syscall.h>
#include <keyboard.h>
#include <console.h>
#include <smp.h>
#include <apic.h>
#include <limine.h>

#define hcf() asm volatile("cli; hlt");

// this function sets up the syscall interface
// sets up the memory for the userspace program
// , loads it into the, address space, switches cpu to ring 3
// and jumps to the entry (the process becomes the init process)
void setup_enter_userspace_proc(void);

__attribute__((noreturn))
void reclaim_limine_memory(uint8_t *stack);

extern process_t init_process;

// global variables
static framebuffer_t fb;
static bitmap_allocator_t frame_allocator;
static heap_t kheap;
static mutex_t mutex_list[3] = {0};
static percpu_t pc;


void _start(void) {
	if (!get_boot_data(BOOT_BASE_REVISION)) {
		hcf();
	}

	struct limine_framebuffer_response *fb_info = get_boot_data(BOOT_FRAMEBUFFER);
	if (!fb_info || fb_info->framebuffer_count < 1) {
		hcf();
	}

	framebuffer_init(fb_info->framebuffers[0], &fb);

	early_printk_init(&fb);

	printk(QEMU_SERIAL | EARLY, "BAYOS\n");
	printk(QEMU_SERIAL | EARLY, "[OK] Framebuffer\n");

	gdt_init();
	printk(QEMU_SERIAL | EARLY, "[OK] GDT\n");

	exceptions_init();
	printk(QEMU_SERIAL | EARLY, "[OK] Exceptions\n");

	struct limine_memmap_response *mm_info = get_boot_data(BOOT_MEMORY_MAP);
	if (!mm_info) {
		printk(QEMU_SERIAL | EARLY, "[FAIL] no memory map provided by limine\n");
		hcf();
	}

	struct limine_hhdm_response *hhdm_info = get_boot_data(BOOT_HHDM);
	if (!hhdm_info) {
		printk(QEMU_SERIAL | EARLY, "[FAIL] no hhdm mapping provided by limine\n");
		hcf();
	}

	bitmap_allocator_init(mm_info, hhdm_info->offset, &frame_allocator);
	printk(QEMU_SERIAL | EARLY, "[OK] Bitmap Allocator\n");

	if (vmm_init(&frame_allocator) != VMM_OK) {
		printk(QEMU_SERIAL | EARLY, "[FAIL] initialize VMM failed\n");
		hcf();
	}

	printk(QEMU_SERIAL | EARLY, "[OK] VMM\n");

	uint64_t pml4;
	__asm__ volatile("mov %%cr3, %0" : "=r"(pml4) : : "memory");
	if (kheap_init(&frame_allocator, pml4, &kheap) != KHEAP_OK) {
		printk(QEMU_SERIAL | EARLY, "[FAIL] initialize kheap failed\n");
		hcf();
	}
	printk(QEMU_SERIAL | EARLY, "[OK] HEAP\n");

	init_percpu_here(&pc);

	keyboard_init();
	printk(QEMU_SERIAL | EARLY, "[OK] Keyboard\n");

	// this is where mutexes for global variables are created
	// mutexes are used like so: (example for bitmap_allocator)
	// 	bitmap_allocator_t *ba = MUTEX_LOCK(g_ba);
	// 	... use the frame allocator
	// 	... NEVER take more than one mutex at once
	// 	MUTEX_UNLOCK(g_ba);

	g_ba.data = &frame_allocator;
	g_ba.lock = mutex_create(&mutex_list[0]);
	g_fb.data = &fb;
	g_fb.lock = mutex_create(&mutex_list[1]);
	g_kheap.data = &kheap;
	g_kheap.lock = mutex_create(&mutex_list[2]);
	printk(QEMU_SERIAL | EARLY, "[OK] Mutexes\n");

	fpu_init();
	printk(QEMU_SERIAL | EARLY, "[OK] FPU\n");

	apic_init();
	printk(QEMU_SERIAL | EARLY, "[OK] APIC\n");

	// save this for mp startup
	// it will not work with copied values
	struct limine_mp_response *mp_info = get_boot_data(BOOT_MP);

	// reclaim the bootloader reclaimable memory
	copy_boot_data();
	printk(QEMU_SERIAL | EARLY, "[OK] Boot data copied\n");
	// copy the limine page table
	pml4 = vmm_clone_table(&frame_allocator, pml4 & VMM_ADDR_MASK_4K, 4);
	asm volatile("mov %0, %%cr3" :: "r"(pml4) : "memory");

	sched_init();
	printk(QEMU_SERIAL | EARLY, "[OK] Scheduler\n");
	// as soon as the scheduler is started
	// we should only use the global version of things
	// like framebuffer, frame_allocator and so on
	// so printk(EARLY, ... also should not be used anymore
	printk(QEMU_SERIAL | EARLY, "Starting scheduler\n");
	asm volatile("sti");

	setup_enter_userspace_proc();

	bring_up_cores(mp_info);

	// switch our stack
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
		:: "r"(stack), "r"(reclaim_limine_memory) : "memory");
	__builtin_unreachable();
}

__attribute__((noreturn))
void reclaim_limine_memory(uint8_t *stack) {
	// here we have our new stack
	// we can reclaim all limine memory
	
	bitmap_allocator_reclaim();

	asm volatile(
		"mov %0, %%rsp;"
		"xor %%ebp, %%ebp;"
		"call *%1;"
		"ud2"
		:: "r"(stack), "r"(idle_loop) : "memory");
	__builtin_unreachable();

}

void setup_enter_userspace_proc(void) {
	process_t *proc = kmalloc(sizeof(*proc));
	if (!proc) {
		printk(QEMU_SERIAL | FB, "[FAIL] Failed to allocate init process struct\n");
		hcf();
	}
	memset(proc, 0, sizeof(*proc));

	proc->pid = get_unique_pid();
	proc->status = READY;
	proc->mmap_next = USER_MMAP_BASE;
	proc->fds[FD_STDIN] = &console_file;
	proc->fds[FD_STDOUT] = &console_file;
	proc->fds[FD_STDERR] = &console_file;

	proc->kernel_stack = kmalloc(KERNEL_STACK_SIZE);
	if (!proc->kernel_stack) {
		printk(QEMU_SERIAL | FB, "[FAIL] Failed to alloc init process kernel stack\n");
		hcf();
	}
	fpu_state_init(proc->fpu_state);

	uint8_t *elf = NULL;
	uint64_t elf_size = initramfs_lookup("/usr/bin/init", &elf);
	if (!elf) {
		printk(QEMU_SERIAL | FB, "[FAIL] Initramfs does not contain init process\n");
		hcf();
	}

	// init takes over the current address space, so it must never free it
	proc->cr3 = read_cr3();
	uint64_t cr3 = proc->cr3 & VMM_ADDR_MASK_4K;

	uint64_t entry;
	bitmap_allocator_t *ba = MUTEX_LOCK(g_ba);
	elf_status_t e_st = elf_load(ba, cr3, elf, elf_size, &entry);
	MUTEX_UNLOCK(g_ba);
	if (e_st != ELF_OK) {
		printk(QEMU_SERIAL | FB, "[FAIL] Could not load init process into memory\n");
		hcf();
	}

	ba = MUTEX_LOCK(g_ba);
	vmm_status_t st = vmm_map_range(ba, cr3, USER_PROC_STACK_ADDRESS_LOWER_BOUND, 0,
	                                USER_PROC_STACK_SIZE, VMM_RW | VMM_XD | VMM_US);
	if (st == VMM_OK)
		st = vmm_map_range(ba, cr3, 0x1000, 0, 0x2000, VMM_RW | VMM_XD | VMM_US);
	MUTEX_UNLOCK(g_ba);
	if (st != VMM_OK) {
		printk(QEMU_SERIAL | FB, "[FAIL] Failed to prepare init process\n");
		hcf();
	}
	*(uint64_t *)0x2000 = 0x2000;   // for mlibc's rtld

	// empty argc, argv, envp and auxv
	memset((void *)USER_PROC_STACK_ADDRESS_LOWER_BOUND, 0, USER_PROC_STACK_SIZE);

	uintptr_t top = ((uintptr_t)proc->kernel_stack + KERNEL_STACK_SIZE) & ~0xFULL;
	proc->context = (cpu_status_t *)top - 1;
	memset(proc->context, 0, sizeof(*proc->context));
	proc->context->iret.rip = entry;
	proc->context->iret.cs = 0x33;
	proc->context->iret.flags = 0x202;
	proc->context->iret.rsp = (USER_PROC_STACK_ADDRESS_UPPER_BOUND - 48) & ~0xFULL;
	proc->context->iret.ss = 0x2b;

	syscall_init();
	insert_process(proc);
}

