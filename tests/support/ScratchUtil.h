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
