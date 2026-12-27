#include <sched.h>
#include <stddef.h>
#include <io.h>
#include <printk.h>
#include <gdt.h>
#include <spinlock.h>
#include <smp.h>
#include <apic.h>

// globals
// protected by spinlock
process_t *process_list = NULL;
spinlock_t process_list_lock = SPINLOCK_INIT;

// the init process
// will always stay active to make sure the
// process_list is never empty
process_t init_process;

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
	init_process.status = BLOCKED;
	init_process.pid = 0;
	init_process.cr3 = read_cr3();
	process_list = &init_process;
}

void timer_tick(void) {
		g_ticks++;
}

static process_t *pick_next(process_t *cur) {
	process_t *start = (cur && cur->next) ? cur->next : process_list;
	process_t *p = start;

	while (p) {
		if (!__atomic_load_n(&p->on_cpu, __ATOMIC_ACQUIRE) &&
			__atomic_load_n(&p->status, __ATOMIC_ACQUIRE) == READY)
			return p;

		p = p->next ? p->next : process_list;
		if (p == start)
			break;
	}
	return NULL;
}

cpu_status_t *schedule(cpu_status_t *context, uint64_t b_timer) {
	percpu_t *cpu = get_percpu();
	process_t *orig = cpu->current;
	process_t *next = NULL;

	cpu->prev = NULL;
	if (orig)
		orig->context = context;
	else 
		cpu->idle = context;

	if (b_timer) {
		if (cpu->id == 0)
			timer_tick();
		lapic_eoi();
	}

	if (spinlock_trylock(&process_list_lock)) {
		next = pick_next(orig);
		if (next) {
			next->on_cpu = 1;
			next->status = RUNNING;
		}
		spinlock_release(&process_list_lock);
	}

	if (!next) {
		if (!orig)
			return context;

		int s = __atomic_load_n(&orig->status, __ATOMIC_ACQUIRE);
		if (s != BLOCKED && s != DEAD) {
			orig->status = RUNNING;
			return context;
		}
	}

	cpu->prev = orig;
	cpu->current = next;

	if (orig)
		asm volatile("fxsave64 %0" : "=m"(orig->fpu_state));

	if (!next) {
		write_cr3(init_process.cr3);
		return cpu->idle;
	}

	asm volatile("fxrstor64 %0" : : "m"(next->fpu_state));
	cpu->kstack_top = (uint64_t)next->kernel_stack + KERNEL_STACK_SIZE;
	change_rsp0((void *)cpu->kstack_top);
	if (orig && orig->cr3 == next->cr3) {
		// we dont need to reload the cr3,
		// since its the same anyway
	} else {
		write_cr3(next->cr3);
	}
	return next->context;
}

__attribute__((noreturn, naked))
void idle_loop(void) {
	for (;;)
		asm volatile("sti; hlt");
}

void finish_switch(void) {
	percpu_t *cpu = get_percpu();
	process_t *prev = cpu->prev;
	if (!prev)
		return;

	if (prev->status == RUNNING)
		prev->status = READY;
	__atomic_store_n(&prev->on_cpu, 0, __ATOMIC_RELEASE);
	cpu->prev = NULL;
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

	while (p->on_cpu != 0) {
		yield();
	}

	if (process_list == p) {
		process_list = process_list->next;
		p->next = nullptr;
		spinlock_irqrestore(&process_list_lock, flags);
		return;
	}

	process_t *current = process_list;

	while (current->next != nullptr) {
		if (current->next == p ) {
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
