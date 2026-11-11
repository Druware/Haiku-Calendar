/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef HIT_TEST_H
#define HIT_TEST_H


// What lies under a point of a view (section 6.5 of
// docs/design/calendar-app.md, package CA-3): pure functions of the layout
// structures of this directory and a point in the coordinates of the
// layout (hour grid, all-day band, month cells, small month, year).


#include <Point.h>
#include <SupportDefs.h>

#include "CalGridLayout.h"
#include "MiniMonthLayout.h"
#include "MonthLayout.h"
#include "YearLayout.h"


static const float kCalResizeZone = 6;			// pixels at each end
static const float kCalResizeMinimumHeight = 20;	// of a chip with zones
static const int32 kCalSnapMinutes = 15;


// #pragma mark - Hour grid


enum CalGridHitKind {
	CAL_GRID_HIT_NONE = 0,		// the gutter or outside
	CAL_GRID_HIT_EVENT,			// a chip: move
	CAL_GRID_HIT_EVENT_TOP,		// a chip's start: resize
	CAL_GRID_HIT_EVENT_BOTTOM,	// a chip's end: resize
	CAL_GRID_HIT_SLOT			// empty space of a day
};


struct CalGridHit {
			CalGridHitKind	kind;
			int32			chip;			// into layout.chips, or -1
			int32			event;			// the chip's event, or -1
			int32			column;			// -1 for none
			CalDate			date;			// the column's day
			int32			minute;			// snapped down to 15 minutes,
											// 0 .. 1425
};


// Chips are tried from the last drawn to the first (the one on top wins).
// The resize zones are the kCalResizeZone pixel rows at the top and the
// bottom of a chip at least kCalResizeMinimumHeight high, and only at an
// end that is the event's own (not where it continues from or into another
// day); elsewhere the whole chip moves. The minute is the one of the
// point, also over a chip.
CalGridHit			CalHitTestGrid(const CalGridLayout& layout,
						BPoint where);


// #pragma mark - All-day band


enum CalBandHitKind {
	CAL_BAND_HIT_NONE = 0,
	CAL_BAND_HIT_BAR,
	CAL_BAND_HIT_DAY			// empty space of a lane
};


struct CalBandHit {
			CalBandHitKind	kind;
			int32			bar;			// into layout.bars, or -1
			int32			event;
			int32			column;
			CalDate			date;
			int32			lane;			// from the point's y
};


// where is in band content coordinates (the band's scroll offset added).
CalBandHit			CalHitTestBand(const CalGridLayout& layout,
						BPoint where);


// #pragma mark - Month


enum CalMonthHitKind {
	CAL_MONTH_HIT_NONE = 0,
	CAL_MONTH_HIT_ITEM,			// a bar or a timed row
	CAL_MONTH_HIT_MORE,			// a "N more" row
	CAL_MONTH_HIT_CELL			// the rest of a day cell
};


struct CalMonthHit {
			CalMonthHitKind	kind;
			int32			cell;			// into layout.cells, or -1
			CalDate			date;			// the cell's day
			int32			item;			// into layout.items, or -1
			int32			event;
			int32			slot;			// the item's, the more row's,
											// or the row under the point
											// (-1 on the number line)
};


CalMonthHit			CalHitTestMonth(const CalMonthLayout& layout,
						BPoint where);


// #pragma mark - Small month and year


enum CalMiniHitKind {
	CAL_MINI_HIT_NONE = 0,
	CAL_MINI_HIT_DAY,
	CAL_MINI_HIT_PREVIOUS,		// the arrows
	CAL_MINI_HIT_NEXT,
	CAL_MINI_HIT_TITLE			// the rest of the title row
};


struct CalMiniHit {
			CalMiniHitKind	kind;
			int32			cell;			// into layout.cells, or -1
			CalDate			date;
			bool			inMonth;
};


// Every one of the 42 days is a hit (the mini month moves to a day of the
// previous or the next month when one is clicked).
CalMiniHit			CalHitTestMiniMonth(const CalMiniMonthLayout& layout,
						BPoint where);


struct CalYearHit {
			CalMiniHitKind	kind;			// NONE, DAY or TITLE
			int32			month;			// 1 .. 12, or 0
			CalDate			date;
};


// Only the days of each month itself are hits: the year view does not
// draw the other months' days of a grid.
CalYearHit			CalHitTestYear(const CalYearLayout& layout,
						BPoint where);


#endif	// HIT_TEST_H
