/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_ICU_ZONE_RESOLVER_H
#define CAL_ICU_ZONE_RESOLVER_H


// The sync server's time zone resolver (standalone-calendar.md 5.7): any
// IANA zone name through libroot's ICU backend, for the TZIDs of a feed
// that CalEventZones does not know. ToUtc sets TZ=:<name>, calls tzset,
// searches the offset with localtime_r as CalOffsetZone::ToUtc does (the
// offsets a day before and a day after; a repeated local time is its first
// occurrence, a skipped one is read with the offset before the change) and
// restores TZ. libroot silently gives GMT for a name it does not know, so a
// name is used only when BTimeZone(name).ID() is not "Etc/Unknown"; an
// empty name is refused (BTimeZone("") is the system zone). A dozen
// common Windows zone names (Outlook feeds) are mapped to IANA names;
// every other name is B_NAME_NOT_FOUND, never guessed.
//
// Thread safety: none. TZ is process-global and libroot's tzset is not
// thread-safe, so the resolver is used on one thread only, and nothing
// else in the process may read the system zone while it runs.


#include <map>

#include <String.h>

#include <HaikuCalendar/EventAttributes.h>


class CalIcuZoneResolver : public CalZoneResolver {
public:
	virtual	status_t		ToUtc(const char* zone,
								const CalICalDateTime& local,
								int64* utcSeconds) const;
								// B_NAME_NOT_FOUND for an unknown or empty zone, B_BAD_VALUE for invalid fields or a NULL argument

	// The IANA name the resolver uses for zone: the Windows mapping
	// applied, "" when the zone is unknown.
			BString			ZoneId(const char* zone) const;

private:
	mutable	std::map<BString, BString> fKnown;	// zone -> ZoneId
};


#endif	// CAL_ICU_ZONE_RESOLVER_H
