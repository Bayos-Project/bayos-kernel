#ifndef VMM_H
#define VMM_H

#define VMM_ENTRIES (512)

#define VMM_PAGE_SIZE_4K (0x1000ULL)
#define VMM_PAGE_SIZE_2M (0x200000ULL)
#define VMM_PAGE_SIZE_1G (0x40000000ULL)

#define VMM_PRESENT	(1ULL)
#define VMM_RW		(1ULL << 1)
#define VMM_US		(1ULL << 2)
#define VMM_PWT		(1ULL << 3)
#define VMM_PCD		(1ULL << 4)
#define VMM_A		(1ULL << 5)
#define VMM_D		(1ULL << 6)
#define VMM_PAT		(1ULL << 7)
#define VMM_PS		(1ULL << 7)
#define VMM_G		(1ULL << 8)
#define VMM_PAT_HUG	(1ULL << 12)
#define VMM_XD		(1ULL << 63)

#define VMM_ADDR_MASK_4K (0x000ffffffffff000ULL)
#define VMM_ADDR_MASK_2M (0x000fffffffe00000ULL)
#define VMM_ADDR_MASK_1G (0x000fffffc0000000ULL)

#define VMM_LOWER_HALF_END 0x0000800000000000ULL

#include <stdint.h>
#include <pmm.h>

struct virt_addr_t {
	uint64_t offset;
	uint64_t PT;
	uint64_t PD;
	uint64_t PDP;
	uint64_t PML4;
};

typedef enum {
	VMM_OK = 0,
	VMM_ERR_NOT_MAPPED = 1,
	VMM_ERR_NON_CANONICAL = 2,
	VMM_ERR_UNKNOWN_ERR = 3,
	VMM_ERR_NULL_HHDM = 4,
	VMM_ERR_NULL_BA = 5,
	VMM_ERR_NULL_FRAME = 6,
	VMM_ERR_OUT_OF_MEM = 7,
	VMM_ERR_HUGE_PAGE_CONFLICT = 8,
	VMM_ERR_ALR_MAPPED = 9,
	VMM_ERR_NOT_ALIGNED = 10,
	VMM_ERR_ADDR_FLAGS = 11,
	VMM_ERR_SIZE = 12,
	VMM_ERR_OVERFLOW = 13,
	VMM_ERR_ROLLBACK = 14,
	VMM_ERR_PMM = 15,
	VMM_ERR_OVERLAP = 16,
} vmm_status_t;

vmm_status_t vmm_init(bitmap_allocator_t *ba);
struct virt_addr_t separate_addr(uint64_t addr);
vmm_status_t vmm_translate(uint64_t phys_pml4, uint64_t virt, uint64_t *phys_ret);
vmm_status_t vmm_map(bitmap_allocator_t *ba, uint64_t phys_pml4, uint64_t virt, uint64_t phys, uint64_t flags);
vmm_status_t vmm_unmap(uint64_t phys_pml4, uint64_t virt, uint64_t *phys_ret);

vmm_status_t vmm_map_range(bitmap_allocator_t *ba, uint64_t phys_pml4, uint64_t virt, uint64_t phys, uint64_t size, uint64_t flags);
vmm_status_t vmm_unmap_range(bitmap_allocator_t *ba, uint64_t phys_pml4, uint64_t virt, uint64_t size, uint64_t free_frames);

vmm_status_t vmm_copy_range(bitmap_allocator_t *ba, uint64_t src_pml4, uint64_t src_virt, uint64_t dst_pml4, uint64_t dst_virt, uint64_t size, uint64_t flags);
vmm_status_t vmm_validate_virt_range(uint64_t virt, uint64_t size);

vmm_status_t vmm_copy_page_table(bitmap_allocator_t *ba, uint64_t cr3_in, uint64_t *cr3_out);
vmm_status_t vmm_free_page_table(bitmap_allocator_t *ba, uint64_t cr3);

vmm_status_t vmm_copy_level(bitmap_allocator_t *ba, uint64_t src_phys, int level, uint64_t *dst_phys);
vmm_status_t vmm_free_level(bitmap_allocator_t *ba, uint64_t table_phys, int level);

void *phys_to_virt(uint64_t phys);

uint64_t vmm_clone_table(bitmap_allocator_t *ba, uint64_t src_phys, int level);

void handle_tlb_shootdown(void);

#endif // !_VMM_H
