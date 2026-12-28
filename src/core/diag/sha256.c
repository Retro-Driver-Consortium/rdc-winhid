/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "sha256.h"
#include "rptout.h"

/* FIPS 180-4, sections 4.2.2, 5.1.1, 5.3.3 and 6.2. */
static const rdch_u32 RDCH_FARDATA round_constant[64] = {
    0x428a2f98UL,0x71374491UL,0xb5c0fbcfUL,0xe9b5dba5UL,
    0x3956c25bUL,0x59f111f1UL,0x923f82a4UL,0xab1c5ed5UL,
    0xd807aa98UL,0x12835b01UL,0x243185beUL,0x550c7dc3UL,
    0x72be5d74UL,0x80deb1feUL,0x9bdc06a7UL,0xc19bf174UL,
    0xe49b69c1UL,0xefbe4786UL,0x0fc19dc6UL,0x240ca1ccUL,
    0x2de92c6fUL,0x4a7484aaUL,0x5cb0a9dcUL,0x76f988daUL,
    0x983e5152UL,0xa831c66dUL,0xb00327c8UL,0xbf597fc7UL,
    0xc6e00bf3UL,0xd5a79147UL,0x06ca6351UL,0x14292967UL,
    0x27b70a85UL,0x2e1b2138UL,0x4d2c6dfcUL,0x53380d13UL,
    0x650a7354UL,0x766a0abbUL,0x81c2c92eUL,0x92722c85UL,
    0xa2bfe8a1UL,0xa81a664bUL,0xc24b8b70UL,0xc76c51a3UL,
    0xd192e819UL,0xd6990624UL,0xf40e3585UL,0x106aa070UL,
    0x19a4c116UL,0x1e376c08UL,0x2748774cUL,0x34b0bcb5UL,
    0x391c0cb3UL,0x4ed8aa4aUL,0x5b9cca4fUL,0x682e6ff3UL,
    0x748f82eeUL,0x78a5636fUL,0x84c87814UL,0x8cc70208UL,
    0x90befffaUL,0xa4506cebUL,0xbef9a3f7UL,0xc67178f2UL
};

static rdch_u32 rotate(rdch_u32 x, unsigned n)
{
    return (x >> n) | (x << (32 - n));
}

static void compress(struct rdch_sha256 *s)
{
    rdch_u32 w[64], a,b,c,d,e,f,g,h, x,y,t1,t2;
    unsigned i;
    for (i = 0; i < 16; ++i) {
        const rdch_u8 *p = s->block + i * 4;
        w[i] = ((rdch_u32)p[0] << 24) | ((rdch_u32)p[1] << 16) |
               ((rdch_u32)p[2] << 8) | p[3];
    }
    for (; i < 64; ++i) {
        x = w[i - 15];
        y = w[i - 2];
        w[i] = w[i - 16] + w[i - 7] + (rotate(x,7)^rotate(x,18)^(x>>3))
             + (rotate(y,17)^rotate(y,19)^(y>>10));
    }
    a=s->state[0]; b=s->state[1]; c=s->state[2]; d=s->state[3];
    e=s->state[4]; f=s->state[5]; g=s->state[6]; h=s->state[7];
    for (i = 0; i < 64; ++i) {
        t1 = h + (rotate(e,6)^rotate(e,11)^rotate(e,25)) +
             ((e & f) ^ (~e & g)) + round_constant[i] + w[i];
        t2 = (rotate(a,2)^rotate(a,13)^rotate(a,22)) +
             ((a & b) ^ (a & c) ^ (b & c));
        h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    s->state[0]+=a; s->state[1]+=b; s->state[2]+=c; s->state[3]+=d;
    s->state[4]+=e; s->state[5]+=f; s->state[6]+=g; s->state[7]+=h;
}

void rdch_sha256_init(struct rdch_sha256 *s)
{
    s->state[0]=0x6a09e667UL; s->state[1]=0xbb67ae85UL;
    s->state[2]=0x3c6ef372UL; s->state[3]=0xa54ff53aUL;
    s->state[4]=0x510e527fUL; s->state[5]=0x9b05688cUL;
    s->state[6]=0x1f83d9abUL; s->state[7]=0x5be0cd19UL;
    s->used=0; s->bits_hi=0; s->bits_lo=0;
}

void rdch_sha256_update(struct rdch_sha256 *s, const rdch_u8 *p, unsigned n)
{
    rdch_u32 bits = (rdch_u32)n << 3;
    s->bits_hi += ((rdch_u32)n >> 29) + (s->bits_lo > (rdch_u32)0xffffffffUL - bits);
    s->bits_lo += bits;
    while (n--) {
        s->block[s->used++] = *p++;
        if (s->used == 64) {
            compress(s);
            s->used = 0;
        }
    }
}

static void big_endian(rdch_u8 *p, rdch_u32 value)
{
    unsigned i;
    for (i = 4; i; --i) {
        p[i - 1] = (rdch_u8)value;
        value >>= 8;
    }
}

void rdch_sha256_final(struct rdch_sha256 *s, rdch_u8 digest[32])
{
    unsigned i;
    s->block[s->used++] = 128;
    if (s->used > 56) {
        while (s->used < 64) s->block[s->used++] = 0;
        compress(s);
        s->used = 0;
    }
    while (s->used < 56) s->block[s->used++] = 0;
    big_endian(s->block + 56, s->bits_hi);
    big_endian(s->block + 60, s->bits_lo);
    compress(s);
    for (i = 0; i < 8; ++i) big_endian(digest + 4 * i, s->state[i]);
}
