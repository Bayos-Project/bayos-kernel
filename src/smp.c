#include <smp.h>
#include <io.h>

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
