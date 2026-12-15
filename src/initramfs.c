#include <initramfs.h>
#include <limine.h>
#include <stdint.h>
#include <memory.h>
#include <string.h>
#include <file_desc.h>
#include <errno.h>
#include <kheap.h>
#include <printk.h>

// NOTE: this assumes the module loaded by limine
// is a tar archive and there is only one archive loaded
// This constraint doesnt really matter for now
// if we ever were to add filesystem support, the handling of initramfs needs to be reworked anyways

// also only read from the files and never write to them
// this way we dont need to worry about concurrent access and can do all this without a lock

__attribute__((used, section(".limine_requests")))
volatile struct limine_module_request module_request = {
	.id = LIMINE_MODULE_REQUEST_ID,
	.revision = 0,
};

file_t *alloc_file(file_ops_t *ops, void *priv) {
	file_t *f = kmalloc(sizeof(*f));
	if (!f) { return NULL; }
	memset(f, 0, sizeof(*f));
	f->ops = ops;
	f->priv = priv;
	f->refs = 1;
	return f;
}

void free_file(file_t *f) {
	if (!f) { return; }
	if (f->ops && f->ops->close) { f->ops->close(f); }
	kfree(f);
}

void normalize_path(char *dst, const char *src) {
	while (src[0] == '.' && src[1] == '/') { src += 2; }
	while (src[0] == '/') { src++; }
	dst[0] = '/';
	strcpy(dst + 1, src);
}

static int oct2bin(uint8_t *str, int size) {
	int n = 0;
	int digits = 0;
	uint8_t *c = str;

	while (size-- > 0) {
		if (*c == '\0' || *c == ' ') { break; }
		if (*c < '0' || *c > '7') { return -1; }
		n = n * 8 + (*c - '0');
		digits++;
		c++;
	}

	return (digits) ? n : 0;
}

int initramfs_lookup(char *filename, uint8_t **out) {
	if (!filename || !out) {
		return -1;
	}

	if (!module_request.response || module_request.response->module_count != 1) {
		return 0;
	}

	uint8_t *ptr = module_request.response->modules[0]->address;

	while (!memcmp(ptr + 257, "ustar", 5)) {
		int filesize = oct2bin(ptr + 0x7c, 11);
		if (!memcmp(ptr + 1, filename, strlen(filename) + 1)) {
			*out = ptr + 512;
			return filesize;
		}
		ptr += (((filesize + 511) / 512) + 1) * 512;
	}
	return 0;
}

int initramfs_list_dir(const char *dir, char *buf, size_t buflen) {
	if (!dir) { return -1; }
	if (!module_request.response || module_request.response->module_count != 1) { return 0; }

	uint64_t dirlen = strlen(dir);
	uint64_t needed = 0;
	uint8_t *ptr = module_request.response->modules[0]->address;

	/* we don't care about ustar header */
	while (!memcmp(ptr + 257, "ustar", 5)) {
		int64_t filesize = oct2bin(ptr + 124, 12);
		char *name = (char *)ptr + 1;
		char type = ptr[156];

		if ((type == '0' || type == '\0')
		        && !(memcmp(name, dir, dirlen))
		        && name[dirlen] != '\0'
		        && !strchr(name + dirlen, '/')) {
			uint64_t n = strlen(name + dirlen);

			if (needed + n + 1 <= buflen) {
				memcpy(buf + needed, name + dirlen, n);
				buf[needed + n] = '\n';
			}

			needed += n + 1;
		}

		ptr += (((filesize + 511) / 512) + 1) * 512;
	}
	return needed;
}

static int64_t initramfs_read(file_t *f, uint8_t *buf, uint64_t len) {
	initramfs_file_t *d = (initramfs_file_t *)f->priv;

	if (d->pos >= d->size) { return 0; }
	uint64_t n = d->size - d->pos;
	if (n > len) { n = len; }
	memcpy(buf, d->data + d->pos, n);
	d->pos += n;
	return (int64_t)n;
}

static int64_t initramfs_seek(file_t *f, int64_t off, int64_t whence) {
	initramfs_file_t *d = f->priv;
	int64_t base;

	switch (whence) {
	case 0:
		base = 0;
		break;
	case 1:
		base = (int64_t)d->pos;
		break;
	case 2:
		base = (int64_t)d->size;
		break;
	default:
		return -EINVAL;
	}

	int64_t np = base + off;
	if (np < 0) { return -EINVAL; }
	d->pos = (uint64_t)np;
	return np;
}

static void initramfs_close(file_t *f) {
	kfree(f->priv);
}

const file_ops_t initramfs_ops = {
	.read = initramfs_read,
	.read_nb = initramfs_read,
	.write = NULL,
	.seek = initramfs_seek,
	.close = initramfs_close,
};
