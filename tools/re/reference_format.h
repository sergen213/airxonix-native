/* What a reference run stores after every picture; shared by the recorder under Wine (C, 32 bit) and the native comparer. */
#ifndef REFERENCE_FORMAT_H
#define REFERENCE_FORMAT_H
#include <stdint.h>
#include <string.h>

#define REFERENCE_MAGIC 0x32585841u /* AXX2 */
#define REFERENCE_FRAME_TIMES 0x43c0b8u
#define REFERENCE_DATA_BEGIN 0x43c000u /* all writable data of the program */
#define REFERENCE_DATA_END 0x5b4000u
#define REFERENCE_PAGE 4096u
#define REFERENCE_PAGES ((REFERENCE_DATA_END - REFERENCE_DATA_BEGIN) / REFERENCE_PAGE)

struct ReferenceStep {
    uint32_t magic, step;
    uint32_t dt;             /* the clock moved by this much before the picture */
    uint32_t return_address; /* of RenderEnd: names the loop that is running */
    uint32_t frame_times[4]; /* newest first */
    uint64_t pages[REFERENCE_PAGES];
};

/* Stored whole, so that a difference can be read as a value. The page hashes cover everything else. */
static const struct ReferenceRange { uint32_t at, bytes; } kReferenceRanges[] = {
    {0x43f5e0, 4},                    /* random state */
    {0x535c20, 4},                    /* brightness */
    {0x544608, 0x544738 - 0x544608},  /* trail length, bonuses, digger, chaser, mine count */
    {0x547438, 0x547e28 - 0x547438},  /* wall particles: how many are free decides about random numbers; mines, ball count */
    {0x577e28, 0x578d30 - 0x577e28},  /* session, player, camera, input, labels, trail, balls */
    {0x579930, 0x5799a8 - 0x579930},  /* fire timer, rising heights, burst */
    {0x57ee3c, 4224},                 /* field */
};

static inline void reference_hash_pages(const uint8_t* data, uint64_t* pages) {
    for (uint32_t p = 0; p < REFERENCE_PAGES; ++p) {
        uint64_t h = 1469598103934665603ull;
        for (uint32_t i = 0; i < REFERENCE_PAGE; i += 8) { uint64_t v; memcpy(&v, data + p * REFERENCE_PAGE + i, 8); h = (h ^ v) * 1099511628211ull; }
        pages[p] = h;
    }
}
#endif
