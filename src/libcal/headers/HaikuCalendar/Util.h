/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_CALENDAR_UTIL_H
#define HAIKU_CALENDAR_UTIL_H


// Two helpers of the Enhanced Mail kit's NoteMessage.h, copied for the
// calendar library. Thread safe.


#include <stddef.h>

#include <String.h>


// A random version 4 UUID, lower-case, 8-4-4-4-12; from /dev/urandom,
// else from the clocks and a counter.
BString	CalNewUuid();

// valid UTF-8 (no overlong forms, surrogates or values above U+10FFFF).
bool	CalIsValidUtf8(const char* data, size_t length);


#endif	// HAIKU_CALENDAR_UTIL_H
