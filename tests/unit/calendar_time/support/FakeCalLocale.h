/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef FAKE_CAL_LOCALE_H
#define FAKE_CAL_LOCALE_H


// A CalLocale with English names and the formats of the Locale Kit's en_US
// conventions (month first, Sunday first, 12 hour clock) or en_GB (day
// first, Monday first, 24 hour clock), for the calendar_* test areas. The
// first weekday and the clock can be chosen independently. The
// calendar_time area checks that UsLike() and GbLike() write exactly what
// CalSystemLocale("en", "en_US") and ("en", "en_GB") write on the box, so
// tests built on the fake describe the real application. Header only:
// include it from any area.


#include "../../../../src/calendar/model/CalLocale.h"


class FakeCalLocale : public CalLocale {
public:
	FakeCalLocale(bool dayBeforeMonth, int32 firstWeekday, bool use24Hour)
		:
		fDayBeforeMonth(dayBeforeMonth),
		fFirstWeekday(firstWeekday),
		fUse24Hour(use24Hour)
	{
	}

	static FakeCalLocale UsLike()
	{
		return FakeCalLocale(false, 0, false);
	}

	static FakeCalLocale GbLike()
	{
		return FakeCalLocale(true, 1, true);
	}

	virtual int32 FirstWeekday() const
	{
		return fFirstWeekday;
	}

	virtual bool Use24HourClock() const
	{
		return fUse24Hour;
	}

	virtual bool DayBeforeMonth() const
	{
		return fDayBeforeMonth;
	}

	virtual BString MonthName(int32 month, CalNameWidth width) const
	{
		static const char* const kNames[12] = { "January", "February",
			"March", "April", "May", "June", "July", "August", "September",
			"October", "November", "December" };
		if (month < 1 || month > 12)
			return BString();
		BString name(kNames[month - 1]);
		if (width == CAL_NAME_ABBREVIATED)
			name.Truncate(3);
		else if (width == CAL_NAME_NARROW)
			name.Truncate(1);
		return name;
	}

	virtual BString WeekdayName(int32 weekday, CalNameWidth width) const
	{
		static const char* const kNames[7] = { "Sunday", "Monday",
			"Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
		if (weekday < 0 || weekday > 6)
			return BString();
		BString name(kNames[weekday]);
		if (width == CAL_NAME_ABBREVIATED)
			name.Truncate(2);
		else if (width == CAL_NAME_NARROW)
			name.Truncate(1);
		return name;
	}

	virtual BString FormatDate(const CalDate& date,
		CalDateFormat format) const
	{
		BString month = MonthName(date.month, CAL_NAME_FULL);
		BString text;
		switch (format) {
			case CAL_DATE_FULL:
				text = WeekdayName(date.Weekday(), CAL_NAME_FULL);
				if (fDayBeforeMonth) {
					text << " " << date.day << " " << month << " "
						<< date.year;
				} else {
					text << ", " << month << " " << date.day << ", "
						<< date.year;
				}
				break;
			case CAL_DATE_LONG:
				if (fDayBeforeMonth)
					text << date.day << " " << month << " " << date.year;
				else
					text << month << " " << date.day << ", " << date.year;
				break;
			case CAL_DATE_SHORT:
				if (fDayBeforeMonth) {
					text.SetToFormat("%02" B_PRId32 "/%02" B_PRId32 "/%"
						B_PRId32, date.day, date.month, date.year);
				} else {
					text.SetToFormat("%" B_PRId32 "/%" B_PRId32 "/%02"
						B_PRId32, date.month, date.day, date.year % 100);
				}
				break;
			case CAL_DATE_DAY_MONTH:
				if (fDayBeforeMonth)
					text << date.day << " " << month;
				else
					text << month << " " << date.day;
				break;
			case CAL_DATE_MONTH_YEAR:
				text << month << " " << date.year;
				break;
		}
		return text;
	}

	virtual BString FormatTime(int32 hour, int32 minute) const
	{
		BString text;
		if (fUse24Hour) {
			text.SetToFormat("%02" B_PRId32 ":%02" B_PRId32, hour, minute);
		} else {
			// The Locale Kit writes U+202F (narrow no-break space) before
			// the AM/PM marker.
			int32 shown = hour % 12 == 0 ? 12 : hour % 12;
			text.SetToFormat("%" B_PRId32 ":%02" B_PRId32 "\xe2\x80\xaf%s",
				shown, minute, hour < 12 ? "AM" : "PM");
		}
		return text;
	}

private:
	bool	fDayBeforeMonth;
	int32	fFirstWeekday;
	bool	fUse24Hour;
};


#endif	// FAKE_CAL_LOCALE_H
