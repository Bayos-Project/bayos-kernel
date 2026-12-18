#include <stdint.h>
#include <stddef.h>
#include <fpu.h>
#include <stdbool.h>
#include <limine.h>
#include <framebuffer.h>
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

__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] = LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
	.id = LIMINE_FRAMEBUFFER_REQUEST_ID,
	.revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memory_map_request = {
	.id = LIMINE_MEMMAP_REQUEST_ID,
	.revision = 0,
};

__attribute__((used, section(".limine_requests")))
volatile struct limine_hhdm_request hhdm_request = {
	.id = LIMINE_HHDM_REQUEST_ID,
	.revision = 0,
};

__attribute__((used, section(".limine_requests")))
volatile struct limine_mp_request mp_request = {
	.id = LIMINE_MP_REQUEST_ID,
	.revision = 0,
	.flags = LIMINE_MP_REQUEST_X86_64_X2APIC,
};

__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t limine_requests_start_marker[] = LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t limine_requests_end_marker[] = LIMINE_REQUESTS_END_MARKER;

#define hcf() asm volatile("cli; hlt");

// this function sets up the syscall interface
// sets up the memory for the userspace program
// , loads it into the, address space, switches cpu to ring 3
// and jumps to the entry (the process becomes the init process)
void setup_enter_userspace_proc(void);

void _start(void) {
	if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision)) {
		hcf();
	}

	if (framebuffer_request.response == NULL || framebuffer_request.response->framebuffer_count < 1) {
		hcf();
	}

	framebuffer_t fb;
	framebuffer_init(framebuffer_request.response->framebuffers[0], &fb);

	early_printk_init(&fb);

	printk(QEMU_SERIAL | EARLY, "BAYOS\n");
	printk(QEMU_SERIAL | EARLY, "[OK] Framebuffer\n");

	gdt_init();
	printk(QEMU_SERIAL | EARLY, "[OK] GDT\n");

	exceptions_init();
	printk(QEMU_SERIAL | EARLY, "[OK] Exceptions\n");

	if (memory_map_request.response == NULL) {
		printk(QEMU_SERIAL | EARLY, "[FAIL] no memory map provided by limine\n");
		hcf();
	}

	if (hhdm_request.response == NULL) {
		printk(QEMU_SERIAL | EARLY, "[FAIL] no hhdm mapping provided by limine\n");
		hcf();
	}

	bitmap_allocator_t frame_allocator;
	bitmap_allocator_init(memory_map_request.response, hhdm_request.response->offset, &frame_allocator);
	printk(QEMU_SERIAL | EARLY, "[OK] Bitmap Allocator\n");

	if (vmm_init(&frame_allocator) != VMM_OK) {
		printk(QEMU_SERIAL | EARLY, "[FAIL] initialize VMM failed\n");
		hcf();
	}

	printk(QEMU_SERIAL | EARLY, "[OK] VMM\n");

	// TODO: build our own page table
	// so we can reclaim the limine memory
	uint64_t pml4;
	__asm__ volatile("mov %%cr3, %0" : "=r"(pml4) : : "memory");
	heap_t kheap;
	if (kheap_init(&frame_allocator, pml4, &kheap) != KHEAP_OK) {
		printk(QEMU_SERIAL | EARLY, "[FAIL] initialize kheap failed\n");
		hcf();
	}
	printk(QEMU_SERIAL | EARLY, "[OK] HEAP\n");

	percpu_t pc;
	init_percpu_here(&pc);

	sched_init();
	printk(QEMU_SERIAL | EARLY, "[OK] Scheduler\n");

	keyboard_init();
	printk(QEMU_SERIAL | EARLY, "[OK] Keyboard\n");

	// this is where mutexes for global variables are created
	// mutexes are used like so: (example for bitmap_allocator)
	// 	bitmap_allocator_t *ba = MUTEX_LOCK(g_ba);
	// 	... use the frame allocator
	// 	... NEVER take more than one mutex at once
	// 	MUTEX_UNLOCK(g_ba);
	mutex_t mutex_list[3] = {0};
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

	// as soon as the scheduler is started
	// we should only use the global version of things
	// like framebuffer, frame_allocator and so on
	// so printk(EARLY, ... also should not be used anymore
	printk(QEMU_SERIAL | EARLY, "Starting scheduler\n");
	// this line starts the scheduler
	asm volatile("sti");

	setup_enter_userspace_proc();

	// we bring up smp now
	// we could also do it earlier but most of the kernel initialization 
	// does not really benefit from smp, so it does not matter
	bring_up_cores(mp_request.response);

	for (;;)
		// since we have no use for our timeslice, just yield
	{
		yield();
	}

	hcf();
	__builtin_unreachable();
}

void setup_enter_userspace_proc(void) {
	// first we need to create the process
	process_t *proc = kmalloc(sizeof(process_t));
	if (!proc) {
		printk(QEMU_SERIAL | FB, "[FAIL] Failed to allocate init process struct\n");
		hcf();
	}

	memset(proc, 0, sizeof(process_t));

	// we need a cpu context to enter ring 3
	cpu_status_t enter_ring_3_context = { 0 };

	// fill the process struct
	proc->status = READY;
	// this should be one, since its the first pid we generate
	proc->pid = get_unique_pid();
	proc->kernel_stack = NULL;
	proc->mmap_next = USER_MMAP_BASE;
	proc->anon_head = NULL;

	/* initialize the file descriptors for stdin, stdout, stderr */
	proc->fds[FD_STDIN] = &console_file;
	proc->fds[FD_STDOUT] = &console_file;
	proc->fds[FD_STDERR] = &console_file;

	// find the elf file
	uint8_t *init_elf;

	int init_elf_size = initramfs_lookup("/usr/bin/init", &init_elf);
	if (!init_elf) {
		printk(QEMU_SERIAL | FB, "[FAIL] Initramfs does not contain init process\n");
		hcf();
	}

	// the init process gets our current address space
	// this also means it can never stop. otherwise we could not have an
	// address space anymore
	uint64_t cr3 = read_cr3();
	proc->cr3 = cr3;

	// before we add our process we need to set up the address space
	// for the init process
	cr3 &= VMM_ADDR_MASK_4K;

	uint64_t elf_entry;
	bitmap_allocator_t *ba = MUTEX_LOCK(g_ba);
	elf_status_t e_st = elf_load(ba, cr3, init_elf, init_elf_size, &elf_entry);
	MUTEX_UNLOCK(g_ba);

	if (e_st != ELF_OK) {
		printk(QEMU_SERIAL | FB, "[Fail] Could not load init process into memory\n");
		hcf();
	}

	// configure the iret for userspace
	enter_ring_3_context.iret.rip = elf_entry;
	enter_ring_3_context.iret.cs = 0x33;
	enter_ring_3_context.iret.flags = 0x202;
	enter_ring_3_context.iret.rsp = USER_PROC_STACK_ADDRESS_UPPER_BOUND;
	enter_ring_3_context.iret.ss = 0x2b;

	// write it into the proc struct
	proc->context = &enter_ring_3_context;

	proc->kernel_stack = kmalloc(0x1000);
	if (!proc->kernel_stack) {
		printk(QEMU_SERIAL | FB, "[FAIL] Failed to alloc init process kernel stack\n");
		hcf();
	}

	fpu_state_init(proc->fpu_state);

	// first allocate the stack
	ba = MUTEX_LOCK(g_ba);
	vmm_status_t st = vmm_map_range(ba, cr3, USER_PROC_STACK_ADDRESS_LOWER_BOUND, 0, USER_PROC_STACK_SIZE, VMM_RW | VMM_XD | VMM_US);
	MUTEX_UNLOCK(g_ba);
	if (st != VMM_OK) {
		printk(QEMU_SERIAL | FB, "[FAIL] Failed to map init process stack\n");
		hcf();
	}

	// this is somehow needed for rtdl in mlibc
	// i dont really know why though
	ba = MUTEX_LOCK(g_ba);
	st = vmm_map_range(ba, cr3, 0x1000, 0, 0x2000, VMM_RW | VMM_XD | VMM_US);
	MUTEX_UNLOCK(g_ba);
	if (st != VMM_OK) {
		printk(QEMU_SERIAL | FB, "[FAIL] Failed to prepare init process\n");
		hcf();
	}
	*(uint64_t *)0x2000 = 0x2000;

	syscall_init();

	// finally insert the process
	insert_process(proc);
	// the process is guaranteed to be behind us in the schedule list
	// we yield now to keep the stack
	// the new process will be scheduled before this stack is lost
	// we have to do this to keep the context valid
	yield();
}
