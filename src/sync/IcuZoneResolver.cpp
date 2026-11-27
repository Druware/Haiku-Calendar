/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "IcuZoneResolver.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include <TimeZone.h>

#include <HaikuCalendar/ICalendar.h>


namespace {


const int64 kSecondsPerDay = 86400;


// Windows zone names (CLDR windowsZones, territory 001) that CalEventZones
// does not know already.
const struct {
	const char*	windows;
	const char*	iana;
} kWindowsZones[] = {
	{ "Alaskan Standard Time", "America/Anchorage" },
	{ "Hawaiian Standard Time", "Pacific/Honolulu" },
	{ "US Mountain Standard Time", "America/Phoenix" },
	{ "Atlantic Standard Time", "America/Halifax" },
	{ "Romance Standard Time", "Europe/Paris" },
	{ "Central European Standard Time", "Europe/Warsaw" },
	{ "FLE Standard Time", "Europe/Helsinki" },
	{ "GTB Standard Time", "Europe/Bucharest" },
	{ "Russian Standard Time", "Europe/Moscow" },
	{ "India Standard Time", "Asia/Kolkata" },
	{ "China Standard Time", "Asia/Shanghai" },
	{ "Singapore Standard Time", "Asia/Singapore" },
	{ "Tokyo Standard Time", "Asia/Tokyo" },
	{ "AUS Eastern Standard Time", "Australia/Sydney" }
};


int32
offset_at(int64 utc)
{
	time_t value = (time_t)utc;
	struct tm fields;
	memset(&fields, 0, sizeof(fields));
	if (localtime_r(&value, &fields) == NULL)
		return 0;
	return (int32)fields.tm_gmtoff;
}


// CalOffsetZone::ToUtc of the Calendar (model/CalTime.cpp) over offset_at.
int64
to_utc(int64 wall)
{
	int32 before = offset_at(wall - kSecondsPerDay);
	int32 after = offset_at(wall + kSecondsPerDay);
	int64 asBefore = wall - before;
	if (before == after)
		return asBefore;
	int64 asAfter = wall - after;
	bool beforeFits = offset_at(asBefore) == before;
	bool afterFits = offset_at(asAfter) == after;
	if (beforeFits && afterFits)
		return asBefore < asAfter ? asBefore : asAfter;
	if (afterFits)
		return asAfter;
	return asBefore;
}


}	// namespace


BString
CalIcuZoneResolver::ZoneId(const char* zone) const
{
	if (zone == NULL || zone[0] == '\0')
		return BString();
	std::map<BString, BString>::const_iterator found = fKnown.find(zone);
	if (found != fKnown.end())
		return found->second;

	BString name(zone);
	for (size_t i = 0; i < sizeof(kWindowsZones) / sizeof(kWindowsZones[0]);
			i++) {
		if (strcasecmp(zone, kWindowsZones[i].windows) == 0) {
			name = kWindowsZones[i].iana;
			break;
		}
	}
	BTimeZone timeZone(name.String());
	BString id;
	if (timeZone.InitCheck() == B_OK && timeZone.ID() != "Etc/Unknown")
		id = name;
	fKnown[zone] = id;
	return id;
}


status_t
CalIcuZoneResolver::ToUtc(const char* zone, const CalICalDateTime& local,
	int64* utcSeconds) const
{
	if (zone == NULL || utcSeconds == NULL)
		return B_BAD_VALUE;
	BString id = ZoneId(zone);
	if (id.IsEmpty())
		return B_NAME_NOT_FOUND;
	CalICalDateTime fields(local);
	fields.dateOnly = false;
	fields.utc = false;
	fields.tzid = "";
	int64 wall;
	if (!fields.IsValid() || CalICalendar::ToEpoch(fields, &wall) != B_OK)
		return B_BAD_VALUE;

	const char* old = getenv("TZ");
	BString saved(old != NULL ? old : "");
	BString value(":");
	value << id;
	setenv("TZ", value.String(), 1);
	tzset();
	*utcSeconds = to_utc(wall);
	if (old != NULL)
		setenv("TZ", saved.String(), 1);
	else
		unsetenv("TZ");
	tzset();
	return B_OK;
}
