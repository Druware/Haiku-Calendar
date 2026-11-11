/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_TIME_H
#define CAL_TIME_H


// Civil dates, wall-clock times and the injected time zone (section 3.5).
// All logic works on UTC int64 seconds and civil CalDates.
// Stub of package CA-0: CA-1 replaces this file and keeps the names and
// signatures below (docs/design/calendar-app.md sections 3 to 6).
// Nothing here has a body yet; no code calls it.


#include <SupportDefs.h>


struct CalDate {
	int32		year;
	int32		month;		// 1-12
	int32		day;		// 1-31
	// Civil arithmetic (AddDays, DaysBetween, Weekday, DaysInMonth,
	// ordering) is defined by CA-1.
};


struct CalDateTime {
	CalDate		date;
	int32		hour;
	int32		minute;
	int32		second;
};


class CalZone {
public:
	virtual						~CalZone();

	virtual	CalDateTime			ToLocal(int64 utc) const = 0;
	// A skipped hour reads with the offset before the change, a repeated
	// one is the first occurrence.
	virtual	int64				ToUtc(const CalDateTime& local) const = 0;
};


// The system zone (localtime_r and mktime, or BTimeZone; CA-1 spike).
class CalSystemZone : public CalZone {
public:
	virtual	CalDateTime			ToLocal(int64 utc) const;
	virtual	int64				ToUtc(const CalDateTime& local) const;
};


#endif	// CAL_TIME_H
