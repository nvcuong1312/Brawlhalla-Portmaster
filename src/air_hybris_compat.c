/* Build the existing Android ABI adapters with AIR-specific thread semantics.
 * Keep the original runtime tree read-only; Unity's timed wake workaround is
 * deliberately not applied to AIR's native renderer.
 */
#define bionic_compat_table air_base_compat_table
#include "hybris_compat.c"
#undef bionic_compat_table

static int air_cond_wait(void *condition, void *mutex)
{
    if (COND_SHARED_WITH_ANDROID(condition) || MUTEX_SHARED_WITH_ANDROID(mutex))
        return 0;
    struct bcond *state = cond_of(condition);
    return pthread_cond_wait(&state->c, mutex_of(mutex));
}

const so_shim *bionic_compat_table(void)
{
    const so_shim *result = air_base_compat_table();
    for (so_shim *entry = table; entry->name; entry++)
        if (!strcmp(entry->name, "pthread_cond_wait"))
            entry->fn = (void *)air_cond_wait;
    return result;
}
