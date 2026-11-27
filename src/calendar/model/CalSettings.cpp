/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalSettings.h"

#include <math.h>
#include <string.h>
#include <sys/stat.h>

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Path.h>

#include "../ViewInterface.h"


const char* const CalSettings::kFileName = "calendar.settings";


namespace {


const char* const kTempName = ".calendar.settings.tmp";

const char* const kFieldFrame = "frame";
const char* const kFieldView = "view";
const char* const kFieldSidebarVisible = "sidebar_visible";
const char* const kFieldSidebarWidth = "sidebar_width";
const char* const kFieldDisabled = "disabled";
const char* const kFieldColourKey = "colour_key";
const char* const kFieldColourIndex = "colour_index";
const char* const kFieldDefaultCalendar = "default_calendar";
const char* const kFieldConfirmDelete = "confirm_delete";
const char* const kFieldPreviousApp = "previous_calendar_app";

const char* const kKnownFields[] = {
	kFieldFrame, kFieldView, kFieldSidebarVisible, kFieldSidebarWidth,
	kFieldDisabled, kFieldColourKey, kFieldColourIndex,
	kFieldDefaultCalendar, kFieldConfirmDelete, kFieldPreviousApp
};

const float kMaxSidebarWidth = 10000;


bool
valid_view(int32 view)
{
	return view >= CAL_VIEW_DAY && view <= CAL_VIEW_YEAR;
}


bool
valid_frame(BRect frame)
{
	return frame.IsValid() && frame.Width() >= 1 && frame.Height() >= 1
		&& isfinite(frame.left) && isfinite(frame.top)
		&& isfinite(frame.right) && isfinite(frame.bottom);
}


bool
valid_sidebar_width(float width)
{
	return isfinite(width) && width >= 0 && width <= kMaxSidebarWidth;
}


}	// namespace


CalSettings::CalSettings()
{
	Reset();
}


void
CalSettings::Reset()
{
	fUnknown.MakeEmpty();
	fHasFrame = false;
	fFrame = BRect();
	fView = CAL_VIEW_WEEK;
	fSidebarVisible = true;
	fSidebarWidth = 0;
	fDisabled.MakeEmpty();
	fColours.clear();
	fDefaultCalendar = "";
	fConfirmDeletes = true;
	fHasPreviousApp = false;
	fPreviousApp = "";
}


status_t
CalSettings::Load(const char* directory)
{
	Reset();
	if (directory == NULL || directory[0] == '\0')
		return B_BAD_VALUE;

	BPath path(directory, kFileName);
	status_t status = path.InitCheck();
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_READ_ONLY);
	status = file.InitCheck();
	if (status != B_OK)
		return status;
	off_t size = 0;
	status = file.GetSize(&size);
	if (status != B_OK)
		return status;
	if (size <= 0 || size > kMaxFileSize)
		return B_BAD_DATA;
	BMessage loaded;
	if (loaded.Unflatten(&file) != B_OK)
		return B_BAD_DATA;

	BRect frame;
	if (loaded.FindRect(kFieldFrame, &frame) == B_OK && valid_frame(frame)) {
		fHasFrame = true;
		fFrame = frame;
	}
	int32 view;
	if (loaded.FindInt32(kFieldView, &view) == B_OK && valid_view(view))
		fView = view;
	bool flag;
	if (loaded.FindBool(kFieldSidebarVisible, &flag) == B_OK)
		fSidebarVisible = flag;
	float width;
	if (loaded.FindFloat(kFieldSidebarWidth, &width) == B_OK
		&& valid_sidebar_width(width)) {
		fSidebarWidth = width;
	}
	const char* text;
	for (int32 i = 0;
			loaded.FindString(kFieldDisabled, i, &text) == B_OK; i++) {
		if (text[0] != '\0' && !fDisabled.HasString(text))
			fDisabled.Add(text);
	}
	int32 index;
	for (int32 i = 0;
			loaded.FindString(kFieldColourKey, i, &text) == B_OK
				&& loaded.FindInt32(kFieldColourIndex, i, &index) == B_OK;
			i++) {
		if (text[0] != '\0' && index >= 0 && index < kColourCount)
			fColours[BString(text)] = index;
	}
	if (loaded.FindString(kFieldDefaultCalendar, &text) == B_OK)
		fDefaultCalendar = text;
	if (loaded.FindBool(kFieldConfirmDelete, &flag) == B_OK)
		fConfirmDeletes = flag;
	if (loaded.FindString(kFieldPreviousApp, &text) == B_OK) {
		fHasPreviousApp = true;
		fPreviousApp = text;
	}

	for (size_t i = 0; i < sizeof(kKnownFields) / sizeof(kKnownFields[0]);
			i++) {
		loaded.RemoveName(kKnownFields[i]);
	}
	fUnknown = loaded;
	return B_OK;
}


/*static*/ status_t
CalSettings::CopyOnce(const char* from, const char* to)
{
	BPath target(to, kFileName);
	BEntry existing(target.Path());
	if (target.InitCheck() != B_OK || existing.Exists())
		return B_OK;
	CalSettings settings;
	if (settings.Load(from) != B_OK)
		return B_OK;
	return settings.Save(to);
}


status_t
CalSettings::Save(const char* directory) const
{
	if (directory == NULL || directory[0] == '\0')
		return B_BAD_VALUE;
	status_t status = create_directory(directory, 0700);
	if (status != B_OK)
		return status;

	BMessage settings(fUnknown);
	if (fHasFrame)
		settings.AddRect(kFieldFrame, fFrame);
	settings.AddInt32(kFieldView, fView);
	settings.AddBool(kFieldSidebarVisible, fSidebarVisible);
	settings.AddFloat(kFieldSidebarWidth, fSidebarWidth);
	for (int32 i = 0; i < fDisabled.CountStrings(); i++)
		settings.AddString(kFieldDisabled, fDisabled.StringAt(i));
	for (std::map<BString, int32>::const_iterator it = fColours.begin();
			it != fColours.end(); ++it) {
		settings.AddString(kFieldColourKey, it->first);
		settings.AddInt32(kFieldColourIndex, it->second);
	}
	settings.AddString(kFieldDefaultCalendar, fDefaultCalendar);
	settings.AddBool(kFieldConfirmDelete, fConfirmDeletes);
	if (fHasPreviousApp)
		settings.AddString(kFieldPreviousApp, fPreviousApp);

	BPath path(directory, kFileName);
	BPath temp(directory, kTempName);
	if ((status = path.InitCheck()) != B_OK
		|| (status = temp.InitCheck()) != B_OK) {
		return status;
	}
	BFile file(temp.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status = file.InitCheck();
	if (status == B_OK)
		status = file.SetPermissions(S_IRUSR | S_IWUSR);
	if (status == B_OK)
		status = settings.Flatten(&file);
	if (status == B_OK)
		status = file.Sync();
	file.Unset();
	BEntry entry(temp.Path());
	if (status == B_OK)
		status = entry.Rename(path.Path(), true);
	if (status != B_OK)
		entry.Remove();
	return status;
}


void
CalSettings::SetFrame(BRect frame)
{
	if (!valid_frame(frame))
		return;
	fHasFrame = true;
	fFrame = frame;
}


void
CalSettings::SetView(int32 view)
{
	if (valid_view(view))
		fView = view;
}


void
CalSettings::SetSidebarWidth(float width)
{
	if (valid_sidebar_width(width))
		fSidebarWidth = width;
}


bool
CalSettings::IsEnabled(const char* key) const
{
	return key == NULL || !fDisabled.HasString(key);
}


void
CalSettings::SetEnabled(const char* key, bool enabled)
{
	if (key == NULL || key[0] == '\0')
		return;
	if (enabled)
		fDisabled.Remove(key);
	else if (!fDisabled.HasString(key))
		fDisabled.Add(key);
}


int32
CalSettings::ColourIndex(const char* key) const
{
	if (key != NULL) {
		std::map<BString, int32>::const_iterator found
			= fColours.find(BString(key));
		if (found != fColours.end())
			return found->second;
	}
	return DefaultColourIndex(key);
}


status_t
CalSettings::SetColourIndex(const char* key, int32 index)
{
	if (key == NULL || key[0] == '\0' || index < 0 || index >= kColourCount)
		return B_BAD_VALUE;
	fColours[BString(key)] = index;
	return B_OK;
}


void
CalSettings::ClearColourIndex(const char* key)
{
	if (key != NULL)
		fColours.erase(BString(key));
}


bool
CalSettings::HasColourOverride(const char* key) const
{
	return key != NULL && fColours.find(BString(key)) != fColours.end();
}


/*static*/ int32
CalSettings::DefaultColourIndex(const char* key)
{
	return CalDefaultColourIndex(key);
}


void
CalSettings::ForgetOtherSources(const BStringList& present)
{
	for (int32 i = fDisabled.CountStrings() - 1; i >= 0; i--) {
		if (!present.HasString(fDisabled.StringAt(i)))
			fDisabled.Remove(i);
	}
	for (std::map<BString, int32>::iterator it = fColours.begin();
			it != fColours.end();) {
		if (!present.HasString(it->first))
			it = fColours.erase(it);
		else
			++it;
	}
}


status_t
CalSettings::RenameKey(const char* oldKey, const char* newKey)
{
	if (oldKey == NULL || oldKey[0] == '\0' || newKey == NULL
		|| newKey[0] == '\0')
		return B_BAD_VALUE;
	if (strcmp(oldKey, newKey) == 0)
		return B_OK;
	bool enabled = IsEnabled(oldKey);
	SetEnabled(oldKey, true);
	SetEnabled(newKey, enabled);

	fColours.erase(BString(newKey));
	std::map<BString, int32>::iterator colour = fColours.find(BString(oldKey));
	if (colour != fColours.end()) {
		fColours[BString(newKey)] = colour->second;
		fColours.erase(colour);
	}

	if (fDefaultCalendar == oldKey)
		fDefaultCalendar = newKey;
	else if (fDefaultCalendar == newKey)
		fDefaultCalendar = "";
	return B_OK;
}


void
CalSettings::SetDefaultCalendar(const char* key)
{
	fDefaultCalendar = key != NULL ? key : "";
}


void
CalSettings::SetPreviousCalendarApp(const char* signature)
{
	fHasPreviousApp = true;
	fPreviousApp = signature != NULL ? signature : "";
}


void
CalSettings::ClearPreviousCalendarApp()
{
	fHasPreviousApp = false;
	fPreviousApp = "";
}
