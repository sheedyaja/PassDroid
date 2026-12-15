// SPDX-License-Identifier: GPL-3.0-or-later
// Minimal __emutls_get_address for the NDK r23 libc++ static archive (built with emulated TLS).
// Layout of the control block as emitted by clang/gcc: size, align, index (lazy), template.
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

struct __emutls_control {
	size_t size;
	size_t align;
	union { uintptr_t index; void *address; } object;
	void *value;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void destroy(void *p) { free(p); }

void *__emutls_get_address(struct __emutls_control *c)
{
	pthread_key_t key;
	uintptr_t idx = __atomic_load_n(&c->object.index, __ATOMIC_ACQUIRE);
	if (!idx) {
		pthread_mutex_lock(&lock);
		idx = c->object.index;
		if (!idx) {
			if (pthread_key_create(&key, destroy))
				abort();
			idx = (uintptr_t)key + 1;
			__atomic_store_n(&c->object.index, idx, __ATOMIC_RELEASE);
		}
		pthread_mutex_unlock(&lock);
	}
	key = (pthread_key_t)(idx - 1);
	void *p = pthread_getspecific(key);
	if (!p) {
		size_t a = c->align < sizeof(void *) ? sizeof(void *) : c->align;
		if (posix_memalign(&p, a, c->size))
			abort();
		if (c->value)
			memcpy(p, c->value, c->size);
		else
			memset(p, 0, c->size);
		pthread_setspecific(key, p);
	}
	return p;
}
