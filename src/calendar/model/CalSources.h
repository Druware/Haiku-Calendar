/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_SOURCES_H
#define CAL_SOURCES_H


// The calendars: the directories two levels below the calendar root,
// grouped by account directory (section 3.1).
// Stub of package CA-0: CA-2 replaces this file and keeps the names and
// signatures below (docs/design/calendar-app.md sections 3 to 6).
// Nothing here has a body yet; no code calls it.


#include <Node.h>
#include <String.h>
#include <SupportDefs.h>


struct CalSource {
	BString		key;				// <account directory>/<calendar directory>
	BString		accountName;
	BString		calendarName;
	node_ref	node;
	BString		path;
	BString		collectionHref;		// PIM:collection_href, "" for a local
									// calendar
	int64		lastSync;			// PIM:last_sync
	bool		enabled;
	int32		colourIndex;
};


class CalSourceModel;


#endif	// CAL_SOURCES_H
