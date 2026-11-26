/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_CALENDAR_PIM_TYPES_H
#define HAIKU_CALENDAR_PIM_TYPES_H


// The calendar indices and the cap on indexed string attributes, the event
// subset of the Enhanced Mail kit's PimTypes.h (the MIME type
// registration is not copied: the applications never did it).
//
// Indices: CAL:start and CAL:end (B_INT64_TYPE), CAL:uid, CAL:summary and
// CAL:calendar (B_STRING_TYPE), PIM:dirty (B_INT32_TYPE), on every mounted
// volume with B_FS_HAS_QUERY. A volume whose file system cannot create
// indices (the packagefs volumes /boot/system and /boot/home/config answer
// B_NOT_SUPPORTED) is skipped at its first index and is no failure. No
// index on PIM:href or PIM:account.
//
// Indexed strings. BFS keys an index on at most 255 bytes of an attribute
// (MAX_INDEX_KEY_LENGTH, bfs.h) and cuts longer values, which can split a
// UTF-8 character and leaves a key without its NUL. Every B_STRING_TYPE
// attribute the event store writes under an indexed name is therefore
// capped at kCalIndexedStringLimit bytes of text (plus the NUL: 255) at a
// UTF-8 character boundary. Indexed names: the three CAL:* strings above
// and CAL:type.
//
// Thread safety: the functions keep no state.


#include <stddef.h>

#include <String.h>
#include <SupportDefs.h>


static const size_t kCalIndexedStringLimit = 254;	// bytes, without the NUL


status_t	CalCreatePimIndices();
				// the indices above on every query volume; B_OK, or the first error other than B_FILE_EXISTS and a volume's B_NOT_SUPPORTED (the remaining indices are still created)

// The name is one of the indexed string attributes above.
bool		CalPimIsIndexedString(const char* name);
// value cut to at most kCalIndexedStringLimit bytes at a UTF-8 boundary
// (an incomplete sequence at the end is dropped); shorter values unchanged.
BString		CalPimCapIndexedString(const char* value);


// #pragma mark - for tests


// CalCreatePimIndices with the index creation call injected: creator is
// called once per index for every mounted volume with B_FS_HAS_QUERY and
// returns B_OK or an error (B_FILE_EXISTS counts as success; B_NOT_SUPPORTED
// means the volume cannot have indices: its remaining indices are not
// tried and it is no failure). B_BAD_VALUE for a NULL creator.
typedef status_t (*CalPimIndexCreator)(dev_t device, const char* name,
	uint32 type, void* cookie);
status_t	CalCreatePimIndicesWith(CalPimIndexCreator creator, void* cookie);


#endif	// HAIKU_CALENDAR_PIM_TYPES_H
