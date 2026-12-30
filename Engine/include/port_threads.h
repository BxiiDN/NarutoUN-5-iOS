// Force-included into every engine C++ file on Apple platforms.
// Secondary threads get a 512 KB stack there; recompiled guest call chains need far more, and
// std::thread has no way to ask for it. Routing the pthread_create call inside libc++ through this
// wrapper gives each engine thread an 8 MB stack without touching upstream sources.
#pragma once
#if defined(__APPLE__) && defined(__cplusplus)
#include <pthread.h>
static inline int port_pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*fn)(void *), void *arg)
{
    if (attr)
        return pthread_create(thread, attr, fn, arg);
    pthread_attr_t big;
    if (pthread_attr_init(&big) != 0)
        return pthread_create(thread, nullptr, fn, arg);
    pthread_attr_setstacksize(&big, 8u * 1024u * 1024u);
    pthread_attr_set_qos_class_np(&big, QOS_CLASS_USER_INTERACTIVE, 0);
    const int result = pthread_create(thread, &big, fn, arg);
    pthread_attr_destroy(&big);
    return result;
}
#define pthread_create port_pthread_create
#endif
