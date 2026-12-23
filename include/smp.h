#ifndef SMP_H
#define SMP_H

#include <sched.h>
#include <limine.h>

#define MAX_CPUS 256

typedef struct percpu {
	struct percpu *self;
	process_t *current;
	uint64_t id;
	
} percpu_t;

// initialize the percpu struct on the current cpu
// it will store the pointer in
void init_percpu_here(percpu_t *pc);

percpu_t *get_percpu(void);

// bring up the other cores
void bring_up_cores(struct limine_mp_response *lmp);

#endif // SMP_H
