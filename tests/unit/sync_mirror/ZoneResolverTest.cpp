/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalIcuZoneResolver (src/sync/IcuZoneResolver, standalone-calendar.md
// 5.7, phase 0 U4): every hour around the 2026 daylight changes of the
// zones CalEventZones also knows gives the same UTC time from both (the
// two pin each other, as calendar_time does for CalSystemZone), Paris and
// Tokyo against fixed values, the skipped and the repeated hour, unknown,
// empty and Windows names, and TZ restored afterwards. TZ is changed for
// the runner process only.


#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <string>

#include <HaikuCalendar/EventAttributes.h>
#include <HaikuCalendar/ICalendar.h>

#include "UnitTest.h"

#include "../../../src/sync/IcuZoneResolver.h"


namespace {


CalICalDateTime
local(int32 year, int32 month, int32 day, int32 hour, int32 minute = 0)
{
	CalICalDateTime value;
	value.year = year;
	value.month = month;
	value.day = day;
	value.hour = hour;
	value.minute = minute;
	return value;
}


int64
utc(int32 year, int32 month, int32 day, int32 hour, int32 minute = 0)
{
	CalICalDateTime value = local(year, month, day, hour, minute);
	value.utc = true;
	int64 seconds = 0;
	CalICalendar::ToEpoch(value, &seconds);
	return seconds;
}


// Keeps the runner's TZ across a test.
class SavedTz {
public:
	SavedTz()
	{
		const char* value = getenv("TZ");
		fSet = value != NULL;
		if (fSet)
			fValue = value;
	}

	~SavedTz()
	{
		if (fSet)
			setenv("TZ", fValue.c_str(), 1);
		else
			unsetenv("TZ");
		tzset();
	}

private:
	bool		fSet;
	std::string	fValue;
};


}	// namespace


TEST(ResolverAgreesWithCalEventZones)
{
	// Each zone with the days of its 2026 changes and a plain day.
	const struct {
		const char*	zone;
		int32		days[3][2];		// month, day
	} zones[] = {
		{ "America/Los_Angeles", { { 3, 8 }, { 11, 1 }, { 7, 1 } } },
		{ "America/Denver", { { 3, 8 }, { 11, 1 }, { 1, 15 } } },
		{ "America/Chicago", { { 3, 8 }, { 11, 1 }, { 7, 1 } } },
		{ "America/New_York", { { 3, 8 }, { 11, 1 }, { 1, 15 } } },
		{ "Europe/Berlin", { { 3, 29 }, { 10, 25 }, { 7, 1 } } },
		{ "Europe/Budapest", { { 3, 29 }, { 10, 25 }, { 1, 15 } } },
		{ "Europe/London", { { 3, 29 }, { 10, 25 }, { 7, 1 } } }
	};
	CalIcuZoneResolver resolver;
	int compared = 0;
	for (size_t z = 0; z < sizeof(zones) / sizeof(zones[0]); z++) {
		for (int d = 0; d < 3; d++) {
			for (int32 hour = 0; hour < 24; hour++) {
				for (int32 minute = 0; minute < 60; minute += 30) {
					CalICalDateTime value = local(2026, zones[z].days[d][0],
						zones[z].days[d][1], hour, minute);
					int64 expected = 0;
					int64 actual = 0;
					CHECK_STATUS(CalEventZones::ToUtc(zones[z].zone, value,
						&expected), B_OK);
					CHECK_STATUS(resolver.ToUtc(zones[z].zone, value,
						&actual), B_OK);
					if (actual != expected) {
						printf("    %s %02d-%02d %02d:%02d\n", zones[z].zone,
							(int)value.month, (int)value.day, (int)hour,
							(int)minute);
					}
					CHECK_EQ(actual, expected);
					compared++;
				}
			}
		}
	}
	CHECK_EQ(compared, 7 * 3 * 48);
}


TEST(ResolverParisAndTokyo)
{
	CalIcuZoneResolver resolver;
	int64 seconds = 0;
	CHECK_STATUS(resolver.ToUtc("Europe/Paris", local(2026, 7, 1, 12),
		&seconds), B_OK);
	CHECK_EQ(seconds, utc(2026, 7, 1, 10));
	CHECK_STATUS(resolver.ToUtc("Europe/Paris", local(2026, 1, 15, 12),
		&seconds), B_OK);
	CHECK_EQ(seconds, utc(2026, 1, 15, 11));
	// The skipped hour reads with the offset before the change, the
	// repeated one is its first occurrence (RFC 5545 3.3.5).
	CHECK_STATUS(resolver.ToUtc("Europe/Paris", local(2026, 3, 29, 2, 30),
		&seconds), B_OK);
	CHECK_EQ(seconds, utc(2026, 3, 29, 1, 30));
	CHECK_STATUS(resolver.ToUtc("Europe/Paris", local(2026, 10, 25, 2, 30),
		&seconds), B_OK);
	CHECK_EQ(seconds, utc(2026, 10, 25, 0, 30));

	CHECK_STATUS(resolver.ToUtc("Asia/Tokyo", local(2026, 7, 1, 12),
		&seconds), B_OK);
	CHECK_EQ(seconds, utc(2026, 7, 1, 3));
	CHECK_STATUS(resolver.ToUtc("Asia/Tokyo", local(2026, 1, 1, 0),
		&seconds), B_OK);
	CHECK_EQ(seconds, utc(2025, 12, 31, 15));
	// A DATE (midnight) and the form flags are read as wall-clock fields.
	CalICalDateTime date = local(2026, 7, 1, 0);
	date.dateOnly = true;
	date.tzid = "Asia/Tokyo";
	CHECK_STATUS(resolver.ToUtc("Asia/Tokyo", date, &seconds), B_OK);
	CHECK_EQ(seconds, utc(2026, 6, 30, 15));
}


TEST(ResolverRefusesUnknownAndEmptyNames)
{
	CalIcuZoneResolver resolver;
	int64 seconds = 42;
	CHECK_STATUS(resolver.ToUtc("Not/AZone", local(2026, 7, 1, 12),
		&seconds), B_NAME_NOT_FOUND);
	CHECK_STATUS(resolver.ToUtc("", local(2026, 7, 1, 12), &seconds),
		B_NAME_NOT_FOUND);
	CHECK_STATUS(resolver.ToUtc("Mars/Olympus", local(2026, 7, 1, 12),
		&seconds), B_NAME_NOT_FOUND);
	CHECK_EQ(seconds, (int64)42);
	CHECK_STATUS(resolver.ToUtc(NULL, local(2026, 7, 1, 12), &seconds),
		B_BAD_VALUE);
	CHECK_STATUS(resolver.ToUtc("Asia/Tokyo", local(2026, 7, 1, 12), NULL),
		B_BAD_VALUE);
	CHECK_STATUS(resolver.ToUtc("Asia/Tokyo", local(2026, 2, 30, 12),
		&seconds), B_BAD_VALUE);
	CHECK_STR_EQ(resolver.ZoneId("Not/AZone").String(), "");
	CHECK_STR_EQ(resolver.ZoneId("").String(), "");
	CHECK_STR_EQ(resolver.ZoneId("Asia/Tokyo").String(), "Asia/Tokyo");
	// A Windows name the table lacks is unknown, never guessed.
	CHECK_STR_EQ(resolver.ZoneId("Nowhere Standard Time").String(), "");
}


TEST(ResolverMapsWindowsNames)
{
	CalIcuZoneResolver resolver;
	CHECK_STR_EQ(resolver.ZoneId("Tokyo Standard Time").String(),
		"Asia/Tokyo");
	CHECK_STR_EQ(resolver.ZoneId("romance standard time").String(),
		"Europe/Paris");
	int64 windows = 0;
	int64 iana = 0;
	CHECK_STATUS(resolver.ToUtc("Romance Standard Time",
		local(2026, 7, 1, 12), &windows), B_OK);
	CHECK_STATUS(resolver.ToUtc("Europe/Paris", local(2026, 7, 1, 12),
		&iana), B_OK);
	CHECK_EQ(windows, iana);
	CHECK_STATUS(resolver.ToUtc("India Standard Time", local(2026, 7, 1, 12),
		&windows), B_OK);
	CHECK_EQ(windows, utc(2026, 7, 1, 6, 30));
}


TEST(ResolverRestoresTz)
{
	SavedTz saved;
	CalIcuZoneResolver resolver;
	int64 seconds = 0;

	setenv("TZ", ":America/New_York", 1);
	tzset();
	CHECK_STATUS(resolver.ToUtc("Asia/Tokyo", local(2026, 7, 1, 12),
		&seconds), B_OK);
	CHECK_STR_EQ(getenv("TZ"), ":America/New_York");
	time_t noon = (time_t)utc(2026, 7, 1, 16);
	struct tm fields;
	memset(&fields, 0, sizeof(fields));
	CHECK(localtime_r(&noon, &fields) != NULL);
	CHECK_EQ((int32)fields.tm_hour, (int32)12);

	unsetenv("TZ");
	tzset();
	CHECK_STATUS(resolver.ToUtc("Asia/Tokyo", local(2026, 7, 1, 12),
		&seconds), B_OK);
	CHECK(getenv("TZ") == NULL);
}
