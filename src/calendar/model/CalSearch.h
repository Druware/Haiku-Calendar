/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_SEARCH_H
#define CAL_SEARCH_H


// Search (section 3.6 of docs/design/calendar-app.md, package CA-5): the
// query on CAL:summary and CAL:location, and the grouping of the events it
// finds into result rows.
//
// The pattern. BFS matches a quoted query string as a wildcard pattern in
// which '*' is any run of characters, '?' one character and "[...]" a set;
// the file system's parser drops every backslash of the value before
// matching (QueryParser CopyString), so a backslash cannot escape a
// wildcard. BuildPattern therefore escapes with sets: '*' becomes "[*]",
// '?' "[?]" and '[' "[[]"; a backslash, which no pattern can match
// literally, becomes '?'. Case is folded the way BQuery::PushString(text,
// true) does it, every letter with distinct cases becoming "[xX]"
// (BUnicodeChar), so the comparison is case-insensitive for any script.
// White space at either end is trimmed and each inner space becomes '*' as
// in PushString (and Tracker's Find): "team review" finds "Team weekly
// review". The result is wrapped in '*' ("contains"). A pattern is cut, at
// a whole character, to kMaxPatternBytes, inside the file system's limit of
// 255 bytes for a query value (B_FILE_NAME_LENGTH with its NUL) and the
// 254 byte limit of indexed strings. Empty text, text that is only
// wildcards and spaces, and text that is not UTF-8 are refused (no query).
//
// The query. CAL:summary is indexed; CAL:location is not (CalCreatePimIndices
// indexes CAL:start, CAL:end, CAL:uid, CAL:summary, CAL:calendar), and a
// BFS equation on an attribute without an index contributes nothing to an
// "or". The predicate is therefore
//   (CAL:summary == p) || ((CAL:start >= INT64_MIN) && (CAL:location == p))
// whose second half walks the CAL:start index (every event file) and tests
// the location of each; the file system may report a file that matches
// both halves twice, and CalBQuerySearch reports it once.
//
// The grouping. Group drops series masters (D5: PIM:readonly without
// CAL:recurrence_id) and folds the events that share a non-empty CAL:uid
// into one row showing the nearest occurrence that has not ended (or, when
// all have ended, the latest one) with "repeats" set. Rows that have not
// ended come first by start, then the ended ones by start descending, at
// most kCalSearchMaxRows. All-day events are placed at the local midnights
// of their civil dates (D6). The path filter of the range query (calendar
// root, enabled calendars, not in a Trash) is the caller's: Group expects
// events that passed it.


#include <vector>

#include <Entry.h>
#include <String.h>
#include <SupportDefs.h>

#include "CalEvent.h"


class BQuery;
class BVolume;
class CalZone;


static const int32 kCalSearchMaxRows = 500;


struct CalSearchRow {
	CalEvent			event;		// the occurrence shown
	int32				count;		// events in the group (1 or more)
	bool				repeats;	// count > 1, or the event is a repeat
									// member or carries an RRULE
};


struct CalSearchResult {
	std::vector<CalSearchRow> rows;	// at most kCalSearchMaxRows
	int32				totalRows;	// before the cut
	bool				truncated;	// totalRows > rows.size()
};


class CalSearch {
public:
	static constexpr int32		kMaxPatternBytes = 254;

	// The BFS pattern for text (see above); B_BAD_VALUE when text is
	// refused, *pattern then empty.
	static	status_t			BuildPattern(const char* text,
									BString* pattern);
	// Pushes the predicate for text onto an empty query. B_BAD_VALUE when
	// text is refused (nothing pushed), or a BQuery error.
	static	status_t			Build(const char* text, BQuery* query);

	// Rows from the events a search found (see above). now is UTC epoch
	// seconds, zone the display zone.
	static	void				Group(const std::vector<CalEvent>& events,
									int64 now, const CalZone& zone,
									CalSearchResult* result);
};


// Runs a search once (not live) on one volume, the one that holds the
// calendar root, and returns the matching files: each once, none whose name
// starts with a dot (CalPimStore's temporaries). The caller reads them
// (CalEventReader), filters them like the range query and groups them.
// Runs on the store's worker, never on a window thread.
class CalBQuerySearch {
public:
	static	status_t			Find(const BVolume& volume, const char* text,
									std::vector<entry_ref>* refs);
};


#endif	// CAL_SEARCH_H
