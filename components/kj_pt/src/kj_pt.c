#include "kj_pt.h"

#include <stddef.h>

/* 协程条目：节点、函数、实例状态和用户上下文。节点在运行链表中。 */
typedef struct kj_pt_thread_entry
{
    kj_dlink_t node;
    kj_pt_thread_fn_t thread_fn;
    kj_pt_t pt;
    void *ctx;
} kj_pt_thread_entry_t;

static kj_pt_thread_entry_t *kj_pt_entry_from_pt(kj_pt_t *pt)
{
    return (kj_pt_thread_entry_t *)((void *)((char *)pt -
                                             offsetof(kj_pt_thread_entry_t, pt)));
}

static uint32_t kj_pt_now_ms(const kj_pt_runner_t *runner)
{
    return runner->tick_fn(runner->tick_ctx);
}

/*
 * 判断 now 是否已经到达 deadline（允许 uint32_t 回绕）。
 * 要求 now 与 deadline 之间的距离小于 2^31 ms。
 */
static bool kj_pt_time_reached(uint32_t now, uint32_t deadline)
{
    return (uint32_t)(now - deadline) < 0x80000000u;
}

#if KJ_PT_CONFIG_USE_FREERTOS

static bool kj_pt_lock(kj_pt_runner_t *runner)
{
    if (runner->lock == NULL)
    {
        return false;
    }

    return xSemaphoreTake(runner->lock, portMAX_DELAY) == pdTRUE;
}

static void kj_pt_unlock(kj_pt_runner_t *runner)
{
    (void)xSemaphoreGive(runner->lock);
}

#else /* KJ_PT_CONFIG_USE_FREERTOS */

static bool kj_pt_lock(kj_pt_runner_t *runner)
{
    KJ_PT_CONFIG_LOCK(runner);
    return true;
}

static void kj_pt_unlock(kj_pt_runner_t *runner)
{
    KJ_PT_CONFIG_UNLOCK(runner);
}

#endif /* KJ_PT_CONFIG_USE_FREERTOS */

static void kj_pt_wake(kj_pt_runner_t *runner)
{
#if KJ_PT_CONFIG_USE_FREERTOS
    if (runner->wake != NULL)
    {
        (void)xSemaphoreGive(runner->wake);
    }
#else
    runner->wake_pending = 1u;
#endif
}

/* 调用方必须持有 runner 锁。 */
static void kj_pt_apply_adds(kj_pt_runner_t *runner)
{
    kj_pt_t *pt;
    kj_pt_thread_entry_t *entry;

    while (kj_queue_dequeue(&runner->add_queue, &pt, KJ_QUEUE_NO_WAIT))
    {
        if (pt == NULL)
        {
            continue;
        }

        entry = kj_pt_entry_from_pt(pt);
        kj_dlink_add_tail(&entry->node, &runner->thread_list);
    }
}

/* 调用方必须持有 runner 锁。摘除所有已请求删除的协程并归还条目。 */
static void kj_pt_reap_removed(kj_pt_runner_t *runner)
{
    kj_pt_thread_entry_t *entry;
    kj_pt_thread_entry_t *next;

    kj_dlink_for_each_entry_safe_type(kj_pt_thread_entry_t, entry, next,
                                      &runner->thread_list, node)
    {
        if (entry->pt.remove_requested != 0)
        {
            kj_dlink_del_init(&entry->node);
            entry->pt.runner = NULL;
            (void)kj_pool_put(&runner->thread_pool, entry);
        }
    }
}

bool kj_pt_runner_init(kj_pt_runner_t *runner,
                       void *thread_mem,
                       uint32_t thread_mem_size,
                       kj_pt_tick_fn_t tick_fn,
                       void *tick_ctx)
{
    uint32_t entry_size;
    uint32_t entry_count;

    if (runner == NULL)
    {
        return false;
    }

    /* 初始化失败后 runner 必须处于不可用状态，避免残留旧句柄。 */
    runner->initialized = 0u;
    runner->processing = 0u;
#if KJ_PT_CONFIG_USE_FREERTOS
    runner->lock = NULL;
    runner->wake = NULL;
#endif

    if ((thread_mem == NULL) || (tick_fn == NULL))
    {
        return false;
    }

    entry_size = (uint32_t)sizeof(kj_pt_thread_entry_t);
    if (thread_mem_size < entry_size)
    {
        return false;
    }
    entry_count = thread_mem_size / entry_size;

    runner->tick_fn = tick_fn;
    runner->tick_ctx = tick_ctx;
    kj_dlink_init(&runner->thread_list);

#if !KJ_PT_CONFIG_USE_FREERTOS
    runner->wake_pending = 0u;
#endif

    if (!kj_pool_init(&runner->thread_pool, thread_mem, entry_size, entry_count))
    {
        return false;
    }

    if (!kj_queue_init(&runner->add_queue,
                       (uint32_t)sizeof(kj_pt_t *),
                       (uint32_t)KJ_PT_CONFIG_ADD_QUEUE_DEPTH,
                       (void *)runner->add_queue_storage.bytes))
    {
        return false;
    }

#if KJ_PT_CONFIG_USE_FREERTOS
    runner->lock = xSemaphoreCreateMutexStatic(&runner->lock_control);
    if (runner->lock == NULL)
    {
        return false;
    }

    runner->wake = xSemaphoreCreateBinaryStatic(&runner->wake_control);
    if (runner->wake == NULL)
    {
        return false;
    }
#endif

    runner->initialized = 1u;

    return true;
}

uint32_t kj_pt_thread_entry_size(void)
{
    return (uint32_t)sizeof(kj_pt_thread_entry_t);
}

kj_pt_t *kj_pt_runner_add(kj_pt_runner_t *runner,
                          kj_pt_thread_fn_t thread_fn,
                          void *ctx)
{
    kj_pt_thread_entry_t *entry;
    kj_pt_t *pt = NULL;

    if ((runner == NULL) || (thread_fn == NULL))
    {
        return NULL;
    }

    if (!kj_pt_lock(runner))
    {
        return NULL;
    }

    if (runner->initialized == 0)
    {
        kj_pt_unlock(runner);
        return NULL;
    }

    entry = (kj_pt_thread_entry_t *)kj_pool_get(&runner->thread_pool);
    if (entry != NULL)
    {
        entry->thread_fn = thread_fn;
        entry->ctx = ctx;
        entry->pt.lc = 0u;
        entry->pt.flags = 0u;
        entry->pt.deadline_ms = 0u;
        entry->pt.remove_requested = 0u;
        entry->pt.suspended = 0u;
        entry->pt.runner = runner;
        kj_dlink_init(&entry->node);

        pt = &entry->pt;
        if (!kj_queue_enqueue(&runner->add_queue, &pt, KJ_QUEUE_NO_WAIT))
        {
            pt = NULL;
            (void)kj_pool_put(&runner->thread_pool, entry);
        }
        else
        {
            kj_pt_wake(runner);
        }
    }

    kj_pt_unlock(runner);

    return pt;
}

bool kj_pt_runner_remove(kj_pt_runner_t *runner, kj_pt_t *pt)
{
    bool requested = false;

    if ((runner == NULL) || (pt == NULL))
    {
        return false;
    }

    if (!kj_pt_lock(runner))
    {
        return false;
    }

    if ((runner->initialized != 0) && (pt->runner == runner))
    {
        pt->remove_requested = 1u;
        requested = true;
        kj_pt_wake(runner);
    }

    kj_pt_unlock(runner);

    return requested;
}

bool kj_pt_remove(kj_pt_t *pt)
{
    if ((pt == NULL) || (pt->runner == NULL))
    {
        return false;
    }

    return kj_pt_runner_remove(pt->runner, pt);
}

bool kj_pt_runner_resume(kj_pt_runner_t *runner, kj_pt_t *pt)
{
    bool resumed = false;

    if ((runner == NULL) || (pt == NULL))
    {
        return false;
    }

    if (!kj_pt_lock(runner))
    {
        return false;
    }

    if ((runner->initialized != 0) && (pt->runner == runner) &&
        (pt->suspended != 0u) && (pt->remove_requested == 0u))
    {
        pt->suspended = 0u;
        resumed = true;
        kj_pt_wake(runner);
    }

    kj_pt_unlock(runner);

    return resumed;
}

bool kj_pt_resume(kj_pt_t *pt)
{
    if ((pt == NULL) || (pt->runner == NULL))
    {
        return false;
    }

    return kj_pt_runner_resume(pt->runner, pt);
}

bool kj_pt_runner_process(kj_pt_runner_t *runner)
{
    kj_pt_thread_entry_t *entry;
    kj_pt_thread_entry_t *next;
    bool non_empty;

    if (runner == NULL)
    {
        return false;
    }

    if (!kj_pt_lock(runner))
    {
        return false;
    }

    if ((runner->initialized == 0) || (runner->processing != 0))
    {
        kj_pt_unlock(runner);
        return false;
    }

    runner->processing = 1u;
    kj_pt_apply_adds(runner);
    kj_pt_reap_removed(runner);
    kj_pt_unlock(runner);

    /*
     * 执行协程时不持有 runner 锁：协程内部可以调用 add/remove，包括删除
     * 当前协程。add 只入队，remove 只设置标记，都不会在此时修改链表。
     */
    kj_dlink_for_each_entry_safe_type(kj_pt_thread_entry_t, entry, next,
                                      &runner->thread_list, node)
    {
        /*
         * 挂起标志是单字节，resume 可能由其它任务并发清零。这里读到 1 时本次
         * 跳过，下一次调度周期即可运行；读到 0 时正常执行。
         */
        if (entry->pt.suspended == 0u)
        {
            (void)entry->thread_fn(&entry->pt, entry->ctx);
        }
    }

    if (!kj_pt_lock(runner))
    {
        runner->processing = 0u;
        return false;
    }

    kj_pt_reap_removed(runner);
    non_empty = (kj_dlink_empty(&runner->thread_list) == 0);
    runner->processing = 0u;
    kj_pt_unlock(runner);

    return non_empty;
}

uint32_t kj_pt_runner_next_timeout_ms(kj_pt_runner_t *runner)
{
    kj_pt_thread_entry_t *entry;
    uint32_t now;
    uint32_t remaining;
    uint32_t timeout = KJ_PT_NO_TIMEOUT;

    if (runner == NULL)
    {
        return KJ_PT_NO_TIMEOUT;
    }

    if (!kj_pt_lock(runner))
    {
        return KJ_PT_NO_TIMEOUT;
    }

    if ((runner->initialized == 0) || (runner->tick_fn == NULL))
    {
        kj_pt_unlock(runner);
        return KJ_PT_NO_TIMEOUT;
    }

    now = kj_pt_now_ms(runner);

    kj_dlink_for_each_entry_type(kj_pt_thread_entry_t, entry,
                                 &runner->thread_list, node)
    {
        /* 让出的协程需要下一轮立即调度，runner 不能休眠。 */
        if ((entry->pt.flags & KJ_PT_FLAG_YIELDED) != 0)
        {
            timeout = 0u;
            continue;
        }

        if ((entry->pt.flags & KJ_PT_FLAG_TIMED) == 0)
        {
            continue;
        }

        if (kj_pt_time_reached(now, entry->pt.deadline_ms))
        {
            remaining = 0u;
        }
        else
        {
            remaining = entry->pt.deadline_ms - now;
        }

        if (remaining < timeout)
        {
            timeout = remaining;
        }
    }

    kj_pt_unlock(runner);

    return timeout;
}

bool kj_pt_runner_can_sleep(kj_pt_runner_t *runner)
{
    if ((runner == NULL) || (runner->initialized == 0))
    {
        return false;
    }

    /*
     * 0 表示存在 yielded 协程或已经到期的定时等待，必须先再次 process；
     * KJ_PT_NO_TIMEOUT 和大于 0 的剩余时间都表示可以休眠。
     */
    return kj_pt_runner_next_timeout_ms(runner) != 0u;
}

void kj_pt_runner_wait(kj_pt_runner_t *runner, uint32_t timeout_ms)
{
    if ((runner == NULL) || (runner->initialized == 0))
    {
        return;
    }

#if KJ_PT_CONFIG_USE_FREERTOS
    {
        TickType_t ticks;

        if (timeout_ms == KJ_PT_NO_TIMEOUT)
        {
            ticks = portMAX_DELAY;
        }
        else
        {
            ticks = pdMS_TO_TICKS(timeout_ms);
            if ((ticks == 0u) && (timeout_ms > 0u))
            {
                ticks = 1u;
            }
        }

        (void)xSemaphoreTake(runner->wake, ticks);
    }
#else
    if (runner->wake_pending != 0)
    {
        runner->wake_pending = 0u;
        return;
    }

    KJ_PT_CONFIG_IDLE(timeout_ms);
    runner->wake_pending = 0u;
#endif
}

void kj_pt_runner_wake(kj_pt_runner_t *runner)
{
    if ((runner == NULL) || (runner->initialized == 0))
    {
        return;
    }

    kj_pt_wake(runner);
}

bool kj_pt_wait_ms(kj_pt_t *pt, uint32_t ms)
{
    uint32_t now;

    if ((pt == NULL) || (pt->runner == NULL) || (pt->runner->tick_fn == NULL))
    {
        return true;
    }

    now = kj_pt_now_ms(pt->runner);

    if ((pt->flags & KJ_PT_FLAG_WAITING) == 0)
    {
        pt->deadline_ms = now + ms;
        pt->flags = (uint16_t)(pt->flags |
                               (uint16_t)(KJ_PT_FLAG_WAITING | KJ_PT_FLAG_TIMED));
    }

    if (kj_pt_time_reached(now, pt->deadline_ms))
    {
        pt->flags = (uint16_t)(pt->flags &
                               (uint16_t)~(uint16_t)(KJ_PT_FLAG_WAITING |
                                                     KJ_PT_FLAG_TIMED));
        return true;
    }

    return false;
}

bool kj_pt_wait_until_timeout(kj_pt_t *pt,
                              bool condition,
                              uint32_t timeout_ms,
                              bool *timed_out)
{
    uint32_t now;

    if (condition)
    {
        if (pt != NULL)
        {
            pt->flags = (uint16_t)(pt->flags &
                                   (uint16_t)~(uint16_t)(KJ_PT_FLAG_WAITING |
                                                         KJ_PT_FLAG_TIMED));
        }
        if (timed_out != NULL)
        {
            *timed_out = false;
        }
        return true;
    }

    if ((pt == NULL) || (pt->runner == NULL) || (pt->runner->tick_fn == NULL))
    {
        if (timed_out != NULL)
        {
            *timed_out = true;
        }
        return true;
    }

    now = kj_pt_now_ms(pt->runner);

    if ((pt->flags & KJ_PT_FLAG_WAITING) == 0)
    {
        pt->deadline_ms = now + timeout_ms;
        pt->flags = (uint16_t)(pt->flags |
                               (uint16_t)(KJ_PT_FLAG_WAITING | KJ_PT_FLAG_TIMED));
    }

    if (kj_pt_time_reached(now, pt->deadline_ms))
    {
        pt->flags = (uint16_t)(pt->flags &
                               (uint16_t)~(uint16_t)(KJ_PT_FLAG_WAITING |
                                                     KJ_PT_FLAG_TIMED));
        if (timed_out != NULL)
        {
            *timed_out = true;
        }
        return true;
    }

    return false;
}
