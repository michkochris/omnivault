#include "test_simple_c89.h"

/* 1. GREEN OK: clean C89 function and locals */
int simple_compute(const simple_item_t *item, int scale) {
    int total = 0;

    if (item == 0) {
        return 0;
    }
    total = item->value * scale;
    return total;
}

/* 2. PURPLE WARNING (-Wshadow): inner 'count' shadows outer 'count' */
int simple_shadow_demo(const simple_item_t *item, int limit) {
    int count = 10;

    if (item != 0) {
        int count = 42;
        if (count > limit) {
            return count;
        }
    }
    return count;
}

/* 3. RED ERROR: mismatched delimiter ']' where ')' is expected */
int simple_broken_demo(int x) {
    int result = 0;

    if (x > 0) {
        result = (x + 1];
    }
    return result;
}
