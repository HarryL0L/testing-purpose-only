/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* BPTC (BC7 / BC6H) block decoders, following the Khronos Data Format
 * Specification. Used when the ES driver lacks EXT_texture_compression_bptc. */
#include "bptc.h"
#include "bptc_tables.h"

#include <string.h>

struct bitreader {
    const uint8_t *data;
    unsigned pos;
};

static uint32_t read_bits(struct bitreader *r, unsigned n)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < n; i++, r->pos++)
        v |= (uint32_t)((r->data[r->pos >> 3] >> (r->pos & 7)) & 1) << i;
    return v;
}

static int weight(unsigned bits, unsigned index)
{
    static const uint8_t w2[4] = { 0, 21, 43, 64 };
    static const uint8_t w3[8] = { 0, 9, 18, 27, 37, 46, 55, 64 };
    static const uint8_t w4[16] = { 0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 };
    return bits == 2 ? w2[index] : bits == 3 ? w3[index] : w4[index];
}

/* ------------------------------------------------------------ BC7 */

/* NS, PB, RB, ISB, CB, AB, EPB, SPB, IB, IB2 */
static const uint8_t bc7_modes[8][10] = {
    { 3, 4, 0, 0, 4, 0, 1, 0, 3, 0 }, { 2, 6, 0, 0, 6, 0, 0, 1, 3, 0 },
    { 3, 6, 0, 0, 5, 0, 0, 0, 2, 0 }, { 2, 6, 0, 0, 7, 0, 1, 0, 2, 0 },
    { 1, 0, 2, 1, 5, 6, 0, 0, 2, 3 }, { 1, 0, 2, 0, 7, 8, 0, 0, 2, 2 },
    { 1, 0, 0, 0, 7, 7, 1, 0, 4, 0 }, { 2, 6, 0, 0, 5, 5, 1, 0, 2, 0 },
};

static int subset_of(int ns, int part, int texel)
{
    return ns == 1 ? 0 : ns == 2 ? bptc_partition2[part][texel] : bptc_partition3[part][texel];
}

static bool is_anchor(int ns, int part, int texel)
{
    if (texel == 0)
        return true;
    if (ns == 2)
        return texel == bptc_anchor2[part];
    if (ns == 3)
        return texel == bptc_anchor3_2[part] || texel == bptc_anchor3_3[part];
    return false;
}

void gl4a_bc7_block(const uint8_t *block, uint8_t out[16][4])
{
    int mode = 0;
    while (mode < 8 && !(block[0] & (1 << mode)))
        mode++;
    if (mode == 8) {
        memset(out, 0, 16 * 4);
        return;
    }
    const uint8_t *m = bc7_modes[mode];
    int ns = m[0], cb = m[4], ab = m[5], ib = m[8], ib2 = m[9];
    struct bitreader r = { block, (unsigned)mode + 1 };
    int part = read_bits(&r, m[1]);
    int rot = read_bits(&r, m[2]);
    int isb = read_bits(&r, m[3]);

    uint8_t ep[3][2][4]; /* subset, endpoint, channel */
    for (int ch = 0; ch < 3; ch++)
        for (int s = 0; s < ns; s++)
            for (int e = 0; e < 2; e++)
                ep[s][e][ch] = (uint8_t)read_bits(&r, cb);
    if (ab)
        for (int s = 0; s < ns; s++)
            for (int e = 0; e < 2; e++)
                ep[s][e][3] = (uint8_t)read_bits(&r, ab);
    int pbits = 0;
    uint8_t p[3][2] = { { 0 } };
    if (m[6]) {
        pbits = 1;
        for (int s = 0; s < ns; s++)
            for (int e = 0; e < 2; e++)
                p[s][e] = (uint8_t)read_bits(&r, 1);
    } else if (m[7]) {
        pbits = 1;
        for (int s = 0; s < ns; s++)
            p[s][0] = p[s][1] = (uint8_t)read_bits(&r, 1);
    }
    /* add P-bits below the stored bits and replicate the top bits */
    for (int s = 0; s < ns; s++)
        for (int e = 0; e < 2; e++)
            for (int ch = 0; ch < 4; ch++) {
                if (ch == 3 && !ab) {
                    ep[s][e][3] = 255;
                    continue;
                }
                int bits = (ch == 3 ? ab : cb) + pbits;
                unsigned v = ep[s][e][ch];
                if (pbits)
                    v = (v << 1) | p[s][e];
                v <<= 8 - bits;
                v |= v >> bits;
                ep[s][e][ch] = (uint8_t)v;
            }

    uint8_t idx1[16], idx2[16];
    for (int i = 0; i < 16; i++)
        idx1[i] = (uint8_t)read_bits(&r, ib - (is_anchor(ns, part, i) ? 1 : 0));
    if (ib2)
        for (int i = 0; i < 16; i++)
            idx2[i] = (uint8_t)read_bits(&r, ib2 - (i == 0 ? 1 : 0));

    for (int i = 0; i < 16; i++) {
        int s = subset_of(ns, part, i);
        int ci = idx1[i], cbits = ib, ai = idx1[i], abits = ib;
        if (ib2) {
            if (isb) {
                ci = idx2[i];
                cbits = ib2;
            } else {
                ai = idx2[i];
                abits = ib2;
            }
        }
        int wc = weight(cbits, ci), wa = weight(abits, ai);
        for (int ch = 0; ch < 4; ch++) {
            int w = ch == 3 ? wa : wc;
            out[i][ch] = (uint8_t)(((64 - w) * ep[s][0][ch] + w * ep[s][1][ch] + 32) >> 6);
        }
        if (rot) {
            uint8_t t = out[i][3];
            out[i][3] = out[i][rot - 1];
            out[i][rot - 1] = t;
        }
    }
}

/* ------------------------------------------------------------ BC6H */

static int32_t sign_extend(int32_t v, int bits)
{
    if (bits >= 32)
        return v;
    uint32_t m = 1u << (bits - 1);
    v &= (int32_t)((1u << bits) - 1);
    return (int32_t)((v ^ m) - m);
}

static int32_t unquantize(int32_t x, int epb, bool is_signed)
{
    if (!is_signed) {
        if (epb >= 15)
            return x;
        if (x == 0)
            return 0;
        if (x == (1 << epb) - 1)
            return 0xFFFF;
        return ((x << 15) + 0x4000) >> (epb - 1);
    }
    if (epb >= 16)
        return x;
    bool neg = x < 0;
    if (neg)
        x = -x;
    int32_t unq;
    if (x == 0)
        unq = 0;
    else if (x >= (1 << (epb - 1)) - 1)
        unq = 0x7FFF;
    else
        unq = ((x << 15) + 0x4000) >> (epb - 1);
    return neg ? -unq : unq;
}

static uint16_t finish_unquantize(int32_t v, bool is_signed)
{
    if (!is_signed)
        return (uint16_t)((v * 31) >> 6);
    return v < 0 ? (uint16_t)((((-v) * 31) >> 5) | 0x8000) : (uint16_t)((v * 31) >> 5);
}

void gl4a_bc6h_block(const uint8_t *block, bool is_signed, uint16_t out[16][4])
{
    int mode = block[0] & 3;
    if (mode >= 2)
        mode = block[0] & 31;
    const struct bc6h_mode *md = NULL;
    for (int i = 0; i < 14; i++)
        if (bc6h_modes[i].num == mode)
            md = &bc6h_modes[i];
    if (!md) {
        for (int i = 0; i < 16; i++) {
            out[i][0] = out[i][1] = out[i][2] = 0;
            out[i][3] = 0x3C00;
        }
        return;
    }
    uint32_t vars[14] = { 0 };
    struct bitreader r = { block, 0 };
    for (int f = 0; f < md->nfields; f++) {
        int a = md->f[f].a, b = md->f[f].b;
        int count = (a >= b ? a - b : b - a) + 1;
        for (int k = 0; k < count; k++) {
            uint32_t bit = read_bits(&r, 1);
            int dst = a >= b ? b + k : b - k;
            vars[md->f[f].var] |= bit << dst;
        }
    }
    int ns = md->pb ? 2 : 1;
    int part = (int)vars[1];
    int32_t e[4][3];
    for (int j = 0; j < 2 * ns; j++)
        for (int ch = 0; ch < 3; ch++) {
            int32_t v = (int32_t)vars[2 + ch * 4 + j];
            if (j == 0) {
                if (is_signed)
                    v = sign_extend(v, md->epb);
            } else if (is_signed || md->transformed) {
                v = sign_extend(v, md->transformed ? md->delta[ch] : md->epb);
            }
            e[j][ch] = v;
        }
    if (md->transformed) {
        for (int j = 1; j < 2 * ns; j++)
            for (int ch = 0; ch < 3; ch++) {
                e[j][ch] = (e[0][ch] + e[j][ch]) & ((1 << md->epb) - 1);
                if (is_signed)
                    e[j][ch] = sign_extend(e[j][ch], md->epb);
            }
    }
    for (int j = 0; j < 2 * ns; j++)
        for (int ch = 0; ch < 3; ch++)
            e[j][ch] = unquantize(e[j][ch], md->epb, is_signed);

    int ib = ns == 1 ? 4 : 3;
    r.pos = ns == 1 ? 65 : 82;
    for (int i = 0; i < 16; i++) {
        bool anchor = i == 0 || (ns == 2 && i == bptc_anchor2[part]);
        int idx = (int)read_bits(&r, ib - (anchor ? 1 : 0));
        int s = ns == 2 ? bptc_partition2[part][i] : 0;
        int w = weight(ib, idx);
        for (int ch = 0; ch < 3; ch++) {
            int32_t v = ((64 - w) * e[2 * s][ch] + w * e[2 * s + 1][ch] + 32) >> 6;
            out[i][ch] = finish_unquantize(v, is_signed);
        }
        out[i][3] = 0x3C00; /* 1.0 */
    }
}
