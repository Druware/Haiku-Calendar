/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// A fake source add-on of the sync_server tests (HaikuCalendar/SourceAbi.h,
// standalone-calendar.md 7). Built by fixtures.mk in variants:
// FAKE_ID (the id, default "fake"), FAKE_VERSION (default "1-a") and
// FAKE_ABI_MAJOR (default the host's). What a fetch does comes from the
// subscription's settings:
//   string "mode"     "ok" (default): CAL_FETCH_OK with "blob" and "etag",
//                     or CAL_FETCH_NOT_MODIFIED when the request's etag is
//                     "etag"; "fail": B_ERROR, CAL_ERR_HTTP, the text
//                     "The server answered 503" and int32 "retry" as
//                     retry_after; "slow": waits int32 "seconds", ends with
//                     B_CANCELED as soon as cancel was called; "stuck":
//                     waits forever and ignores cancel; "throw": throws;
//                     "refuse": cal_source_create refuses with
//                     "The address is not valid"
//   string "blob"     the iCalendar text
//   string "etag"     the validator
// It logs "fetch with validators", "fetch without validators", "fetch
// started", "cancel seen" (INFO), never a setting.


#include <stdexcept>

#include <Message.h>
#include <OS.h>
#include <String.h>

#include <atomic>
#include <string.h>

#include <HaikuCalendar/SourceAbi.h>


#ifndef FAKE_ID
#define FAKE_ID "fake"
#endif
#ifndef FAKE_VERSION
#define FAKE_VERSION "1-a"
#endif
#ifndef FAKE_ABI_MAJOR
#define FAKE_ABI_MAJOR CAL_SOURCE_ABI_MAJOR
#endif


struct CalSourceInstance {
	const CalSourceHost*	host;
	BMessage				settings;
	std::atomic<bool>		cancelled{false};
};


namespace {


const CalSourceInfo kInfo = {
	sizeof(CalSourceInfo), FAKE_ABI_MAJOR, CAL_SOURCE_ABI_MINOR, 0, 0,
	FAKE_ID, "Fake", FAKE_VERSION, NULL, "fake", "", 900
};


void
say(const CalSourceInstance* instance, const char* text)
{
	instance->host->log(instance->host, CAL_SOURCE_LOG_INFO, text);
}


bool
cancelled(CalSourceInstance* instance)
{
	return instance->cancelled || instance->host->cancel_requested(
		instance->host);
}


void
copy_text(char* target, size_t size, const char* text)
{
	strncpy(target, text, size - 1);
	target[size - 1] = '\0';
}


status_t
fake_fetch(CalSourceInstance* instance, const CalFetchRequest* request,
	CalFetchResult* result)
{
	say(instance, request->etag[0] != '\0' || request->last_modified[0] != '\0'
		? "fetch with validators" : "fetch without validators");
	BString mode = instance->settings.GetString("mode", "ok");
	if (mode == "throw")
		throw std::runtime_error("fake failure");
	if (mode == "fail") {
		result->error_class = CAL_ERR_HTTP;
		result->retry_after = instance->settings.GetInt32("retry", 0);
		copy_text(result->text, sizeof(result->text),
			"The server answered 503");
		return B_ERROR;
	}
	if (mode == "slow" || mode == "stuck") {
		say(instance, "fetch started");
		bigtime_t end = system_time()
			+ instance->settings.GetInt32("seconds", 3600) * 1000000LL;
		bool stuck = mode == "stuck";
		while (stuck || system_time() < end) {
			if (!stuck && cancelled(instance)) {
				say(instance, "cancel seen");
				result->error_class = CAL_ERR_CANCELLED;
				copy_text(result->text, sizeof(result->text),
					"The refresh was cancelled");
				return B_CANCELED;
			}
			snooze(20000);
		}
	}
	BString etag = instance->settings.GetString("etag", "");
	if (!etag.IsEmpty() && etag == request->etag) {
		result->outcome = CAL_FETCH_NOT_MODIFIED;
		return B_OK;
	}
	result->outcome = CAL_FETCH_OK;
	*result->calendar = instance->settings.GetString("blob", "");
	copy_text(result->etag, sizeof(result->etag), etag.String());
	return B_OK;
}


void
fake_cancel(CalSourceInstance* instance)
{
	instance->cancelled = true;
}


void
fake_destroy(CalSourceInstance* instance)
{
	delete instance;
}


const CalSourceOps kOps = {
	sizeof(CalSourceOps), fake_fetch, fake_cancel, fake_destroy
};


}	// namespace


#pragma GCC visibility push(default)
extern "C" {


uint32
cal_source_abi_version(void)
{
	return ((uint32)FAKE_ABI_MAJOR << 16) | CAL_SOURCE_ABI_MINOR;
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
	if (BString(settings->GetString("mode", "")) == "refuse") {
		host->set_error(host, "The address is not valid");
		return B_BAD_VALUE;
	}
	CalSourceInstance* created = new CalSourceInstance;
	created->host = host;
	created->settings = *settings;
	*instance = created;
	*ops = &kOps;
	return B_OK;
}


}
#pragma GCC visibility pop
