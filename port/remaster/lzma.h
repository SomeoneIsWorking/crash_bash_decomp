/* An LZMA decoder, for the remaster layer's reading of another game's archives (nitro.c): one raw LZMA stream at a time, as an
 * Alchemy archive holds its files' blocks. */
#ifndef REMASTER_LZMA_H
#define REMASTER_LZMA_H

#include <stddef.h>
#include <stdint.h>

/* A raw stream with its 5 bytes of properties (lc, lp and pb; the dictionary's size, unused, as the output is the dictionary): the
   bytes written to out, at most out_size, or 0 if the stream is broken. work: lzma_work_size() bytes of the caller's, one stream's at a time. */
size_t lzma_raw(const uint8_t props[5], const uint8_t *in, size_t in_size, uint8_t *out, size_t out_size, void *work);
size_t lzma_work_size(void);

#endif
