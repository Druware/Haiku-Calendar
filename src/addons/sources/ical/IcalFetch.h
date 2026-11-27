/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef ICAL_FETCH_H
#define ICAL_FETCH_H


// One fetch of the ical add-on (standalone-calendar.md 8.2, 8.3): a local
// file, or an http(s) address through the HTTP seam with the add-on's own
// redirect loop, the status rules and the content check. The address is
// the output of IcalNormaliseUrl (an absolute path or an http:// or
// https:// URL). Every text it gives the host (the log line, the result's
// text) is free of the address: the log names the host only.


#include <atomic>

#include <HaikuCalendar/SourceAbi.h>

#include "IcalHttp.h"


struct IcalFetchContext {
	const CalSourceHost*		host;		// log and cancel_requested
	const std::atomic<bool>*	cancelled;	// the instance's cancel flag
	IcalHttpGetFunction			get;		// IcalHttpGet outside the tests
};


static const int32 kIcalMaxRedirects = 5;
static const bigtime_t kIcalConnectTimeout = 15000000;
static const bigtime_t kIcalTotalTimeout = 120000000;


// B_OK with result->outcome set (and result->calendar filled for
// CAL_FETCH_OK), else an error status with error_class and text set:
// B_CANCELED after a cancel.
status_t	IcalFetch(const IcalFetchContext& context, const char* address,
				const CalFetchRequest* request, CalFetchResult* result);

// After an optional UTF-8 byte order mark and white space, the text starts
// with BEGIN:VCALENDAR (ignoring case).
bool		IcalLooksLikeCalendar(const BString& text);


#endif	// ICAL_FETCH_H
