/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include <HaikuCalendar/Util.h>

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <OS.h>


namespace {


// The length of the valid UTF-8 sequence at data[i], 0 if there is none.
size_t
utf8_sequence_length(const char* data, size_t length, size_t i)
{
	unsigned char c = data[i];
	if (c < 0x80)
		return 1;
	size_t sequence;
	uint32 code;
	if (c >= 0xC2 && c <= 0xDF) {
		sequence = 2;
		code = c & 0x1F;
	} else if (c >= 0xE0 && c <= 0xEF) {
		sequence = 3;
		code = c & 0x0F;
	} else if (c >= 0xF0 && c <= 0xF4) {
		sequence = 4;
		code = c & 0x07;
	} else
		return 0;
	if (i + sequence > length)
		return 0;
	for (size_t k = 1; k < sequence; k++) {
		unsigned char next = data[i + k];
		if ((next & 0xC0) != 0x80)
			return 0;
		code = (code << 6) | (next & 0x3F);
	}
	if ((sequence == 3 && code < 0x800) || (sequence == 4 && code < 0x10000)
		|| (code >= 0xD800 && code <= 0xDFFF) || code > 0x10FFFF)
		return 0;
	return sequence;
}


}	// namespace


BString
CalNewUuid()
{
	unsigned char bytes[16];
	bool random = false;
	int fd = open("/dev/urandom", O_RDONLY);
	if (fd >= 0) {
		random = read(fd, bytes, sizeof(bytes)) == (ssize_t)sizeof(bytes);
		close(fd);
	}
	if (!random) {
		static int32 sCounter = 0;
		uint64 a = (uint64)system_time() ^ ((uint64)real_time_clock_usecs()
			<< 17);
		uint64 b = ((uint64)atomic_add(&sCounter, 1) << 32)
			^ (uint64)(addr_t)&bytes ^ (uint64)find_thread(NULL);
		memcpy(bytes, &a, 8);
		memcpy(bytes + 8, &b, 8);
	}
	bytes[6] = (bytes[6] & 0x0f) | 0x40;
	bytes[8] = (bytes[8] & 0x3f) | 0x80;
	BString text;
	for (int i = 0; i < 16; i++) {
		if (i == 4 || i == 6 || i == 8 || i == 10)
			text << "-";
		char hex[3];
		snprintf(hex, sizeof(hex), "%02x", bytes[i]);
		text << hex;
	}
	return text;
}


bool
CalIsValidUtf8(const char* data, size_t length)
{
	if (data == NULL)
		return length == 0;
	size_t i = 0;
	while (i < length) {
		size_t sequence = utf8_sequence_length(data, length, i);
		if (sequence == 0)
			return false;
		i += sequence;
	}
	return true;
}
