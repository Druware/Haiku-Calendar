/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_CALENDAR_EVENT_ATTRIBUTES_H
#define HAIKU_CALENDAR_EVENT_ATTRIBUTES_H


// The CAL:* attributes of an event file derived from its iCalendar object
// (docs/PLAN.md section 3.5, sections 3.6 and 3.12 of docs/design/phase5.md,
// package P5-4b), and the small built-in time zone table of section 3.6.
// Implemented in src/libcal. Pure code, no global state.
//
// The event. The first VEVENT without RECURRENCE-ID is the object's event
// (a series master or a single event); when every VEVENT has one (an
// override stored alone), the first VEVENT, and CAL:recurrence_id is set.
//
// Times. CAL:start, CAL:end, CAL:recurrence_id and CAL:last_modified are
// UTC epoch seconds. A UTC value is taken as is; a TZID value is converted
// with CalEventZones, else with the resolver given to Derive (if any), and
// an unknown zone is B_NOT_SUPPORTED (never guessed); a floating value and
// a DATE (midnight) are resolved in the floating zone given to Derive (NULL
// or "" means UTC). CAL:end is DTEND, else DTSTART plus DURATION, else
// DTSTART plus one day for a DATE and DTSTART itself for a DATE-TIME (RFC
// 5545 3.6.1). An end before the start is B_BAD_DATA.
//
// Values. CAL:description is the unescaped DESCRIPTION cut to at most 1024
// bytes at a UTF-8 character boundary. CAL:tz is the TZID of DTSTART, else
// the X-EM-TZID property (the Windows zone name the Graph mapper keeps).
// CAL:organizer and every CAL:attendees entry are the address without a
// leading "mailto:" (any case); attendees and categories (every CATEGORIES
// property, every item) are joined with ", ". CAL:status is the STATUS
// value in upper case. CAL:rrule is the first RRULE value as written.
// CAL:allday is written whenever CAL:start is (true for a DATE DTSTART).
// CAL:type is "event"; CAL:calendar is the collection name the caller
// gives. Absent properties give absent attributes. VTODO is not derived in
// this phase (CAL:due and CAL:percent are never set).


#include <stddef.h>

#include <String.h>
#include <SupportDefs.h>


class BMessage;
class BNode;
class CalICalComponent;
struct CalICalDateTime;


// #pragma mark - CalEventZones


// The built-in zones of section 3.6: "UTC" (also "Etc/UTC"), the Windows
// names Pacific, Mountain, Central and Eastern Standard Time (US rules since
// 2007: daylight time from the second Sunday of March 02:00 local to the
// first Sunday of November 02:00 local), W. Europe, Central Europe and GMT
// Standard Time (EU rules since 1996: the last Sunday of March 01:00 UTC to
// the last Sunday of October 01:00 UTC), each also under the IANA name of
// its main city (America/Los_Angeles, America/Denver, America/Chicago,
// America/New_York, Europe/Berlin, Europe/Budapest, Europe/London), because
// TZIDs in iCalendar files written by other programs are usually IANA
// names. Names compare case-insensitively. A local time in a year before a
// zone's rules began is B_NOT_SUPPORTED. A local time that does not exist
// (the hour skipped in spring) is read with the offset before the change, a
// local time that occurs twice is the first occurrence (RFC 5545 3.3.5).
class CalEventZones {
public:
	static	bool			IsKnown(const char* name);
	static	status_t		ToUtc(const char* zone, const CalICalDateTime& local,
								int64* utcSeconds);
								// the fields of local are read as wall-clock time in zone (dateOnly, utc and tzid are ignored); B_NAME_NOT_FOUND for an unknown zone, B_BAD_VALUE for invalid fields
};


// #pragma mark - CalZoneResolver


// Time zones CalEventZones does not know (standalone-calendar.md 5.7):
// Derive asks a resolver, when it is given one, for a zone name
// CalEventZones::ToUtc answers with B_NAME_NOT_FOUND. ToUtc has the
// contract of CalEventZones::ToUtc: B_NAME_NOT_FOUND for a zone the
// resolver does not know either (never guessed).
class CalZoneResolver {
public:
	virtual					~CalZoneResolver();

	virtual	status_t		ToUtc(const char* zone,
								const CalICalDateTime& local,
								int64* utcSeconds) const = 0;
};


// #pragma mark - CalEventAttributes


class CalEventAttributes {
public:
							CalEventAttributes();

	static	status_t		Derive(const CalICalComponent& calendar,
								const char* calendarName,
								CalEventAttributes* out, BString* error,
								const char* floatingZone = NULL,
								const CalZoneResolver* resolver = NULL);
								// B_OK; B_BAD_DATA (no VEVENT, no or bad DTSTART, bad DTEND or DURATION, end before start, bad RECURRENCE-ID or LAST-MODIFIED), B_NOT_SUPPORTED (a zone not in CalEventZones, or before its rules), B_BAD_VALUE (NULL out or error, calendar not a VCALENDAR); *error says which property

			status_t		ToMessage(BMessage* attributes) const;
								// one field per present attribute, named as the attribute, typed as it is stored: B_STRING_TYPE, B_INT64_TYPE, B_BOOL_TYPE (CAL:allday); existing fields of those names are replaced
	static	const char* const*	Names();	// every CAL:* name Derive can set, NULL-terminated, for removing stale attributes

	static	constexpr size_t	kDescriptionLimit = 1024;	// bytes

			// The derived values; a has* flag or an empty string means absent.
			BString			uid;			// CAL:uid
			BString			summary;		// CAL:summary
			BString			location;		// CAL:location
			BString			description;	// CAL:description
			bool			hasStart;
			int64			start;			// CAL:start
			int64			end;			// CAL:end (set with start)
			bool			allDay;			// CAL:allday (set with start)
			BString			tz;				// CAL:tz
			BString			rrule;			// CAL:rrule
			bool			hasRecurrenceId;
			int64			recurrenceId;	// CAL:recurrence_id
			BString			status;			// CAL:status
			BString			organizer;		// CAL:organizer
			BString			attendees;		// CAL:attendees
			BString			categories;		// CAL:categories
			BString			calendar;		// CAL:calendar
			BString			type;			// CAL:type
			bool			hasLastModified;
			int64			lastModified;	// CAL:last_modified

	// Reads every name of Names() back from a node, in the types ToMessage
	// gives them (the reader of the Calendar application, section 9 G1 of
	// docs/design/calendar-app.md). An absent attribute is an absent value
	// (empty string, false has* flag); hasStart is true only when CAL:start
	// and CAL:end are both present (Derive sets them together), and allDay
	// is read whether or not they are. A string's trailing NUL is dropped.
	// B_OK also when none is present; B_BAD_VALUE for a NULL out or an
	// uninitialised node; B_BAD_TYPE for an attribute of another type or
	// size; B_BAD_DATA for a string over kReadStringLimit bytes; a read
	// error as returned. *out is changed only on B_OK.
	static	status_t		Read(BNode& node, CalEventAttributes* out);

	static	constexpr size_t	kReadStringLimit = 65536;	// bytes
};


#endif	// HAIKU_CALENDAR_EVENT_ATTRIBUTES_H
