/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_FACTHASH_H
#define RDC_FACTHASH_H

/* SHA-256, FIPS 180-4 sections 5.1.1, 5.2.1 and 6.2.
 * The Setup targets use 32-bit unsigned long. */
struct fact_hash {
    unsigned long h[8], low, high;
    unsigned used;
    unsigned char block[64];
};

static unsigned long rotr(unsigned long x, unsigned n)
{
    return (x >> n) | (x << (32 - n));
}

static void hash_block(struct fact_hash *s)
{
    static const unsigned long k[64] = {
        0x428a2f98UL, 0x71374491UL, 0xb5c0fbcfUL, 0xe9b5dba5UL,
        0x3956c25bUL, 0x59f111f1UL, 0x923f82a4UL, 0xab1c5ed5UL,
        0xd807aa98UL, 0x12835b01UL, 0x243185beUL, 0x550c7dc3UL,
        0x72be5d74UL, 0x80deb1feUL, 0x9bdc06a7UL, 0xc19bf174UL,
        0xe49b69c1UL, 0xefbe4786UL, 0x0fc19dc6UL, 0x240ca1ccUL,
        0x2de92c6fUL, 0x4a7484aaUL, 0x5cb0a9dcUL, 0x76f988daUL,
        0x983e5152UL, 0xa831c66dUL, 0xb00327c8UL, 0xbf597fc7UL,
        0xc6e00bf3UL, 0xd5a79147UL, 0x06ca6351UL, 0x14292967UL,
        0x27b70a85UL, 0x2e1b2138UL, 0x4d2c6dfcUL, 0x53380d13UL,
        0x650a7354UL, 0x766a0abbUL, 0x81c2c92eUL, 0x92722c85UL,
        0xa2bfe8a1UL, 0xa81a664bUL, 0xc24b8b70UL, 0xc76c51a3UL,
        0xd192e819UL, 0xd6990624UL, 0xf40e3585UL, 0x106aa070UL,
        0x19a4c116UL, 0x1e376c08UL, 0x2748774cUL, 0x34b0bcb5UL,
        0x391c0cb3UL, 0x4ed8aa4aUL, 0x5b9cca4fUL, 0x682e6ff3UL,
        0x748f82eeUL, 0x78a5636fUL, 0x84c87814UL, 0x8cc70208UL,
        0x90befffaUL, 0xa4506cebUL, 0xbef9a3f7UL, 0xc67178f2UL
    };
    unsigned long w[64], v[8], a, b, t1, t2;
    unsigned i, j;
    for (i = 0; i < 16; ++i) {
        w[i] = 0;
        for (j = 0; j < 4; ++j)
            w[i] = (w[i] << 8) | s->block[i * 4 + j];
    }
    for (; i < 64; ++i) {
        a = w[i - 15];
        b = w[i - 2];
        w[i] = w[i - 16] + (rotr(a, 7) ^ rotr(a, 18) ^ (a >> 3)) +
               w[i - 7] + (rotr(b, 17) ^ rotr(b, 19) ^ (b >> 10));
    }
    for (i = 0; i < 8; ++i)
        v[i] = s->h[i];
    for (i = 0; i < 64; ++i) {
        a = v[0];
        b = v[4];
        t1 = v[7] + (rotr(b, 6) ^ rotr(b, 11) ^ rotr(b, 25)) +
             ((b & v[5]) ^ (~b & v[6])) + k[i] + w[i];
        t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) +
             ((a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]));
        for (j = 7; j; --j)
            v[j] = v[j - 1];
        v[4] += t1;
        v[0] = t1 + t2;
    }
    for (i = 0; i < 8; ++i)
        s->h[i] += v[i];
    s->used = 0;
}

static void hash_begin(struct fact_hash *s)
{
    static const unsigned long initial[] = {
        0x6a09e667UL, 0xbb67ae85UL, 0x3c6ef372UL, 0xa54ff53aUL,
        0x510e527fUL, 0x9b05688cUL, 0x1f83d9abUL, 0x5be0cd19UL
    };
    unsigned i;
    for (i = 0; i < 8; ++i)
        s->h[i] = initial[i];
    s->low = s->high = s->used = 0;
}

static void hash_add(struct fact_hash *s, const void *data, unsigned size)
{
    const unsigned char *bytes = data;
    unsigned long old = s->low;
    s->low += size;
    if (s->low < old)
        ++s->high;
    while (size--) {
        s->block[s->used++] = *bytes++;
        if (s->used == sizeof(s->block))
            hash_block(s);
    }
}

static void hash_end(struct fact_hash *s, unsigned char digest[32])
{
    unsigned long high = (s->high << 3) | (s->low >> 29);
    unsigned long low = s->low << 3;
    unsigned i;
    s->block[s->used++] = 0x80;
    if (s->used > 56) {
        while (s->used < 64)
            s->block[s->used++] = 0;
        hash_block(s);
    }
    while (s->used < 56)
        s->block[s->used++] = 0;
    for (i = 0; i < 4; ++i) {
        s->block[56 + i] = (unsigned char)(high >> (24 - 8 * i));
        s->block[60 + i] = (unsigned char)(low >> (24 - 8 * i));
    }
    hash_block(s);
    for (i = 0; i < 32; ++i)
        digest[i] = (unsigned char)(s->h[i / 4] >> (24 - 8 * (i % 4)));
}

#endif
