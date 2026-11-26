/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_IMPORT_H
#define CAL_IMPORT_H


// Opening calendar files and the opt-in binding of text/calendar (section
// 5.5 of docs/design/calendar-app.md, package CA-12). UI-free.
//
// Import. A calendar file from outside the calendar root (a downloaded
// invitation, say) is read and parsed with CalICalendar::Parse; each VEVENT
// becomes one CalImportItem: a VCALENDAR of its own holding a copy of that
// VEVENT and of the VTIMEZONE components its TZID parameters name, with a
// floating DTSTART or DTEND (a wall-clock time "wherever you are") turned
// into UTC in the display zone, and the title and times
// CalEventAttributes::Derive gives for it (the preview). Add writes one item
// as a new event by the create path of section 4.3: a new UID (CalNewUuid)
// and DTSTAMP now replace the file's, everything else of the VEVENT stays
// (description, attendees, alarms, unknown properties), and
// CalPimStore::CreateLocalEvent writes it with no account id into the
// chosen calendar's directory, so the daemon's scan uploads it to a synced
// calendar. The file itself is never copied. Refused, and never added: a
// VEVENT with RRULE, RDATE or EXRULE (a series: neither the editor nor the
// daemon's push handles repeat rules, sections 4.1 and Q5) or with
// RECURRENCE-ID (one instance of a series), and one Derive refuses (no
// DTSTART, a time zone CalEventZones does not know, an end before the
// start). VTODO, VJOURNAL and the other components are not events and are
// left out.
//
// Opening. IsBelow tells a file inside the calendar root (an event file,
// opened in its event window) from one elsewhere (previewed and imported).
//
// The preferred application of text/calendar. The build and the installer
// never change it (the type is not this project's). CalPreferredApp is the
// user's opt-in from the menu: Use remembers the type's preferred
// application in CalSettings (the "remembered empty" form when there was
// none) and makes the Calendar the preferred one; StopUsing gives the
// remembered one back. The database is injected, so tests use a fake or a
// scratch type, never text/calendar.


#include <vector>

#include <Entry.h>
#include <String.h>
#include <SupportDefs.h>

#include <HaikuCalendar/ICalendar.h>


class CalSettings;
class CalZone;
struct CalSource;
struct CalWriteResult;


// #pragma mark - Import


enum CalImportProblem {
	CAL_IMPORT_OK = 0,
	CAL_IMPORT_REPEATING,		// RRULE, RDATE, EXRULE or RECURRENCE-ID
	CAL_IMPORT_UNUSABLE			// Derive refused it (CalImportItem::error)
};


// One VEVENT of a file.
struct CalImportItem {
								CalImportItem();

	int32						index;		// among the file's VEVENTs, from 0
	CalImportProblem			problem;
	BString						error;		// Derive's text when UNUSABLE
	CalICalComponent			calendar;	// what Add writes, before the new
											// UID and DTSTAMP
	BString						summary;	// for the preview
	BString						location;
	bool						hasTimes;	// Derive gave start and end
	int64						start;		// UTC; all-day: UTC midnights,
	int64						end;		// end exclusive
	bool						allDay;
};


class CalImport {
public:
	// Parse's own limit on the input.
	static constexpr off_t		kMaxFileBytes = 4 * 1024 * 1024;

	// The text of the file at ref (symbolic links followed). B_BAD_VALUE
	// for something that is not a file, B_BUFFER_OVERFLOW over
	// kMaxFileBytes, B_IO_ERROR when it shrank while it was read, a
	// Storage Kit error as returned.
	static	status_t			ReadFile(const entry_ref& ref, BString* text);

	// The items of a calendar text, in the order of its VEVENTs, with
	// floating times read in zone. B_BAD_DATA with Parse's message when the
	// text is not iCalendar; B_OK with no items when it has no VEVENT.
	static	status_t			Parse(const char* text, size_t length,
									const CalZone& zone,
									std::vector<CalImportItem>* items,
									BString* error);

	// How many items Add accepts.
	static	int32				CountAddable(
									const std::vector<CalImportItem>& items);

	// The calendar Add writes for item: its copy with a new UID and
	// DTSTAMP = now (UTC epoch seconds). B_NOT_ALLOWED for a refused item.
	static	status_t			MakeEvent(const CalImportItem& item,
									int64 now, CalICalComponent* calendar);

	// Writes item as a new event in calendar's directory (see above).
	// *result is filled as CalEventWriter::Create fills it (a create, for
	// the undo stack). B_NOT_ALLOWED for a refused item, B_BAD_VALUE for a
	// calendar without a path; CreateLocalEvent's error (and text in
	// result->error) otherwise. Nothing is written on an error.
	static	status_t			Add(const CalImportItem& item,
									const CalSource& calendar, int64 now,
									CalWriteResult* result);

	// Whether path names something inside the directory root (not root
	// itself). Both are normalised first when they exist.
	static	bool				IsBelow(const char* root, const char* path);
};


// #pragma mark - Preferred application


// The two MIME database operations of the opt-in, for one type.
class CalMimeDatabase {
public:
	virtual						~CalMimeDatabase();

	// B_OK with "" when the type has no preferred application.
	virtual	status_t			GetPreferredApp(const char* type,
									BString* signature) = 0;
	// "" removes the preferred application.
	virtual	status_t			SetPreferredApp(const char* type,
									const char* signature) = 0;
};


// BMimeType and the registrar.
class CalSystemMimeDatabase : public CalMimeDatabase {
public:
	virtual	status_t			GetPreferredApp(const char* type,
									BString* signature);
	virtual	status_t			SetPreferredApp(const char* type,
									const char* signature);
};


class CalPreferredApp {
public:
	// The choice is in effect: Use ran and StopUsing has not since.
	static	bool				InEffect(const CalSettings& settings);

	// Remembers the type's preferred application in settings ("" when it
	// has none, or when it is signature already) and makes signature the
	// preferred one. While the choice is in effect the remembered one is
	// kept and signature is set again. On an error the settings are
	// unchanged.
	static	status_t			Use(CalMimeDatabase& database,
									const char* type, const char* signature,
									CalSettings* settings);

	// Gives the remembered application back (SetPreferredApp, "" for none)
	// when the type's preferred application is still signature, and then
	// forgets it; a choice made since (in FileTypes, say) is kept.
	// *restored (may be NULL) tells whether the database was changed. B_OK
	// and nothing done when the choice is not in effect. On an error the
	// choice stays in effect.
	static	status_t			StopUsing(CalMimeDatabase& database,
									const char* type, const char* signature,
									CalSettings* settings,
									bool* restored = NULL);
};


#endif	// CAL_IMPORT_H
