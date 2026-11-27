/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef ICAL_HTTP_H
#define ICAL_HTTP_H


// The HTTP seam of the ical add-on (standalone-calendar.md 8.2): one GET,
// no redirects followed, strict TLS. IcalHttpGet (IcalHttp.cpp) is the only
// code of the add-on that uses network headers; the redirect loop, the
// status rules and the content check are in IcalFetch.cpp, which takes the
// seam as a function so the tests can put a fake transport there.


#include <String.h>
#include <SupportDefs.h>


struct IcalHttpRequest {
								IcalHttpRequest();

	BString						url;			// absolute http:// or https://
	BString						etag;			// If-None-Match when not empty
	BString						lastModified;	// If-Modified-Since when not empty
	uint32						maxBytes;		// body limit
	bigtime_t					connectTimeout;	// until the connection is open
	bigtime_t					deadline;		// system_time() of the end
	// Polled every 100 ms; true stops the request.
	bool						(*cancelled)(void* cookie);
	void*						cancelCookie;
};


struct IcalHttpResponse {
								IcalHttpResponse();

	int32						httpStatus;		// 0 when no answer arrived
	bool						tlsRefused;		// a certificate was refused
	bool						timedOut;		// a timeout or the deadline ended it
	bool						cancelled;
	bool						tooLarge;		// the body passed maxBytes
	BString						location;		// resolved against url; "" if none or unusable
	BString						etag;
	BString						lastModified;
	int32						retryAfter;		// seconds (number or HTTP date), 0 if none
	BString						body;
};


// The transport status: B_OK when the whole answer arrived (httpStatus is
// then set), else the error that ended it. Never throws.
typedef status_t (*IcalHttpGetFunction)(const IcalHttpRequest& request,
	IcalHttpResponse* response);

// The legacy client (BHttpRequest of libnetservices.a).
status_t	IcalHttpGet(const IcalHttpRequest& request,
				IcalHttpResponse* response);


#endif	// ICAL_HTTP_H
