/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalMove (section 4.6 of docs/design/calendar-app.md, area calendar_edit):
// snapping, moves inside a day and across days, across a daylight change
// (local time of day kept), resizing with the minimum duration, into and
// out of the all-day band, the month view's day moves keeping time of day,
// and the refusals.


#include "UnitTest.h"

#include "../../../src/calendar/model/CalEvent.h"
#include "../../../src/calendar/model/CalMove.h"
#include "../../../src/calendar/model/CalTime.h"


namespace {


const CalDate kDay(2026, 11, 10);


int64
utc(int32 year, int32 month, int32 day, int32 hour = 0, int32 minute = 0)
{
	return CalUtcSeconds(CalDateTime(CalDate(year, month, day), hour, minute));
}


// A local wall-clock time in zone.
int64
local(const CalZone& zone, int32 year, int32 month, int32 day,
	int32 hour = 0, int32 minute = 0)
{
	return zone.ToUtc(CalDateTime(CalDate(year, month, day), hour, minute));
}


CalMovePoint
at(const CalDate& day, int32 hour, int32 minute = 0)
{
	return CalMovePoint(day, hour * 60 + minute);
}


bool
drag(const CalMoveTimes& event, CalMoveMode mode, const CalMovePoint& from,
	const CalMovePoint& to, const CalZone& zone, CalMoveTimes* result,
	int32 snap = kCalMoveSnapMinutes)
{
	return CalMove::Drag(event, mode, from, to, snap, zone, result) == B_OK;
}


}	// namespace


TEST(MoveSnap)
{
	CHECK_EQ(CalMove::Snap(0, 15), (int32)0);
	CHECK_EQ(CalMove::Snap(7, 15), (int32)0);
	CHECK_EQ(CalMove::Snap(8, 15), (int32)15);
	CHECK_EQ(CalMove::Snap(22, 15), (int32)15);
	CHECK_EQ(CalMove::Snap(23, 15), (int32)30);
	CHECK_EQ(CalMove::Snap(1439, 15), (int32)1440);
	CHECK_EQ(CalMove::Snap(-7, 15), (int32)0);
	CHECK_EQ(CalMove::Snap(-8, 15), (int32)-15);
	CHECK_EQ(CalMove::Snap(37, 1), (int32)37);
	CHECK_EQ(CalMove::Snap(5, 10), (int32)10);
}


TEST(MoveInsideAndAcrossDays)
{
	CalFixedZone zone(3600);
	CalMoveTimes event(local(zone, 2026, 11, 10, 9),
		local(zone, 2026, 11, 10, 10), false);
	CalMoveTimes result;

	// Pressed at 09:10 (09:15 snapped), released at 10:40 (10:45): 90
	// minutes later.
	CHECK(drag(event, CAL_MOVE_BODY, at(kDay, 9, 10), at(kDay, 10, 40), zone,
		&result));
	CHECK(result == CalMoveTimes(local(zone, 2026, 11, 10, 10, 30),
		local(zone, 2026, 11, 10, 11, 30), false));

	// The pointer back where it was pressed: no change.
	CHECK(drag(event, CAL_MOVE_BODY, at(kDay, 9, 10), at(kDay, 9, 12), zone,
		&result));
	CHECK(result == event);

	// An event off the grid keeps its offset.
	CalMoveTimes odd(local(zone, 2026, 11, 10, 9, 7),
		local(zone, 2026, 11, 10, 9, 37), false);
	CHECK(drag(odd, CAL_MOVE_BODY, at(kDay, 9, 15), at(kDay, 9, 30), zone,
		&result));
	CHECK(result == CalMoveTimes(local(zone, 2026, 11, 10, 9, 22),
		local(zone, 2026, 11, 10, 9, 52), false));

	// Snapping off (Shift): one minute steps.
	CHECK(drag(event, CAL_MOVE_BODY, at(kDay, 9, 10), at(kDay, 9, 17), zone,
		&result, 1));
	CHECK(result == CalMoveTimes(local(zone, 2026, 11, 10, 9, 7),
		local(zone, 2026, 11, 10, 10, 7), false));

	// Two days later at the same height (the week view), and over midnight.
	CHECK(drag(event, CAL_MOVE_BODY, at(kDay, 9, 30),
		at(kDay.AddDays(2), 9, 30), zone, &result));
	CHECK(result == CalMoveTimes(local(zone, 2026, 11, 12, 9),
		local(zone, 2026, 11, 12, 10), false));
	CHECK(drag(event, CAL_MOVE_BODY, at(kDay, 9), at(kDay, 23, 30), zone,
		&result));
	CHECK(result == CalMoveTimes(local(zone, 2026, 11, 10, 23, 30),
		local(zone, 2026, 11, 11, 0, 30), false));
	CHECK(drag(event, CAL_MOVE_BODY, at(kDay, 9), at(kDay.AddDays(-1), 9),
		zone, &result));
	CHECK(result == CalMoveTimes(local(zone, 2026, 11, 9, 9),
		local(zone, 2026, 11, 9, 10), false));

	// A CalEvent's times.
	CalEvent chip;
	chip.start = event.start;
	chip.end = event.end;
	chip.allDay = false;
	CHECK(CalMoveTimes::Of(chip) == event);
}


// Daylight time ends on 2026-11-01 in Los Angeles and on 2026-10-25 in
// Berlin: a move by a day keeps 09:00 at 09:00 and the hour of duration.
TEST(MoveAcrossDaylightChange)
{
	CalKitZone losAngeles("America/Los_Angeles");
	CHECK_STATUS(losAngeles.InitCheck(), B_OK);
	CalMoveTimes event(utc(2026, 10, 31, 16), utc(2026, 10, 31, 17), false);
	CHECK_EQ(losAngeles.ToLocal(event.start).hour, (int32)9);
	CalMoveTimes result;
	CHECK(drag(event, CAL_MOVE_BODY, at(CalDate(2026, 10, 31), 9),
		at(CalDate(2026, 11, 1), 9), losAngeles, &result));
	CHECK(result == CalMoveTimes(utc(2026, 11, 1, 17), utc(2026, 11, 1, 18),
		false));
	CHECK_STATUS(CalMove::MoveByDays(event, 1, losAngeles, &result), B_OK);
	CHECK(result == CalMoveTimes(utc(2026, 11, 1, 17), utc(2026, 11, 1, 18),
		false));

	CalKitZone berlin("Europe/Berlin");
	CHECK_STATUS(berlin.InitCheck(), B_OK);
	// 09:00 CEST is 07:00Z; 09:00 CET the next day is 08:00Z.
	CalMoveTimes summer(utc(2026, 10, 24, 7), utc(2026, 10, 24, 8), false);
	CHECK_STATUS(CalMove::MoveByDays(summer, 1, berlin, &result), B_OK);
	CHECK(result == CalMoveTimes(utc(2026, 10, 25, 8), utc(2026, 10, 25, 9),
		false));
	// And back.
	CHECK_STATUS(CalMove::MoveByDays(result, -1, berlin, &result), B_OK);
	CHECK(result == summer);
}


TEST(MoveResize)
{
	CalFixedZone zone(0);
	CalMoveTimes event(utc(2026, 11, 10, 9), utc(2026, 11, 10, 10), false);
	CalMoveTimes result;

	// The bottom edge to 11:07, snapped to 11:00.
	CHECK(drag(event, CAL_MOVE_END, at(kDay, 10), at(kDay, 11, 7), zone,
		&result));
	CHECK(result == CalMoveTimes(utc(2026, 11, 10, 9), utc(2026, 11, 10, 11),
		false));
	// Above the start: the minimum of 15 minutes.
	CHECK(drag(event, CAL_MOVE_END, at(kDay, 10), at(kDay, 8), zone,
		&result));
	CHECK(result == CalMoveTimes(utc(2026, 11, 10, 9),
		utc(2026, 11, 10, 9, 15), false));
	// Into the next day (the week view), to its midnight.
	CHECK(drag(event, CAL_MOVE_END, at(kDay, 10), at(kDay.AddDays(1), 1),
		zone, &result));
	CHECK(result == CalMoveTimes(utc(2026, 11, 10, 9), utc(2026, 11, 11, 1),
		false));
	CHECK(drag(event, CAL_MOVE_END, at(kDay, 10), CalMovePoint(kDay, 1440),
		zone, &result));
	CHECK(result == CalMoveTimes(utc(2026, 11, 10, 9), utc(2026, 11, 11),
		false));

	// The top edge to 08:50, snapped to 08:45; below the end: 15 minutes.
	CHECK(drag(event, CAL_MOVE_START, at(kDay, 9), at(kDay, 8, 50), zone,
		&result));
	CHECK(result == CalMoveTimes(utc(2026, 11, 10, 8, 45),
		utc(2026, 11, 10, 10), false));
	CHECK(drag(event, CAL_MOVE_START, at(kDay, 9), at(kDay, 12), zone,
		&result));
	CHECK(result == CalMoveTimes(utc(2026, 11, 10, 9, 45),
		utc(2026, 11, 10, 10), false));

	// A zero-length event resized by its top edge to its own time: 15
	// minutes, never negative.
	CalMoveTimes point(utc(2026, 11, 10, 9), utc(2026, 11, 10, 9), false);
	CHECK(drag(point, CAL_MOVE_START, at(kDay, 9), at(kDay, 9), zone,
		&result));
	CHECK(result == CalMoveTimes(utc(2026, 11, 10, 8, 45),
		utc(2026, 11, 10, 9), false));
	CHECK(result.end - result.start >= 0);

	// The pointer in the band: no change; an all-day event: refused.
	CHECK(drag(event, CAL_MOVE_END, at(kDay, 10), CalMovePoint::AllDay(kDay),
		zone, &result));
	CHECK(result == event);
	CalMoveTimes allDay(utc(2026, 11, 10), utc(2026, 11, 11), true);
	CHECK_STATUS(CalMove::Drag(allDay, CAL_MOVE_END,
		CalMovePoint::AllDay(kDay), at(kDay, 12), kCalMoveSnapMinutes, zone,
		&result), B_BAD_VALUE);
}


TEST(MoveIntoAndOutOfAllDayBand)
{
	// Eight hours west of UTC: all-day days never shift.
	CalFixedZone zone(-8 * 3600);
	CalMoveTimes event(local(zone, 2026, 11, 10, 9),
		local(zone, 2026, 11, 10, 10), false);
	CalMoveTimes result;

	// Timed into the band, one day to the right: all-day on the 11th.
	CHECK(drag(event, CAL_MOVE_BODY, at(kDay, 9),
		CalMovePoint::AllDay(kDay.AddDays(1)), zone, &result));
	CHECK(result == CalMoveTimes(utc(2026, 11, 11), utc(2026, 11, 12), true));
	// An event over midnight covers two days.
	CalMoveTimes late(local(zone, 2026, 11, 10, 23),
		local(zone, 2026, 11, 11, 1), false);
	CHECK(drag(late, CAL_MOVE_BODY, at(kDay, 23), CalMovePoint::AllDay(kDay),
		zone, &result));
	CHECK(result == CalMoveTimes(utc(2026, 11, 10), utc(2026, 11, 12), true));

	// All-day out of the band into the grid: one hour at the pointer.
	CalMoveTimes allDay(utc(2026, 11, 10), utc(2026, 11, 12), true);
	CHECK(drag(allDay, CAL_MOVE_BODY, CalMovePoint::AllDay(kDay),
		at(kDay.AddDays(1), 14, 5), zone, &result));
	CHECK(result == CalMoveTimes(local(zone, 2026, 11, 11, 14),
		local(zone, 2026, 11, 11, 15), false));

	// All-day inside the band: whole days, span kept.
	CHECK(drag(allDay, CAL_MOVE_BODY, CalMovePoint::AllDay(kDay),
		CalMovePoint::AllDay(kDay.AddDays(3)), zone, &result));
	CHECK(result == CalMoveTimes(utc(2026, 11, 13), utc(2026, 11, 15), true));

	// A long timed event drawn in the band stays timed: inside the band it
	// moves by days, into the grid it starts at the pointer.
	CalMoveTimes trip(local(zone, 2026, 11, 10, 18),
		local(zone, 2026, 11, 12, 8), false);
	CHECK(drag(trip, CAL_MOVE_BODY, CalMovePoint::AllDay(kDay),
		CalMovePoint::AllDay(kDay.AddDays(2)), zone, &result));
	CHECK(result == CalMoveTimes(local(zone, 2026, 11, 12, 18),
		local(zone, 2026, 11, 14, 8), false));
	CHECK(drag(trip, CAL_MOVE_BODY, CalMovePoint::AllDay(kDay),
		at(kDay, 12), zone, &result));
	CHECK(result == CalMoveTimes(local(zone, 2026, 11, 10, 12),
		local(zone, 2026, 11, 12, 2), false));
}


TEST(MoveByDaysForMonthView)
{
	CalFixedZone zone(5 * 3600);
	CalMoveTimes event(local(zone, 2026, 11, 10, 9, 30),
		local(zone, 2026, 11, 10, 11), false);
	CalMoveTimes result;
	CHECK_STATUS(CalMove::MoveByDays(event, 7, zone, &result), B_OK);
	CHECK(result == CalMoveTimes(local(zone, 2026, 11, 17, 9, 30),
		local(zone, 2026, 11, 17, 11), false));
	CHECK_STATUS(CalMove::MoveByDays(event, -12, zone, &result), B_OK);
	CHECK(result == CalMoveTimes(local(zone, 2026, 10, 29, 9, 30),
		local(zone, 2026, 10, 29, 11), false));

	CalMoveTimes allDay(utc(2026, 11, 30), utc(2026, 12, 2), true);
	CHECK_STATUS(CalMove::MoveByDays(allDay, 2, zone, &result), B_OK);
	CHECK(result == CalMoveTimes(utc(2026, 12, 2), utc(2026, 12, 4), true));
}


TEST(MoveRefusals)
{
	CalFixedZone zone(0);
	CalMoveTimes backwards(utc(2026, 11, 10, 10), utc(2026, 11, 10, 9),
		false);
	CalMoveTimes event(utc(2026, 11, 10, 9), utc(2026, 11, 10, 10), false);
	CalMoveTimes result;
	CHECK_STATUS(CalMove::Drag(backwards, CAL_MOVE_BODY, at(kDay, 9),
		at(kDay, 10), kCalMoveSnapMinutes, zone, &result), B_BAD_VALUE);
	CHECK_STATUS(CalMove::Drag(event, CAL_MOVE_BODY, at(kDay, 9),
		at(kDay, 10), 0, zone, &result), B_BAD_VALUE);
	CHECK_STATUS(CalMove::Drag(event, CAL_MOVE_BODY, at(kDay, 9),
		at(kDay, 10), kCalMoveSnapMinutes, zone, NULL), B_BAD_VALUE);
	CHECK_STATUS(CalMove::MoveByDays(backwards, 1, zone, &result),
		B_BAD_VALUE);
}
