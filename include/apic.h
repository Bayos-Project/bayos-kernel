#ifndef APIC_H
#define APIC_H

#include <stdint.h>

void apic_init(void);

void lapic_eoi(void);

void lapic_timer_start(void);

uint64_t num_of_cores(void);

void all_cores_nmi(void);

#endif // APIC_H
