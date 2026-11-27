/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef SCRATCH_UTIL_H
#define SCRATCH_UTIL_H


// Shared helpers of the unit tests (scratch directories, files and
// attributes). Everything they write lives under
// EM_TEST_FIXTURE_DIR/scratch in the build tree.


#include <map>
#include <string>

#include <Entry.h>
#include <File.h>


// The scratch directory of one test: EM_TEST_FIXTURE_DIR/scratch/<name>,
// removed and recreated empty.
std::string	reset_scratch(const char* name);
void		remove_scratch(const char* name);

// The hand-made subscription mirror (tests/support/holidays, built into
// EM_TEST_FIXTURE_DIR/holidays by an area's fixtures.mk including
// holidays.mk) copied with its attributes into root: the path of
// root/Subscriptions/Holidays, or "" on a failure. It holds
// kHolidaysChristmas and kHolidaysMarket (CAL:readonly) and kHolidaysNote
// (the user's own file, unmarked); the directory has CAL:readonly,
// CAL:subscription kHolidaysId and PIM:last_sync kHolidaysLastSync.
static const char* const kHolidaysKey = "Subscriptions/Holidays";
static const char* const kHolidaysId = "6f1c2a9e-3b7d-4e21-9a55-0c8d1e2f3a4b";
static const char* const kHolidaysChristmas = "2026-12-25 Christmas Day.ics";
static const char* const kHolidaysMarket = "2026-11-10 Market Day.ics";
static const char* const kHolidaysNote = "2026-11-11 My own note.ics";
static const int64 kHolidaysLastSync = 1794312000;
std::string	copy_holidays(const std::string& root);

// Reads a file; to_crlf converts LF line ends to CRLF.
bool		read_text_file(const std::string& path, std::string* text);
std::string	to_crlf(const std::string& text);
bool		write_file(const std::string& path, const std::string& data);

std::string	path_of(const entry_ref& ref);
bool		path_exists(const std::string& path);

struct AttrValue {
	type_code			type;
	std::string			data;	// raw bytes, including a string's NUL
};
// Every attribute of the node at path.
bool		read_attributes(const std::string& path,
				std::map<std::string, AttrValue>* attributes);
bool		read_string_attr(const std::string& path, const char* name,
				std::string* value);
bool		read_int32_attr(const std::string& path, const char* name,
				int32* value);


#endif	// SCRATCH_UTIL_H
