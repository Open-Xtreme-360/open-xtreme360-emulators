// SPDX-License-Identifier: MIT
// The GNU calls that choose a thread's processor, for a core that expects them, over xsdk's.
#pragma once

#include <pthread.h>
#include <stddef.h>

#include "xsdk/thread.h"

typedef struct {
	unsigned threads; // a bit for each of the console's six hardware threads
} cpu_set_t;

#define CPU_SETSIZE 6
#define CPU_ZERO(set) ((set)->threads = 0)
#define CPU_SET(thread, set) ((set)->threads |= 1u << (thread))
#define CPU_ISSET(thread, set) ((set)->threads >> (thread) & 1)

static inline int pthread_getaffinity_np(pthread_t thread, size_t, cpu_set_t *set)
{
	set->threads = pthread_equal(thread, pthread_self()) ? 1u << xsdk_thread_hardware_thread() : 1u;
	return 0;
}

// The console keeps each thread on one of them, so the first takes it.
static inline int pthread_setaffinity_np(pthread_t thread, size_t, const cpu_set_t *set)
{
	const HANDLE handle = pthread_equal(thread, pthread_self()) ? XSDK_CURRENT_THREAD : xsdk_pthread_handle(thread);
	return xsdk_thread_place(handle, static_cast<uint32_t>(__builtin_ctz(set->threads ? set->threads : 1))) < 0;
}
