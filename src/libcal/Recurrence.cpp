/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include <HaikuCalendar/Recurrence.h>

#include <stdint.h>
#include <strings.h>

#include <algorithm>
#include <set>
#include <string>

#include <HaikuCalendar/EventAttributes.h>


namespace {


const int64 kDay = 86400;
// A zone's offset is below this, so a wall-clock time this far from a
// bound is on the same side of it in UTC.
const int64 kSlack = 2 * kDay;

enum { kDaily, kWeekly, kMonthly, kYearly };

// The steps a period costs: the days it can examine.
const int64 kPeriodSteps[] = { 1, 7, 31, 366 };


struct Rule {
	int32			freq = kDaily;
	int64			interval = 1;
	bool			hasCount = false;
	int64			count = 0;
	bool			hasUntil = false;
	CalICalDateTime	until;
	uint32			months = 0;			// bit m for month m
	std::vector<int32> monthDays;		// -31 .. -1, 1 .. 31
	std::vector<std::pair<int32, int32> > days;	// (ordinal or 0, weekday)
	int32			wkst = 0;			// 0 = MO .. 6 = SU
};


// DTSTART, as the walk needs it.
struct Start {
	CalICalDateTime	value;
	int64			day = 0;			// days since 1970-01-01
	int64			timeOfDay = 0;		// seconds
	int32			weekday = 0;
	int64			weekStart = 0;		// the day its week (WKST) starts
	int64			monthIndex = 0;		// year * 12 + month - 1
};


int64
floor_div(int64 a, int64 b)
{
	int64 q = a / b;
	return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
}


// Proleptic Gregorian days since 1970-01-01 (H. Hinnant's algorithm).
int64
days_from_civil(int64 y, int64 m, int64 d)
{
	y -= m <= 2;
	int64 era = floor_div(y, 400);
	int64 yoe = y - era * 400;
	int64 doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	int64 doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}


void
civil_from_days(int64 z, int32* y, int32* m, int32* d)
{
	z += 719468;
	int64 era = floor_div(z, 146097);
	int64 doe = z - era * 146097;
	int64 yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	int64 doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	int64 mp = (5 * doy + 2) / 153;
	*d = (int32)(doy - (153 * mp + 2) / 5 + 1);
	*m = (int32)(mp < 10 ? mp + 3 : mp - 9);
	*y = (int32)(yoe + era * 400 + (*m <= 2));
}


// 0 = Monday .. 6 = Sunday; 1970-01-01 was a Thursday.
int32
weekday(int64 day)
{
	return (int32)((day % 7 + 7 + 3) % 7);
}


bool
is_leap(int64 y)
{
	return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}


int32
days_in_month(int64 y, int32 m)
{
	static const int32 kDays[] = {
		31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
	};
	return m == 2 && is_leap(y) ? 29 : kDays[m - 1];
}


std::vector<std::string>
split(const std::string& text, char separator)
{
	std::vector<std::string> parts;
	size_t from = 0;
	while (true) {
		size_t at = text.find(separator, from);
		parts.push_back(text.substr(from, at - from));
		if (at == std::string::npos)
			return parts;
		from = at + 1;
	}
}


bool
parse_number(const std::string& text, bool sign, int64 min, int64 max,
	int64* value)
{
	size_t at = 0;
	bool negative = false;
	if (sign && at < text.size() && (text[at] == '+' || text[at] == '-'))
		negative = text[at++] == '-';
	if (at == text.size() || text.size() - at > 10)
		return false;
	int64 result = 0;
	for (; at < text.size(); at++) {
		if (text[at] < '0' || text[at] > '9')
			return false;
		result = result * 10 + (text[at] - '0');
	}
	if (negative)
		result = -result;
	if (result < min || result > max)
		return false;
	*value = result;
	return true;
}


int32
weekday_code(const std::string& text)
{
	static const char* const kCodes[] = {
		"MO", "TU", "WE", "TH", "FR", "SA", "SU"
	};
	for (int32 i = 0; i < 7; i++) {
		if (text == kCodes[i])
			return i;
	}
	return -1;
}


status_t
refuse(BString* error, status_t status, const char* text,
	const std::string& detail = "")
{
	*error = text;
	if (!detail.empty())
		*error << " (" << detail.c_str() << ")";
	return status;
}


status_t
parse_rule(const BString& value, Rule* rule, BString* error)
{
	BString upper(value);
	upper.ToUpper();
	std::set<std::string> seen;
	bool hasFreq = false;
	std::vector<std::string> parts
		= split(std::string(upper.String(), upper.Length()), ';');
	for (size_t i = 0; i < parts.size(); i++) {
		size_t equals = parts[i].find('=');
		if (equals == std::string::npos || equals == 0)
			return refuse(error, B_BAD_DATA, "bad RRULE part", parts[i]);
		std::string name = parts[i].substr(0, equals);
		std::string text = parts[i].substr(equals + 1);
		if (!seen.insert(name).second)
			return refuse(error, B_BAD_DATA, "repeated RRULE part", name);
		int64 number;
		if (name == "FREQ") {
			static const char* const kFreqs[] = {
				"DAILY", "WEEKLY", "MONTHLY", "YEARLY"
			};
			hasFreq = false;
			for (int32 k = 0; k < 4; k++) {
				if (text == kFreqs[k]) {
					rule->freq = k;
					hasFreq = true;
				}
			}
			if (!hasFreq) {
				return refuse(error, text == "SECONDLY" || text == "MINUTELY"
						|| text == "HOURLY" ? B_NOT_SUPPORTED : B_BAD_DATA,
					"the repeat frequency is not supported", text);
			}
		} else if (name == "INTERVAL") {
			if (!parse_number(text, false, 1, INT32_MAX, &rule->interval))
				return refuse(error, B_BAD_DATA, "bad INTERVAL", text);
		} else if (name == "COUNT") {
			if (!parse_number(text, false, 1, INT32_MAX, &rule->count))
				return refuse(error, B_BAD_DATA, "bad COUNT", text);
			rule->hasCount = true;
		} else if (name == "UNTIL") {
			if (CalICalendar::ParseDateTimeValue(text.c_str(), &rule->until)
					!= B_OK)
				return refuse(error, B_BAD_DATA, "bad UNTIL", text);
			rule->hasUntil = true;
		} else if (name == "BYMONTH") {
			std::vector<std::string> items = split(text, ',');
			for (size_t k = 0; k < items.size(); k++) {
				if (!parse_number(items[k], false, 1, 12, &number))
					return refuse(error, B_BAD_DATA, "bad BYMONTH", text);
				rule->months |= 1u << number;
			}
		} else if (name == "BYMONTHDAY") {
			std::vector<std::string> items = split(text, ',');
			for (size_t k = 0; k < items.size(); k++) {
				if (!parse_number(items[k], true, -31, 31, &number)
					|| number == 0)
					return refuse(error, B_BAD_DATA, "bad BYMONTHDAY", text);
				rule->monthDays.push_back((int32)number);
			}
		} else if (name == "BYDAY") {
			std::vector<std::string> items = split(text, ',');
			for (size_t k = 0; k < items.size(); k++) {
				const std::string& item = items[k];
				int32 day = item.size() >= 2
					? weekday_code(item.substr(item.size() - 2)) : -1;
				number = 0;
				std::string ordinal = item.substr(0,
					item.size() >= 2 ? item.size() - 2 : 0);
				if (day < 0 || (!ordinal.empty()
						&& (!parse_number(ordinal, true, -53, 53, &number)
							|| number == 0)))
					return refuse(error, B_BAD_DATA, "bad BYDAY", text);
				rule->days.push_back(std::make_pair((int32)number, day));
			}
		} else if (name == "WKST") {
			rule->wkst = weekday_code(text);
			if (rule->wkst < 0)
				return refuse(error, B_BAD_DATA, "bad WKST", text);
		} else
			return refuse(error, B_NOT_SUPPORTED, "the rule part is not supported",
				name);
	}
	if (!hasFreq)
		return refuse(error, B_BAD_DATA, "RRULE without FREQ");
	if (rule->hasCount && rule->hasUntil)
		return refuse(error, B_BAD_DATA, "RRULE with both COUNT and UNTIL");
	if (rule->freq == kWeekly && !rule->monthDays.empty())
		return refuse(error, B_BAD_DATA, "BYMONTHDAY in a weekly RRULE");
	if (rule->freq == kDaily || rule->freq == kWeekly) {
		for (size_t i = 0; i < rule->days.size(); i++) {
			if (rule->days[i].first != 0)
				return refuse(error, B_BAD_DATA,
					"a BYDAY ordinal in a daily or weekly RRULE");
		}
	}
	return B_OK;
}


// Days of month (y, m), 1 .. 31 in order, that BYMONTHDAY and BYDAY (its
// ordinals counted in the month) name; defaultDay when the rule has
// neither.
void
month_days(const Rule& rule, int64 y, int32 m, int32 defaultDay,
	std::vector<int32>* out)
{
	out->clear();
	int32 count = days_in_month(y, m);
	bool byMonthDay = !rule.monthDays.empty();
	bool byDay = !rule.days.empty();
	if (!byMonthDay && !byDay) {
		if (defaultDay <= count)
			out->push_back(defaultDay);
		return;
	}
	bool inMonthDay[32] = {};
	bool inDay[32] = {};
	for (size_t i = 0; i < rule.monthDays.size(); i++) {
		int32 day = rule.monthDays[i] > 0 ? rule.monthDays[i]
			: count + rule.monthDays[i] + 1;
		if (day >= 1 && day <= count)
			inMonthDay[day] = true;
	}
	int32 firstWeekday = weekday(days_from_civil(y, m, 1));
	for (size_t i = 0; i < rule.days.size(); i++) {
		int32 ordinal = rule.days[i].first;
		int32 first = 1 + (rule.days[i].second - firstWeekday + 7) % 7;
		int32 last = first + 7 * ((count - first) / 7);
		if (ordinal == 0) {
			for (int32 day = first; day <= count; day += 7)
				inDay[day] = true;
		} else {
			int32 day = ordinal > 0 ? first + 7 * (ordinal - 1)
				: last + 7 * (ordinal + 1);
			if (day >= 1 && day <= count)
				inDay[day] = true;
		}
	}
	for (int32 day = 1; day <= count; day++) {
		if ((!byMonthDay || inMonthDay[day]) && (!byDay || inDay[day]))
			out->push_back(day);
	}
}


// The days of year y that BYMONTHDAY (in every month) and BYDAY (its
// ordinals counted in the year) name, in order.
void
year_days(const Rule& rule, int64 y, std::vector<int64>* out)
{
	int64 first = days_from_civil(y, 1, 1);
	int32 count = is_leap(y) ? 366 : 365;
	std::vector<bool> inMonthDay(count, rule.monthDays.empty());
	std::vector<bool> inDay(count, rule.days.empty());
	if (!rule.monthDays.empty()) {
		Rule monthly;
		monthly.monthDays = rule.monthDays;
		std::vector<int32> days;
		for (int32 m = 1; m <= 12; m++) {
			month_days(monthly, y, m, 0, &days);
			for (size_t i = 0; i < days.size(); i++)
				inMonthDay[days_from_civil(y, m, days[i]) - first] = true;
		}
	}
	int32 firstWeekday = weekday(first);
	for (size_t i = 0; i < rule.days.size(); i++) {
		int32 ordinal = rule.days[i].first;
		int32 index = (rule.days[i].second - firstWeekday + 7) % 7;
		int32 last = index + 7 * ((count - 1 - index) / 7);
		if (ordinal == 0) {
			for (int32 k = index; k < count; k += 7)
				inDay[k] = true;
		} else {
			int32 k = ordinal > 0 ? index + 7 * (ordinal - 1)
				: last + 7 * (ordinal + 1);
			if (k >= 0 && k < count)
				inDay[k] = true;
		}
	}
	for (int32 k = 0; k < count; k++) {
		if (inMonthDay[k] && inDay[k])
			out->push_back(first + k);
	}
}


bool
month_allowed(const Rule& rule, int32 month)
{
	return rule.months == 0 || (rule.months & (1u << month)) != 0;
}


// The candidate days of period k, in order, and the period's first day.
void
period_days(const Rule& rule, const Start& start, int64 k,
	int64* periodStart, std::vector<int64>* out)
{
	out->clear();
	int32 y;
	int32 m;
	int32 d;
	switch (rule.freq) {
		case kDaily:
		{
			int64 day = start.day + k * rule.interval;
			*periodStart = day;
			civil_from_days(day, &y, &m, &d);
			if (!month_allowed(rule, m))
				return;
			if (!rule.monthDays.empty()) {
				Rule monthly;
				monthly.monthDays = rule.monthDays;
				std::vector<int32> days;
				month_days(monthly, y, m, 0, &days);
				if (std::find(days.begin(), days.end(), d) == days.end())
					return;
			}
			bool dayOk = rule.days.empty();
			for (size_t i = 0; i < rule.days.size(); i++)
				dayOk = dayOk || rule.days[i].second == weekday(day);
			if (dayOk)
				out->push_back(day);
			return;
		}
		case kWeekly:
		{
			int64 first = start.weekStart + k * 7 * rule.interval;
			*periodStart = first;
			for (int64 day = first; day < first + 7; day++) {
				bool dayOk = rule.days.empty()
					? weekday(day) == start.weekday : false;
				for (size_t i = 0; i < rule.days.size(); i++)
					dayOk = dayOk || rule.days[i].second == weekday(day);
				civil_from_days(day, &y, &m, &d);
				if (dayOk && month_allowed(rule, m))
					out->push_back(day);
			}
			return;
		}
		case kMonthly:
		{
			int64 index = start.monthIndex + k * rule.interval;
			int64 year = index / 12;
			int32 month = (int32)(index % 12) + 1;
			*periodStart = days_from_civil(year, month, 1);
			if (!month_allowed(rule, month))
				return;
			std::vector<int32> days;
			month_days(rule, year, month, start.value.day, &days);
			for (size_t i = 0; i < days.size(); i++)
				out->push_back(*periodStart + days[i] - 1);
			return;
		}
		default:
		{
			int64 year = start.value.year + k * rule.interval;
			*periodStart = days_from_civil(year, 1, 1);
			if (rule.months != 0) {
				std::vector<int32> days;
				for (int32 month = 1; month <= 12; month++) {
					if (!month_allowed(rule, month))
						continue;
					month_days(rule, year, month, start.value.day, &days);
					for (size_t i = 0; i < days.size(); i++)
						out->push_back(days_from_civil(year, month, days[i]));
				}
			} else if (!rule.monthDays.empty() || !rule.days.empty())
				year_days(rule, year, out);
			else if (start.value.day <= days_in_month(year, start.value.month))
				out->push_back(days_from_civil(year, start.value.month,
					start.value.day));
			return;
		}
	}
}


// The first period worth walking when COUNT does not need them all: one
// that starts before the window does.
int64
first_period(const Rule& rule, const Start& start, int64 from)
{
	int64 fromDay = floor_div(from - kSlack, kDay) - 1;
	int32 y;
	int32 m;
	int32 d;
	civil_from_days(fromDay, &y, &m, &d);
	int64 k;
	switch (rule.freq) {
		case kDaily:
			k = floor_div(fromDay - start.day, rule.interval);
			break;
		case kWeekly:
			k = floor_div(fromDay - start.weekStart, 7 * rule.interval);
			break;
		case kMonthly:
			k = floor_div((int64)y * 12 + m - 1 - start.monthIndex,
				rule.interval) - 1;
			break;
		default:
			k = floor_div(y - start.value.year, rule.interval) - 1;
			break;
	}
	return std::max(k, (int64)0);
}


status_t
to_utc(const CalICalDateTime& value, const CalZoneResolver* resolver,
	int64* utc, BString* error)
{
	if (value.utc || value.dateOnly || value.tzid.IsEmpty()) {
		if (CalICalendar::ToEpoch(value, utc) == B_OK)
			return B_OK;
		return refuse(error, B_BAD_DATA, "bad date or time");
	}
	status_t status = CalEventZones::ToUtc(value.tzid.String(), value, utc);
	if (status == B_NAME_NOT_FOUND && resolver != NULL)
		status = resolver->ToUtc(value.tzid.String(), value, utc);
	if (status == B_OK)
		return B_OK;
	return refuse(error, B_NOT_SUPPORTED, "the time zone cannot be resolved",
		value.tzid.String());
}


CalICalDateTime
on_day(const CalICalDateTime& start, int64 day)
{
	CalICalDateTime value = start;
	civil_from_days(day, &value.year, &value.month, &value.day);
	return value;
}


bool
is_cancelled(const CalICalComponent& event)
{
	const CalICalProperty* status = event.Property("STATUS");
	return status != NULL
		&& strcasecmp(status->Value().String(), "CANCELLED") == 0;
}


bool
same_form(const CalICalDateTime& a, const CalICalDateTime& b)
{
	return a.dateOnly == b.dateOnly && a.utc == b.utc
		&& a.tzid.ICompare(b.tzid) == 0;
}


// The walk; *steps and *generated are what it used, also on a refusal.
status_t
expand(const CalICalComponent& master,
	const std::vector<const CalICalComponent*>& overrides,
	const CalRecurrenceWindow& window, const CalZoneResolver* resolver,
	const CalRecurrenceLimits& limits,
	std::vector<CalRecurrenceInstance>* result, int64* steps,
	int32* generated, BString* error)
{
	const CalICalProperty* property = master.Property("DTSTART");
	Start start;
	if (property == NULL
		|| CalICalendar::ParseDateTime(*property, &start.value) != B_OK)
		return refuse(error, B_BAD_DATA, "bad date or time (DTSTART)");
	if (master.Property("EXRULE") != NULL)
		return refuse(error, B_NOT_SUPPORTED, "EXRULE is not supported");
	std::vector<const CalICalProperty*> rules
		= master.PropertiesNamed("RRULE");
	if (rules.size() > 1)
		return refuse(error, B_NOT_SUPPORTED, "more than one RRULE");
	Rule rule;
	status_t status;
	if (!rules.empty()
		&& (status = parse_rule(rules[0]->Value(), &rule, error)) != B_OK)
		return status;

	const CalICalDateTime& value = start.value;
	start.day = days_from_civil(value.year, value.month, value.day);
	start.timeOfDay = value.hour * 3600 + value.minute * 60 + value.second;
	start.weekday = weekday(start.day);
	start.weekStart = start.day - (start.weekday - rule.wkst + 7) % 7;
	start.monthIndex = (int64)value.year * 12 + value.month - 1;
	int64 startUtc;
	if ((status = to_utc(value, resolver, &startUtc, error)) != B_OK)
		return status;

	int64 stepLimit = std::min(limits.maxSeriesSteps,
		limits.maxSteps - limits.usedSteps);
	std::set<int64> excluded;
	std::set<int64> excludedDays;
	std::vector<const CalICalProperty*> list
		= master.PropertiesNamed("EXDATE");
	for (size_t i = 0; i < list.size(); i++) {
		std::vector<CalICalDateTime> values;
		if (CalICalendar::ParseDateTimeList(*list[i], &values) != B_OK)
			return refuse(error, B_BAD_DATA, "bad EXDATE");
		for (size_t k = 0; k < values.size(); k++) {
			if (++*steps > stepLimit)
				return refuse(error, B_BUFFER_OVERFLOW, "too many EXDATEs");
			int64 utc;
			if (values[k].dateOnly && !value.dateOnly) {
				excludedDays.insert(days_from_civil(values[k].year,
					values[k].month, values[k].day));
			} else if ((status = to_utc(values[k], resolver, &utc, error))
					!= B_OK)
				return status;
			else
				excluded.insert(utc);
		}
	}

	std::set<int64> replaced;
	for (size_t i = 0; i < overrides.size(); i++) {
		const CalICalProperty* id = overrides[i]->Property("RECURRENCE-ID");
		if (id == NULL)
			continue;
		if (id->Parameter("RANGE") != NULL)
			return refuse(error, B_NOT_SUPPORTED,
				"an override with RANGE is not supported");
		CalRecurrenceInstance instance;
		BString ignored;
		if (CalICalendar::ParseDateTime(*id, &instance.start) != B_OK
			|| to_utc(instance.start, resolver, &instance.startUtc, &ignored)
				!= B_OK)
			continue;
		replaced.insert(instance.startUtc);
		if (!is_cancelled(*overrides[i])) {
			instance.override = overrides[i];
			result->push_back(instance);
		}
	}

	std::set<int64> seen;
	auto add = [&](const CalICalDateTime& at, int64 utc) -> status_t {
		if (utc < window.from || utc >= window.to || excluded.count(utc) != 0
			|| replaced.count(utc) != 0 || !seen.insert(utc).second
			|| (!value.dateOnly && excludedDays.count(
				days_from_civil(at.year, at.month, at.day)) != 0))
			return B_OK;
		if (++*generated > limits.maxPerSeries) {
			BString text;
			text << "more than " << limits.maxPerSeries << " occurrences";
			return refuse(error, B_BUFFER_OVERFLOW, text.String());
		}
		if (limits.usedTotal + *generated > limits.maxTotal) {
			BString text;
			text << "more than " << limits.maxTotal
				<< " occurrences in the calendar";
			return refuse(error, B_BUFFER_OVERFLOW, text.String());
		}
		CalRecurrenceInstance instance;
		instance.start = at;
		instance.startUtc = utc;
		result->push_back(instance);
		return B_OK;
	};

	// DTSTART is the first instance.
	if ((status = add(value, startUtc)) != B_OK)
		return status;

	if (!rules.empty()) {
		int64 untilNaive = 0;
		int64 untilUtc = 0;
		int64 untilDay = 0;
		if (rule.hasUntil) {
			CalICalendar::ToEpoch(rule.until, &untilNaive);
			untilUtc = untilNaive;
			untilDay = days_from_civil(rule.until.year, rule.until.month,
				rule.until.day);
		}
		bool zoned = !value.dateOnly && !value.utc && !value.tzid.IsEmpty();
		int64 lastDay = days_from_civil(9999, 12, 31);
		int64 emitted = 1;
		std::vector<int64> days;
		bool done = rule.hasCount && emitted >= rule.count;
		for (int64 k = rule.hasCount ? 0 : first_period(rule, start,
				window.from); !done; k++) {
			*steps += kPeriodSteps[rule.freq];
			if (*steps > stepLimit) {
				return refuse(error, B_BUFFER_OVERFLOW,
					"the rule takes too long to expand");
			}
			int64 periodStart;
			period_days(rule, start, k, &periodStart, &days);
			if (periodStart > lastDay
				|| periodStart * kDay + start.timeOfDay
					>= window.to + kSlack)
				break;
			for (size_t i = 0; i < days.size() && !done; i++) {
				int64 day = days[i];
				if (day <= start.day || day > lastDay)
					continue;
				CalICalDateTime at = on_day(value, day);
				int64 naive = day * kDay + start.timeOfDay;
				int64 utc = naive;
				bool resolved = false;
				if (rule.hasUntil) {
					bool after;
					if (rule.until.dateOnly)
						after = day > untilDay;
					else if (!rule.until.utc || !zoned)
						after = naive > untilNaive;
					else if (naive <= untilUtc - kSlack)
						after = false;
					else if (naive > untilUtc + kSlack)
						after = true;
					else {
						if ((status = to_utc(at, resolver, &utc, error))
								!= B_OK)
							return status;
						resolved = true;
						after = utc > untilUtc;
					}
					if (after) {
						done = true;
						break;
					}
				}
				emitted++;
				done = rule.hasCount && emitted >= rule.count;
				if (naive < window.from - kSlack
					|| naive >= window.to + kSlack)
					continue;
				if (!resolved
					&& (status = to_utc(at, resolver, &utc, error)) != B_OK)
					return status;
				if ((status = add(at, utc)) != B_OK)
					return status;
			}
		}
	}

	list = master.PropertiesNamed("RDATE");
	for (size_t i = 0; i < list.size(); i++) {
		std::vector<CalICalDateTime> values;
		if (CalICalendar::ParseDateTimeList(*list[i], &values) != B_OK)
			return refuse(error, B_NOT_SUPPORTED, "an RDATE that is not a date");
		for (size_t k = 0; k < values.size(); k++) {
			if (++*steps > stepLimit)
				return refuse(error, B_BUFFER_OVERFLOW, "too many RDATEs");
			int64 utc;
			if ((status = to_utc(values[k], resolver, &utc, error)) != B_OK
				|| (status = add(values[k], utc)) != B_OK)
				return status;
		}
	}

	std::stable_sort(result->begin(), result->end(),
		[](const CalRecurrenceInstance& a, const CalRecurrenceInstance& b) {
			return a.startUtc < b.startUtc;
		});
	return B_OK;
}


}	// namespace


/*static*/ bool
CalRecurrence::IsSeries(const CalICalComponent& event)
{
	return event.Property("RECURRENCE-ID") == NULL
		&& (event.Property("RRULE") != NULL || event.Property("RDATE") != NULL
			|| event.Property("EXRULE") != NULL);
}


/*static*/ status_t
CalRecurrence::Expand(const CalICalComponent& master,
	const std::vector<const CalICalComponent*>& overrides,
	const CalRecurrenceWindow& window, const CalZoneResolver* resolver,
	CalRecurrenceLimits* limits, std::vector<CalRecurrenceInstance>* instances,
	BString* error)
{
	if (limits == NULL || instances == NULL || error == NULL)
		return B_BAD_VALUE;
	instances->clear();
	*error = "";
	std::vector<CalRecurrenceInstance> result;
	int64 steps = 0;
	int32 generated = 0;
	status_t status = expand(master, overrides, window, resolver, *limits,
		&result, &steps, &generated, error);
	limits->usedSteps += steps;
	if (status != B_OK)
		return status;
	limits->usedTotal += generated;
	instances->swap(result);
	return B_OK;
}


/*static*/ status_t
CalRecurrence::Occurrence(const CalICalComponent& master,
	const CalRecurrenceInstance& instance, const CalZoneResolver* resolver,
	CalICalComponent* event)
{
	if (event == NULL || !instance.start.IsValid())
		return B_BAD_VALUE;
	const CalICalProperty* property = master.Property("DTSTART");
	CalICalDateTime start;
	if (property == NULL
		|| CalICalendar::ParseDateTime(*property, &start) != B_OK)
		return B_BAD_DATA;
	CalICalComponent result = master;
	const char* const dropped[] = {
		"RRULE", "RDATE", "EXDATE", "EXRULE", "RECURRENCE-ID"
	};
	for (size_t i = 0; i < sizeof(dropped) / sizeof(dropped[0]); i++)
		result.RemoveProperties(dropped[i]);
	result.SetProperty(CalICalendar::DateTimeProperty("DTSTART",
		instance.start));

	if ((property = master.Property("DTEND")) != NULL) {
		CalICalDateTime end;
		if (CalICalendar::ParseDateTime(*property, &end) != B_OK)
			return B_BAD_DATA;
		BString ignored;
		int64 from;
		int64 to;
		if (same_form(start, end)) {
			// The wall-clock length, so 09:00-10:00 stays that across DST.
			int64 at;
			CalICalDateTime moved;
			if (CalICalendar::ToEpoch(start, &from) != B_OK
				|| CalICalendar::ToEpoch(end, &to) != B_OK
				|| CalICalendar::ToEpoch(instance.start, &at) != B_OK
				|| CalICalendar::FromEpoch(at + to - from, &moved) != B_OK)
				return B_BAD_DATA;
			moved.dateOnly = instance.start.dateOnly;
			moved.utc = instance.start.utc;
			moved.tzid = instance.start.tzid;
			result.SetProperty(CalICalendar::DateTimeProperty("DTEND", moved));
		} else {
			if (to_utc(start, resolver, &from, &ignored) != B_OK
				|| to_utc(end, resolver, &to, &ignored) != B_OK || to < from)
				return B_BAD_DATA;
			result.RemoveProperties("DTEND");
			result.SetProperty(CalICalProperty("DURATION",
				CalICalendar::FormatDuration(to - from).String()));
		}
	}
	result.AddProperty(CalICalendar::DateTimeProperty("RECURRENCE-ID",
		instance.start));
	*event = result;
	return B_OK;
}
