/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalZone: the fixed zone, the kit's daylight zones (America/Los_Angeles,
// Europe/Berlin through CalEventZones), the system zone through localtime_r
// (with TZ set for the runner process only, never the system setting), 23
// and 25 hour days, the skipped and the repeated hour, the UTC range of a
// local day and the all-day rule (section 7 of docs/design/calendar-app.md,
// area calendar_time; docs/spikes/calendar-time.md).


#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <string>

#include "UnitTest.h"

#include "../../../src/calendar/model/CalTime.h"


namespace {


int64
utc(int32 year, int32 month, int32 day, int32 hour = 0, int32 minute = 0,
	int32 second = 0)
{
	return CalUtcSeconds(CalDateTime(CalDate(year, month, day), hour, minute,
		second));
}


CalDateTime
wall(int32 year, int32 month, int32 day, int32 hour = 0, int32 minute = 0,
	int32 second = 0)
{
	return CalDateTime(CalDate(year, month, day), hour, minute, second);
}


int64
day_length(const CalZone& zone, const CalDate& date)
{
	int64 from;
	int64 to;
	CalDayRange(zone, date, &from, &to);
	return to - from;
}


// Sets TZ for this process while it lives and restores the previous value.
class TzScope {
public:
	TzScope(const char* value)
	{
		const char* previous = getenv("TZ");
		fHadPrevious = previous != NULL;
		if (fHadPrevious)
			fPrevious = previous;
		if (value != NULL)
			setenv("TZ", value, 1);
		else
			unsetenv("TZ");
		tzset();
	}

	~TzScope()
	{
		if (fHadPrevious)
			setenv("TZ", fPrevious.c_str(), 1);
		else
			unsetenv("TZ");
		tzset();
	}

private:
	bool		fHadPrevious;
	std::string	fPrevious;
};


// Over every quarter hour of 2026: ToUtc(ToLocal(t)) is t except for the
// second reading of the repeated hour (one hour earlier: the first
// occurrence wins), and ToLocal(ToUtc(w)) is w except in the skipped hour
// (one hour later). Returns false at the first other result.
bool
check_year_invariants(const CalZone& zone, int32* repeated, int32* skipped)
{
	*repeated = 0;
	*skipped = 0;
	int64 begin = utc(2026, 1, 1);
	int64 end = utc(2027, 1, 1);
	for (int64 t = begin; t < end; t += 900) {
		int64 back = zone.ToUtc(zone.ToLocal(t));
		if (back == t - 3600)
			(*repeated)++;
		else if (back != t)
			return false;

		CalDateTime local = CalUtcFields(t);
		CalDateTime again = zone.ToLocal(zone.ToUtc(local));
		if (CalUtcSeconds(again) == t + 3600)
			(*skipped)++;
		else if (again != local)
			return false;
	}
	return true;
}


}	// namespace


TEST(CalFixedZoneConversions)
{
	CalFixedZone india(5 * 3600 + 1800);
	CHECK(india.ToLocal(utc(2026, 11, 10, 20)) == wall(2026, 11, 11, 1, 30));
	CHECK_EQ(india.ToUtc(wall(2026, 11, 11, 1, 30)), utc(2026, 11, 10, 20));
	CalFixedZone pacific(-8 * 3600);
	CHECK(pacific.ToLocal(0) == wall(1969, 12, 31, 16));
	CHECK_EQ(pacific.ToUtc(wall(1969, 12, 31, 16)), (int64)0);
	for (int64 t = utc(2026, 1, 1); t < utc(2027, 1, 1); t += 7 * 3600 + 13) {
		CHECK_EQ(india.ToUtc(india.ToLocal(t)), t);
		CHECK_EQ(pacific.ToUtc(pacific.ToLocal(t)), t);
	}
	CHECK_EQ(day_length(india, CalDate(2026, 3, 8)), (int64)86400);
	CHECK_EQ(india.OffsetAt(12345), (int32)19800);
}


TEST(CalKitZoneLosAngelesChanges)
{
	CalKitZone zone("America/Los_Angeles");
	CHECK_STATUS(zone.InitCheck(), B_OK);

	// Spring: 2026-03-08 02:00 PST becomes 03:00 PDT at 10:00Z.
	CHECK(zone.ToLocal(utc(2026, 3, 8, 9, 59, 59))
		== wall(2026, 3, 8, 1, 59, 59));
	CHECK(zone.ToLocal(utc(2026, 3, 8, 10)) == wall(2026, 3, 8, 3));
	CHECK_EQ(zone.ToUtc(wall(2026, 3, 8, 1, 30)), utc(2026, 3, 8, 9, 30));
	// The skipped hour reads with the offset before the change.
	CHECK_EQ(zone.ToUtc(wall(2026, 3, 8, 2, 30)), utc(2026, 3, 8, 10, 30));
	CHECK_EQ(zone.ToUtc(wall(2026, 3, 8, 3, 30)), utc(2026, 3, 8, 10, 30));

	// Autumn: 2026-11-01 02:00 PDT becomes 01:00 PST at 09:00Z.
	CHECK(zone.ToLocal(utc(2026, 11, 1, 8, 59, 59))
		== wall(2026, 11, 1, 1, 59, 59));
	CHECK(zone.ToLocal(utc(2026, 11, 1, 9)) == wall(2026, 11, 1, 1));
	CHECK(zone.ToLocal(utc(2026, 11, 1, 9, 30)) == wall(2026, 11, 1, 1, 30));
	// The repeated hour is its first occurrence.
	CHECK_EQ(zone.ToUtc(wall(2026, 11, 1, 1, 30)), utc(2026, 11, 1, 8, 30));
	CHECK_EQ(zone.ToUtc(wall(2026, 11, 1, 0, 30)), utc(2026, 11, 1, 7, 30));
	CHECK_EQ(zone.ToUtc(wall(2026, 11, 1, 2, 30)), utc(2026, 11, 1, 10, 30));

	// 23 and 25 hour days, and an ordinary one.
	CHECK_EQ(day_length(zone, CalDate(2026, 3, 8)), (int64)(23 * 3600));
	CHECK_EQ(day_length(zone, CalDate(2026, 11, 1)), (int64)(25 * 3600));
	CHECK_EQ(day_length(zone, CalDate(2026, 11, 10)), (int64)(24 * 3600));
	int64 from;
	int64 to;
	CalDayRange(zone, CalDate(2026, 3, 8), &from, &to);
	CHECK_EQ(from, utc(2026, 3, 8, 8));
	CHECK_EQ(to, utc(2026, 3, 9, 7));
	CalLocalRange(zone, CalDate(2026, 11, 1), CalDate(2026, 11, 8), &from,
		&to);
	CHECK_EQ(to - from, (int64)(7 * 86400 + 3600));

	int32 repeated;
	int32 skipped;
	CHECK(check_year_invariants(zone, &repeated, &skipped));
	CHECK_EQ(repeated, 4);
	CHECK_EQ(skipped, 4);
}


TEST(CalKitZoneBerlinChanges)
{
	CalKitZone zone("Europe/Berlin");
	CHECK_STATUS(zone.InitCheck(), B_OK);

	// Spring: 2026-03-29 02:00 CET becomes 03:00 CEST at 01:00Z.
	CHECK(zone.ToLocal(utc(2026, 3, 29, 0, 59, 59))
		== wall(2026, 3, 29, 1, 59, 59));
	CHECK(zone.ToLocal(utc(2026, 3, 29, 1)) == wall(2026, 3, 29, 3));
	CHECK_EQ(zone.ToUtc(wall(2026, 3, 29, 2, 30)), utc(2026, 3, 29, 1, 30));

	// Autumn: 2026-10-25 03:00 CEST becomes 02:00 CET at 01:00Z.
	CHECK(zone.ToLocal(utc(2026, 10, 25, 0, 30)) == wall(2026, 10, 25, 2, 30));
	CHECK(zone.ToLocal(utc(2026, 10, 25, 1, 30)) == wall(2026, 10, 25, 2, 30));
	CHECK_EQ(zone.ToUtc(wall(2026, 10, 25, 2, 30)),
		utc(2026, 10, 25, 0, 30));

	CHECK_EQ(day_length(zone, CalDate(2026, 3, 29)), (int64)(23 * 3600));
	CHECK_EQ(day_length(zone, CalDate(2026, 10, 25)), (int64)(25 * 3600));
	CHECK_EQ(day_length(zone, CalDate(2026, 7, 1)), (int64)(24 * 3600));

	int32 repeated;
	int32 skipped;
	CHECK(check_year_invariants(zone, &repeated, &skipped));
	CHECK_EQ(repeated, 4);
	CHECK_EQ(skipped, 4);
}


TEST(CalKitZoneNamesAndFallbacks)
{
	CalKitZone windows("Pacific Standard Time");
	CalKitZone iana("America/Los_Angeles");
	CHECK_STATUS(windows.InitCheck(), B_OK);
	for (int64 t = utc(2026, 3, 1); t < utc(2026, 3, 15); t += 1800)
		CHECK(windows.ToLocal(t) == iana.ToLocal(t));

	CalKitZone unknown("Nowhere/Invalid");
	CHECK_STATUS(unknown.InitCheck(), B_NAME_NOT_FOUND);
	CHECK_STR_EQ(unknown.Name(), "Nowhere/Invalid");
	CHECK(unknown.ToLocal(utc(2026, 7, 1, 12)) == wall(2026, 7, 1, 12));
	CHECK_EQ(unknown.ToUtc(wall(2026, 7, 1, 12)), utc(2026, 7, 1, 12));

	// The kit has the US rules from 2007 only: standard time before.
	CHECK_EQ(iana.ToUtc(wall(2005, 7, 1, 12)), utc(2005, 7, 1, 20));
	CHECK(iana.ToLocal(utc(2005, 7, 1, 20)) == wall(2005, 7, 1, 12));
}


TEST_WITH_TIMEOUT(CalSystemZoneMatchesTheKitZones, 300)
{
	const char* const kZones[] = { "America/Los_Angeles", "Europe/Berlin" };
	for (size_t i = 0; i < sizeof(kZones) / sizeof(kZones[0]); i++) {
		std::string tz = std::string(":") + kZones[i];
		TzScope scope(tz.c_str());
		CalSystemZone system;
		CalKitZone kit(kZones[i]);
		int64 begin = utc(2026, 1, 1);
		int64 end = utc(2027, 1, 1);
		for (int64 t = begin; t < end; t += 900) {
			const char* differs = NULL;
			CalDateTime local = CalUtcFields(t);
			if (system.ToLocal(t) != kit.ToLocal(t))
				differs = "ToLocal of the instant";
			else if (system.ToUtc(local) != kit.ToUtc(local))
				differs = "ToUtc of the wall-clock time";
			if (differs != NULL) {
				BString message;
				message.SetToFormat("%s: %s %" B_PRId64 " differs", kZones[i],
					differs, t);
				test_fail(__FILE__, __LINE__, message.String());
				return;
			}
		}
	}
}


TEST(CalSystemZoneDaylightDays)
{
	TzScope scope(":America/Los_Angeles");
	CalSystemZone zone;
	CHECK_EQ(day_length(zone, CalDate(2026, 3, 8)), (int64)(23 * 3600));
	CHECK_EQ(day_length(zone, CalDate(2026, 11, 1)), (int64)(25 * 3600));
	CHECK_EQ(zone.ToUtc(wall(2026, 3, 8, 2, 30)), utc(2026, 3, 8, 10, 30));
	CHECK_EQ(zone.ToUtc(wall(2026, 11, 1, 1, 30)), utc(2026, 11, 1, 8, 30));
	CHECK(zone.ToLocal(utc(2026, 11, 1, 9, 30)) == wall(2026, 11, 1, 1, 30));
	CHECK_EQ(zone.OffsetAt(utc(2026, 1, 15)), (int32)(-8 * 3600));
	CHECK_EQ(zone.OffsetAt(utc(2026, 7, 15)), (int32)(-7 * 3600));
	// Far from the kit's years: the system's zone data has the rules.
	CHECK_EQ(zone.OffsetAt(utc(2100, 7, 1, 12)), (int32)(-7 * 3600));
}


TEST(CalSystemZoneFollowsTheSystemSetting)
{
	// TZ unset: the zone the user chose in the Time preferences.
	TzScope scope(NULL);
	CalSystemZone zone;
	time_t now = time(NULL);
	struct tm fields;
	memset(&fields, 0, sizeof(fields));
	CHECK(localtime_r(&now, &fields) != NULL);
	CHECK_EQ(zone.OffsetAt(now), (int32)fields.tm_gmtoff);
	CHECK_EQ(zone.ToUtc(zone.ToLocal(now)), (int64)now);
}


TEST(CalSystemZoneUnknownNameIsUtc)
{
	// The Locale Kit's backend falls back to GMT for a zone it does not
	// know (docs/spikes/calendar-time.md).
	TzScope scope(":Nowhere/Invalid");
	CalSystemZone zone;
	CHECK_EQ(zone.OffsetAt(utc(2026, 7, 1)), (int32)0);
	CHECK(zone.ToLocal(utc(2026, 7, 1, 12)) == wall(2026, 7, 1, 12));
}


TEST(CalEventDaysAllDayIsNeverConverted)
{
	CalKitZone west("America/Los_Angeles");
	CalKitZone east("Europe/Berlin");
	CalFixedZone farWest(-12 * 3600);
	CalFixedZone farEast(14 * 3600);
	const CalZone* zones[] = { &west, &east, &farWest, &farEast };
	int64 start = utc(2026, 11, 10);
	for (size_t i = 0; i < sizeof(zones) / sizeof(zones[0]); i++) {
		CalDate first;
		CalDate last;
		CalEventDays(*zones[i], start, utc(2026, 11, 11), true, &first,
			&last);
		CHECK(first == CalDate(2026, 11, 10));
		CHECK(last == CalDate(2026, 11, 10));
		CalEventDays(*zones[i], start, utc(2026, 11, 13), true, &first,
			&last);
		CHECK(first == CalDate(2026, 11, 10));
		CHECK(last == CalDate(2026, 11, 12));
		CalEventDays(*zones[i], start, start, true, &first, &last);
		CHECK(first == CalDate(2026, 11, 10));
		CHECK(last == CalDate(2026, 11, 10));
	}

	// The same instants as a timed event do move with the zone.
	CalDate first;
	CalDate last;
	CalEventDays(west, start, utc(2026, 11, 11), false, &first, &last);
	CHECK(first == CalDate(2026, 11, 9));
	CHECK(last == CalDate(2026, 11, 10));
	CalEventDays(east, start, utc(2026, 11, 11), false, &first, &last);
	CHECK(first == CalDate(2026, 11, 10));
	CHECK(last == CalDate(2026, 11, 11));
}


TEST(CalEventDaysTimed)
{
	CalKitZone zone("Europe/Berlin");
	CalDate first;
	CalDate last;
	// 22:00 to 02:00 local covers two days.
	CalEventDays(zone, zone.ToUtc(wall(2026, 11, 10, 22)),
		zone.ToUtc(wall(2026, 11, 11, 2)), false, &first, &last);
	CHECK(first == CalDate(2026, 11, 10) && last == CalDate(2026, 11, 11));
	// Ending at local midnight covers one.
	CalEventDays(zone, zone.ToUtc(wall(2026, 11, 10, 22)),
		zone.ToUtc(wall(2026, 11, 11)), false, &first, &last);
	CHECK(first == CalDate(2026, 11, 10) && last == CalDate(2026, 11, 10));
	// A zero-length event covers its day.
	int64 instant = zone.ToUtc(wall(2026, 11, 10, 9));
	CalEventDays(zone, instant, instant, false, &first, &last);
	CHECK(first == CalDate(2026, 11, 10) && last == CalDate(2026, 11, 10));
	// Across the autumn change: 25 hours from midnight is the same day's
	// end.
	CalEventDays(zone, zone.ToUtc(wall(2026, 10, 25)),
		zone.ToUtc(wall(2026, 10, 25)) + 25 * 3600, false, &first, &last);
	CHECK(first == CalDate(2026, 10, 25) && last == CalDate(2026, 10, 25));
}
