#pragma once
#include "heap.h"
#include <stdbool.h>

// The kernel and the host tests supply different page sources.
void *slab_page_get(enum alloc_flags flags);
void slab_page_put(void *page);

enum { SLAB_FOREIGN = 2, SLAB_INVALID = 22, SLAB_DOUBLE = 114, SLAB_CORRUPT = 14 };
#ifdef CHITOS_DEBUG
#define RED_BYTES 16
#else
#define RED_BYTES 0
#endif
void set_guards(unsigned char *p, size_t bytes);
bool guards_intact(const unsigned char *p, size_t bytes);
void poison(unsigned char *p, size_t bytes);
void *slab_alloc(struct object_cache *cache, size_t bytes, enum alloc_flags flags);
int slab_free(struct object_cache *cache, void *ptr);
