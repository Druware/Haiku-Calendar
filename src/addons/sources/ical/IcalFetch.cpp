/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "IcalFetch.h"

#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <File.h>
#include <OS.h>
#include <String.h>


namespace {


const int64 kMiB = 1024 * 1024;


void
copy_text(char* target, size_t size, const char* text)
{
	strncpy(target, text, size - 1);
	target[size - 1] = '\0';
}


// Sets the failure and returns status.
status_t
fail(CalFetchResult* result, status_t status, int32 errorClass,
	const char* text)
{
	result->error_class = errorClass;
	copy_text(result->text, sizeof(result->text), text);
	return status;
}


void
say(const IcalFetchContext& context, int32 level, const BString& text)
{
	context.host->log(context.host, level, text.String());
}


bool
cancelled(void* cookie)
{
	const IcalFetchContext* context = (const IcalFetchContext*)cookie;
	return (context->cancelled != NULL && context->cancelled->load())
		|| context->host->cancel_requested(context->host);
}


bool
is_https(const BString& url)
{
	return url.ICompare("https://", 8) == 0;
}


bool
is_http(const BString& url)
{
	return url.ICompare("http://", 7) == 0;
}


// The host (and port) of an http(s) URL; IcalNormaliseUrl refused userinfo.
BString
host_of(const BString& url)
{
	int32 start = url.FindFirst("://");
	BString host(start < 0 ? "" : url.String() + start + 3);
	int32 end = host.FindFirst('/');
	int32 query = host.FindFirst('?');
	int32 fragment = host.FindFirst('#');
	if (end < 0 || (query >= 0 && query < end))
		end = query;
	if (end < 0 || (fragment >= 0 && fragment < end))
		end = fragment;
	if (end >= 0)
		host.Truncate(end);
	return host;
}


status_t
too_large(const CalFetchRequest* request, CalFetchResult* result)
{
	BString text;
	text.SetToFormat("The calendar is larger than %" B_PRId64 " MB",
		((int64)request->max_bytes + kMiB - 1) / kMiB);
	return fail(result, B_BUFFER_OVERFLOW, CAL_ERR_TOO_LARGE, text.String());
}


status_t
not_a_calendar(CalFetchResult* result)
{
	return fail(result, B_BAD_DATA, CAL_ERR_FORMAT,
		"The address did not return a calendar");
}


status_t
fetch_file(const char* path, const CalFetchRequest* request,
	CalFetchResult* result)
{
	BFile file(path, B_READ_ONLY);
	status_t status = file.InitCheck();
	if (status == B_ENTRY_NOT_FOUND)
		return fail(result, status, CAL_ERR_LOCAL, "The file was not found");
	struct stat st;
	if (status == B_OK)
		status = file.GetStat(&st);
	if (status == B_OK && !S_ISREG(st.st_mode))
		status = B_IS_A_DIRECTORY;
	if (status != B_OK)
		return fail(result, status, CAL_ERR_LOCAL, "The file cannot be read");

	BString validator;
	validator.SetToFormat("mtime:%" B_PRId64, (int64)st.st_mtime);
	if (validator == request->last_modified) {
		result->outcome = CAL_FETCH_NOT_MODIFIED;
		return B_OK;
	}
	if (st.st_size > (off_t)request->max_bytes)
		return too_large(request, result);

	BString* text = result->calendar;
	text->Truncate(0);
	if (st.st_size > 0) {
		char* buffer = text->LockBuffer(st.st_size);
		if (buffer == NULL)
			return fail(result, B_NO_MEMORY, CAL_ERR_LOCAL,
				"The file cannot be read");
		ssize_t read = file.ReadAt(0, buffer, st.st_size);
		text->UnlockBuffer(read > 0 ? read : 0);
		if (read != st.st_size) {
			text->Truncate(0);
			return fail(result, read < 0 ? (status_t)read : B_IO_ERROR,
				CAL_ERR_LOCAL, "The file cannot be read");
		}
	}
	if (!IcalLooksLikeCalendar(*text)) {
		text->Truncate(0);
		return not_a_calendar(result);
	}
	copy_text(result->last_modified, sizeof(result->last_modified),
		validator.String());
	result->outcome = CAL_FETCH_OK;
	return B_OK;
}


// The answer to a final (not redirected) HTTP response.
status_t
answer(const CalFetchRequest* request, IcalHttpResponse& response,
	status_t transport, CalFetchResult* result)
{
	int32 code = response.httpStatus;
	BString text;
	switch (code) {
		case 200:
			if (response.tooLarge)
				return too_large(request, result);
			if (transport != B_OK)
				return fail(result, transport, CAL_ERR_NETWORK,
					"The connection was lost");
			if (!IcalLooksLikeCalendar(response.body))
				return not_a_calendar(result);
			result->calendar->Adopt(response.body);
			// Only a 200 sets validators; one that does not fit is not kept
			// (a cut validator would never match).
			if (response.etag.Length() < (int32)sizeof(result->etag))
				copy_text(result->etag, sizeof(result->etag),
					response.etag.String());
			if (response.lastModified.Length()
					< (int32)sizeof(result->last_modified)) {
				copy_text(result->last_modified,
					sizeof(result->last_modified),
					response.lastModified.String());
			}
			result->outcome = CAL_FETCH_OK;
			return B_OK;
		case 304:
			result->outcome = CAL_FETCH_NOT_MODIFIED;
			return B_OK;
		case 401:
		case 403:
			text.SetToFormat("The server refused access (HTTP %" B_PRId32 ")",
				code);
			break;
		case 404:
			text = "Not found (HTTP 404)";
			break;
		case 410:
			text = "The calendar no longer exists (HTTP 410)";
			break;
		case 429:
		case 503:
			text.SetToFormat("The server is busy (HTTP %" B_PRId32 ")", code);
			result->retry_after = response.retryAfter;
			break;
		default:
			text.SetToFormat("HTTP error %" B_PRId32, code);
			break;
	}
	return fail(result, B_ERROR, CAL_ERR_HTTP, text.String());
}


status_t
fetch_url(const IcalFetchContext& context, const char* address,
	const CalFetchRequest* request, CalFetchResult* result, int32* redirects)
{
	bigtime_t deadline = system_time() + kIcalTotalTimeout;
	if (request->deadline > 0 && request->deadline < deadline)
		deadline = request->deadline;

	BString url(address);
	for (*redirects = 0; ; (*redirects)++) {
		IcalHttpRequest hop;
		hop.url = url;
		hop.etag = request->etag;
		// A file's validator means nothing to a server.
		if (strncmp(request->last_modified, "mtime:", 6) != 0)
			hop.lastModified = request->last_modified;
		hop.maxBytes = request->max_bytes;
		hop.connectTimeout = kIcalConnectTimeout;
		hop.deadline = deadline;
		hop.cancelled = cancelled;
		hop.cancelCookie = (void*)&context;
		IcalHttpResponse response;
		status_t transport = context.get(hop, &response);

		if (response.cancelled || cancelled((void*)&context))
			return fail(result, B_CANCELED, CAL_ERR_CANCELLED,
				"The refresh was cancelled");
		if (response.timedOut)
			return fail(result, B_TIMED_OUT, CAL_ERR_TIMEOUT,
				"The server did not answer in time");
		if (response.httpStatus == 0 && response.tlsRefused)
			return fail(result, B_NOT_ALLOWED, CAL_ERR_TLS,
				"The server's certificate was refused");
		if (response.httpStatus == 0)
			return fail(result, transport != B_OK ? transport : B_IO_ERROR,
				CAL_ERR_NETWORK, "The server cannot be reached");

		int32 code = response.httpStatus;
		bool redirect = code == 301 || code == 302 || code == 303
			|| code == 307 || code == 308;
		if (!redirect || response.location.IsEmpty())
			return answer(request, response, transport, result);
		if (*redirects == kIcalMaxRedirects)
			return fail(result, B_ERROR, CAL_ERR_HTTP,
				"The address redirects too many times");
		if (is_https(url) && !is_https(response.location))
			return fail(result, B_NOT_ALLOWED, CAL_ERR_HTTP,
				is_http(response.location)
					? "The address redirects to an unencrypted page"
					: "The address redirects to an unsupported address");
		if (!is_https(response.location) && !is_http(response.location))
			return fail(result, B_NOT_ALLOWED, CAL_ERR_HTTP,
				"The address redirects to an unsupported address");
		// A permanent redirect does not change the stored address.
		url = response.location;
	}
}


}	// namespace


bool
IcalLooksLikeCalendar(const BString& text)
{
	const char* p = text.String();
	if (strncmp(p, "\xef\xbb\xbf", 3) == 0)
		p += 3;
	while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
		p++;
	return strncasecmp(p, "BEGIN:VCALENDAR", 15) == 0;
}


status_t
IcalFetch(const IcalFetchContext& context, const char* address,
	const CalFetchRequest* request, CalFetchResult* result)
{
	bigtime_t start = system_time();
	bool local = address[0] == '/';
	int32 redirects = 0;
	status_t status = local ? fetch_file(address, request, result)
		: fetch_url(context, address, request, result, &redirects);

	BString line(local ? "local file" : host_of(address).String());
	line << ": ";
	if (status != B_OK)
		line << result->text;
	else if (result->outcome == CAL_FETCH_NOT_MODIFIED)
		line << "not modified";
	else
		line << result->calendar->Length() << " bytes";
	if (redirects > 0)
		line << ", " << redirects << " redirect" << (redirects > 1 ? "s" : "");
	line << " in " << (system_time() - start) / 1000 << " ms";
	say(context, status == B_OK ? CAL_SOURCE_LOG_INFO : CAL_SOURCE_LOG_WARNING,
		line);
	return status;
}
