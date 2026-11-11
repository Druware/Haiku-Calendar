/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_LOCALE_H
#define CAL_LOCALE_H


// Dates and times as the user's locale writes them (sections 2.1, 3.5 and
// 5.8 of docs/design/calendar-app.md, package CA-1). Month and weekday
// names, date and time formats, the first weekday and the 12 or 24 hour
// clock come from the Locale Kit behind the small CalLocale interface, so
// that tests inject a fake; they are not catalog strings. What the Locale
// Kit offers at this Haiku revision and what it does not is recorded in
// docs/spikes/calendar-time.md.


#include <FormattingConventions.h>
#include <Language.h>
#include <String.h>
#include <TimeZone.h>

#include "CalTime.h"


enum CalNameWidth {
	CAL_NAME_FULL = 0,			// "November", "Tuesday"
	CAL_NAME_ABBREVIATED,		// "Nov", "Tu"
	CAL_NAME_NARROW				// "N", "T"
};


enum CalDateFormat {
	CAL_DATE_FULL = 0,			// "Tuesday, November 10, 2026"
	CAL_DATE_LONG,				// "November 10, 2026", "10 November 2026"
	CAL_DATE_SHORT,				// "11/10/26", "10/11/2026"
	CAL_DATE_DAY_MONTH,			// "November 10", "10 November"
	CAL_DATE_MONTH_YEAR			// "November 2026"
};


// Implementations are immutable and may be used from several threads.
class CalLocale {
public:
	virtual					~CalLocale();

	virtual	int32			FirstWeekday() const = 0;	// 0 Sunday .. 6 Saturday
	virtual	bool			Use24HourClock() const = 0;
	virtual	bool			DayBeforeMonth() const = 0;
								// the long date names the day first
	virtual	BString			MonthName(int32 month,
								CalNameWidth width) const = 0;
								// month 1 .. 12; "" outside
	virtual	BString			WeekdayName(int32 weekday,
								CalNameWidth width) const = 0;
								// weekday 0 Sunday .. 6; "" outside
	virtual	BString			FormatDate(const CalDate& date,
								CalDateFormat format) const = 0;
	virtual	BString			FormatTime(int32 hour, int32 minute) const = 0;
								// the short time format: "1:05 PM", "13:05"
};


// The Locale Kit. The default constructor takes the user's language and
// formatting conventions (with the user's 12 or 24 hour choice) at the time
// it runs (a B_LOCALE_CHANGED message asks for a new object); the others
// name them, for tests. Dates are formatted as civil dates (the noon of the
// day in UTC, formatted in GMT), so no zone can shift them. Times keep the
// Locale Kit's narrow no-break space before "AM" and "PM".
class CalSystemLocale : public CalLocale {
public:
							CalSystemLocale();
							CalSystemLocale(const char* language,
								const char* conventions);
							CalSystemLocale(const BLanguage& language,
								const BFormattingConventions& conventions);

	virtual	int32			FirstWeekday() const;
	virtual	bool			Use24HourClock() const;
	virtual	bool			DayBeforeMonth() const;
	virtual	BString			MonthName(int32 month,
								CalNameWidth width) const;
	virtual	BString			WeekdayName(int32 weekday,
								CalNameWidth width) const;
	virtual	BString			FormatDate(const CalDate& date,
								CalDateFormat format) const;
	virtual	BString			FormatTime(int32 hour, int32 minute) const;

private:
			void			_Init();

			BLanguage		fLanguage;
			BFormattingConventions fConventions;
			BTimeZone		fUtc;
			int32			fFirstWeekday;
			bool			fDayBeforeMonth;
			BString			fDayMonthPattern;
			BString			fMonthYearPattern;
};


// The title of the period a view shows (section 2.1): the long date for a
// day ("10 November 2026"), the first and last day for a week ("9 – 15
// November 2026", "October 26 – November 1, 2026"), the month and year for
// a month ("November 2026") and the year number for a year.
BString				CalPeriodTitle(const CalLocale& locale, CalPeriod period,
						const CalDate& cursor);

// An ICU date pattern with one field removed: the field (every pattern
// letter field, "d" or "y" for example) and the literal text that joins it
// to the field after it, or, for the last field, its trailing literal text
// or else the text joining it to the field before it; spaces at both ends
// are trimmed. Quoted literals are kept as written. "MMMM d, y" without "y"
// is "MMMM d", "d. MMMM y" without "d" is "MMMM y", "y年M月d日" without "d" is
// "y年M月". A pattern without the field is returned unchanged.
BString				CalPatternWithout(const char* pattern, char field);


#endif	// CAL_LOCALE_H
