/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The entry points of the ical source add-on (HaikuCalendar/SourceAbi.h,
// standalone-calendar.md 8): settings string "url", normalised by
// IcalNormaliseUrl from libcal (shared with the Calendar's dialog, so the
// two agree); one fetch per instance through IcalFetch.


#include <atomic>
#include <new>

#include <Message.h>
#include <String.h>

#include <HaikuCalendar/BuildConfig.h>
#include <HaikuCalendar/SourceAbi.h>
#include <HaikuCalendar/Subscriptions.h>

#include "IcalFetch.h"


struct CalSourceInstance {
	const CalSourceHost*	host;
	BString					address;	// IcalNormaliseUrl's output
	std::atomic<bool>		cancelled{false};
};


namespace {


const CalSourceInfo kInfo = {
	sizeof(CalSourceInfo), CAL_SOURCE_ABI_MAJOR, CAL_SOURCE_ABI_MINOR, 0,
	CAL_SOURCE_CAP_NONE, "ical", "iCalendar", kCalVersionString,
	"Copyright 2026, Druware.", "http,https,webcal,webcals,file",
	"text/calendar,.ics", 900
};


status_t
ical_fetch(CalSourceInstance* instance, const CalFetchRequest* request,
	CalFetchResult* result)
{
	if (request == NULL || result == NULL || !CAL_HAS(request, deadline)
		|| !CAL_HAS(result, text) || result->calendar == NULL
		|| request->etag == NULL || request->last_modified == NULL)
		return B_BAD_VALUE;
	IcalFetchContext context = { instance->host, &instance->cancelled,
		IcalHttpGet };
	return IcalFetch(context, instance->address.String(), request, result);
}


void
ical_cancel(CalSourceInstance* instance)
{
	instance->cancelled = true;
}


void
ical_destroy(CalSourceInstance* instance)
{
	delete instance;
}


const CalSourceOps kOps = {
	sizeof(CalSourceOps), ical_fetch, ical_cancel, ical_destroy
};


}	// namespace


#pragma GCC visibility push(default)
extern "C" {


uint32
cal_source_abi_version(void)
{
	return CAL_SOURCE_ABI_VERSION;
}


const CalSourceInfo*
cal_source_info(void)
{
	return &kInfo;
}


status_t
cal_source_create(const CalSourceHost* host, const BMessage* settings,
	CalSourceInstance** instance, const CalSourceOps** ops)
{
	if (host == NULL || !CAL_HAS(host, cancel_requested) || instance == NULL
		|| ops == NULL)
		return B_BAD_VALUE;
	const char* url = NULL;
	if (settings == NULL || settings->FindString("url", &url) != B_OK) {
		host->set_error(host, "The subscription has no address");
		return B_BAD_VALUE;
	}
	BString address;
	BString error;
	if (IcalNormaliseUrl(url, &address, &error) != B_OK) {
		host->set_error(host, error.String());
		return B_BAD_VALUE;
	}
	CalSourceInstance* created = new(std::nothrow) CalSourceInstance;
	if (created == NULL)
		return B_NO_MEMORY;
	created->host = host;
	created->address = address;
	*instance = created;
	*ops = &kOps;
	return B_OK;
}


}
#pragma GCC visibility pop
