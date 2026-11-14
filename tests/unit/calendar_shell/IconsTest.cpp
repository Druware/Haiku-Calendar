/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The button icons (package CB-1, docs/design/note-event-apps.md 3.2):
// every named icon is a resource of the built dev EnhancedMailCalendar and
// renders non-empty at 16 and 24 pixels; a missing icon leaves a button's
// label alone.


#include <Bitmap.h>
#include <Button.h>
#include <File.h>
#include <Resources.h>

#include "UnitTest.h"

#include "../../../src/calendar/ui/CalIcons.h"


namespace {


// Pixels whose alpha is not zero.
int32
opaque_pixels(const BBitmap* bitmap)
{
	const uint8* bits = (const uint8*)bitmap->Bits();
	int32 count = 0;
	for (int32 i = 3; i < (int32)bitmap->BitsLength(); i += 4) {
		if (bits[i] != 0)
			count++;
	}
	return count;
}


}	// namespace


TEST(CalendarButtonIconsRender)
{
	BFile file(EM_BUILD_DIR "/bin/EnhancedMailCalendar", B_READ_ONLY);
	CHECK_STATUS(file.InitCheck(), B_OK);
	BResources resources;
	CHECK_STATUS(resources.SetTo(&file), B_OK);
	CHECK_EQ(kCalIconCount, 7);
	const float sizes[] = { 16, 24 };
	for (int i = 0; i < kCalIconCount; i++) {
		for (int s = 0; s < 2; s++) {
			BBitmap* icon = CalLoadIcon(kCalIconNames[i], sizes[s],
				&resources);
			if (icon == NULL)
				fprintf(stderr, "icon %s at %g\n", kCalIconNames[i], sizes[s]);
			CHECK(icon != NULL);
			CHECK_EQ(icon->Bounds().IntegerWidth() + 1, (int32)sizes[s]);
			int32 opaque = opaque_pixels(icon);
			delete icon;
			CHECK(opaque > sizes[s]);
		}
	}
	CHECK(CalLoadIcon("cal:no-such-icon", 16, &resources) == NULL);
}


TEST(CalendarIconSizeFollowsTheFont)
{
	float size = CalIconSize();
	CHECK(size >= be_plain_font->Size());
	CHECK_EQ((int32)size % 4, 0);
}


TEST(MissingIconKeepsTheLabel)
{
	BButton button("test.button", "Label", NULL);
	CHECK(!CalSetButtonIcon(&button, "cal:no-such-icon", true));
	CHECK_STR_EQ(button.Label(), "Label");
}
