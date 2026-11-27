/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_EVENT_H
#define CAL_EVENT_H


// One event file as the views see it, read from its CAL:* and PIM:*
// attributes (docs/design/calendar-app.md section 3.2), and its identity
// across rewrites of its file.


#include <Entry.h>
#include <Node.h>
#include <String.h>
#include <SupportDefs.h>


// Identity across a rewrite of the file (every rewrite is a new node): the
// uid plus the recurrence id, or none. Ordered by uid, then no recurrence
// id before any, then the recurrence id.
struct CalKey {
								CalKey();
								CalKey(const char* uid);
								CalKey(const char* uid, int64 recurrenceId);

	BString		uid;
	bool		hasRecurrenceId;
	int64		recurrenceId;		// 0 when hasRecurrenceId is false

			bool				operator==(const CalKey& other) const;
			bool				operator!=(const CalKey& other) const;
			bool				operator<(const CalKey& other) const;
};


struct CalEvent {
								CalEvent();

	entry_ref	ref;
	node_ref	node;
	BString		sourceKey;			// the calendar it was found in
	BString		uid, summary, location, tz, status, error, etag;
	int64		start, end;			// UTC epoch seconds; all-day: UTC
									// midnights, end exclusive
	bool		allDay;
	bool		hasRrule;
	bool		hasRecurrenceId;
	int64		recurrenceId;
	bool		readonly, dirty, synced;	// PIM:readonly, PIM:dirty,
											// PIM:href present
	bool		sourceReadOnly;		// CAL:readonly: a subscription's mirror
									// (standalone-calendar.md 5.5); not a
									// series rule, so it is still drawn

	// A series master a sync materialised: PIM:readonly and no
	// CAL:recurrence_id (D5). Never drawn; its occurrences are files of
	// their own. A file with CAL:rrule and no PIM:readonly (a CalDAV or
	// hand-made series) is not a master: it is drawn once (section 3.4).
			bool				IsSeriesMaster() const;
			bool				IsRepeatMember() const;		// hasRecurrenceId
			bool				IsCancelled() const;	// status "CANCELLED"
			bool				IsViewOnly() const;
									// readonly || sourceReadOnly
									// || IsSeriesMaster()
			CalKey				Key() const;

	// The store's order: start, end, summary, then the key.
	static	bool				Before(const CalEvent& a, const CalEvent& b);
};


#endif	// CAL_EVENT_H
