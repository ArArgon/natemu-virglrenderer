/*
 * SPDX-License-Identifier: MIT
 */

#ifndef VIRGL_THREAD_CLASS_H
#define VIRGL_THREAD_CLASS_H

#ifdef __APPLE__
#include <pthread/qos.h>

/* The QoS class of the threads a guest waits for, in the VMM's process, the render
 * server and its workers. It must be above the class of the VMM's vCPU threads
 * (user-initiated in natemu): a guest that keeps every core busy, or that polls for
 * the answer, would otherwise hold back the threads that make the answer.
 *
 * It takes effect in a process with a task role only (server/main.c).
 */
#define VIRGL_SERVING_THREAD_QOS QOS_CLASS_USER_INTERACTIVE
#endif

/* Gives the calling thread that class. A new thread starts at the default class. */
static inline void
virgl_thread_serves_guest(void)
{
#ifdef __APPLE__
   pthread_set_qos_class_self_np(VIRGL_SERVING_THREAD_QOS, 0);
#endif
}

#endif /* VIRGL_THREAD_CLASS_H */
