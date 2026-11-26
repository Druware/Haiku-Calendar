/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_EVENT_READER_H
#define CAL_EVENT_READER_H


// Reads one event file into a CalEvent with CalEventAttributes::Read and
// CalPimSyncAttributes::Read (docs/design/calendar-app.md section 3.2). The
// file is never parsed. CAL:description, CAL:organizer, CAL:attendees and
// CAL:categories are left to the event window.


#include <Entry.h>
#include <SupportDefs.h>


struct CalEvent;


class CalEventReader {
public:
	// Fills every field of *event but sourceKey (the store's), which is
	// left as it was. B_OK; B_BAD_TYPE for a file whose BEOS:TYPE is not
	// text/calendar (or has none); B_NAME_NOT_FOUND for one without
	// CAL:start or CAL:end; both are files to skip, not errors. B_BUSY when
	// the node stayed busy (being replaced) over kBusyRetries reads; any
	// other error as the Storage Kit or the kit reader returned it (a
	// CAL:* or PIM:* attribute of the wrong type is B_BAD_TYPE too). *event
	// is changed only on B_OK.
	static	status_t			Read(const entry_ref& ref, CalEvent* event);

	static	constexpr int32		kBusyRetries = 5;		// 1 ms apart
};


#endif	// CAL_EVENT_READER_H
