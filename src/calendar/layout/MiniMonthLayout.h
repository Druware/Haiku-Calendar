/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef MINI_MONTH_LAYOUT_H
#define MINI_MONTH_LAYOUT_H


// The geometry of a small month grid (sections 2.4, 2.5 and 6.4 of
// docs/design/calendar-app.md, package CA-3): the mini month of the
// sidebar and each month of the year view. A title row (with the previous
// and next month arrows in the mini month), a row of weekday initials and
// always six rows of days, starting on the day CalMonthGridStart gives, so
// that the grid never changes height. Pure code; frames are inclusive, on
// whole pixels (see CalGridLayout.h).


#include <set>

#include <Rect.h>
#include <SupportDefs.h>

#include "../model/CalTime.h"


static const int32 kCalMiniMonthWeeks = 6;


// The days that have at least one event of an enabled calendar, as
// CalDate::DayNumber() values.
typedef std::set<int64> CalDaySet;


struct CalMiniMonthInput {
			int32			year;
			int32			month;			// 1 .. 12
			int32			firstWeekday;	// 0 Sunday .. 6
			BRect			frame;
			float			fontHeight;
			bool			arrows;			// previous and next in the title
			CalDate			today;
			CalDate			shadeFirst;		// the days [shadeFirst,
			CalDate			shadeEnd;		// shadeEnd) the main view shows;
											// equal for none
			const CalDaySet* eventDays;		// NULL for none
};


struct CalMiniMonthCell {
			CalDate			date;
			bool			inMonth;
			bool			today;
			bool			shaded;
			bool			hasEvents;
			BRect			frame;
};


struct CalMiniMonthLayout {
			int32			year;
			int32			month;
			BRect			frame;
			BRect			titleFrame;		// the whole title row
			BRect			previousFrame;	// invalid without arrows
			BRect			nextFrame;
			int32			weekdays[7];	// 0 Sunday .. 6, per column
			BRect			weekdayFrames[7];
			CalMiniMonthCell cells[kCalMiniMonthWeeks * 7];	// row by row
};


// The size a small month asks for at a font height: seven day cells of
// 1.8 font heights by six rows of 1.4, a title of 1.4 and a weekday row of
// 1.2, rounded up to whole pixels.
float				CalMiniMonthPreferredWidth(float fontHeight);
float				CalMiniMonthPreferredHeight(float fontHeight);

// Lays a month out in input.frame: the title and weekday rows at their
// preferred heights (cut to the frame), the six day rows share the rest;
// the arrows are square, one title height wide, at the two ends of the
// title row.
void				CalLayoutMiniMonth(const CalMiniMonthInput& input,
						CalMiniMonthLayout* layout);


#endif	// MINI_MONTH_LAYOUT_H
