/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalMove.h"

#include "CalEvent.h"


namespace {


const int64 kMinutesPerDay = 1440;


int64
snap_floor_div(int64 value, int64 divisor)
{
	int64 quotient = value / divisor;
	if ((value % divisor) != 0 && ((value < 0) != (divisor < 0)))
		quotient--;
	return quotient;
}


// Wall-clock seconds: the local fields counted as if they were UTC, so
// that adding days or minutes keeps the local time of day.
int64
wall_of(const CalZone& zone, int64 utc)
{
	return CalUtcSeconds(zone.ToLocal(utc));
}


int64
utc_of_wall(const CalZone& zone, int64 wall)
{
	return zone.ToUtc(CalUtcFields(wall));
}


// The snapped grid position of point in wall-clock minutes since
// 1970-01-01.
int64
grid_minute(const CalMovePoint& point, int32 snapMinutes)
{
	return point.day.DayNumber() * kMinutesPerDay
		+ CalMove::Snap(point.minute, snapMinutes);
}


// The UTC instant of the snapped pointer time of point.
int64
pointer_utc(const CalMovePoint& point, int32 snapMinutes, const CalZone& zone)
{
	return utc_of_wall(zone, grid_minute(point, snapMinutes) * 60);
}


// A timed event as an all-day event over the local days it covers, moved
// by days.
CalMoveTimes
as_all_day(const CalMoveTimes& event, int64 days, const CalZone& zone)
{
	CalDate first;
	CalDate last;
	CalEventDays(zone, event.start, event.end, false, &first, &last);
	return CalMoveTimes(CalUtcSeconds(CalDateTime(first.AddDays(days))),
		CalUtcSeconds(CalDateTime(last.AddDays(days + 1))), true);
}


}	// namespace


// #pragma mark - CalMovePoint


CalMovePoint::CalMovePoint()
	:
	minute(0),
	allDayBand(false)
{
}


CalMovePoint::CalMovePoint(const CalDate& day, int32 minute)
	:
	day(day),
	minute(minute),
	allDayBand(false)
{
}


/*static*/ CalMovePoint
CalMovePoint::AllDay(const CalDate& day)
{
	CalMovePoint point(day, 0);
	point.allDayBand = true;
	return point;
}


// #pragma mark - CalMoveTimes


CalMoveTimes::CalMoveTimes()
	:
	start(0),
	end(0),
	allDay(false)
{
}


CalMoveTimes::CalMoveTimes(int64 start, int64 end, bool allDay)
	:
	start(start),
	end(end),
	allDay(allDay)
{
}


/*static*/ CalMoveTimes
CalMoveTimes::Of(const CalEvent& event)
{
	return CalMoveTimes(event.start, event.end, event.allDay);
}


bool
CalMoveTimes::operator==(const CalMoveTimes& other) const
{
	return start == other.start && end == other.end && allDay == other.allDay;
}


// #pragma mark - CalMove


/*static*/ status_t
CalMove::Drag(const CalMoveTimes& event, CalMoveMode mode,
	const CalMovePoint& from, const CalMovePoint& to, int32 snapMinutes,
	const CalZone& zone, CalMoveTimes* result)
{
	if (result == NULL || snapMinutes < 1 || event.end < event.start)
		return B_BAD_VALUE;
	int64 duration = event.end - event.start;

	if (mode != CAL_MOVE_BODY) {
		if (event.allDay)
			return B_BAD_VALUE;
		if (to.allDayBand) {
			*result = event;
			return B_OK;
		}
		int64 pointer = pointer_utc(to, snapMinutes, zone);
		int64 minimum = kCalMoveMinimumMinutes * 60;
		if (mode == CAL_MOVE_END) {
			*result = CalMoveTimes(event.start,
				pointer > event.start + minimum ? pointer
					: event.start + minimum, false);
		} else {
			*result = CalMoveTimes(pointer < event.end - minimum ? pointer
				: event.end - minimum, event.end, false);
		}
		return B_OK;
	}

	int64 days = CalDate::DaysBetween(from.day, to.day);
	if (to.allDayBand) {
		if (event.allDay || from.allDayBand)
			return MoveByDays(event, days, zone, result);
		// A timed event dropped in the band becomes all-day.
		*result = as_all_day(event, days, zone);
		return B_OK;
	}
	if (event.allDay) {
		// An all-day event dropped in the grid: one hour at the pointer.
		int64 start = pointer_utc(to, snapMinutes, zone);
		*result = CalMoveTimes(start, start + 3600, false);
		return B_OK;
	}
	if (from.allDayBand) {
		// A long timed event taken from the band: it starts at the pointer.
		int64 start = pointer_utc(to, snapMinutes, zone);
		*result = CalMoveTimes(start, start + duration, false);
		return B_OK;
	}
	int64 minutes = grid_minute(to, snapMinutes)
		- grid_minute(from, snapMinutes);
	int64 start = utc_of_wall(zone, wall_of(zone, event.start) + minutes * 60);
	*result = CalMoveTimes(start, start + duration, false);
	return B_OK;
}


/*static*/ status_t
CalMove::MoveByDays(const CalMoveTimes& event, int32 days,
	const CalZone& zone, CalMoveTimes* result)
{
	if (result == NULL || event.end < event.start)
		return B_BAD_VALUE;
	if (event.allDay) {
		*result = CalMoveTimes(event.start + days * kCalSecondsPerDay,
			event.end + days * kCalSecondsPerDay, true);
		return B_OK;
	}
	int64 start = utc_of_wall(zone,
		wall_of(zone, event.start) + days * kCalSecondsPerDay);
	*result = CalMoveTimes(start, start + (event.end - event.start), false);
	return B_OK;
}


/*static*/ int32
CalMove::Snap(int32 minute, int32 snapMinutes)
{
	if (snapMinutes <= 1)
		return minute;
	return (int32)(snap_floor_div((int64)minute + snapMinutes / 2, snapMinutes)
		* snapMinutes);
}
