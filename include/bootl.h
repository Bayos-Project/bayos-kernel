#ifndef _BOOTL_H
#define _BOOTL_H

typedef enum {
	BOOT_BASE_REVISION,
	BOOT_FRAMEBUFFER,
	BOOT_MEMORY_MAP,
	BOOT_HHDM,
	BOOT_MP,
	BOOT_MODULE,
} bootload_info_type_t;

// returns a pointer to the response provided by limine
// this is always safe to call, even after limine mem was reclaimed
void *get_boot_data(bootload_info_type_t type);

int copy_boot_data(void);

#endif // _BOOTL_H
