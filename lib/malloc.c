#include "libc.h"

typedef struct heap_blk {
    uint32_t size;
    uint32_t used;
    struct heap_blk *next;
    uint32_t pad;
} heap_blk_t;

static heap_blk_t *g_heap_head;
static uint32_t g_heap_total;

void heap_init(uint32_t start, uint32_t size)
{
    uint32_t aligned = (start + 15U) & ~15U;
    uint32_t avail = (start + size) - aligned;

    if (avail <= sizeof(heap_blk_t)) {
        g_heap_head = NULL;
        g_heap_total = 0U;
        return;
    }

    g_heap_head = (heap_blk_t *)(uintptr_t)aligned;
    g_heap_head->size = avail - (uint32_t)sizeof(heap_blk_t);
    g_heap_head->used = 0U;
    g_heap_head->next = NULL;
    g_heap_head->pad = 0U;
    g_heap_total = avail;
}

void *kmalloc(size_t size)
{
    uint32_t req = ((uint32_t)size + 15U) & ~15U;
    heap_blk_t *b = g_heap_head;

    if (req == 0U || !b) {
        return NULL;
    }

    while (b) {
        if (!b->used && b->size >= req) {
            if (b->size >= req + (uint32_t)sizeof(heap_blk_t) + 16U) {
                heap_blk_t *nb = (heap_blk_t *)((uint8_t *)(b + 1) + req);
                nb->size = b->size - req - (uint32_t)sizeof(heap_blk_t);
                nb->used = 0U;
                nb->next = b->next;
                nb->pad = 0U;
                b->size = req;
                b->next = nb;
            }
            b->used = 1U;
            return (void *)(b + 1);
        }
        b = b->next;
    }
    return NULL;
}

void kfree(void *ptr)
{
    heap_blk_t *b;
    heap_blk_t *cur;

    if (!ptr) {
        return;
    }
    b = ((heap_blk_t *)ptr) - 1;
    b->used = 0U;

    cur = g_heap_head;
    while (cur && cur->next) {
        if (!cur->used && !cur->next->used) {
            cur->size += (uint32_t)sizeof(heap_blk_t) + cur->next->size;
            cur->next = cur->next->next;
        } else {
            cur = cur->next;
        }
    }
}

void heap_stats(uint32_t *total, uint32_t *used, uint32_t *free_bytes, uint32_t *blocks)
{
    uint32_t u = 0U, fr = 0U, cnt = 0U;
    heap_blk_t *b = g_heap_head;

    while (b) {
        cnt++;
        if (b->used) {
            u += b->size;
        } else {
            fr += b->size;
        }
        b = b->next;
    }
    if (total) *total = g_heap_total;
    if (used) *used = u;
    if (free_bytes) *free_bytes = fr;
    if (blocks) *blocks = cnt;
}
