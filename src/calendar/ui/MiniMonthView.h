/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef MINI_MONTH_VIEW_H
#define MINI_MONTH_VIEW_H


// The mini month of the sidebar, always six rows (sections 2.5 and 6.4 of
// docs/design/calendar-app.md, package CA-6): a title with the month and
// year between a previous and a next arrow, the weekday initials and the
// days, laid out by CalLayoutMiniMonth. Today is circled, the days the main
// view shows are shaded, and the days with events carry a dot.
//
// A click on a day posts kCalMsgShowDate (the date fields of
// ViewInterface.h, no view) to the target; the arrows and the scroll wheel
// change the month shown and post kMiniMonthMsgMonthChanged, so that the
// owner can give the new month's event days. Nothing here reads the store.


#include <Messenger.h>
#include <String.h>
#include <View.h>

#include "../layout/MiniMonthLayout.h"


class CalLocale;


enum {
	// int32 "year", "month": the month shown changed (arrows, wheel).
	kMiniMonthMsgMonthChanged	= 'MmMc'
};


class MiniMonthView : public BView {
public:
								MiniMonthView(const char* name);
	virtual						~MiniMonthView();

	// Not owned; month and weekday names come from it. Without one the
	// title and the initials are empty.
			void				SetLocale(const CalLocale* locale);
			void				SetTarget(const BMessenger& target);

			void				SetMonth(int32 year, int32 month);
			int32				Year() const { return fYear; }
			int32				Month() const { return fMonth; }
	// Steps the month shown (previous -1, next 1) and posts
	// kMiniMonthMsgMonthChanged.
			void				StepMonth(int32 steps);

			void				SetToday(const CalDate& today);
	// The days [first, end) the main view shows; equal for none.
			void				SetShaded(const CalDate& first,
									const CalDate& end);
			void				SetEventDays(const CalDaySet& days);

	// The days the grid shows: [*first, *end), 42 days.
			void				GetShownDays(CalDate* first,
									CalDate* end) const;

	// "month <yyyy-mm> today <date> shaded <first> <end> events <n>" and
	// one line "cell <date> <in|out> [today] [shaded] [dot] x y w h" per
	// cell, for the tests.
			BString				DescribeForTest();

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				FrameResized(float width, float height);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			float				_FontHeight();
			void				_Layout(CalMiniMonthLayout* layout);

			const CalLocale*	fLocale;
			BMessenger			fTarget;
			int32				fYear;
			int32				fMonth;
			CalDate				fToday;
			CalDate				fShadeFirst;
			CalDate				fShadeEnd;
			CalDaySet			fEventDays;
};


#endif	// MINI_MONTH_VIEW_H
