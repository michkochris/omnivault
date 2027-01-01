/******************************************************************************
- Filename:    utility_arena.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Deterministic Bump-Pointer Arena Allocator &
               Monotonic Slice String Interner Implementation (Pure ANSI C89,
               Zero I/O, Zero <ctype.h>, Bomb-Cap Hardened).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_arena.h"

/* Pure ANSI C89 64-bit FNV-1a constants (zero ULL suffixes). */
#define UTILITY_FNV1A_OFFSET UTILITY_U64_C(0xcbf29ce4UL, 0x84222325UL)
#define UTILITY_FNV1A_PRIME  UTILITY_U64_C(0x00000100UL, 0x000001b3UL)

#define UTILITY_INTERN_INITIAL_BUCKETS ((size_t)64U)
#define UTILITY_INTERN_INITIAL_ENTRIES ((size_t)32U)
#define UTILITY_INTERN_MAX_SYMBOLS     ((size_t)0xFFFFFFFEUL)

/* Monotonic internal ID counter for distinct arena/mark binding. */
static utility_u64_t s_arena_next_id = 0UL;

static utility_u64_t arena_next_id(void)
{
#if defined(__GNUC__) || defined(__clang__)
    return __atomic_add_fetch(&s_arena_next_id, (utility_u64_t)1UL, __ATOMIC_RELAXED);
#else
    s_arena_next_id += 1UL;
    return s_arena_next_id;
#endif
}

/* Aligned sentinel returned for size == 0 requests when no active buffer cursor exists. */
static union utility_max_align s_zero_alloc_sentinel;

static int arena_is_power_of_two(size_t v)
{
    return (v != 0U && (v & (v - 1U)) == 0U) ? 1 : 0;
}

static utility_error_t arena_align_up_size(size_t val, size_t align, size_t *out)
{
    size_t mask;

    if (!arena_is_power_of_two(align) || out == NULL) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    mask = align - 1U;
    if (val > SIZE_MAX - mask) {
        return UTILITY_ERR_SEC_OVERFLOW;
    }
    *out = (val + mask) & (~mask);
    return UTILITY_SUCCESS;
}

static size_t arena_header_aligned_size(void)
{
    size_t aligned = 0U;
    (void)arena_align_up_size(sizeof(utility_arena_block_t), UTILITY_DEFAULT_ALIGN, &aligned);
    return aligned;
}

static utility_error_t arena_add_heap_block(
    utility_arena_t *arena,
    size_t min_size,
    size_t align
)
{
    size_t hdr_size;
    size_t extra_slack;
    size_t req_payload;
    size_t remaining;
    size_t max_fit_payload;
    size_t payload_cap;
    size_t doubled;
    size_t block_total;
    unsigned char *raw;
    utility_arena_block_t *blk;
    utility_error_t rc;

    hdr_size = arena_header_aligned_size();
    extra_slack = (align > UTILITY_DEFAULT_ALIGN) ? (align - 1U) : 0U;

    rc = utility_sec_add_size(min_size, extra_slack, &req_payload);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }

    if (arena->total_allocated_bytes >= arena->max_bytes_cap) {
        return UTILITY_ERR_SEC_BOMB_CAP;
    }
    remaining = arena->max_bytes_cap - arena->total_allocated_bytes;
    if (remaining < hdr_size) {
        return UTILITY_ERR_SEC_BOMB_CAP;
    }
    max_fit_payload = remaining - hdr_size;
    if (req_payload > max_fit_payload) {
        return UTILITY_ERR_SEC_BOMB_CAP;
    }

    payload_cap = arena->default_block_bytes;
    if (arena->current != NULL && arena->current->cap > 0U) {
        if (utility_sec_mul_size(arena->current->cap, 2U, &doubled) == UTILITY_SUCCESS &&
            doubled > payload_cap) {
            payload_cap = doubled;
        } else if (arena->current->cap > payload_cap) {
            payload_cap = arena->current->cap;
        }
    }
    if (payload_cap < req_payload) {
        payload_cap = req_payload;
    }
    if (payload_cap > max_fit_payload) {
        payload_cap = max_fit_payload;
    }
    if (payload_cap == 0U) {
        return UTILITY_ERR_SEC_BOMB_CAP;
    }

    rc = utility_sec_add_size(hdr_size, payload_cap, &block_total);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }

    raw = (unsigned char *)malloc(block_total);
    if (raw == NULL) {
        return UTILITY_ERROR_MEMORY_ALLOCATION;
    }

    blk = (utility_arena_block_t *)(void *)raw;
    blk->prev        = arena->current;
    blk->next        = NULL;
    blk->base        = raw + hdr_size;
    blk->cap         = payload_cap;
    blk->used        = 0U;
    blk->alloc_total = block_total;
    blk->is_heap     = 1;

    if (arena->current != NULL) {
        arena->current->next = blk;
    } else {
        arena->head = blk;
    }
    arena->current = blk;
    arena->capacity_bytes += blk->cap;
    arena->total_allocated_bytes += blk->alloc_total;

    return UTILITY_SUCCESS;
}

utility_error_t utility_arena_init_fixed(
    utility_arena_t *arena,
    void *buf,
    size_t cap
)
{
    size_t raw_addr;
    size_t rem;
    size_t pad;
    unsigned char *aligned_base;
    size_t usable_cap;

    if (arena == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (buf == NULL && cap > 0U) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    memset(arena, 0, sizeof(*arena));

    aligned_base = NULL;
    usable_cap = 0U;

    if (buf != NULL && cap > 0U) {
        raw_addr = (size_t)buf;
        rem = raw_addr % UTILITY_DEFAULT_ALIGN;
        pad = (rem == 0U) ? 0U : (UTILITY_DEFAULT_ALIGN - rem);
        if (pad <= cap) {
            aligned_base = ((unsigned char *)buf) + pad;
            usable_cap = cap - pad;
        }
    }

    arena->fixed_block.prev        = NULL;
    arena->fixed_block.next        = NULL;
    arena->fixed_block.base        = aligned_base;
    arena->fixed_block.cap         = usable_cap;
    arena->fixed_block.used        = 0U;
    arena->fixed_block.alloc_total = 0U;
    arena->fixed_block.is_heap     = 0;

    arena->head                  = &arena->fixed_block;
    arena->current               = &arena->fixed_block;
    arena->default_block_bytes   = usable_cap;
    arena->max_bytes_cap         = usable_cap;
    arena->used_bytes            = 0U;
    arena->capacity_bytes        = usable_cap;
    arena->total_allocated_bytes = 0U;
    arena->is_fixed              = 1;

    arena->arena_id   = arena_next_id();
    arena->generation = 1UL;

    return UTILITY_SUCCESS;
}

utility_error_t utility_arena_init_heap(
    utility_arena_t *arena,
    size_t initial_block_bytes,
    size_t max_bytes_cap
)
{
    if (arena == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }

    memset(arena, 0, sizeof(*arena));

    arena->default_block_bytes = (initial_block_bytes > 0U)
        ? initial_block_bytes
        : UTILITY_ARENA_DEFAULT_BLOCK_BYTES;
    arena->max_bytes_cap = (max_bytes_cap > 0U)
        ? max_bytes_cap
        : UTILITY_ARENA_DEFAULT_MAX_BYTES;
    arena->is_fixed = 0;

    arena->arena_id   = arena_next_id();
    arena->generation = 1UL;

    return UTILITY_SUCCESS;
}

utility_error_t utility_arena_alloc_align(
    utility_arena_t *arena,
    size_t size,
    size_t align,
    void **out_ptr
)
{
    utility_arena_block_t *blk;
    size_t mask;
    size_t cur_addr;
    size_t pad;
    size_t needed;
    size_t avail;
    utility_error_t rc;

    if (arena == NULL || out_ptr == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    *out_ptr = NULL;

    if (!arena_is_power_of_two(align)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    mask = align - 1U;

    /* Explicit size == 0 contract: return a valid aligned non-NULL cursor. */
    if (size == 0U) {
        blk = arena->current;
        if (blk != NULL && blk->base != NULL) {
            cur_addr = (size_t)(blk->base + blk->used);
            pad = (align - (cur_addr & mask)) & mask;
            avail = blk->cap - blk->used;
            if (pad <= avail) {
                *out_ptr = (void *)(blk->base + blk->used + pad);
                return UTILITY_SUCCESS;
            }
        }
        if (align <= UTILITY_DEFAULT_ALIGN) {
            *out_ptr = (void *)&s_zero_alloc_sentinel;
            return UTILITY_SUCCESS;
        }
        if (arena->is_fixed) {
            return UTILITY_ERROR_BUFFER_OVERFLOW;
        }
        rc = arena_add_heap_block(arena, 1U, align);
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
        blk = arena->current;
        cur_addr = (size_t)(blk->base + blk->used);
        pad = (align - (cur_addr & mask)) & mask;
        *out_ptr = (void *)(blk->base + blk->used + pad);
        return UTILITY_SUCCESS;
    }

    /* Fast path: allocate from current block if space permits. */
    blk = arena->current;
    if (blk != NULL && blk->base != NULL) {
        cur_addr = (size_t)(blk->base + blk->used);
        pad = (align - (cur_addr & mask)) & mask;
        rc = utility_sec_add_size(pad, size, &needed);
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
        avail = blk->cap - blk->used;
        if (needed <= avail) {
            *out_ptr = (void *)(blk->base + blk->used + pad);
            blk->used += needed;
            arena->used_bytes += needed;
            return UTILITY_SUCCESS;
        }
    }

    /* Fixed arena cannot grow: check pad+size overflow before reporting full. */
    if (arena->is_fixed) {
        if (size > SIZE_MAX - mask) {
            return UTILITY_ERR_SEC_OVERFLOW;
        }
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }

    /* Heap-backed arena: chain a new block charged against max_bytes_cap. */
    rc = arena_add_heap_block(arena, size, align);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }

    blk = arena->current;
    cur_addr = (size_t)(blk->base + blk->used);
    pad = (align - (cur_addr & mask)) & mask;
    rc = utility_sec_add_size(pad, size, &needed);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }
    avail = blk->cap - blk->used;
    if (needed > avail) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }

    *out_ptr = (void *)(blk->base + blk->used + pad);
    blk->used += needed;
    arena->used_bytes += needed;
    return UTILITY_SUCCESS;
}

utility_error_t utility_arena_alloc(
    utility_arena_t *arena,
    size_t size,
    void **out_ptr
)
{
    return utility_arena_alloc_align(arena, size, UTILITY_DEFAULT_ALIGN, out_ptr);
}

utility_error_t utility_arena_calloc(
    utility_arena_t *arena,
    size_t count,
    size_t elem_size,
    void **out_ptr
)
{
    size_t total;
    void *ptr;
    utility_error_t rc;

    if (arena == NULL || out_ptr == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    *out_ptr = NULL;

    rc = utility_sec_mul_size(count, elem_size, &total);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }

    rc = utility_arena_alloc_align(arena, total, UTILITY_DEFAULT_ALIGN, &ptr);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }

    if (total > 0U) {
        memset(ptr, 0, total);
    }
    *out_ptr = ptr;
    return UTILITY_SUCCESS;
}

utility_error_t utility_arena_dup_slice(
    utility_arena_t *arena,
    utility_slice_t src,
    utility_slice_t *out_slice
)
{
    size_t alloc_len;
    void *raw;
    char *buf;
    utility_error_t rc;

    if (arena == NULL || out_slice == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(src)) {
        out_slice->data = NULL;
        out_slice->len  = 0U;
        return UTILITY_ERROR_INVALID_INPUT;
    }

    rc = utility_sec_add_size(src.len, 1U, &alloc_len);
    if (rc != UTILITY_SUCCESS) {
        out_slice->data = NULL;
        out_slice->len  = 0U;
        return rc;
    }

    rc = utility_arena_alloc_align(arena, alloc_len, 1U, &raw);
    if (rc != UTILITY_SUCCESS) {
        out_slice->data = NULL;
        out_slice->len  = 0U;
        return rc;
    }

    buf = (char *)raw;
    if (src.len > 0U) {
        memcpy(buf, src.data, src.len);
    }
    buf[src.len] = '\0';

    out_slice->data = buf;
    out_slice->len  = src.len;
    return UTILITY_SUCCESS;
}

utility_arena_mark_t utility_arena_mark(const utility_arena_t *arena)
{
    utility_arena_mark_t m;

    m.arena_id   = 0UL;
    m.generation = 0UL;
    m.block      = NULL;
    m.offset     = 0U;
    m.valid      = 0;

    if (arena == NULL || arena->arena_id == 0UL) {
        return m;
    }

    m.arena_id   = arena->arena_id;
    m.generation = arena->generation;
    m.block      = (void *)arena->current;
    m.offset     = (arena->current != NULL) ? arena->current->used : 0U;
    m.valid      = 1;
    return m;
}

utility_error_t utility_arena_reset_to(
    utility_arena_t *arena,
    utility_arena_mark_t mark
)
{
    utility_arena_block_t *blk;
    utility_arena_block_t *target;
    utility_arena_block_t *tail;
    utility_arena_block_t *next_blk;

    if (arena == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (mark.valid == 0 ||
        arena->arena_id == 0UL ||
        mark.arena_id != arena->arena_id ||
        mark.generation != arena->generation) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    /* Case A: mark captured when heap arena had zero allocated blocks. */
    if (mark.block == NULL) {
        if (arena->is_fixed || mark.offset != 0U) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        tail = arena->head;
        while (tail != NULL) {
            next_blk = tail->next;
            if (tail->is_heap) {
                free(tail);
            }
            tail = next_blk;
        }
        arena->head                  = NULL;
        arena->current               = NULL;
        arena->used_bytes            = 0U;
        arena->capacity_bytes        = 0U;
        arena->total_allocated_bytes = 0U;
        return UTILITY_SUCCESS;
    }

    /* Case B: verify mark.block is a live block in this arena's chain. */
    target = NULL;
    blk = arena->head;
    while (blk != NULL) {
        if ((void *)blk == mark.block) {
            target = blk;
            break;
        }
        blk = blk->next;
    }
    if (target == NULL) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (mark.offset > target->used || mark.offset > target->cap) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    /* Free every trailing block strictly after `target` and adjust accounting. */
    tail = target->next;
    while (tail != NULL) {
        next_blk = tail->next;
        arena->used_bytes            -= tail->used;
        arena->capacity_bytes        -= tail->cap;
        arena->total_allocated_bytes -= tail->alloc_total;
        if (tail->is_heap) {
            free(tail);
        }
        tail = next_blk;
    }

    target->next = NULL;
    arena->used_bytes -= (target->used - mark.offset);
    target->used = mark.offset;
    arena->current = target;
    return UTILITY_SUCCESS;
}

void utility_arena_reset(utility_arena_t *arena)
{
    utility_arena_block_t *tail;
    utility_arena_block_t *next_blk;

    if (arena == NULL) {
        return;
    }

    if (arena->is_fixed) {
        arena->fixed_block.used = 0U;
        arena->used_bytes       = 0U;
        arena->generation      += 1UL;
        return;
    }

    if (arena->head != NULL) {
        tail = arena->head->next;
        while (tail != NULL) {
            next_blk = tail->next;
            if (tail->is_heap) {
                free(tail);
            }
            tail = next_blk;
        }
        arena->head->next            = NULL;
        arena->head->used            = 0U;
        arena->current               = arena->head;
        arena->used_bytes            = 0U;
        arena->capacity_bytes        = arena->head->cap;
        arena->total_allocated_bytes = arena->head->alloc_total;
    } else {
        arena->current               = NULL;
        arena->used_bytes            = 0U;
        arena->capacity_bytes        = 0U;
        arena->total_allocated_bytes = 0U;
    }
    arena->generation += 1UL;
}

void utility_arena_destroy(utility_arena_t *arena)
{
    utility_arena_block_t *blk;
    utility_arena_block_t *next_blk;

    if (arena == NULL) {
        return;
    }

    if (!arena->is_fixed) {
        blk = arena->head;
        while (blk != NULL) {
            next_blk = blk->next;
            if (blk->is_heap) {
                free(blk);
            }
            blk = next_blk;
        }
    }

    memset(arena, 0, sizeof(*arena));
}

size_t utility_arena_used_bytes(const utility_arena_t *arena)
{
    return (arena != NULL) ? arena->used_bytes : 0U;
}

size_t utility_arena_capacity_bytes(const utility_arena_t *arena)
{
    return (arena != NULL) ? arena->capacity_bytes : 0U;
}

size_t utility_arena_total_allocated_bytes(const utility_arena_t *arena)
{
    return (arena != NULL) ? arena->total_allocated_bytes : 0U;
}

size_t utility_arena_max_bytes(const utility_arena_t *arena)
{
    return (arena != NULL) ? arena->max_bytes_cap : 0U;
}

/* ============================================================================
 * Monotonic Slice String Interner Implementation
 * ============================================================================ */

static utility_u64_t intern_hash_slice(utility_slice_t s)
{
    utility_u64_t h = UTILITY_FNV1A_OFFSET;
    size_t i;

    if (s.data != NULL) {
        for (i = 0U; i < s.len; ++i) {
            h ^= (utility_u64_t)(unsigned char)s.data[i];
            h *= UTILITY_FNV1A_PRIME;
        }
    }
    return h;
}

static size_t intern_next_pow2(size_t n)
{
    size_t cap = UTILITY_INTERN_INITIAL_BUCKETS;

    while (cap < n) {
        if (cap > (SIZE_MAX >> 1)) {
            return 0U;
        }
        cap <<= 1;
    }
    return cap;
}

static utility_error_t intern_grow_buckets(utility_intern_t *intern, size_t new_cap)
{
    utility_sym_id_t *new_buckets;
    size_t bytes;
    size_t mask;
    size_t i;
    size_t slot;
    utility_u64_t h;
    utility_error_t rc;

    if (!arena_is_power_of_two(new_cap)) {
        return UTILITY_ERROR_INVALID_SIZE;
    }

    rc = utility_sec_mul_size(new_cap, sizeof(utility_sym_id_t), &bytes);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }

    new_buckets = (utility_sym_id_t *)calloc(new_cap, sizeof(utility_sym_id_t));
    if (new_buckets == NULL) {
        return UTILITY_ERROR_MEMORY_ALLOCATION;
    }

    mask = new_cap - 1U;
    for (i = 0U; i < intern->count; ++i) {
        h = intern_hash_slice(intern->entries[i]);
        slot = (size_t)(h & (utility_u64_t)mask);
        while (new_buckets[slot] != UTILITY_SYM_INVALID) {
            slot = (slot + 1U) & mask;
        }
        new_buckets[slot] = (utility_sym_id_t)(i + 1U);
    }

    free(intern->buckets);
    intern->buckets    = new_buckets;
    intern->bucket_cap = new_cap;
    return UTILITY_SUCCESS;
}

static utility_error_t intern_grow_entries(utility_intern_t *intern, size_t new_cap)
{
    utility_slice_t *new_entries;
    size_t bytes;
    utility_error_t rc;

    rc = utility_sec_mul_size(new_cap, sizeof(utility_slice_t), &bytes);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }

    new_entries = (utility_slice_t *)realloc(intern->entries, bytes);
    if (new_entries == NULL) {
        return UTILITY_ERROR_MEMORY_ALLOCATION;
    }

    intern->entries   = new_entries;
    intern->entry_cap = new_cap;
    return UTILITY_SUCCESS;
}

utility_error_t utility_intern_init(
    utility_intern_t *intern,
    size_t initial_buckets,
    size_t max_arena_bytes
)
{
    size_t cap;
    utility_error_t rc;

    if (intern == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }

    memset(intern, 0, sizeof(*intern));

    rc = utility_arena_init_heap(&intern->sym_arena, 0U, max_arena_bytes);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }

    if (initial_buckets > 0U) {
        cap = intern_next_pow2(initial_buckets);
        if (cap == 0U) {
            utility_arena_destroy(&intern->sym_arena);
            return UTILITY_ERR_SEC_OVERFLOW;
        }
        rc = intern_grow_buckets(intern, cap);
        if (rc != UTILITY_SUCCESS) {
            utility_arena_destroy(&intern->sym_arena);
            return rc;
        }
    }

    return UTILITY_SUCCESS;
}

void utility_intern_destroy(utility_intern_t *intern)
{
    if (intern == NULL) {
        return;
    }
    free(intern->buckets);
    free(intern->entries);
    utility_arena_destroy(&intern->sym_arena);
    memset(intern, 0, sizeof(*intern));
}

int utility_intern_find(
    const utility_intern_t *intern,
    utility_slice_t s,
    utility_sym_id_t *out_id,
    utility_slice_t *out_slice
)
{
    size_t mask;
    size_t slot;
    utility_u64_t h;
    utility_sym_id_t id;

    if (intern == NULL || !utility_slice_is_valid(s)) {
        return 0;
    }

    /* Canonical empty-slice fast path ({NULL, 0} == {"", 0}). */
    if (s.len == 0U) {
        if (intern->empty_id == UTILITY_SYM_INVALID) {
            return 0;
        }
        if (out_id != NULL) {
            *out_id = intern->empty_id;
        }
        if (out_slice != NULL) {
            *out_slice = intern->entries[(size_t)intern->empty_id - 1U];
        }
        return 1;
    }

    if (intern->bucket_cap == 0U || intern->buckets == NULL) {
        return 0;
    }

    mask = intern->bucket_cap - 1U;
    h = intern_hash_slice(s);
    slot = (size_t)(h & (utility_u64_t)mask);

    for (;;) {
        id = intern->buckets[slot];
        if (id == UTILITY_SYM_INVALID) {
            return 0;
        }
        if (utility_slice_eq(intern->entries[(size_t)id - 1U], s)) {
            if (out_id != NULL) {
                *out_id = id;
            }
            if (out_slice != NULL) {
                *out_slice = intern->entries[(size_t)id - 1U];
            }
            return 1;
        }
        slot = (slot + 1U) & mask;
    }
}

utility_error_t utility_intern_put(
    utility_intern_t *intern,
    utility_slice_t s,
    utility_sym_id_t *out_id,
    utility_slice_t *out_slice
)
{
    utility_sym_id_t existing_id;
    utility_slice_t existing_slice;
    size_t next_bucket_cap;
    size_t next_entry_cap;
    size_t threshold;
    utility_slice_t stored;
    utility_sym_id_t new_id;
    size_t mask;
    size_t slot;
    utility_u64_t h;
    utility_error_t rc;

    if (intern == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(s)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    /* Deduplicate existing symbol (including {NULL, 0} vs {"", 0}). */
    if (utility_intern_find(intern, s, &existing_id, &existing_slice)) {
        if (out_id != NULL) {
            *out_id = existing_id;
        }
        if (out_slice != NULL) {
            *out_slice = existing_slice;
        }
        return UTILITY_SUCCESS;
    }

    if (intern->count >= UTILITY_INTERN_MAX_SYMBOLS) {
        return UTILITY_ERR_SEC_OVERFLOW;
    }

    /*
     * Atomic growth rule: reserve BOTH hash buckets and dense entry vector
     * BEFORE allocating bytes inside sym_arena so a resize failure never
     * orphans bytes in sym_arena.
     */
    if (intern->bucket_cap == 0U) {
        rc = intern_grow_buckets(intern, UTILITY_INTERN_INITIAL_BUCKETS);
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
    } else {
        /* Overflow-free 75% load factor check: count >= cap - (cap >> 2). */
        threshold = intern->bucket_cap - (intern->bucket_cap >> 2);
        if (intern->count >= threshold) {
            rc = utility_sec_mul_size(intern->bucket_cap, 2U, &next_bucket_cap);
            if (rc != UTILITY_SUCCESS) {
                return rc;
            }
            rc = intern_grow_buckets(intern, next_bucket_cap);
            if (rc != UTILITY_SUCCESS) {
                return rc;
            }
        }
    }

    if (intern->count >= intern->entry_cap) {
        if (intern->entry_cap == 0U) {
            next_entry_cap = UTILITY_INTERN_INITIAL_ENTRIES;
        } else {
            rc = utility_sec_mul_size(intern->entry_cap, 2U, &next_entry_cap);
            if (rc != UTILITY_SUCCESS) {
                return rc;
            }
        }
        rc = intern_grow_entries(intern, next_entry_cap);
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
    }

    /* Tables are guaranteed to have capacity; now copy bytes into sym_arena. */
    rc = utility_arena_dup_slice(&intern->sym_arena, s, &stored);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }

    new_id = (utility_sym_id_t)(intern->count + 1U);
    intern->entries[intern->count] = stored;

    mask = intern->bucket_cap - 1U;
    h = intern_hash_slice(stored);
    slot = (size_t)(h & (utility_u64_t)mask);
    while (intern->buckets[slot] != UTILITY_SYM_INVALID) {
        slot = (slot + 1U) & mask;
    }
    intern->buckets[slot] = new_id;
    intern->count += 1U;

    if (stored.len == 0U) {
        intern->empty_id = new_id;
    }

    if (out_id != NULL) {
        *out_id = new_id;
    }
    if (out_slice != NULL) {
        *out_slice = stored;
    }
    return UTILITY_SUCCESS;
}

utility_error_t utility_intern_get_by_id(
    const utility_intern_t *intern,
    utility_sym_id_t id,
    utility_slice_t *out_slice
)
{
    if (intern == NULL || out_slice == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (id == UTILITY_SYM_INVALID || (size_t)id > intern->count) {
        out_slice->data = NULL;
        out_slice->len  = 0U;
        return UTILITY_ERROR_INVALID_INPUT;
    }
    *out_slice = intern->entries[(size_t)id - 1U];
    return UTILITY_SUCCESS;
}

size_t utility_intern_count(const utility_intern_t *intern)
{
    return (intern != NULL) ? intern->count : 0U;
}
