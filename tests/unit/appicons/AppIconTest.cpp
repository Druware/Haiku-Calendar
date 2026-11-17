/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The application icons of the built binaries ("make all" builds them
// before the tests): EnhancedMailCalendar and EnhancedMailEvent carry the
// vector icon ("BEOS:ICON") of artwork/hvif byte for byte, which their rdef
// templates import, and declare their supported type in release builds
// only.


#include <stdlib.h>
#include <string.h>

#include <string>

#include <AppFileInfo.h>
#include <File.h>
#include <Message.h>
#include <Mime.h>
#include <Resources.h>

#include "UnitTest.h"


namespace {


bool
read_file(const char* path, std::string* data)
{
	BFile file(path, B_READ_ONLY);
	off_t size;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK)
		return false;
	data->assign(size, '\0');
	return file.Read(&(*data)[0], size) == size;
}


// Checks that binary carries artwork as its vector icon, as a resource and
// as BAppFileInfo reports it.
void
check_icon(const char* binary, const char* artworkPath)
{
	std::string artwork;
	CHECK(read_file(artworkPath, &artwork));
	CHECK(!artwork.empty());

	BFile file(binary, B_READ_ONLY);
	CHECK_STATUS(file.InitCheck(), B_OK);
	BResources resources;
	CHECK_STATUS(resources.SetTo(&file), B_OK);
	size_t size;
	const void* data = resources.LoadResource(B_VECTOR_ICON_TYPE, "BEOS:ICON",
		&size);
	CHECK(data != NULL);
	CHECK_EQ(size, artwork.size());
	CHECK(memcmp(data, artwork.data(), size) == 0);

	BAppFileInfo info(&file);
	CHECK_STATUS(info.InitCheck(), B_OK);
	uint8* icon = NULL;
	size_t iconSize = 0;
	CHECK_STATUS(info.GetIcon(&icon, &iconSize), B_OK);
	bool same = iconSize == artwork.size()
		&& memcmp(icon, artwork.data(), iconSize) == 0;
	delete[] icon;
	CHECK(same);
}


}	// namespace


// docs/design/calendar-app.md 5.6 (CA-13). The release build also declares
// text/calendar as a supported type (5.5); this dev build must not, or
// mimeset would add the dev application to the type's supporting
// applications (and, where the type is not installed, install it with the
// dev application as its preferred handler).
TEST(CalendarCarriesItsIcon)
{
	const char* binary = EM_BUILD_DIR "/bin/EnhancedMailCalendar";
	check_icon(binary, EM_TOP_DIR "/artwork/hvif/Calendar.hvif");

	BFile file(binary, B_READ_ONLY);
	CHECK_STATUS(file.InitCheck(), B_OK);
	BAppFileInfo info(&file);
	CHECK_STATUS(info.InitCheck(), B_OK);
	BMessage types;
	if (info.GetSupportedTypes(&types) == B_OK)
		CHECK(types.GetString("types", 0, NULL) == NULL);
}


// docs/design/event-app.md 5.4: Event carries its own icon and, like
// the Calendar, declares text/calendar in release builds only.
TEST(EventCarriesItsIcon)
{
	const char* binary = EM_BUILD_DIR "/bin/EnhancedMailEvent";
	check_icon(binary, EM_TOP_DIR "/artwork/hvif/Event.hvif");

	BFile file(binary, B_READ_ONLY);
	CHECK_STATUS(file.InitCheck(), B_OK);
	BAppFileInfo info(&file);
	CHECK_STATUS(info.InitCheck(), B_OK);
	BMessage types;
	if (info.GetSupportedTypes(&types) == B_OK)
		CHECK(types.GetString("types", 0, NULL) == NULL);
}
