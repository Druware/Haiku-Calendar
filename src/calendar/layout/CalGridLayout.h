/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_GRID_LAYOUT_H
#define CAL_GRID_LAYOUT_H


// The geometry of the day and week views (section 2.2 of
// docs/design/calendar-app.md, package CA-3): the day columns, the chips of
// the hour grid and the bars of the all-day band. Pure code: the font
// height and the widths are given, the zone is injected.
//
// Coordinates. Frames are BRects with inclusive edges, as the Interface Kit
// draws them, on whole pixels. The hour grid (the scrolling view) starts at
// y = 0 with midnight; the all-day band has its own origin, y = 0 at the
// top of its first lane; both share the x of the day columns, which start
// after the hour-label gutter. The hour grid of a day is always 24 rows by
// wall-clock minute of the day, also on a day of 23 or 25 hours (section
// 3.5): an event is placed by its local wall-clock times.


#include <vector>

#include <Rect.h>
#include <SupportDefs.h>

#include "EventPacking.h"


static const int32 kCalChipMinimumMinutes = 30;
static const int32 kCalBandVisibleLanes = 4;
static const float kCalChipGap = 2;


struct CalGridMetrics {
			float			hourHeight;		// 3 x font height, at least 40
			float			laneHeight;		// one all-day lane: font + 4
			float			minimumChipHeight;	// 30 minutes
			float			gridHeight;		// 24 hours
};


// The metrics for a plain font of the given height (ascent + descent +
// leading), rounded up to whole pixels.
CalGridMetrics		CalGridMetricsFor(float fontHeight);


struct CalGridInput {
			CalDate			firstDay;
			int32			days;			// 1 (day) to 7 (week)
			float			width;			// the gutter plus the columns
			float			gutterWidth;	// the hour labels
			float			fontHeight;
};


struct CalGridColumn {
			CalDate			date;
			float			left;			// inclusive
			float			right;
};


// A timed event, or the part of it on one day when it crosses midnight.
struct CalGridChip {
			int32			event;			// index into the events
			int32			column;
			int32			startMinute;	// its wall-clock minutes on that
			int32			endMinute;		// day, end exclusive
			bool			continuesBefore;	// from the day before
			bool			continuesAfter;		// into the next day
			CalPackSlot		slot;
			BRect			frame;			// hour grid coordinates
};


// An all-day event, or a timed one of a day or more, in the band.
struct CalBandBar {
			int32			event;
			int32			firstColumn;	// clipped to the shown days
			int32			lastColumn;
			int32			lane;
			bool			startsBefore;	// before the first shown day
			bool			endsAfter;		// after the last shown day
			BRect			frame;			// band coordinates
};


struct CalGridLayout {
			CalGridMetrics	metrics;
			float			gutterWidth;
			std::vector<CalGridColumn> columns;
			std::vector<CalGridChip> chips;	// in drawing order: by column,
											// then start, longer first, key
			std::vector<CalBandBar> bars;	// by first column, longer
											// first, key
			int32			lanes;			// lanes the bars use
			int32			visibleLanes;	// 1 to kCalBandVisibleLanes
			int32			hiddenBars;		// bars in lanes past the
											// visible ones: the "+N"
			float			bandHeight;		// visibleLanes lanes
			float			bandContentHeight;	// every lane (at least one)

			float			YForMinute(float minute) const;
			float			MinuteForY(float y) const;
			int32			ColumnAt(float x) const;	// -1 outside
};


// Lays out the events that touch the days [firstDay, firstDay + days):
// spanning events (CalIsSpanningEvent) as band bars placed first fit into
// lanes, the others as chips per day, packed with CalPackEvents. A chip is
// at least kCalChipMinimumMinutes high (moved up at the end of the day)
// and kCalChipGap narrower than its share of the column.
void				CalLayoutGrid(const CalGridInput& input,
						const CalZone& zone,
						const std::vector<CalLayoutEvent>& events,
						CalGridLayout* layout);


// The inclusive pixel edges of part index of count equal parts of
// [origin, origin + length): they tile the length with no gap and no
// overlap. Used by every layout of this directory.
void				CalSplitEdges(float origin, float length, int32 index,
						int32 count, float* first, float* last);

// Whether where lies in frame, its right and bottom pixel rows included
// (x in [left, right + 1), y in [top, bottom + 1)).
bool				CalFrameContains(const BRect& frame, BPoint where);


#endif	// CAL_GRID_LAYOUT_H
