#ifndef GDT_H
#define GDT_H

#include <stdint.h>

int8_t gdt_init(void);
void change_rsp0(void *);

void load_gdt(void);
void reload_segments(void);

void add_tss_and_load(uint64_t cpu_id);

int allocate_gdt_structures(uint64_t cpu_count);

#endif
