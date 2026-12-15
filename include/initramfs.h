#ifndef INITRAMFS_H
#define INITRAMFS_H

#include <stdint.h>
#include <stddef.h>
#include <file_desc.h>

typedef struct {
	uint8_t *data;
	uint64_t size;
	uint64_t pos;
} initramfs_file_t;

extern const file_ops_t initramfs_ops;

void normalize_path(char *out, const char *path);
int initramfs_lookup(char *filename, uint8_t **out);
int initramfs_list_dir(const char *dir, char *buf, size_t buflen);
file_t *alloc_file(file_ops_t *ops, void *priv);
void free_file(file_t *f);

#endif // INITRAMFS_H
