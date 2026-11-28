/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalIcons.h"

#include <math.h>

#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <Font.h>
#include <IconUtils.h>
#include <Resources.h>


const char* const kCalIconPrevious = "cal:previous";
const char* const kCalIconNext = "cal:next";
const char* const kCalIconNewEvent = "cal:new_event";
const char* const kCalIconSidebar = "cal:sidebar";
const char* const kCalIconSave = "cal:save";
const char* const kCalIconCancel = "cal:cancel";
const char* const kCalIconDelete = "cal:delete";
const char* const kCalIconToday = "cal:today";
const char* const kCalIconDay = "cal:day";
const char* const kCalIconWeek = "cal:week";
const char* const kCalIconMonth = "cal:month";
const char* const kCalIconYear = "cal:year";

const char* const kCalIconNames[] = {
	kCalIconPrevious, kCalIconNext, kCalIconNewEvent, kCalIconSidebar,
	kCalIconSave, kCalIconCancel, kCalIconDelete, kCalIconToday, kCalIconDay,
	kCalIconWeek, kCalIconMonth, kCalIconYear
};
const int kCalIconCount = sizeof(kCalIconNames) / sizeof(kCalIconNames[0]);


/*!	The icon size of a button, in pixels: 1.3 times the plain font size,
	rounded up to a multiple of 4, so the icons follow the user's font.
*/
float
CalIconSize()
{
	float size = ceilf(be_plain_font->Size() * 1.3f);
	return ceilf(size / 4) * 4;
}


/*!	Renders the vector icon \a name of \a resources (NULL: the running
	application's resources) into a new B_RGBA32 bitmap of \a size pixels.
	Returns NULL when the resource is missing or does not render; the caller
	owns the bitmap.
*/
BBitmap*
CalLoadIcon(const char* name, float size, BResources* resources)
{
	if (resources == NULL)
		resources = be_app != NULL ? be_app->AppResources() : NULL;
	if (resources == NULL || name == NULL || size < 1)
		return NULL;

	size_t length = 0;
	const void* data = resources->LoadResource(B_VECTOR_ICON_TYPE, name,
		&length);
	if (data == NULL)
		return NULL;

	BBitmap* bitmap = new BBitmap(BRect(0, 0, size - 1, size - 1), B_RGBA32);
	if (bitmap->InitCheck() != B_OK
		|| BIconUtils::GetVectorIcon((const uint8*)data, length, bitmap)
			!= B_OK) {
		delete bitmap;
		return NULL;
	}
	return bitmap;
}


/*!	Gives \a button the icon \a name at CalIconSize(). With \a iconOnly the
	label is emptied, but only once the icon loaded: a missing icon never
	hides the button's function. The tooltip names an icon-only button.
	Returns whether the icon was set.
*/
bool
CalSetButtonIcon(BButton* button, const char* name, bool iconOnly)
{
	BBitmap* icon = CalLoadIcon(name, CalIconSize());
	if (icon == NULL)
		return false;
	// SetIcon copies the bitmap.
	status_t status = button->SetIcon(icon);
	delete icon;
	if (status != B_OK)
		return false;
	if (iconOnly)
		button->SetLabel(NULL);
	return true;
}
