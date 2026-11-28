/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_ICONS_H
#define CAL_ICONS_H


// The button icons of the Calendar and Event applications (section 3 of
// docs/design/note-event-apps.md): vector icons in the application's own
// resources, imported by the rdef from artwork/hvif.


class BBitmap;
class BButton;
class BResources;


// Resource names (type B_VECTOR_ICON_TYPE) of the button icons.
extern const char* const kCalIconPrevious;
extern const char* const kCalIconNext;
extern const char* const kCalIconNewEvent;
extern const char* const kCalIconSidebar;
extern const char* const kCalIconSave;
extern const char* const kCalIconCancel;
extern const char* const kCalIconDelete;
extern const char* const kCalIconToday;
// The segments of the main window's Day, Week, Month, Year control.
extern const char* const kCalIconDay;
extern const char* const kCalIconWeek;
extern const char* const kCalIconMonth;
extern const char* const kCalIconYear;

// Every name above, kCalIconCount of them, for the tests.
extern const char* const kCalIconNames[];
extern const int kCalIconCount;


float CalIconSize();
BBitmap* CalLoadIcon(const char* name, float size,
	BResources* resources = 0);
bool CalSetButtonIcon(BButton* button, const char* name, bool iconOnly);


#endif	// CAL_ICONS_H
