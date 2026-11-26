/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_TIME_H
#define CAL_TIME_H


// Civil dates, wall-clock times, time zones and periods of the Calendar
// (section 3.5 of docs/design/calendar-app.md, package CA-1). Every other
// part of the application works on UTC epoch seconds (int64) and on CalDate
// values; the zone is always injected. The calendar is the proleptic
// Gregorian one, with no year 0 limit in the arithmetic (valid dates are
// the years 1 to 9999). Pure code except CalSystemZone, which asks the
// system's localtime_r for the offset (docs/spikes/calendar-time.md).


#include <String.h>
#include <SupportDefs.h>


static const int64 kCalSecondsPerDay = 86400;


// #pragma mark - CalDate


struct CalDate {
							CalDate();		// 1970-01-01
							CalDate(int32 year, int32 month, int32 day);

			int32			year;
			int32			month;			// 1 .. 12
			int32			day;			// 1 .. DaysInMonth

			bool			IsValid() const;	// years 1 .. 9999

			int64			DayNumber() const;	// days since 1970-01-01
	static	CalDate			FromDayNumber(int64 dayNumber);

			CalDate			AddDays(int64 days) const;
			CalDate			AddMonths(int32 months) const;
								// the day is cut to the last day of the
								// month reached (31 January + 1 = 28 or
								// 29 February)
			int32			Weekday() const;	// 0 Sunday .. 6 Saturday

	static	int64			DaysBetween(const CalDate& from,
								const CalDate& to);	// to - from
	static	int32			DaysInMonth(int32 year, int32 month);
								// 0 for a month outside 1 .. 12
	static	bool			IsLeapYear(int32 year);

			bool			operator==(const CalDate& other) const;
			bool			operator!=(const CalDate& other) const;
			bool			operator<(const CalDate& other) const;
			bool			operator<=(const CalDate& other) const;
			bool			operator>(const CalDate& other) const;
			bool			operator>=(const CalDate& other) const;
};


// #pragma mark - CalDateTime


struct CalDateTime {
							CalDateTime();	// 1970-01-01 00:00:00
							CalDateTime(const CalDate& date, int32 hour = 0,
								int32 minute = 0, int32 second = 0);

			CalDate			date;
			int32			hour;			// 0 .. 23
			int32			minute;			// 0 .. 59
			int32			second;			// 0 .. 59

			bool			IsValid() const;
			int32			SecondOfDay() const;

			bool			operator==(const CalDateTime& other) const;
			bool			operator!=(const CalDateTime& other) const;
			bool			operator<(const CalDateTime& other) const;
			bool			operator<=(const CalDateTime& other) const;
			bool			operator>(const CalDateTime& other) const;
			bool			operator>=(const CalDateTime& other) const;
};


// The civil fields of a UTC instant and back, with no zone at all: the
// reading of the UTC fields of an all-day event (section 3.5). The fields
// given to CalUtcSeconds may lie outside their ranges; they are added up
// (hour 24 is the next midnight).
CalDateTime			CalUtcFields(int64 utc);
int64				CalUtcSeconds(const CalDateTime& fields);


// #pragma mark - CalZone


// A time zone. ToUtc reads a local time that does not exist (the hour
// skipped when daylight time starts) with the offset before the change, and
// a local time that occurs twice (the hour repeated when it ends) as its
// first occurrence, as CalEventZones and RFC 5545 3.3.5 do. Implementations
// are immutable and may be used from several threads.
class CalZone {
public:
	virtual					~CalZone();

	virtual	CalDateTime		ToLocal(int64 utc) const = 0;
	virtual	int64			ToUtc(const CalDateTime& local) const = 0;
};


// A zone defined by its UTC offset at every instant. ToLocal adds the
// offset; ToUtc tries the offsets in effect a day before and a day after the
// local time and applies the rules above, so zones whose changes are at
// least two days apart (every zone there is) convert exactly.
class CalOffsetZone : public CalZone {
public:
	virtual	int32			OffsetAt(int64 utc) const = 0;
								// seconds east of UTC

	virtual	CalDateTime		ToLocal(int64 utc) const;
	virtual	int64			ToUtc(const CalDateTime& local) const;
};


// A constant offset, for tests and the dev option --zone +hh:mm.
class CalFixedZone : public CalOffsetZone {
public:
							CalFixedZone(int32 offsetSeconds);

	virtual	int32			OffsetAt(int64 utc) const;

private:
			int32			fOffset;
};


// The system time zone, through localtime_r (its tm_gmtoff). It follows a
// change of the system zone at once, and the TZ environment variable when
// that is set (docs/spikes/calendar-time.md).
class CalSystemZone : public CalOffsetZone {
public:
	virtual	int32			OffsetAt(int64 utc) const;
};


// A zone of the kit's CalEventZones table by name (America/Los_Angeles,
// Europe/Berlin, the Windows names, ...): the daylight zone of the tests
// and the dev option --zone <name>. ToUtc is CalEventZones::ToUtc; ToLocal is
// derived from it. Outside the years for which the kit has the zone's
// rules, and for a name the kit does not know (InitCheck
// B_NAME_NOT_FOUND, then the zone is UTC), the zone's standard offset of
// January 2026 is used.
class CalKitZone : public CalZone {
public:
							CalKitZone(const char* name);

			status_t		InitCheck() const;
			const char*		Name() const;

	virtual	CalDateTime		ToLocal(int64 utc) const;
	virtual	int64			ToUtc(const CalDateTime& local) const;

private:
			int32			_OffsetForWall(int64 wall) const;

			BString			fName;
			status_t		fStatus;
			int32			fStandardOffset;
};


// #pragma mark - Days and periods


// The UTC range [*from, *to) of the local days [first, end): from the local
// midnight that starts first to the one that starts end. One day is 23 or
// 25 hours long on a daylight-saving change.
void				CalLocalRange(const CalZone& zone, const CalDate& first,
						const CalDate& end, int64* from, int64* to);
void				CalDayRange(const CalZone& zone, const CalDate& date,
						int64* from, int64* to);

// The first and the last day an event covers (section 3.5). A timed event
// covers the local days from the one of its start to the one holding
// end - 1 second. An all-day event is never converted: its days are the
// UTC fields of start and of end - 1 day (end exclusive).
void				CalEventDays(const CalZone& zone, int64 start, int64 end,
						bool allDay, CalDate* first, CalDate* last);


enum CalPeriod {
	CAL_PERIOD_DAY = 0,
	CAL_PERIOD_WEEK,
	CAL_PERIOD_MONTH,
	CAL_PERIOD_YEAR
};


// The first day of the week holding date, for a first weekday 0 (Sunday)
// to 6 (Saturday).
CalDate				CalWeekStart(const CalDate& date, int32 firstWeekday);

// The days [*first, *end) of the period holding cursor: the day, the week
// from its first weekday, the month, the year.
void				CalPeriodDays(CalPeriod period, const CalDate& cursor,
						int32 firstWeekday, CalDate* first, CalDate* end);

// The cursor moved by steps periods (previous: -1, next: 1); a month or a
// year step keeps the day of the month where it exists, else the month's
// last day.
CalDate				CalStepPeriod(CalPeriod period, const CalDate& cursor,
						int32 steps);


#endif	// CAL_TIME_H
