/* An LZMA decoder (lzma.h), after the format's own reference decoder (LzmaSpec.cpp in Igor Pavlov's LZMA SDK, which is in the public
 * domain): a range coder and the literal, match and repeat-match models, writing into one buffer that is its own dictionary. */
#include <string.h>
#include "lzma.h"

#define PROB_INIT 1024
#define NUM_STATES 12
#define POS_STATES_MAX 16
#define LEN_LOW_BITS 3
#define LEN_MID_BITS 3
#define LEN_HIGH_BITS 8
#define END_POS_MODEL 14
#define FULL_DISTANCES 128
#define ALIGN_BITS 4
#define LEN_TO_POS_STATES 4
#define MATCH_MIN_LEN 2

typedef uint16_t Prob;

typedef struct {
    const uint8_t *in, *in_end;
    uint32_t range, code;
    int corrupted;
} Range;

typedef struct {
    Prob choice, choice2;
    Prob low[POS_STATES_MAX << LEN_LOW_BITS];
    Prob mid[POS_STATES_MAX << LEN_MID_BITS];
    Prob high[1 << LEN_HIGH_BITS];
} LenModel;

typedef struct {
    Prob is_match[NUM_STATES << 4], is_rep[NUM_STATES], is_rep_g0[NUM_STATES], is_rep_g1[NUM_STATES], is_rep_g2[NUM_STATES];
    Prob is_rep0_long[NUM_STATES << 4];
    Prob pos_slot[LEN_TO_POS_STATES][1 << 6];
    Prob pos_special[1 + FULL_DISTANCES - END_POS_MODEL];
    Prob align[1 << ALIGN_BITS];
    LenModel len, rep_len;
} Models;

static uint8_t next_byte(Range *r) {
    if (r->in >= r->in_end) {
        r->corrupted = 1;
        return 0;
    }
    return *r->in++;
}

static void range_init(Range *r) {
    int i;

    r->code = 0;
    r->range = 0xFFFFFFFFu;
    r->corrupted = next_byte(r) != 0;
    for (i = 0; i < 4; i++) {
        r->code = (r->code << 8) | next_byte(r);
    }
    if (r->code == r->range) {
        r->corrupted = 1;
    }
}

static void normalize(Range *r) {
    if (r->range < (1u << 24)) {
        r->range <<= 8;
        r->code = (r->code << 8) | next_byte(r);
    }
}

static unsigned direct_bits(Range *r, int n) {
    uint32_t res = 0;

    do {
        uint32_t t;

        r->range >>= 1;
        r->code -= r->range;
        t = 0u - (r->code >> 31);
        r->code += r->range & t;
        if (r->code == r->range) {
            r->corrupted = 1;
        }
        normalize(r);
        res = (res << 1) + (t + 1);
    } while (--n);
    return res;
}

static unsigned bit(Range *r, Prob *p) {
    uint32_t bound = (r->range >> 11) * *p;
    unsigned b;

    if (r->code < bound) {
        *p += ((1 << 11) - *p) >> 5;
        r->range = bound;
        b = 0;
    } else {
        *p -= *p >> 5;
        r->code -= bound;
        r->range -= bound;
        b = 1;
    }
    normalize(r);
    return b;
}

static unsigned tree(Range *r, Prob *probs, int n) {
    unsigned m = 1;
    int i;

    for (i = 0; i < n; i++) {
        m = (m << 1) + bit(r, &probs[m]);
    }
    return m - (1u << n);
}

static unsigned tree_reverse(Range *r, Prob *probs, int n) {
    unsigned m = 1, sym = 0;
    int i;

    for (i = 0; i < n; i++) {
        unsigned b = bit(r, &probs[m]);

        m = (m << 1) + b;
        sym |= b << i;
    }
    return sym;
}

static unsigned len_decode(Range *r, LenModel *l, unsigned pos_state) {
    if (bit(r, &l->choice) == 0) {
        return tree(r, &l->low[pos_state << LEN_LOW_BITS], LEN_LOW_BITS);
    }
    if (bit(r, &l->choice2) == 0) {
        return 8 + tree(r, &l->mid[pos_state << LEN_MID_BITS], LEN_MID_BITS);
    }
    return 16 + tree(r, l->high, LEN_HIGH_BITS);
}

static void probs_init(Prob *p, size_t n) {
    size_t i;

    for (i = 0; i < n; i++) {
        p[i] = PROB_INIT;
    }
}

/* What one stream's unpacking keeps: the caller's, so several threads can each unpack one */
typedef struct {
    Prob literals[0x300 << 8]; /* lc + lp at most 8: no stream here needs more (3 and 0 are the usual) */
    Models m;
} Work;

size_t lzma_work_size(void) {
    return sizeof(Work);
}

size_t lzma_raw(const uint8_t props[5], const uint8_t *in, size_t in_size, uint8_t *out, size_t out_size, void *work) {
    Work *w = work;
    Prob *literals = w->literals;
    unsigned lc, lp, pb, state = 0;
    uint32_t rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0;
    size_t pos = 0;
    Range r;
    unsigned d = props[0];

    if (d >= 9 * 5 * 5) {
        return 0;
    }
    lc = d % 9;
    d /= 9;
    lp = d % 5;
    pb = d / 5;
    if (lc + lp > 8) {
        return 0;
    }
    probs_init(literals, (size_t)0x300 << (lc + lp));
    probs_init((Prob *)&w->m, sizeof(w->m) / sizeof(Prob));
    r.in = in;
    r.in_end = in + in_size;
    range_init(&r);

    while (pos < out_size && !r.corrupted) {
        unsigned pos_state = (unsigned)pos & ((1u << pb) - 1);
        unsigned len;

        if (bit(&r, &w->m.is_match[(state << 4) + pos_state]) == 0) {
            unsigned prev = pos > 0 ? out[pos - 1] : 0;
            unsigned lit_state = (((unsigned)pos & ((1u << lp) - 1)) << lc) + (prev >> (8 - lc));
            Prob *probs = &literals[(size_t)0x300 * lit_state];
            unsigned sym = 1;

            if (state >= 7) {
                unsigned match = pos > rep0 ? out[pos - rep0 - 1] : 0;

                do {
                    unsigned mb = (match >> 7) & 1, b;

                    match <<= 1;
                    b = bit(&r, &probs[((1 + mb) << 8) + sym]);
                    sym = (sym << 1) | b;
                    if (mb != b) {
                        break;
                    }
                } while (sym < 0x100);
            }
            while (sym < 0x100) {
                sym = (sym << 1) | bit(&r, &probs[sym]);
            }
            out[pos++] = (uint8_t)sym;
            state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
            continue;
        }
        if (bit(&r, &w->m.is_rep[state]) != 0) {
            if (pos == 0) {
                return 0;
            }
            if (bit(&r, &w->m.is_rep_g0[state]) == 0) {
                if (bit(&r, &w->m.is_rep0_long[(state << 4) + pos_state]) == 0) {
                    if (rep0 >= pos) {
                        return 0;
                    }
                    state = state < 7 ? 9 : 11;
                    out[pos] = out[pos - rep0 - 1];
                    pos++;
                    continue;
                }
            } else {
                uint32_t dist;

                if (bit(&r, &w->m.is_rep_g1[state]) == 0) {
                    dist = rep1;
                } else {
                    if (bit(&r, &w->m.is_rep_g2[state]) == 0) {
                        dist = rep2;
                    } else {
                        dist = rep3;
                        rep3 = rep2;
                    }
                    rep2 = rep1;
                }
                rep1 = rep0;
                rep0 = dist;
            }
            len = len_decode(&r, &w->m.rep_len, pos_state);
            state = state < 7 ? 8 : 11;
            if (rep0 >= pos) {
                return 0;
            }
        } else {
            unsigned slot, ls;

            rep3 = rep2;
            rep2 = rep1;
            rep1 = rep0;
            len = len_decode(&r, &w->m.len, pos_state);
            state = state < 7 ? 7 : 10;
            ls = len < LEN_TO_POS_STATES - 1 ? len : LEN_TO_POS_STATES - 1;
            slot = tree(&r, w->m.pos_slot[ls], 6);
            if (slot < 4) {
                rep0 = slot;
            } else {
                int nbits = (int)(slot >> 1) - 1;
                uint32_t dist = (2 | (slot & 1)) << nbits;

                if (slot < END_POS_MODEL) {
                    dist += tree_reverse(&r, &w->m.pos_special[dist - slot], nbits);
                } else {
                    dist += direct_bits(&r, nbits - ALIGN_BITS) << ALIGN_BITS;
                    dist += tree_reverse(&r, w->m.align, ALIGN_BITS);
                }
                rep0 = dist;
            }
            if (rep0 == 0xFFFFFFFFu) {
                break; /* the end marker */
            }
            if (rep0 >= pos) {
                return 0;
            }
        }
        len += MATCH_MIN_LEN;
        while (len-- > 0 && pos < out_size) {
            out[pos] = out[pos - rep0 - 1];
            pos++;
        }
    }
    return r.corrupted ? 0 : pos;
}
