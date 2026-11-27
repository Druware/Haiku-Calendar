/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CALENDAR_LIST_ITEM_H
#define CALENDAR_LIST_ITEM_H


// A calendar row of the sidebar: a check box, the calendar's colour dot
// (model/CalColour.h) and its name (section 2.1 of docs/design/
// calendar-app.md, package CA-6), then a lock for a read-only calendar
// (standalone-calendar.md 5.5). The row is a SettingsTestRow, so
// the test hook reads its name and check box and sets the check box as a
// click on it would (through the SidebarView that holds the list).


#include <GraphicsDefs.h>
#include <ListItem.h>
#include <Rect.h>
#include <String.h>

#include "../../testhook/SettingsTestHook.h"
#include "../model/CalColour.h"
#include "../model/CalSources.h"


class BView;


class CalendarListItem : public BListItem, public SettingsTestRow {
public:
								CalendarListItem(const CalSource& source);
	virtual						~CalendarListItem();

			const CalSource&	Source() const { return fSource; }
			const BString&		Key() const { return fSource.key; }
	// Replaces the source (after a rescan); the check box follows its
	// enabled flag.
			void				SetSource(const CalSource& source);

			bool				IsOn() const { return fSource.enabled; }
			void				SetOn(bool on) { fSource.enabled = on; }

	// The colour index in effect: the source's override, or the automatic
	// one of its key (CalColourIndex).
			int32				ColourIndex() const;

	// Where the check box is drawn inside the row frame given to DrawItem.
			BRect				CheckBoxFrame(BRect itemFrame) const;
	// The frame of the last DrawItem (the outline list indents it); not
	// valid before the row was drawn.
			BRect				LastFrame() const { return fLastFrame; }

	virtual	void				DrawItem(BView* owner, BRect frame,
									bool complete = false);
	virtual	void				Update(BView* owner, const BFont* font);

	// SettingsTestRow
	virtual	BString				TestRowText() const;
	virtual	bool				TestRowIsOn() const;
	virtual	status_t			TestRowSetOn(BListView* list, int32 index,
									bool on);

private:
			void				_DrawLock(BView* owner, BRect frame,
									rgb_color colour);

			CalSource			fSource;
			float				fBoxSize;
			BRect				fLastFrame;
};


#endif	// CALENDAR_LIST_ITEM_H
