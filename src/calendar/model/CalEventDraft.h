/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_EVENT_DRAFT_H
#define CAL_EVENT_DRAFT_H


// The fields of the event window and their validation, UI-free, and the
// draft written into a parsed iCalendar object (sections 4.2 and 4.3 of
// docs/design/calendar-app.md, package CA-4).
//
// Times are the local wall-clock values the window edits. A timed event is
// [start, end) in the injected zone; an all-day event is the civil days
// start.date to end.date, both included (the time fields are ignored), and
// is never converted (section 3.5). A draft loaded from a file (FromCalendar)
// or given UTC times (SetTimes) remembers them: while its local fields still
// read as loaded, GetTimes gives back the exact UTC values, so an edit that
// leaves the times alone never moves an event, also not one in the hour
// repeated when daylight time ends.
//
// ApplyTo changes only the properties the editor owns, and only those whose
// value differs from the file's: SUMMARY, LOCATION and DESCRIPTION (removed
// when empty; cut to 254, 254 and 65536 bytes at a UTF-8 boundary when
// written), DTSTART and DTEND (UTC "Z" for a timed event, VALUE=DATE with an
// exclusive end for an all-day one; DURATION is removed with them) and the
// alarm (one VALARM whose TRIGGER is a duration before the start; any other
// alarm is "custom" and left alone). Every other property and component
// round trips; LAST-MODIFIED is never added.


#include <String.h>
#include <SupportDefs.h>

#include "CalTime.h"


class CalEventAttributes;
class CalICalComponent;


// alertMinutes values besides the minutes before the start (0: at the start).
static const int32 kCalAlertNone = -1;
static const int32 kCalAlertCustom = -2;	// an alarm the editor cannot show;
											// left alone

// The cuts on write (bytes): the indexed attribute limit for the title and
// location, 64 KiB for the notes.
static const int32 kCalTitleLimit = 254;
static const int32 kCalLocationLimit = 254;
static const int32 kCalNotesLimit = 65536;


enum CalDraftProblem {
	CAL_DRAFT_VALID = 0,
	CAL_DRAFT_BAD_START,				// not a valid date and time
	CAL_DRAFT_BAD_END,
	CAL_DRAFT_END_BEFORE_START,			// timed
	CAL_DRAFT_LAST_DAY_BEFORE_FIRST,	// all-day
	CAL_DRAFT_BAD_ALERT
};


class CalEventDraft {
public:
								CalEventDraft();

			BString				title;			// may be empty ("Untitled" is
												// only drawn, never written)
			BString				location;
			BString				notes;			// plain text
			BString				calendarKey;	// the calendar of a new event
												// (CalSource::key)
			bool				allDay;
			CalDateTime			start;
			CalDateTime			end;			// all-day: end.date is the
												// last day, included
			int32				alertMinutes;	// >= 0, kCalAlertNone or
												// kCalAlertCustom

			CalDraftProblem		Validate() const;

	// The draft of the event of a parsed VCALENDAR (the first VEVENT
	// without RECURRENCE-ID, else the first VEVENT, as
	// CalEventAttributes::Derive picks it). Its times are those Derive gives,
	// converted with zone (not for an all-day event). B_BAD_VALUE for a NULL
	// draft or a component that is not a VCALENDAR; Derive's refusal (no
	// VEVENT, a bad or unknown-zone DTSTART, ...) as returned, unless
	// stored (not NULL) has the times: the file's own CAL:start, CAL:end
	// and CAL:allday are taken then (a subscription's event whose zone
	// only the sync program's resolver knows, standalone-calendar.md 5.7).
	static	status_t			FromCalendar(const CalICalComponent& calendar,
									const CalZone& zone,
									CalEventDraft* draft,
									const CalEventAttributes* stored = NULL);

	// The times from UTC values, as the views and CalMove give them
	// (all-day: UTC midnights, end exclusive).
			void				SetTimes(int64 startUtc, int64 endUtc,
									bool allDay, const CalZone& zone);
	// The times in UTC (all-day: UTC midnights, end exclusive). B_BAD_VALUE
	// when the draft is not valid.
			status_t			GetTimes(const CalZone& zone, int64* startUtc,
									int64* endUtc) const;

	// Writes the draft into calendar's event as described above.
	// B_BAD_VALUE for an invalid draft or a component that is not a
	// VCALENDAR, B_BAD_DATA when it has no VEVENT; *calendar is unchanged
	// then.
			status_t			ApplyTo(CalICalComponent* calendar,
									const CalZone& zone) const;

	// text cut to at most limit bytes, never inside a UTF-8 sequence.
	static	BString				CutUtf8(const char* text, int32 limit);

private:
			bool				fHasBase;
			bool				fBaseAllDay;
			CalDateTime			fBaseStart;
			CalDateTime			fBaseEnd;
			int64				fBaseStartUtc;
			int64				fBaseEndUtc;
};


#endif	// CAL_EVENT_DRAFT_H
