#include <stdint.h>

int32_t probe(int32_t i0, double f0, int32_t i1, double f1, int32_t i2, double f2,
              int32_t i3, double f3, int32_t i4, double f4, int32_t i5, double f5,
              double f6, double f7, int32_t i6, double f8, int32_t i7, double f9) {
    const int32_t integers = i0 + i1 + i2 + i3 + i4 + i5 + i6 + i7;
    const int32_t floating = (int32_t)(f0 + f1 + f2 + f3 + f4 + f5 + f6 + f7 + f8 + f9);
    return integers + floating;
}

int32_t float_to_int(double value) {
    return (int32_t)value;
}

#ifdef LANGC_NATIVE_AGGREGATE_TEST
typedef struct { int32_t first; int32_t second; } Pair;
extern void _L1M1_5_6372617465F9_6d616b655f70616972(Pair *, int32_t, int32_t);
extern void _L1M1_5_6372617465F12_666f72776172645f70616972(Pair *);

int32_t call_native_aggregate(void) {
    Pair value;
    _L1M1_5_6372617465F9_6d616b655f70616972(&value, 7, 9);
    _L1M1_5_6372617465F12_666f72776172645f70616972(&value);
    return value.first + value.second;
}
#endif

static int8_t fat_data[8] = {1, 2, 3, 4, 5, 6, 7, 8};
const int8_t *provide(void) { return fat_data; }

struct fat_descriptor { const int8_t *data; uint64_t length; };
int32_t verify_fat(const struct fat_descriptor *value) {
    if (value->data != fat_data || value->length != 8)
        return -1;
    for (uint64_t index = 0; index < value->length; ++index) {
        if (value->data[index] != (int8_t)(index + 1))
            return -2;
    }
    return 9;
}
