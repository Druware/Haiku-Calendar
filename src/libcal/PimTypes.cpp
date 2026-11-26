/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The calendar indices and the indexed-string cap, the event subset of the
// Enhanced Mail kit's PimTypes.cpp. Written from the Haiku API
// documentation of fs_create_index.


#include <HaikuCalendar/PimTypes.h>

#include <errno.h>
#include <string.h>

#include <TypeConstants.h>
#include <fs_index.h>
#include <fs_info.h>


namespace {


status_t
create_index(dev_t device, const char* name, uint32 type, void*)
{
	if (fs_create_index(device, name, type, 0) != 0)
		return errno != 0 ? errno : B_ERROR;
	return B_OK;
}


}	// namespace


// #pragma mark - indices


status_t
CalCreatePimIndicesWith(CalPimIndexCreator creator, void* cookie)
{
	if (creator == NULL)
		return B_BAD_VALUE;

	static const struct {
		const char*	name;
		uint32		type;
	} kIndices[] = {
		{ "CAL:start",		B_INT64_TYPE },
		{ "CAL:end",		B_INT64_TYPE },
		{ "CAL:uid",		B_STRING_TYPE },
		{ "CAL:summary",	B_STRING_TYPE },
		{ "CAL:calendar",	B_STRING_TYPE },
		{ "PIM:dirty",		B_INT32_TYPE }
	};

	status_t result = B_OK;
	int32 cookieIndex = 0;
	dev_t device;
	while ((device = next_dev(&cookieIndex)) >= B_OK) {
		fs_info info;
		if (fs_stat_dev(device, &info) < 0
			|| (info.flags & B_FS_HAS_QUERY) == 0)
			continue;
		for (size_t i = 0; i < sizeof(kIndices) / sizeof(kIndices[0]); i++) {
			status_t status = creator(device, kIndices[i].name,
				kIndices[i].type, cookie);
			// A file system without indices (packagefs) answers every one
			// the same way: the volume is skipped, and it is no failure.
			if (status == B_NOT_SUPPORTED)
				break;
			if (status != B_OK && status != B_FILE_EXISTS && result == B_OK)
				result = status;
		}
	}
	return result;
}


status_t
CalCreatePimIndices()
{
	return CalCreatePimIndicesWith(create_index, NULL);
}


// #pragma mark - indexed strings


bool
CalPimIsIndexedString(const char* name)
{
	if (name == NULL)
		return false;
	return strcmp(name, "CAL:uid") == 0 || strcmp(name, "CAL:summary") == 0
		|| strcmp(name, "CAL:calendar") == 0 || strcmp(name, "CAL:type") == 0;
}


BString
CalPimCapIndexedString(const char* value)
{
	BString text(value != NULL ? value : "");
	if ((size_t)text.Length() <= kCalIndexedStringLimit)
		return text;
	int32 length = (int32)kCalIndexedStringLimit;
	// Back up to the start of the character at the cut, so that no
	// sequence is split.
	while (length > 0 && ((uint8)text.ByteAt(length) & 0xc0) == 0x80)
		length--;
	text.Truncate(length);
	return text;
}
