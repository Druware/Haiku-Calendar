/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef YEAR_LAYOUT_H
#define YEAR_LAYOUT_H


// The geometry of the year view (sections 2.4 and 6.4 of
// docs/design/calendar-app.md, package CA-3): twelve small month grids,
// four columns by three rows, fewer columns when the view is narrow (the
// view then scrolls). Each month is a CalMiniMonthLayout without arrows.
// Pure code; frames are inclusive, on whole pixels (see CalGridLayout.h).


#include <SupportDefs.h>

#include "MiniMonthLayout.h"


static const int32 kCalYearMaxColumns = 4;


struct CalYearInput {
			int32			year;
			int32			firstWeekday;	// 0 Sunday .. 6
			float			width;			// the view's width
			float			fontHeight;
			CalDate			today;
			const CalDaySet* eventDays;		// NULL for none
};


struct CalYearLayout {
			int32			year;
			int32			columns;		// 1 .. 4
			int32			rows;			// 12 / columns, rounded up
			float			gap;			// around and between months
			float			height;			// of the whole content
			CalMiniMonthLayout months[12];	// January first
};


// The columns are the most (up to four) whose months, at least
// CalMiniMonthPreferredWidth wide with one font height of gap around each,
// fit the width; the months share the width left after the gaps and are
// CalMiniMonthPreferredHeight high.
void				CalLayoutYear(const CalYearInput& input,
						CalYearLayout* layout);


#endif	// YEAR_LAYOUT_H
