#ifndef SPINLOCK_H
#define SPINLOCK_H

#include <io.h>
#include <stdint.h>

typedef struct {
	int lock;
} spinlock_t;

#define spinlock_irqsave(x, flags) \
	do { \
		(flags) = save_irqdisable(); \
		while (__atomic_exchange_n(&(x)->lock, 1, __ATOMIC_ACQUIRE)) \
			while (__atomic_load_n(&(x)->lock, __ATOMIC_RELAXED)) \
				__builtin_ia32_pause(); \
	} while (0)

#define spinlock_irqrestore(x, flags) \
	do { \
		__atomic_store_n(&(x)->lock, 0, __ATOMIC_RELEASE); \
		irqrestore(flags); \
	} while (0)

#define spinlock_trylock(x) \
	({ \
		__atomic_exchange_n(&(x)->lock, 1, __ATOMIC_ACQUIRE) ? 0 : 1; \
	})

#define spinlock_lock(x) \
	do { \
		while (__atomic_exchange_n(&(x)->lock, 1, __ATOMIC_ACQUIRE)) \
			while (__atomic_load_n(&(x)->lock, __ATOMIC_RELAXED)) \
				__builtin_ia32_pause(); \
	} while (0)

#define spinlock_release(x) \
	__atomic_store_n(&(x)->lock, 0, __ATOMIC_RELEASE);

#define SPINLOCK_INIT (spinlock_t){ 0 }
;
#endif // SPINLOCK_H
