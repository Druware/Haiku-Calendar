/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalNewUuid and CalIsValidUtf8 (the two NoteMessage.h helpers of the
// Enhanced Mail kit; the kit's NoteMessageTest cases for them).


#include <string.h>

#include <string>
#include <vector>

#include <HaikuCalendar/Util.h>

#include "UnitTest.h"


TEST(UtilNewUuidShape)
{
	std::vector<BString> seen;
	for (int round = 0; round < 50; round++) {
		BString uuid = CalNewUuid();
		CHECK_EQ(uuid.Length(), (int32)36);
		for (int32 i = 0; i < 36; i++) {
			char c = uuid.ByteAt(i);
			if (i == 8 || i == 13 || i == 18 || i == 23)
				CHECK(c == '-');
			else
				CHECK((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
		}
		CHECK(uuid.ByteAt(14) == '4');
		CHECK(strchr("89ab", uuid.ByteAt(19)) != NULL);
		for (size_t k = 0; k < seen.size(); k++)
			CHECK(seen[k] != uuid);
		seen.push_back(uuid);
	}
}


TEST(UtilValidUtf8)
{
	struct {
		std::string	text;
		bool		valid;
	} kCases[] = {
		{ "", true },
		{ "ascii", true },
		{ "\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\xF4\x8F\xBF\xBF", true },
		{ "\xC3", false },
		{ "\xC0\x80", false },
		{ "\xE0\x80\x80", false },
		{ "\xED\xA0\x80", false },
		{ "\xF4\x90\x80\x80", false },
		{ "\xF8\x88\x80\x80\x80", false },
		{ "\x80", false },
		{ std::string("a\0b", 3), true }
	};
	for (size_t i = 0; i < sizeof(kCases) / sizeof(kCases[0]); i++) {
		CHECK_EQ(CalIsValidUtf8(kCases[i].text.data(), kCases[i].text.size()),
			kCases[i].valid);
	}
	CHECK(CalIsValidUtf8(NULL, 0));
	CHECK(!CalIsValidUtf8(NULL, 1));
}
