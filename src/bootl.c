#include <bootl.h>
#include <stdint.h>
#include <limine.h>
#include <stddef.h>
#include <kheap.h>
#include <memory.h>
#include <string.h>
#include <vmm.h>

// these are the things we request of limine when booting

__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] = LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
	.id = LIMINE_FRAMEBUFFER_REQUEST_ID,
	.revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memory_map_request = {
	.id = LIMINE_MEMMAP_REQUEST_ID,
	.revision = 0,
};

__attribute__((used, section(".limine_requests")))
volatile struct limine_hhdm_request hhdm_request = {
	.id = LIMINE_HHDM_REQUEST_ID,
	.revision = 0,
};

__attribute__((used, section(".limine_requests")))
volatile struct limine_mp_request mp_request = {
	.id = LIMINE_MP_REQUEST_ID,
	.revision = 0,
	.flags = LIMINE_MP_REQUEST_X86_64_X2APIC,
};

__attribute__((used, section(".limine_requests")))
volatile struct limine_module_request module_request = {
	.id = LIMINE_MODULE_REQUEST_ID,
	.revision = 0,
};

__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t limine_requests_start_marker[] = LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t limine_requests_end_marker[] = LIMINE_REQUESTS_END_MARKER;

// these are functions and variables to interface limine

// set if copied, unset if not
static int boot_data_copied;

// the copied responses
static struct limine_framebuffer_response *fb_info;
static struct limine_memmap_response *mm_info;
static struct limine_hhdm_response *hhdm_info;
static struct limine_mp_response *mp_info;
static struct limine_module_response *mod_info;

void *get_boot_data(bootload_info_type_t type) {
	if (!boot_data_copied) 
		switch (type) {
			case BOOT_BASE_REVISION:
				// this is a bit cursed, but it works for now
				return (void*)(limine_base_revision[2] == 0 ? 1 : 0);
			case BOOT_FRAMEBUFFER:
				return (void*)framebuffer_request.response;
			case BOOT_MEMORY_MAP:
				return (void*)memory_map_request.response;
			case BOOT_HHDM:
				return (void*)hhdm_request.response;
			case BOOT_MP:
				return (void*)mp_request.response;
			case BOOT_MODULE:
				return (void*)module_request.response;
		}
	else 
		switch (type) {
			case BOOT_BASE_REVISION:
				// this is a bit cursed, but it works for now
				return (void*)(limine_base_revision[2] == 0 ? 1 : 0);
			case BOOT_FRAMEBUFFER:
				return (void*)fb_info;
			case BOOT_MEMORY_MAP:
				return (void*)mm_info;
			case BOOT_HHDM:
				return (void*)hhdm_info;
			case BOOT_MP:
				return (void*)mp_info;
			case BOOT_MODULE:
				return (void*)mod_info;
		}


	return NULL;
}

int copy_boot_data(void) {
	boot_data_copied = 1;

	// HHDM
	if (hhdm_request.response) {
		hhdm_info = kmalloc(sizeof(*hhdm_info));
		if (!hhdm_info)
			return 1;
		*hhdm_info = *hhdm_request.response;
	}

	// Memory map
	if (memory_map_request.response) {
		mm_info = kmalloc(sizeof(*mm_info));
		if (!mm_info)
			return 2;
		*mm_info = *memory_map_request.response;

		struct limine_memmap_entry **src = mm_info->entries;
		mm_info->entries = kmalloc(mm_info->entry_count * sizeof(*src));
		if (!mm_info->entries && mm_info->entry_count)
			return 3;
		for (uint64_t i = 0; i < mm_info->entry_count; i++) {
			mm_info->entries[i] = kmalloc(sizeof(**src));
			if (!mm_info->entries[i])
				return 4;
			*mm_info->entries[i] = *src[i];
		}
	}

	// Framebuffers
	if (framebuffer_request.response) {
		fb_info = kmalloc(sizeof(*fb_info));
		if (!fb_info)
			return 5;
		*fb_info = *framebuffer_request.response;

		struct limine_framebuffer **src = fb_info->framebuffers;
		fb_info->framebuffers = kmalloc(fb_info->framebuffer_count * sizeof(*src));
		if (!fb_info->framebuffers && fb_info->framebuffer_count)
			return 6;
		for (uint64_t i = 0; i < fb_info->framebuffer_count; i++) {
			struct limine_framebuffer *fb = kmalloc(sizeof(*fb));
			if (!fb)
				return 7;
			*fb = *src[i];
			fb_info->framebuffers[i] = fb;

			if (fb->edid && fb->edid_size) {
				void *edid = kmalloc(fb->edid_size);
				if (!edid)
					return 8;
				memcpy(edid, fb->edid, fb->edid_size);
				fb->edid = edid;
			} else {
				fb->edid = NULL;
				fb->edid_size = 0;
			}

			if (fb_info->revision >= 1 && fb->mode_count) {
				struct limine_video_mode **modes = fb->modes;
				fb->modes = kmalloc(fb->mode_count * sizeof(*modes));
				if (!fb->modes)
					return 9;
				for (uint64_t j = 0; j < fb->mode_count; j++) {
					fb->modes[j] = kmalloc(sizeof(**modes));
					if (!fb->modes[j])
						return 10;
					*fb->modes[j] = *modes[j];
				}
			} else {
				fb->modes = NULL;
				fb->mode_count = 0;
			}
		}
	}

	// MP
	if (mp_request.response) {
		mp_info = kmalloc(sizeof(*mp_info));
		if (!mp_info)
			return 11;
		*mp_info = *mp_request.response;

		struct limine_mp_info **src = mp_info->cpus;
		mp_info->cpus = kmalloc(mp_info->cpu_count * sizeof(*src));
		if (!mp_info->cpus && mp_info->cpu_count)
			return 12;
		for (uint64_t i = 0; i < mp_info->cpu_count; i++) {
			mp_info->cpus[i] = kmalloc(sizeof(**src));
			if (!mp_info->cpus[i])
				return 13;
			memcpy(mp_info->cpus[i], src[i], sizeof(**src));
		}
	}

	// Modules
	if (module_request.response) {
		mod_info = kmalloc(sizeof(*mod_info));
		if (!mod_info)
			return 14;
		*mod_info = *module_request.response;

		struct limine_file **src = mod_info->modules;
		mod_info->modules = kmalloc(mod_info->module_count * sizeof(*src));
		if (!mod_info->modules && mod_info->module_count)
			return 15;
		for (uint64_t i = 0; i < mod_info->module_count; i++) {
			struct limine_file *f = kmalloc(sizeof(*f));
			if (!f)
				return 16;
			*f = *src[i];
			mod_info->modules[i] = f;

			if (f->path) {
				size_t len = strlen(f->path) + 1;
				char *path = kmalloc(len);
				if (!path)
					return 17;
				memcpy(path, f->path, len);
				f->path = path;
			}

			if (f->string) {
				size_t len = strlen(f->string) + 1;
				char *string = kmalloc(len);
				if (!string)
					return 18;
				memcpy(string, f->string, len);
				f->string = string;
			}
		}
	}

	return 0;
}
