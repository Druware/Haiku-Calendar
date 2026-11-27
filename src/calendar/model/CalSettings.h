/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_SETTINGS_H
#define CAL_SETTINGS_H


// calendar.settings, the Calendar's own settings file (section 5.7 of
// docs/design/calendar-app.md, package CA-5): a flattened BMessage in the
// settings directory, written atomically (a dot-named temporary with mode
// 0600, fsync, rename) and ignored when it cannot be read. It holds the
// window frame, the last view, the sidebar, the unticked calendars, colour
// overrides, the default calendar for new events, the "do not ask again"
// flag for deletes and the previous preferred application of text/calendar;
// nothing from the events. Fields this version does not know are kept and
// written back unchanged. UI-free; not thread safe (one owner).


#include <map>

#include <Message.h>
#include <Rect.h>
#include <String.h>
#include <StringList.h>
#include <SupportDefs.h>

#include "CalColour.h"


class CalSettings {
public:
	static	const char* const	kFileName;			// "calendar.settings"
	// The palette of CalColour.h: colour indices 0 .. kCalColourCount - 1.
	static constexpr int32	kColourCount = kCalColourCount;
	static constexpr off_t	kMaxFileSize = 1024 * 1024;

								CalSettings();

	// Reads <directory>/calendar.settings. On any failure (no file, a file
	// that is empty, too large or not a flattened message) every value is
	// the default and the error is returned: B_ENTRY_NOT_FOUND for no
	// file, B_BAD_DATA for an unusable one. A field of the wrong type is
	// ignored (its default is used) and dropped at the next save.
			status_t			Load(const char* directory);
	// Writes <directory>/calendar.settings atomically, creating the
	// directory (mode 0700) when it is missing. On failure the old file is
	// untouched and the temporary removed.
			status_t			Save(const char* directory) const;
	// The one-time move to a new settings directory: when <to> has no
	// calendar.settings and <from> has a readable one, Load(from) then
	// Save(to); <from> is left. B_OK when there is nothing to copy.
	static	status_t			CopyOnce(const char* from, const char* to);

	// Every value to its default; the unknown fields go too.
			void				Reset();

	// The window frame; HasFrame is false until one is set or loaded.
			bool				HasFrame() const { return fHasFrame; }
			BRect				Frame() const { return fFrame; }
			void				SetFrame(BRect frame);

	// The last view, a CalViewKind (ViewInterface.h); default week.
			int32				View() const { return fView; }
			void				SetView(int32 view);

			bool				SidebarVisible() const
									{ return fSidebarVisible; }
			void				SetSidebarVisible(bool visible)
									{ fSidebarVisible = visible; }
	// In pixels; 0 (the default) lets the window choose.
			float				SidebarWidth() const { return fSidebarWidth; }
			void				SetSidebarWidth(float width);

	// A calendar is enabled unless it was unticked, so a new calendar
	// shows at once. Keys are CalSource keys (<account>/<calendar>).
			bool				IsEnabled(const char* key) const;
			void				SetEnabled(const char* key, bool enabled);
			const BStringList&	DisabledKeys() const { return fDisabled; }

	// The colour index of a calendar: the override set for its key, or
	// DefaultColourIndex(key).
			int32				ColourIndex(const char* key) const;
	// An index outside 0 .. kColourCount - 1 is B_BAD_VALUE.
			status_t			SetColourIndex(const char* key, int32 index);
			void				ClearColourIndex(const char* key);
			bool				HasColourOverride(const char* key) const;
	// A stable hash of the key (32 bit FNV-1a of its bytes) modulo
	// kColourCount: the same key gets the same colour on every machine and
	// in every version.
	static	int32				DefaultColourIndex(const char* key);

	// Forgets the unticked flags and colour overrides of every key not in
	// present (the calendars that exist now); section 3.1.
			void				ForgetOtherSources(const BStringList& present);

	// A calendar renamed (a subscription's directory, standalone-calendar.md
	// 5.3): the unticked flag, colour override and default calendar of
	// oldKey become newKey's, replacing whatever newKey had. B_BAD_VALUE
	// for a NULL or empty key; nothing changes when the keys are equal.
			status_t			RenameKey(const char* oldKey,
									const char* newKey);

	// The calendar key new events go to; "" until the user chooses one.
			const BString&		DefaultCalendar() const
									{ return fDefaultCalendar; }
			void				SetDefaultCalendar(const char* key);

	// Whether a delete asks first ("Do not ask again" clears it); default
	// true.
			bool				ConfirmDeletes() const
									{ return fConfirmDeletes; }
			void				SetConfirmDeletes(bool confirm)
									{ fConfirmDeletes = confirm; }

	// The preferred application of text/calendar before the user chose
	// Calendar for calendar files (section 5.5). HasPreviousCalendarApp is
	// true while the choice is in effect; the remembered signature may be
	// "" (there was none).
			bool				HasPreviousCalendarApp() const
									{ return fHasPreviousApp; }
			const BString&		PreviousCalendarApp() const
									{ return fPreviousApp; }
			void				SetPreviousCalendarApp(const char* signature);
			void				ClearPreviousCalendarApp();

private:
			BMessage			fUnknown;		// fields of other versions
			bool				fHasFrame;
			BRect				fFrame;
			int32				fView;
			bool				fSidebarVisible;
			float				fSidebarWidth;
			BStringList			fDisabled;
			std::map<BString, int32> fColours;	// overrides by key
			BString				fDefaultCalendar;
			bool				fConfirmDeletes;
			bool				fHasPreviousApp;
			BString				fPreviousApp;
};


#endif	// CAL_SETTINGS_H
