/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef SIDEBAR_VIEW_H
#define SIDEBAR_VIEW_H


// The sidebar (section 2.1 of docs/design/calendar-app.md, package CA-6):
// the calendars in a BOutlineListView (kUiMainSidebarCalendars), the
// accounts as collapsible super items and each calendar a
// CalendarListItem, and below it the mini month (kUiMainSidebarMiniMonth).
//
// The sidebar shows the sources it is given and reports what the user
// asks for to its target (the window, unless set): a click on a check box
// (or Space on the selected row) turns that calendar on or off, and the
// context menu of a row offers "Show only this calendar", the colour
// (automatic or one of CalSettings::kColourCount) and, for a synced
// calendar, "Sync now". The rows change at once; the target applies the
// change to the model, the store and the settings.


#include <set>
#include <vector>

#include <Messenger.h>
#include <String.h>
#include <View.h>

#include "../model/CalSources.h"


class BOutlineListView;
class CalendarListItem;
class MiniMonthView;


enum {
	// string "key", bool "enabled": a calendar was turned on or off.
	kSidebarMsgToggled		= 'SbTg',
	// string "key": only this calendar is on now, every other one off.
	kSidebarMsgShowOnly		= 'SbSo',
	// string "key", int32 "colour" (-1: automatic): a colour was chosen.
	kSidebarMsgColour		= 'SbCl',
	// string "key": sync now was asked for this calendar.
	kSidebarMsgSync			= 'SbSy'
};


static const char* const kSidebarFieldKey = "key";
static const char* const kSidebarFieldEnabled = "enabled";
static const char* const kSidebarFieldColour = "colour";


class SidebarView : public BView {
public:
								SidebarView(const char* name);
	virtual						~SidebarView();

			void				SetTarget(const BMessenger& target);

	// Rebuilds the list from sources (in CalSourceModel order), keeping the
	// selected calendar and the collapsed accounts.
			void				SetSources(
									const std::vector<CalSource>& sources);

	// As the user's click on a row's check box: B_NAME_NOT_FOUND for an
	// unknown key; posts kSidebarMsgToggled when the state changed.
			status_t			SetCalendarOn(const char* key, bool on);
	// As the context menu's "Show only this calendar".
			status_t			ShowOnly(const char* key);
	// As the context menu's colour items; -1 is automatic, other values
	// outside 0 .. CalSettings::kColourCount - 1 are B_BAD_VALUE.
			status_t			SetColour(const char* key, int32 colourIndex);
	// As the context menu's "Sync now"; B_NOT_ALLOWED for a local
	// calendar.
			status_t			SyncNow(const char* key);

			CalendarListItem*	FindItem(const char* key) const;
			BOutlineListView*	CalendarList() const { return fList; }
			MiniMonthView*		MiniMonth() const { return fMiniMonth; }

	// The context menu of the row of key, at a point on the screen.
			void				ShowContextMenu(const char* key,
									BPoint screenWhere);

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_Post(BMessage* message);

			BOutlineListView*	fList;
			MiniMonthView*		fMiniMonth;
			BMessenger			fTarget;
			std::set<BString>	fCollapsed;		// account names
};


#endif	// SIDEBAR_VIEW_H
