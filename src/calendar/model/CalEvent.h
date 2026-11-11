/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_EVENT_H
#define CAL_EVENT_H


// One event file as the views see it, read from its CAL:* and PIM:*
// attributes (section 3.2), and its identity across daemon rewrites.
// Stub of package CA-0: CA-2 replaces this file and keeps the names and
// signatures below (docs/design/calendar-app.md sections 3 to 6).
// Nothing here has a body yet; no code calls it.


#include <Entry.h>
#include <Node.h>
#include <String.h>
#include <SupportDefs.h>


// Identity across a daemon rewrite (every rewrite is a new node): the
// uid plus the recurrence id, or none.
struct CalKey {
	BString		uid;
	bool		hasRecurrenceId;
	int64		recurrenceId;
};


struct CalEvent {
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

	bool		IsSeriesMaster() const;		// readonly && !hasRecurrenceId (D5)
	bool		IsRepeatMember() const;		// hasRecurrenceId
	bool		IsCancelled() const;		// status == "CANCELLED"
	bool		IsViewOnly() const;			// readonly || IsSeriesMaster()
	CalKey		Key() const;
};


#endif	// CAL_EVENT_H
