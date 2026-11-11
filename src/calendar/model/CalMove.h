/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_MOVE_H
#define CAL_MOVE_H


// The maths of moving and resizing an event by drag (section 4.6 of
// docs/design/calendar-app.md, package CA-4). UI-free: the view maps its
// pointer positions with the layout's hit-testing (CA-3) to a CalMovePoint,
// a day and a wall-clock minute of the hour grid or a day of the all-day
// band (or a month cell), and CalMove gives the new times.
//
// Rules. Pointer minutes are snapped to snapMinutes (15; 1 with Shift).
// A move shifts the event by the snapped distance between the press and the
// pointer, in days and wall-clock minutes: a timed event keeps its local
// time of day across days and daylight changes and keeps its elapsed
// duration (section 3.5); an all-day event moves by whole days and is
// never converted. A drop of a timed event in the all-day band makes it an
// all-day event over the days it covered, moved by the days the pointer
// moved; a drop of an all-day event in the grid makes it a timed event of
// one hour starting at the snapped pointer time. A resize sets the start or
// the end to the snapped pointer time (another day in the week view too)
// and keeps at least 15 minutes; all-day events are not resized. No result
// has a negative duration.


#include <SupportDefs.h>

#include "CalTime.h"


struct CalEvent;


enum CalMoveMode {
	CAL_MOVE_BODY = 0,		// the whole event
	CAL_MOVE_START,			// the top edge
	CAL_MOVE_END			// the bottom edge
};


static const int32 kCalMoveSnapMinutes = 15;
static const int32 kCalMoveMinimumMinutes = 15;


// A pointer position: a day, and the wall-clock minute of that day in the
// hour grid (0 .. 1440) unless it is in the all-day band (or a month cell).
struct CalMovePoint {
							CalMovePoint();
							CalMovePoint(const CalDate& day, int32 minute);
	static	CalMovePoint	AllDay(const CalDate& day);

			CalDate			day;
			int32			minute;
			bool			allDayBand;
};


// An event's times: UTC epoch seconds; all-day: UTC midnights, end
// exclusive (as CalEvent has them).
struct CalMoveTimes {
							CalMoveTimes();
							CalMoveTimes(int64 start, int64 end, bool allDay);
	static	CalMoveTimes	Of(const CalEvent& event);

			int64			start;
			int64			end;
			bool			allDay;

			bool			operator==(const CalMoveTimes& other) const;
};


class CalMove {
public:
	// The times of event dragged in mode from the press at from to the
	// pointer at to. B_BAD_VALUE for a snap below 1, an end before the
	// start, or a resize of an all-day event; a resize with the pointer in
	// the all-day band leaves the times as they are.
	static	status_t		Drag(const CalMoveTimes& event, CalMoveMode mode,
								const CalMovePoint& from,
								const CalMovePoint& to, int32 snapMinutes,
								const CalZone& zone, CalMoveTimes* result);

	// The month view: event moved by whole days, keeping its time of day
	// and duration. B_BAD_VALUE for an end before the start.
	static	status_t		MoveByDays(const CalMoveTimes& event, int32 days,
								const CalZone& zone, CalMoveTimes* result);

	// minute rounded to the nearest multiple of snapMinutes (halves up).
	static	int32			Snap(int32 minute, int32 snapMinutes);
};


#endif	// CAL_MOVE_H
