/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// SHA-256, written from FIPS 180-4 (sections 4.1.2, 4.2.2, 5.1.1, 5.3.3 and
// 6.2). No existing implementation was used. The constants were recomputed
// from their definition (fractional parts of the square and cube roots of
// the first primes) before they were written here.


#include "Sha256.h"

#include <string.h>


// K[0..63], FIPS 180-4 section 4.2.2: the first 32 bits of the fractional
// parts of the cube roots of the first 64 primes.
static const uint32 kRoundConstants[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5,
	0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
	0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
	0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
	0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
	0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
	0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
	0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
	0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
	0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
	0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
	0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
	0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
	0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

// H(0), FIPS 180-4 section 5.3.3: the first 32 bits of the fractional parts
// of the square roots of the first 8 primes.
static const uint32 kInitialHash[8] = {
	0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
	0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19
};


static inline uint32
rotate_right(uint32 value, uint32 count)
{
	return (value >> count) | (value << (32 - count));
}


// The six logical functions of FIPS 180-4 section 4.1.2.
static inline uint32
choose(uint32 x, uint32 y, uint32 z)
{
	return (x & y) ^ (~x & z);
}


static inline uint32
majority(uint32 x, uint32 y, uint32 z)
{
	return (x & y) ^ (x & z) ^ (y & z);
}


static inline uint32
big_sigma0(uint32 x)
{
	return rotate_right(x, 2) ^ rotate_right(x, 13) ^ rotate_right(x, 22);
}


static inline uint32
big_sigma1(uint32 x)
{
	return rotate_right(x, 6) ^ rotate_right(x, 11) ^ rotate_right(x, 25);
}


static inline uint32
small_sigma0(uint32 x)
{
	return rotate_right(x, 7) ^ rotate_right(x, 18) ^ (x >> 3);
}


static inline uint32
small_sigma1(uint32 x)
{
	return rotate_right(x, 17) ^ rotate_right(x, 19) ^ (x >> 10);
}


static inline uint32
read_be32(const uint8* bytes)
{
	return ((uint32)bytes[0] << 24) | ((uint32)bytes[1] << 16)
		| ((uint32)bytes[2] << 8) | (uint32)bytes[3];
}


static inline void
write_be32(uint8* bytes, uint32 value)
{
	bytes[0] = (value >> 24) & 0xff;
	bytes[1] = (value >> 16) & 0xff;
	bytes[2] = (value >> 8) & 0xff;
	bytes[3] = value & 0xff;
}


static void
secure_zero(void* data, size_t length)
{
	volatile uint8* bytes = (volatile uint8*)data;
	for (size_t i = 0; i < length; i++)
		bytes[i] = 0;
}


// One 512-bit block, FIPS 180-4 section 6.2.2 steps 1 to 4.
static void
process_block(uint32 state[8], const uint8 block[64])
{
	uint32 schedule[64];
	for (int t = 0; t < 16; t++)
		schedule[t] = read_be32(block + 4 * t);
	for (int t = 16; t < 64; t++) {
		schedule[t] = small_sigma1(schedule[t - 2]) + schedule[t - 7]
			+ small_sigma0(schedule[t - 15]) + schedule[t - 16];
	}

	uint32 a = state[0];
	uint32 b = state[1];
	uint32 c = state[2];
	uint32 d = state[3];
	uint32 e = state[4];
	uint32 f = state[5];
	uint32 g = state[6];
	uint32 h = state[7];

	for (int t = 0; t < 64; t++) {
		uint32 t1 = h + big_sigma1(e) + choose(e, f, g) + kRoundConstants[t]
			+ schedule[t];
		uint32 t2 = big_sigma0(a) + majority(a, b, c);
		h = g;
		g = f;
		f = e;
		e = d + t1;
		d = c;
		c = b;
		b = a;
		a = t1 + t2;
	}

	state[0] += a;
	state[1] += b;
	state[2] += c;
	state[3] += d;
	state[4] += e;
	state[5] += f;
	state[6] += g;
	state[7] += h;

	secure_zero(schedule, sizeof(schedule));
}


const size_t CalSha256::kDigestLength;


CalSha256::CalSha256()
{
	Reset();
}


void
CalSha256::Reset()
{
	memcpy(fState, kInitialHash, sizeof(fState));
	fLength = 0;
	memset(fBuffer, 0, sizeof(fBuffer));
	fBufferLength = 0;
}


void
CalSha256::Update(const void* data, size_t length)
{
	if (data == NULL || length == 0)
		return;

	const uint8* bytes = (const uint8*)data;
	fLength += length;

	if (fBufferLength > 0) {
		size_t take = sizeof(fBuffer) - fBufferLength;
		if (take > length)
			take = length;
		memcpy(fBuffer + fBufferLength, bytes, take);
		fBufferLength += take;
		bytes += take;
		length -= take;
		if (fBufferLength < sizeof(fBuffer))
			return;
		process_block(fState, fBuffer);
		fBufferLength = 0;
	}

	while (length >= sizeof(fBuffer)) {
		process_block(fState, bytes);
		bytes += sizeof(fBuffer);
		length -= sizeof(fBuffer);
	}

	if (length > 0) {
		memcpy(fBuffer, bytes, length);
		fBufferLength = length;
	}
}


// Padding of FIPS 180-4 section 5.1.1: a 1 bit, zeros up to 448 bits modulo
// 512, then the message length in bits as a 64-bit big-endian number. The
// input may have held a secret (the PKCE verifier), so the buffer and the
// state are zeroed afterwards; the object needs Reset() before reuse.
void
CalSha256::Final(uint8 digest[32])
{
	uint64 bitLength = fLength * 8;

	fBuffer[fBufferLength++] = 0x80;
	if (fBufferLength > 56) {
		memset(fBuffer + fBufferLength, 0, sizeof(fBuffer) - fBufferLength);
		process_block(fState, fBuffer);
		fBufferLength = 0;
	}
	memset(fBuffer + fBufferLength, 0, 56 - fBufferLength);
	for (int i = 0; i < 8; i++)
		fBuffer[56 + i] = (uint8)(bitLength >> (56 - 8 * i));
	process_block(fState, fBuffer);

	for (int i = 0; i < 8; i++)
		write_be32(digest + 4 * i, fState[i]);

	secure_zero(fBuffer, sizeof(fBuffer));
	secure_zero(fState, sizeof(fState));
	fBufferLength = 0;
	fLength = 0;
}


void
CalSha256::Hash(const void* data, size_t length, uint8 digest[32])
{
	CalSha256 sha;
	sha.Update(data, length);
	sha.Final(digest);
}
