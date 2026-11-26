/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalSha256 against the FIPS 180-4 / NIST example vectors ("abc", the empty
// message, the 448-bit and 896-bit messages, one million "a"), the padding
// boundaries and split updates. Every expected digest was recomputed
// independently (Python hashlib on the Mac) before it was written here.


#include <string.h>

#include <string>

#include "../../../src/libcal/Sha256.h"
#include "UnitTest.h"


static std::string
hex(const uint8* bytes, size_t length)
{
	static const char kHex[] = "0123456789abcdef";
	std::string out;
	for (size_t i = 0; i < length; i++) {
		out += kHex[bytes[i] >> 4];
		out += kHex[bytes[i] & 0xf];
	}
	return out;
}


static bool
contains_bytes(const void* haystack, size_t length, const void* needle,
	size_t needleLength)
{
	const uint8* bytes = (const uint8*)haystack;
	for (size_t i = 0; i + needleLength <= length; i++) {
		if (memcmp(bytes + i, needle, needleLength) == 0)
			return true;
	}
	return false;
}


static std::string
sha_hex(const std::string& text)
{
	uint8 digest[CalSha256::kDigestLength];
	CalSha256::Hash(text.data(), text.size(), digest);
	return hex(digest, sizeof(digest));
}


TEST(Sha256Fips180Vectors)
{
	CHECK_EQ(sha_hex("abc"), std::string(
		"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
	CHECK_EQ(sha_hex(""), std::string(
		"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
	CHECK_EQ(sha_hex(
			"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
		std::string("248d6a61d20638b8e5c026930c3e6039"
			"a33ce45964ff2167f6ecedd419db06c1"));
	CHECK_EQ(sha_hex("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmn"
			"hijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu"),
		std::string("cf5b16a778af8380036ce59e7b049237"
			"0b249b11e8f07a51afac45037afee9d1"));
}


TEST(Sha256OneMillionA)
{
	// Fed in uneven chunks so the buffering path is exercised as well.
	std::string chunk(997, 'a');
	CalSha256 sha;
	size_t remaining = 1000000;
	while (remaining > 0) {
		size_t take = remaining < chunk.size() ? remaining : chunk.size();
		sha.Update(chunk.data(), take);
		remaining -= take;
	}
	uint8 digest[32];
	sha.Final(digest);
	CHECK_EQ(hex(digest, 32), std::string(
		"cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
}


TEST(Sha256PaddingBoundaries)
{
	struct { size_t length; const char* digest; } vectors[] = {
		{ 55,
			"d5e285683cd4efc02d021a5c62014694"
			"958901005d6f71e89e0989fac77e4072" },
		{ 56,
			"04c26261370ee7541549d16dee320c72"
			"3e3fd14671e66a099afe0a377c16888e" },
		{ 63,
			"75220b47218278e656f2013bb8f0c455"
			"a25eaf01e86c64924e9d48d89776d6f2" },
		{ 64,
			"7ce100971f64e7001e8fe5a51973ecdf"
			"e1ced42befe7ee8d5fd6219506b5393c" },
		{ 65,
			"9537c5fdf120482f7d58d25e9ed583f5"
			"2c02b4e304ea814db1633ad565aed7e9" },
		{ 119,
			"000b48d4edf0fa7bee3c6236ecd2785b"
			"aa5db4eeb8bb54341b029e0d9fa5fb0c" },
		{ 120,
			"13f05a0b594787f5ecd315edc96141bd"
			"3243203d1b7d4f0836f37308b276ba98" },
	};
	for (size_t i = 0; i < sizeof(vectors) / sizeof(vectors[0]); i++)
		CHECK_EQ(sha_hex(std::string(vectors[i].length, 'x')),
			std::string(vectors[i].digest));
}


// A 131-byte message split at every byte boundary 0 to 130 (two Update
// calls), and fed one byte at a time.
TEST(Sha256SplitUpdates)
{
	std::string message;
	for (int i = 0; i < 131; i++)
		message += (char)((i * 7 + 3) & 0xff);
	const std::string expected
		= "4c14830d5f17552093a46de0f6884f8f3010789462dab3db3d1cc679575e01ad";
	CHECK_EQ(sha_hex(message), expected);

	for (size_t split = 0; split <= 130; split++) {
		CalSha256 sha;
		sha.Update(message.data(), split);
		sha.Update(message.data() + split, message.size() - split);
		uint8 digest[32];
		sha.Final(digest);
		if (hex(digest, 32) != expected) {
			printf("    split at %zu differs\n", split);
			CHECK(false);
		}
	}

	CalSha256 sha;
	for (size_t i = 0; i < message.size(); i++)
		sha.Update(message.data() + i, 1);
	uint8 digest[32];
	sha.Final(digest);
	CHECK_EQ(hex(digest, 32), expected);
}


TEST(Sha256ResetAndReuse)
{
	CalSha256 sha;
	sha.Update("garbage", 7);
	sha.Reset();
	sha.Update("abc", 3);
	uint8 first[32];
	sha.Final(first);
	sha.Reset();
	sha.Update("abc", 3);
	uint8 second[32];
	sha.Final(second);
	CHECK(memcmp(first, second, 32) == 0);
	CHECK_EQ(hex(first, 32), std::string(
		"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));

	// NULL with length 0 is a no-op.
	sha.Reset();
	sha.Update(NULL, 0);
	sha.Final(first);
	CHECK_EQ(hex(first, 32), std::string(
		"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
}


// The input may be the PKCE verifier: after Final no copy of it is left in
// the object.
TEST(Sha256FinalWipesInput)
{
	const char secret[] = "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk";
	CalSha256 sha;
	sha.Update(secret, strlen(secret));
	CHECK(contains_bytes(&sha, sizeof(sha), secret, 16));
	uint8 digest[32];
	sha.Final(digest);
	CHECK(!contains_bytes(&sha, sizeof(sha), secret, 8));
}
