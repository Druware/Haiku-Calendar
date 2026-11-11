/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef EVENT_PACKING_H
#define EVENT_PACKING_H


// Packing of the timed events of one day into side by side columns
// (section 6.2 of docs/design/calendar-app.md, package CA-3), and the event
// record every layout of this directory takes. Pure code: no window, no
// file, no clock.


#include <vector>

#include <SupportDefs.h>

#include "../model/CalEvent.h"
#include "../model/CalTime.h"


static const int32 kCalMinutesPerDay = 24 * 60;
static const int32 kCalPackMinimumMinutes = 15;


// What a layout needs of an event: its UTC times (all-day: the UTC
// midnights, end exclusive, section 3.5) and its key. Layouts refer to an
// event by its index in the vector they are given.
struct CalLayoutEvent {
			int64			start;
			int64			end;
			bool			allDay;
			CalKey			key;
};


// Whether an event is drawn as a bar over its days (the all-day band of
// the day and week views, the bars of the month view) rather than in the
// hour grid or as a timed row: an all-day event, or a timed one lasting a
// day (86400 seconds) or more.
bool				CalIsSpanningEvent(const CalLayoutEvent& event);


// The order of two keys (uid, then no recurrence id before one, then the
// recurrence id): negative, 0 or positive. Every layout breaks ties of
// equal times with it, so a result does not depend on the input order.
int					CalLayoutKeyCompare(const CalKey& a, const CalKey& b);


// One event of the day as local wall-clock minutes of the day, end
// exclusive (a segment of an event crossing midnight ends at 1440).
struct CalPackInput {
			int32			startMinute;
			int32			endMinute;
			CalKey			key;
};


// Where an event goes: its column among the columns of its cluster and the
// number of adjacent columns it spans. Its x offset is column / columns of
// the day's width and its width span / columns of it.
struct CalPackSlot {
			int32			column;
			int32			columns;
			int32			span;
			int32			cluster;		// 0, 1, ... in time order
			int32			startMinute;	// the packed interval: clipped to
			int32			endMinute;		// the day, at least 15 minutes
};


// The interval the packing uses for [start, end): clipped to [0, 1440) and
// at least kCalPackMinimumMinutes long (moved back from midnight when
// needed).
void				CalPackInterval(int32 start, int32 end,
						int32* packedStart, int32* packedEnd);

// The slots of the given events, in the order of the input. Events are
// ordered by start, longer first, then by key; a cluster is a maximal set
// of events chained by overlap; inside a cluster each event takes the
// first column whose last event has ended; then each event spans to the
// right over the adjacent columns holding no event that overlaps it.
std::vector<CalPackSlot> CalPackEvents(const std::vector<CalPackInput>& events);


#endif	// EVENT_PACKING_H
