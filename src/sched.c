#include <sched.h>
#include <stddef.h>
#include <io.h>
#include <limine.h>
#include <printk.h>
#include <gdt.h>
#include <spinlock.h>
#include <smp.h>

// globals
// protected by spinlock
process_t *process_list = NULL;
spinlock_t process_list_lock = SPINLOCK_INIT;

// the init process
// will always stay active to make sure the
// process_list is never empty
static process_t init_process;

extern void timer_int_handler;
extern void yield_int_handler;

static volatile uint64_t g_ticks;

void sched_init(void) {
	//
	// first we need to set up a timer interrupt, so
	// we can even create a preemptive scheduler
	//
	// add the handler functions to the idt
	idt_set_descriptor(0x20, (uintptr_t)&timer_int_handler, 0x8e, 0);
	idt_set_descriptor(0x81, (uintptr_t)&yield_int_handler, 0x8e, 0);
	// mask the legacy pic. it could be limine already does this
	// but we can do it anyways
#define PIC1_DATA (0x21)
#define PIC2_DATA (0xa1)
#define PIC_MASK (0xff)
	outb(PIC1_DATA, PIC_MASK);
	outb(PIC2_DATA, PIC_MASK);

	// now as soon as we enable interrupts, one will fire every 10ms

	// so that our schedule function works, we need to create a initial process,
	// (our) _start function
	init_process.status = RUNNING;
	init_process.pid = 0;
	init_process.cr3 = read_cr3();
	process_list = &init_process;
	get_percpu()->current = &init_process;
}

//
// this function will schedule a process
// NOTE: this runs with interrupts disabled
// this function should not modify the process list
//
cpu_status_t *schedule(cpu_status_t *context) {
	// was the process already started once
	if (get_percpu()->current && 
		!get_percpu()->current->started)
		get_percpu()->current->started = 1;

	// TODO: make sure we have a ready process when waiting here
	uint64_t flags;
	spinlock_irqsave(&process_list_lock, flags);
	process_t *old = get_percpu()->current;
	if (old) {
		old->context = context;
		asm volatile("fxsave64 %0"  : "=m"(old->fpu_state) :: "memory");
		if (old->status != DEAD && old->status != BLOCKED)
			old->status = READY;
	}

	for (;;) {
		process_t *prev = get_percpu()->current;
		if (prev && prev->next != NULL)
			get_percpu()->current = get_percpu()->current->next;
		else
			get_percpu()->current = process_list;

		if (get_percpu()->current && 
			(get_percpu()->current->status == DEAD || get_percpu()->current->status == BLOCKED)) {

		} else {
			get_percpu()->current->status = RUNNING;
			break;
		}
	}

	asm volatile("fxrstor64 %0" :: "m"(get_percpu()->current->fpu_state) : "memory");

	if (get_percpu()->current->pid != 0)
		change_rsp0(get_percpu()->current->kernel_stack + 0x1000);

	return get_percpu()->current->context;
	// spinlock is freed later, right before iretq
	// this gives the current processor enough time
	// return before annother bsp selects its old
	// process
}

void timer_tick(void) {
	if (get_percpu()->id == 0)
		g_ticks++;
}

void yield(void) {
	asm volatile("int $0x81");
}

void insert_process(process_t *p) {
	uint64_t flags;
	spinlock_irqsave(&process_list_lock, flags);

	process_t *last = process_list;
	while (last->next != NULL) {
		last = last->next;
	}

	last->next = p;

	spinlock_irqrestore(&process_list_lock, flags);
}

void mark_current_proc_as_dead(void) {
	get_current_process()->status = DEAD;

	// never get scheduled again
	yield();
}

process_t *get_current_process(void) {
	uint64_t flags = save_irqdisable();

	process_t *proc = get_percpu()->current;

	irqrestore(flags);

	return proc;
}

static uint32_t _next_pid = 1;
int get_unique_pid(void) {
	int pid = (int)__atomic_fetch_add(
	              &_next_pid,
	              1,
	              __ATOMIC_SEQ_CST
	          );

	printk(QEMU_SERIAL, "New Pid: %d\n", pid);

	return pid;
}

void remove_process_from_list(process_t *p) {
	uint64_t flags;
	spinlock_irqsave(&process_list_lock, flags);

	if (p == nullptr || process_list == nullptr) {
		spinlock_irqrestore(&process_list_lock, flags);
		return;
	}

	if (process_list == p) {
		process_list = process_list->next;
		p->next = nullptr;
		spinlock_irqrestore(&process_list_lock, flags);
		return;
	}

	process_t *current = process_list;

	while (current->next != nullptr) {
		if (current->next == p) {
			current->next = p->next;
			p->next = nullptr;
			spinlock_irqrestore(&process_list_lock, flags);
			return;
		}

		current = current->next;
	}

	spinlock_irqrestore(&process_list_lock, flags);
}

process_t *get_process_from_pid(int pid) {
	uint64_t flags;
	spinlock_irqsave(&process_list_lock, flags);

	process_t *curr = process_list;
	while (curr != NULL) {
		if (curr->pid == pid) {
			spinlock_irqrestore(&process_list_lock, flags);
			return curr;
		}

		curr = curr->next;
	}

	spinlock_irqrestore(&process_list_lock, flags);
	return NULL;
}

uint64_t get_ticks_ms(void) {
	return (g_ticks * 1000) / TIMER_HZ;
}
