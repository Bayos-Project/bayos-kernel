#ifndef SMP_H
#define SMP_H

#include <sched.h>

typedef struct percpu {
	struct percpu *self;
	process_t *current;
} percpu_t;

// initialize the percpu struct on the current cpu
// it will store the pointer in
void init_percpu_here(percpu_t *pc);

percpu_t *get_percpu(void);

#endif // SMP_H
