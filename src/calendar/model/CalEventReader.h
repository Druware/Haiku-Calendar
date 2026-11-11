/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_EVENT_READER_H
#define CAL_EVENT_READER_H


// Reads one event file into a CalEvent with EmEventAttributes::Read and
// EmPimSyncAttributes::Read (section 3.2).
// Stub of package CA-0: CA-2 replaces this file and keeps the names and
// signatures below (docs/design/calendar-app.md sections 3 to 6).
// Nothing here has a body yet; no code calls it.


#include <Entry.h>
#include <SupportDefs.h>


struct CalEvent;


class CalEventReader {
public:
	static	status_t			Read(const entry_ref& ref, CalEvent* event);
};


#endif	// CAL_EVENT_READER_H
