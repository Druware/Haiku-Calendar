/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// IcalHttpGet: one GET through the legacy private client (BHttpRequest of
// libnetservices.a, docs/spikes/standalone-calendar.md U1/U2), derived from
// the same author's Enhanced Mail EmHttpClient (src/kit/http/HttpClient.cpp)
// with everything but GET left out. The only file of the add-on with
// network headers (standalone-calendar.md 8.2).
//
// - Every request has its own BUrlContext: a certificate a listener accepts
//   would be cached in a shared one. No proxy, no cookies kept.
// - SetFollowLocation(false): a 3xx comes back with its Location, which is
//   resolved here against the request's URL; IcalFetch runs the loop.
// - Strict TLS: CertificateVerificationFailed records the refusal and
//   returns false. The client then ends with status code 0 and an empty
//   body, so status 0 after a refusal is a TLS failure.
// - Accept-Encoding is never set: the client sends "gzip" itself and decodes
//   the answer; a second header would be sent twice.
// - BUrlRequest::SetTimeout reaches only an existing socket, so the calling
//   thread is the watchdog: it waits on a semaphore RequestCompleted
//   releases, waking every 100 ms for the cancel check, the connect timeout
//   (until ConnectionOpened) and the deadline, and calls Stop(), which
//   closes the socket and joins the request thread. It never polls with
//   wait_for_thread_etc (on Haiku that resumes the thread and makes its
//   next interruptible wait fail at once).
// - The body sink refuses to grow past maxBytes; the client then ends with
//   the sink's error.
// - DebugMessage is dropped: it carries header values and the body.
// Side effect: every request thread installs an empty SIGUSR1 handler for
// the whole team (Stop() interrupts blocking calls with it). Host name
// resolution cannot be interrupted, so a cancel then waits for it.


#include "IcalHttp.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <atomic>
#include <new>

#include <HaikuCalendar/BuildConfig.h>
#include <DataIO.h>
#include <OS.h>
#include <Url.h>

#include <HttpHeaders.h>
#include <HttpRequest.h>
#include <HttpResult.h>
#include <UrlContext.h>
#include <UrlProtocolListener.h>
#include <UrlProtocolRoster.h>
#include <UrlRequest.h>


using BPrivate::Network::BHttpHeaders;
using BPrivate::Network::BHttpRequest;
using BPrivate::Network::BHttpResult;
using BPrivate::Network::BUrlContext;
using BPrivate::Network::BUrlProtocolDebugMessage;
using BPrivate::Network::BUrlProtocolListener;
using BPrivate::Network::BUrlProtocolRoster;
using BPrivate::Network::BUrlRequest;


IcalHttpRequest::IcalHttpRequest()
	:
	maxBytes(0),
	connectTimeout(0),
	deadline(0),
	cancelled(NULL),
	cancelCookie(NULL)
{
}


IcalHttpResponse::IcalHttpResponse()
	:
	httpStatus(0),
	tlsRefused(false),
	timedOut(false),
	cancelled(false),
	tooLarge(false),
	retryAfter(0)
{
}


namespace {


const bigtime_t kPollInterval = 100000;


// The body up to a limit; written on the request thread, read after it was
// joined.
class BodySink : public BDataIO {
public:
	BodySink(size_t limit)
		:
		fLimit(limit),
		fTooLarge(false)
	{
	}

	virtual ssize_t Write(const void* buffer, size_t size)
	{
		if (size > fLimit - fData.BufferLength()) {
			fTooLarge = true;
			return B_DEVICE_FULL;
		}
		return fData.Write(buffer, size);
	}

	bool TooLarge() const
	{
		return fTooLarge;
	}

	status_t CopyTo(BString* body) const
	{
		size_t length = fData.BufferLength();
		body->Truncate(0);
		if (length == 0)
			return B_OK;
		char* out = body->LockBuffer(length);
		if (out == NULL)
			return B_NO_MEMORY;
		memcpy(out, fData.Buffer(), length);
		body->UnlockBuffer(length);
		return B_OK;
	}

private:
	BMallocIO	fData;
	size_t		fLimit;
	bool		fTooLarge;
};


// The callbacks of one request, on the request thread.
class Listener : public BUrlProtocolListener {
public:
	Listener()
		:
		fConnected(false),
		fRefused(false),
		fDone(create_sem(0, "ical:http done"))
	{
	}

	~Listener()
	{
		if (fDone >= 0)
			delete_sem(fDone);
	}

	status_t InitCheck() const
	{
		return fDone >= 0 ? B_OK : fDone;
	}

	// B_OK once RequestCompleted ran, else B_TIMED_OUT or B_INTERRUPTED.
	status_t WaitForCompletion(bigtime_t timeout)
	{
		return acquire_sem_etc(fDone, 1, B_RELATIVE_TIMEOUT, timeout);
	}

	virtual void ConnectionOpened(BUrlRequest*)
	{
		fConnected = true;
	}

	virtual void RequestCompleted(BUrlRequest*, bool)
	{
		release_sem(fDone);
	}

	virtual void DebugMessage(BUrlRequest*, BUrlProtocolDebugMessage,
		const char*)
	{
	}

	virtual bool CertificateVerificationFailed(BUrlRequest*, BCertificate&,
		const char*)
	{
		fRefused = true;
		return false;
	}

	bool Connected() const
	{
		return fConnected;
	}

	bool Refused() const
	{
		return fRefused;
	}

private:
	std::atomic<bool>	fConnected;
	std::atomic<bool>	fRefused;
	sem_id				fDone;
};


// One reference to a fresh context for the duration of a request.
class ContextReference {
public:
	ContextReference()
		:
		fContext(new(std::nothrow) BUrlContext())
	{
		if (fContext != NULL)
			fContext->AcquireReference();
	}

	~ContextReference()
	{
		if (fContext != NULL)
			fContext->ReleaseReference();
	}

	BUrlContext* Get() const
	{
		return fContext;
	}

private:
	BUrlContext*	fContext;
};


// Retry-After: delay seconds or an HTTP date; 0 for none or a past date.
int32
retry_after(const char* value)
{
	if (value == NULL)
		return 0;
	BString text(value);
	text.Trim();
	if (text.IsEmpty())
		return 0;
	bool digits = text.Length() <= 9;
	for (int32 i = 0; digits && i < text.Length(); i++)
		digits = isdigit((unsigned char)text.ByteAt(i)) != 0;
	if (digits)
		return atoi(text.String());
	// Not BHttpTime: its BDateTime converts as local time. shortcut: the
	// IMF-fixdate form only (RFC 9110 5.6.7), not the obsolete RFC 850 and
	// asctime forms; add them if a server is seen sending one.
	struct tm tm;
	memset(&tm, 0, sizeof(tm));
	const char* end = strptime(text.String(), "%a, %d %b %Y %H:%M:%S GMT",
		&tm);
	if (end == NULL || *end != '\0')
		return 0;
	time_t delay = timegm(&tm) - time(NULL);
	return delay > 0 && delay < INT32_MAX ? (int32)delay : 0;
}


}	// namespace


status_t
IcalHttpGet(const IcalHttpRequest& request, IcalHttpResponse* response)
{
	*response = IcalHttpResponse();
	bigtime_t start = system_time();

	ContextReference context;
	BHttpHeaders* headers = new(std::nothrow) BHttpHeaders();
	if (context.Get() == NULL || headers == NULL) {
		delete headers;
		return B_NO_MEMORY;
	}
	headers->AddHeader("Accept", "text/calendar, text/plain;q=0.5, */*;q=0.1");
	if (!request.etag.IsEmpty())
		headers->AddHeader("If-None-Match", request.etag.String());
	if (!request.lastModified.IsEmpty())
		headers->AddHeader("If-Modified-Since", request.lastModified.String());

	BodySink sink(request.maxBytes);
	Listener listener;
	if (listener.InitCheck() != B_OK) {
		delete headers;
		return listener.InitCheck();
	}
	BUrl url(request.url.String(), true);
	BUrlRequest* urlRequest = BUrlProtocolRoster::MakeRequest(url, &sink,
		&listener, context.Get());
	BHttpRequest* http = dynamic_cast<BHttpRequest*>(urlRequest);
	if (http == NULL) {
		delete urlRequest;
		delete headers;
		return urlRequest == NULL ? B_NO_MEMORY : B_BAD_VALUE;
	}

	BString agent("HaikuCalendar/");
	agent << kCalVersionString;
	http->SetMethod("GET");
	http->SetFollowLocation(false);
	http->SetAutoReferrer(false);
	http->SetUserAgent(agent);
	http->SetStopOnError(false);
	http->SetDiscardData(false);
	http->AdoptHeaders(headers);

	thread_id thread = http->Run();
	if (thread < 0) {
		delete http;
		return thread;
	}
	bigtime_t connectDeadline = start + request.connectTimeout;
	while (true) {
		status_t waited = listener.WaitForCompletion(kPollInterval);
		if (waited == B_OK)
			break;
		if (waited != B_TIMED_OUT && waited != B_INTERRUPTED)
			break;	// our semaphore vanished: join below
		bigtime_t now = system_time();
		bool cancel = request.cancelled != NULL
			&& request.cancelled(request.cancelCookie);
		bool late = now >= request.deadline
			|| (!listener.Connected() && now >= connectDeadline);
		if (cancel || late) {
			if (http->IsRunning()) {
				response->cancelled = cancel;
				response->timedOut = !cancel;
			}
			http->Stop();
			break;
		}
	}
	// RequestCompleted ran or Stop() joined it.
	status_t exitValue;
	wait_for_thread(thread, &exitValue);

	const BHttpResult& result = static_cast<const BHttpResult&>(
		http->Result());
	status_t status = http->Status();
	response->tlsRefused = listener.Refused();
	response->tooLarge = sink.TooLarge();
	response->httpStatus = result.StatusCode();
	if (response->httpStatus > 0) {
		const BHttpHeaders& answer = result.Headers();
		const char* value = answer["Location"];
		if (value != NULL) {
			BUrl resolved(url, BString(value));
			if (resolved.IsValid())
				response->location = resolved.UrlString();
		}
		if ((value = answer["ETag"]) != NULL)
			response->etag = value;
		if ((value = answer["Last-Modified"]) != NULL)
			response->lastModified = value;
		response->retryAfter = retry_after(answer["Retry-After"]);
	}
	status_t copied = sink.CopyTo(&response->body);
	delete http;

	if (response->cancelled)
		return B_CANCELED;
	if (response->timedOut)
		return B_TIMED_OUT;
	if (response->httpStatus == 0)
		return status != B_OK ? status : B_IO_ERROR;
	// A complete answer; BHttpRequest reports a complete 404 as
	// B_RESOURCE_NOT_FOUND.
	if (status != B_OK && status != B_RESOURCE_NOT_FOUND)
		return status;
	return copied;
}
