/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef MONTH_LAYOUT_H
#define MONTH_LAYOUT_H


// The geometry of the month view (sections 2.3 and 6.3 of
// docs/design/calendar-app.md, package CA-3): the day cells of the week
// rows, the event bars and timed rows in their lanes, and the "N more"
// rows. Pure code; the first weekday comes from the injected locale
// through the caller, the zone is injected. Frames are inclusive, on whole
// pixels (see CalGridLayout.h).


#include <vector>

#include <Rect.h>
#include <SupportDefs.h>

#include "EventPacking.h"


// The first day a month grid shows: the first weekday on or before the
// first of the month, and a whole week earlier when the month starts on
// the first weekday, so that a full row of the previous month's days is
// always shown.
CalDate				CalMonthGridStart(int32 year, int32 month,
						int32 firstWeekday);

// The week rows the month needs from that first day: 5 or 6.
int32				CalMonthGridWeeks(int32 year, int32 month,
						int32 firstWeekday);


struct CalMonthInput {
			int32			year;
			int32			month;			// 1 .. 12
			int32			firstWeekday;	// 0 Sunday .. 6
			BRect			frame;			// the cells, under the weekday
											// names
			float			numberHeight;	// the day number line
			float			rowHeight;		// one event row
};


struct CalMonthCell {
			CalDate			date;
			bool			inMonth;
			int32			week;			// row, 0 ..
			int32			column;			// 0 .. 6
			BRect			frame;
			int32			capacity;		// rows that fit under the number
			int32			hidden;			// events of the day not shown
			bool			hasMore;		// a "N more" row is shown
			BRect			moreFrame;		// valid when hasMore
};


enum CalMonthItemKind {
	CAL_MONTH_BAR = 0,			// a spanning event, over one or more days
	CAL_MONTH_TIMED				// one row of a timed event on one day
};


struct CalMonthItem {
			CalMonthItemKind kind;
			int32			event;			// index into the events
			int32			week;
			int32			firstColumn;	// of the part shown
			int32			lastColumn;
			int32			slot;			// the row under the number (a
											// bar's lane)
			bool			startsBefore;	// the event starts before the
			bool			endsAfter;		// part shown, ends after it
			BRect			frame;
};


struct CalMonthLayout {
			CalDate			firstDay;
			int32			weeks;
			float			numberHeight;	// as given
			float			rowHeight;
			std::vector<CalMonthCell> cells;	// weeks x 7, row by row
			std::vector<CalMonthItem> items;	// by week: the bars in lane
												// order (first day, longer
												// first, key), then the
												// timed rows by day and slot

			int32			CellIndex(const CalDate& date) const;
								// -1 when not shown
};


// Lays out a month. In each week row, the spanning events
// (CalIsSpanningEvent) are clipped to the row, ordered by first day, longer
// first, then key, and placed first fit into lanes; below the bars of each
// day come its timed events in start order (an event crossing midnight on
// each day it covers). capacity = floor((cell height - numberHeight) /
// rowHeight); a day needing more rows than that shows capacity - 1 of them
// and a "N more" row, N being the day's events in the rows not shown (a bar
// hidden on one day counts on each day it covers, and is cut into the
// parts shown).
void				CalLayoutMonth(const CalMonthInput& input,
						const CalZone& zone,
						const std::vector<CalLayoutEvent>& events,
						CalMonthLayout* layout);


#endif	// MONTH_LAYOUT_H
