#include "kj_pool.h"

#include <stddef.h>

#include "kj_common.h"

/* 空闲链表节点，直接存放在空闲条目的起始位置。 */
typedef struct kj_pool_free_node
{
    struct kj_pool_free_node *next;
} kj_pool_free_node_t;

/*
 * 配置检查：头文件要求 entry_size >= sizeof(void *)。空闲节点必须完整放进
 * 一个条目，这里在编译期确认节点大小正好等于一个指针。
 */
KJ_STATIC_ASSERT(sizeof(kj_pool_free_node_t) == sizeof(void *));

static bool kj_pool_args_valid(const kj_pool_t *pool,
                               const void *mem,
                               uint32_t entry_size,
                               uint32_t entry_count)
{
    if ((pool == NULL) || (mem == NULL) || (entry_size == 0u) || (entry_count == 0u))
    {
        return false;
    }

    if (entry_size < (uint32_t)sizeof(kj_pool_free_node_t))
    {
        return false;
    }

    if ((entry_size % (uint32_t)sizeof(void *)) != 0u)
    {
        return false;
    }

    if (((uintptr_t)mem % (uintptr_t)sizeof(void *)) != 0u)
    {
        return false;
    }

    if (entry_count > (UINT32_MAX / entry_size))
    {
        return false;
    }

    return true;
}

static void kj_pool_build_free_list(kj_pool_t *pool)
{
    uint32_t index;
    kj_pool_free_node_t *node = (kj_pool_free_node_t *)(void *)pool->mem;

    pool->free_list = node;

    for (index = 0u; (index + 1u) < pool->entry_count; ++index)
    {
        node->next = (kj_pool_free_node_t *)(void *)&pool->mem[(size_t)(index + 1u) *
                                                              (size_t)pool->entry_size];
        node = node->next;
    }

    node->next = NULL;
}

#if KJ_POOL_CONFIG_CHECK_OWNERSHIP

static bool kj_pool_owns_entry(const kj_pool_t *pool, const void *entry)
{
    uintptr_t start;
    uintptr_t address;
    size_t offset;
    size_t total;

    if ((pool->mem == NULL) || (pool->entry_size == 0u) || (pool->entry_count == 0u))
    {
        return false;
    }

    start = (uintptr_t)pool->mem;
    address = (uintptr_t)entry;

    if (address < start)
    {
        return false;
    }

    offset = (size_t)(address - start);
    total = (size_t)pool->entry_size * (size_t)pool->entry_count;

    if (offset >= total)
    {
        return false;
    }

    return (offset % (size_t)pool->entry_size) == 0u;
}

#endif /* KJ_POOL_CONFIG_CHECK_OWNERSHIP */

#if KJ_POOL_CONFIG_CHECK_DOUBLE_PUT

/* 判断条目是否已经在空闲链表中（重复归还检查）。 */
static bool kj_pool_is_free(const kj_pool_t *pool, const void *entry)
{
    const kj_pool_free_node_t *node = (const kj_pool_free_node_t *)pool->free_list;
    uint32_t inspected = 0u;

    while ((node != NULL) && (inspected < pool->entry_count))
    {
        if ((const void *)node == entry)
        {
            return true;
        }

        node = node->next;
        inspected++;
    }

    return false;
}

#endif /* KJ_POOL_CONFIG_CHECK_DOUBLE_PUT */

#if KJ_POOL_CONFIG_USE_FREERTOS

static bool kj_pool_lock(kj_pool_t *pool)
{
    if (pool->mutex == NULL)
    {
        return false;
    }

    return xSemaphoreTake(pool->mutex, portMAX_DELAY) == pdTRUE;
}

static void kj_pool_unlock(kj_pool_t *pool)
{
    (void)xSemaphoreGive(pool->mutex);
}

#else /* KJ_POOL_CONFIG_USE_FREERTOS */

static bool kj_pool_lock(kj_pool_t *pool)
{
    KJ_POOL_CONFIG_LOCK(pool);
    return true;
}

static void kj_pool_unlock(kj_pool_t *pool)
{
    KJ_POOL_CONFIG_UNLOCK(pool);
}

#endif /* KJ_POOL_CONFIG_USE_FREERTOS */

bool kj_pool_init(kj_pool_t *pool, void *mem, uint32_t entry_size, uint32_t entry_count)
{
    if (!kj_pool_args_valid(pool, mem, entry_size, entry_count))
    {
        return false;
    }

    pool->mem = (uint8_t *)mem;
    pool->entry_size = entry_size;
    pool->entry_count = entry_count;
    kj_pool_build_free_list(pool);

#if KJ_POOL_CONFIG_USE_FREERTOS
    pool->mutex = xSemaphoreCreateMutexStatic(&pool->mutex_control);
    if (pool->mutex == NULL)
    {
        return false;
    }
#endif

    return true;
}

void *kj_pool_get(kj_pool_t *pool)
{
    void *entry = NULL;

    if (pool == NULL)
    {
        return NULL;
    }

    if (!kj_pool_lock(pool))
    {
        return NULL;
    }

    if (pool->free_list != NULL)
    {
        entry = pool->free_list;
        pool->free_list = ((kj_pool_free_node_t *)entry)->next;
    }

    kj_pool_unlock(pool);

    return entry;
}

bool kj_pool_put(kj_pool_t *pool, void *entry)
{
    bool put = false;
    bool allowed = true;

    if ((pool == NULL) || (entry == NULL))
    {
        return false;
    }

    if (!kj_pool_lock(pool))
    {
        return false;
    }

#if KJ_POOL_CONFIG_CHECK_OWNERSHIP
    if (!kj_pool_owns_entry(pool, entry))
    {
        KJ_POOL_CONFIG_ASSERT(0);
        allowed = false;
    }
#endif

#if KJ_POOL_CONFIG_CHECK_DOUBLE_PUT
    if (allowed && kj_pool_is_free(pool, entry))
    {
        KJ_POOL_CONFIG_ASSERT(0);
        allowed = false;
    }
#endif

    if (allowed)
    {
        kj_pool_free_node_t *node = (kj_pool_free_node_t *)entry;

        node->next = (kj_pool_free_node_t *)pool->free_list;
        pool->free_list = node;
        put = true;
    }

    kj_pool_unlock(pool);

    return put;
}
