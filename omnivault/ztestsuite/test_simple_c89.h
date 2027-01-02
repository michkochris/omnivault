#ifndef TEST_SIMPLE_C89_H
#define TEST_SIMPLE_C89_H

typedef enum {
    SIMPLE_MODE_OFF = 0,
    SIMPLE_MODE_ON  = 1
} simple_mode_t;

typedef struct {
    const char *name;
    int value;
    simple_mode_t mode;
} simple_item_t;

typedef int (*simple_cb_fn)(const simple_item_t *item, void *ctx);

int simple_compute(const simple_item_t *item, int scale);
int simple_shadow_demo(const simple_item_t *item, int limit);
int simple_broken_demo(int x);

#endif /* TEST_SIMPLE_C89_H */
