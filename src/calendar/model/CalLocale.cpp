/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalLocale.h"

#include <string.h>
#include <time.h>

#include <vector>

#include <Catalog.h>
#include <DateFormat.h>
#include <Locale.h>
#include <LocaleRoster.h>
#include <TimeFormat.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "CalLocale"


namespace {


struct PatternToken {
	bool			field;
	char			letter;
	int32			start;
	int32			length;
};


// Removes spaces at both ends: ASCII white space and the no-break spaces
// U+00A0 and U+202F, which the Locale Kit writes before "AM" and "PM" and
// leaves at the end when it turns a 12 hour format into a 24 hour one
// (docs/spikes/calendar-time.md).
void
trim_spaces(BString& text)
{
	static const char* const kSpaces[] = { " ", "\t", "\xc2\xa0",
		"\xe2\x80\xaf" };
	bool trimmed = true;
	while (trimmed && text.Length() > 0) {
		trimmed = false;
		for (size_t i = 0; i < sizeof(kSpaces) / sizeof(kSpaces[0]); i++) {
			int32 length = (int32)strlen(kSpaces[i]);
			if (text.Length() >= length
				&& strcmp(text.String() + text.Length() - length,
					kSpaces[i]) == 0) {
				text.Truncate(text.Length() - length);
				trimmed = true;
			}
			if (text.Length() >= length
				&& strncmp(text.String(), kSpaces[i], length) == 0) {
				text.Remove(0, length);
				trimmed = true;
			}
		}
	}
}


bool
is_pattern_letter(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}


// Fields (runs of one ASCII letter) and literal runs (everything else,
// quoted sections and '' included) of an ICU date pattern.
std::vector<PatternToken>
tokenize_pattern(const char* pattern)
{
	std::vector<PatternToken> tokens;
	int32 length = (int32)strlen(pattern);
	int32 i = 0;
	while (i < length) {
		char c = pattern[i];
		int32 j = i;
		if (is_pattern_letter(c)) {
			while (j < length && pattern[j] == c)
				j++;
			tokens.push_back(PatternToken{ true, c, i, j - i });
			i = j;
			continue;
		}
		while (j < length) {
			if (pattern[j] == '\'') {
				// A quoted section; '' is a quote, inside or outside one.
				j++;
				while (j < length && pattern[j] != '\'')
					j++;
				if (j < length)
					j++;
				continue;
			}
			if (is_pattern_letter(pattern[j]))
				break;
			j++;
		}
		tokens.push_back(PatternToken{ false, 0, i, j - i });
		i = j;
	}
	return tokens;
}


}	// namespace


// #pragma mark - CalLocale


CalLocale::~CalLocale()
{
}


// #pragma mark - CalSystemLocale


CalSystemLocale::CalSystemLocale()
	:
	fUtc("GMT"),
	fFirstWeekday(0),
	fDayBeforeMonth(false)
{
	const BLocale* locale = BLocaleRoster::Default()->GetDefaultLocale();
	if (locale != NULL) {
		locale->GetLanguage(&fLanguage);
		locale->GetFormattingConventions(&fConventions);
	}
	_Init();
}


CalSystemLocale::CalSystemLocale(const char* language,
	const char* conventions)
	:
	fLanguage(language),
	fConventions(conventions),
	fUtc("GMT"),
	fFirstWeekday(0),
	fDayBeforeMonth(false)
{
	_Init();
}


CalSystemLocale::CalSystemLocale(const BLanguage& language,
	const BFormattingConventions& conventions)
	:
	fLanguage(language),
	fConventions(conventions),
	fUtc("GMT"),
	fFirstWeekday(0),
	fDayBeforeMonth(false)
{
	_Init();
}


int32
CalSystemLocale::FirstWeekday() const
{
	return fFirstWeekday;
}


bool
CalSystemLocale::Use24HourClock() const
{
	return fConventions.Use24HourClock();
}


bool
CalSystemLocale::DayBeforeMonth() const
{
	return fDayBeforeMonth;
}


BString
CalSystemLocale::MonthName(int32 month, CalNameWidth width) const
{
	BString name;
	if (month < 1 || month > 12)
		return name;
	BDateFormat formatter(fLanguage, fConventions);
	BDateFormatStyle style = B_FULL_DATE_FORMAT;
	if (width == CAL_NAME_ABBREVIATED)
		style = B_MEDIUM_DATE_FORMAT;
	else if (width == CAL_NAME_NARROW)
		style = B_SHORT_DATE_FORMAT;
	if (formatter.GetMonthName(month, name, style) != B_OK)
		name.Truncate(0);
	return name;
}


BString
CalSystemLocale::WeekdayName(int32 weekday, CalNameWidth width) const
{
	BString name;
	if (weekday < 0 || weekday > 6)
		return name;
	BDateFormat formatter(fLanguage, fConventions);
	BDateFormatStyle style = B_FULL_DATE_FORMAT;
	if (width == CAL_NAME_ABBREVIATED)
		style = B_MEDIUM_DATE_FORMAT;
	else if (width == CAL_NAME_NARROW)
		style = B_SHORT_DATE_FORMAT;
	// The Locale Kit counts from Monday = 1 to Sunday = 7 (BWeekday).
	int day = weekday == 0 ? (int)B_WEEKDAY_SUNDAY : (int)weekday;
	if (formatter.GetDayName(day, name, style) != B_OK)
		name.Truncate(0);
	return name;
}


BString
CalSystemLocale::FormatDate(const CalDate& date, CalDateFormat format) const
{
	BDateFormat formatter(fLanguage, fConventions);
	BDateFormatStyle style = B_LONG_DATE_FORMAT;
	switch (format) {
		case CAL_DATE_FULL:
			style = B_FULL_DATE_FORMAT;
			break;
		case CAL_DATE_LONG:
			break;
		case CAL_DATE_SHORT:
			style = B_SHORT_DATE_FORMAT;
			break;
		case CAL_DATE_DAY_MONTH:
			formatter.SetDateFormat(B_LONG_DATE_FORMAT, fDayMonthPattern);
			break;
		case CAL_DATE_MONTH_YEAR:
			formatter.SetDateFormat(B_LONG_DATE_FORMAT, fMonthYearPattern);
			break;
	}

	time_t noon = (time_t)CalUtcSeconds(CalDateTime(date, 12));
	BString text;
	if (formatter.Format(text, noon, style, &fUtc) != B_OK) {
		text.SetToFormat("%04" B_PRId32 "-%02" B_PRId32 "-%02" B_PRId32,
			date.year, date.month, date.day);
	}
	return text;
}


BString
CalSystemLocale::FormatTime(int32 hour, int32 minute) const
{
	BTimeFormat formatter(fLanguage, fConventions);
	time_t value = (time_t)CalUtcSeconds(CalDateTime(CalDate(2000, 1, 1),
		hour, minute));
	BString text;
	if (formatter.Format(text, value, B_SHORT_TIME_FORMAT, &fUtc) != B_OK)
		text.SetToFormat("%02" B_PRId32 ":%02" B_PRId32, hour, minute);
	trim_spaces(text);
	return text;
}


void
CalSystemLocale::_Init()
{
	BDateFormat formatter(fLanguage, fConventions);
	BWeekday start;
	if (formatter.GetStartOfWeek(&start) == B_OK)
		fFirstWeekday = (int32)start % 7;

	BString longPattern;
	formatter.GetDateFormat(B_LONG_DATE_FORMAT, longPattern);
	fDayMonthPattern = CalPatternWithout(longPattern.String(), 'y');
	fMonthYearPattern = CalPatternWithout(longPattern.String(), 'd');

	BDateElement* fields = NULL;
	int count = 0;
	if (formatter.GetFields(fields, count, B_LONG_DATE_FORMAT) == B_OK) {
		for (int i = 0; i < count; i++) {
			if (fields[i] == B_DATE_ELEMENT_DAY) {
				fDayBeforeMonth = true;
				break;
			}
			if (fields[i] == B_DATE_ELEMENT_MONTH)
				break;
		}
		delete[] fields;
	}
}


// #pragma mark - Titles and patterns


BString
CalPeriodTitle(const CalLocale& locale, CalPeriod period,
	const CalDate& cursor)
{
	switch (period) {
		case CAL_PERIOD_DAY:
			return locale.FormatDate(cursor, CAL_DATE_LONG);
		case CAL_PERIOD_WEEK:
		{
			CalDate first = CalWeekStart(cursor, locale.FirstWeekday());
			CalDate last = first.AddDays(6);
			BString firstText;
			if (first.year != last.year)
				firstText = locale.FormatDate(first, CAL_DATE_LONG);
			else if (first.month == last.month && locale.DayBeforeMonth())
				firstText << first.day;
			else
				firstText = locale.FormatDate(first, CAL_DATE_DAY_MONTH);
			BString title(B_TRANSLATE_COMMENT("%first% – %last%",
				"The title of a week: its first and its last day, for "
				"example \"9 – 15 November 2026\""));
			title.ReplaceFirst("%first%", firstText);
			title.ReplaceFirst("%last%", locale.FormatDate(last,
				CAL_DATE_LONG));
			return title;
		}
		case CAL_PERIOD_MONTH:
			return locale.FormatDate(cursor, CAL_DATE_MONTH_YEAR);
		case CAL_PERIOD_YEAR:
		{
			BString title;
			title << cursor.year;
			return title;
		}
	}
	return BString();
}


BString
CalPatternWithout(const char* pattern, char field)
{
	std::vector<PatternToken> tokens = tokenize_pattern(pattern);
	int32 count = (int32)tokens.size();
	int32 index = -1;
	for (int32 i = 0; i < count; i++) {
		if (tokens[i].field && tokens[i].letter == field) {
			index = i;
			break;
		}
	}
	if (index < 0)
		return BString(pattern);

	int32 previous = -1;
	for (int32 i = index - 1; i >= 0 && previous < 0; i--) {
		if (tokens[i].field)
			previous = i;
	}
	int32 next = -1;
	for (int32 i = index + 1; i < count && next < 0; i++) {
		if (tokens[i].field)
			next = i;
	}

	int32 removeFrom = index;
	int32 removeTo = count;
	if (next >= 0)
		removeTo = next;
	else if (index == count - 1 && previous >= 0)
		removeFrom = previous + 1;

	BString result;
	for (int32 i = 0; i < count; i++) {
		if (i >= removeFrom && i < removeTo)
			continue;
		result.Append(pattern + tokens[i].start, tokens[i].length);
	}
	trim_spaces(result);
	return result;
}
