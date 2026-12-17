#include <sem.h>
#include <sched.h>
#include <stddef.h>

semaphore_t *sem_create(semaphore_t *sem, int initial_count) {
	sem->count = initial_count;
	sem->wait_head = NULL;
	sem->wait_tail = NULL;
	sem->lock = SPINLOCK_INIT;

	return sem;
}

void sem_wait(semaphore_t *sem) {
	uint64_t flags;
	spinlock_irqsave(&sem->lock, flags);

	sem->count--;

	if (sem->count < 0) {
		get_current_process()->status = BLOCKED;
		get_current_process()->wait_next = NULL;

		if (sem->wait_tail) {
			sem->wait_tail->wait_next = get_current_process();
		} else {
			sem->wait_head = get_current_process();
		}
		sem->wait_tail = get_current_process();
		spinlock_irqrestore(&sem->lock, flags);
		yield();
		return;
	}

	spinlock_irqrestore(&sem->lock, flags);
}

int sem_trywait(semaphore_t *sem) {
	uint64_t flags;
	spinlock_irqsave(&sem->lock, flags);

	if (sem->count > 0) {
		sem->count--;
		spinlock_irqrestore(&sem->lock, flags);
		return 1;
	}

	spinlock_irqrestore(&sem->lock, flags);
	return 0;
}

void sem_signal(semaphore_t *sem) {
	uint64_t flags;
	spinlock_irqsave(&sem->lock, flags);

	sem->count++;

	if (sem->count <= 0 && sem->wait_head != NULL) {
		process_t *woken = sem->wait_head;
		sem->wait_head = woken->wait_next;
		if (sem->wait_head == NULL) { sem->wait_tail = NULL; }
		woken->wait_next = NULL;
		woken->status = READY;
	}

	spinlock_irqrestore(&sem->lock, flags);
}
