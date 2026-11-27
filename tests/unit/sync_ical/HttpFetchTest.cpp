/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The ical add-on over HTTP (standalone-calendar.md 8.2), with the legacy
// client against TestHttpServer on 127.0.0.1, and with a fake transport at
// the seam for what a plain local server cannot show (https redirects).


#include <string>
#include <thread>
#include <vector>

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include <NetworkAddress.h>

#include "IcalFetch.h"
#include "TestSupport.h"
#include "UnitTest.h"


namespace {


status_t
fetch_url(TestHost& host, const std::string& url, CalFetchRequest* request,
	CalFetchResult* result, IcalHttpGetFunction get = IcalHttpGet,
	const std::atomic<bool>* cancelled = NULL)
{
	IcalFetchContext context = { &host.host, cancelled, get };
	return IcalFetch(context, url.c_str(), request, result);
}


bool
has(const std::string& text, const char* part)
{
	return text.find(part) != std::string::npos;
}


int
count_ignoring_case(const std::string& text, const char* part)
{
	int count = 0;
	size_t length = strlen(part);
	for (size_t i = 0; i + length <= text.size(); i++) {
		if (strncasecmp(text.c_str() + i, part, length) == 0)
			count++;
	}
	return count;
}


const char* const kModified = "Fri, 27 Nov 2026 12:00:00 GMT";


void
serve_feed(const std::string& head, BSocket& socket)
{
	if (has(head, "If-None-Match: \"v1\"")
		|| has(head, "If-Modified-Since: Fri, 27 Nov 2026 12:00:00 GMT")) {
		TestHttpServer::Answer(socket, "304 Not Modified", "ETag: v1\r\n",
			"");
		return;
	}
	TestHttpServer::Answer(socket, "200 OK",
		"Content-Type: text/calendar; charset=utf-8\r\n"
		"ETag: \"v1\"\r\n"
		"Last-Modified: Fri, 27 Nov 2026 12:00:00 GMT\r\n", kTestCalendar);
}


// The request target of a head: "/path?query".
std::string
target_of(const std::string& head)
{
	size_t start = head.find(' ');
	size_t end = head.find(' ', start + 1);
	return start == std::string::npos || end == std::string::npos ? ""
		: head.substr(start + 1, end - start - 1);
}


}	// namespace


TEST(HttpOkWithValidators)
{
	TestHttpServer server(serve_feed);
	CHECK_STATUS(server.Start(), B_OK);
	TestHost host;
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;
	init_fetch(&request, &result, &calendar);
	std::string url = server.Url("/feeds/secret-token-123.ics?key=sekrit");
	CHECK_STATUS(fetch_url(host, url, &request, &result), B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_OK);
	CHECK_STR_EQ(calendar.String(), kTestCalendar);
	CHECK_STR_EQ(result.etag, "\"v1\"");
	CHECK_STR_EQ(result.last_modified, kModified);

	CHECK_EQ(server.Requests(), (int32)1);
	std::string head = server.Head(0);
	CHECK(head.rfind("GET /feeds/secret-token-123.ics?key=sekrit HTTP/1.1\r\n",
		0) == 0);
	CHECK(has(head, "Accept: text/calendar, text/plain;q=0.5, */*;q=0.1\r\n"));
	CHECK(has(head, "User-Agent: HaikuCalendar/"));
	CHECK(!has(head, "If-None-Match"));
	CHECK(!has(head, "If-Modified-Since"));
	// Only the client's own Accept-Encoding, never a second one.
	CHECK(count_ignoring_case(head, "Accept-Encoding") <= 1);

	// The log names the host, never the address.
	CHECK(host.LogsContain("127.0.0.1"));
	CHECK(!host.LogsContain("secret-token"));
	CHECK(!host.LogsContain("sekrit"));
	CHECK(!host.LogsContain("://"));
}


TEST(HttpNotModified)
{
	TestHttpServer server(serve_feed);
	CHECK_STATUS(server.Start(), B_OK);
	TestHost host;
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;

	init_fetch(&request, &result, &calendar, "\"v1\"");
	CHECK_STATUS(fetch_url(host, server.Url("/a.ics"), &request, &result),
		B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_NOT_MODIFIED);
	CHECK(has(server.Head(0), "If-None-Match: \"v1\"\r\n"));
	// A 304 sets no validator (the server sent it unquoted).
	CHECK_STR_EQ(result.etag, "");
	CHECK(calendar.IsEmpty());

	init_fetch(&request, &result, &calendar, "", kModified);
	CHECK_STATUS(fetch_url(host, server.Url("/a.ics"), &request, &result),
		B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_NOT_MODIFIED);
	CHECK(has(server.Head(1), "If-Modified-Since: Fri, 27 Nov 2026 12:00:00 GMT\r\n"));

	// A file's validator is not sent to a server.
	init_fetch(&request, &result, &calendar, "", "mtime:1790000000");
	CHECK_STATUS(fetch_url(host, server.Url("/a.ics"), &request, &result),
		B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_OK);
	CHECK(!has(server.Head(2), "If-Modified-Since"));
}


TEST(HttpRedirectThenOk)
{
	TestHttpServer* serverPointer = NULL;
	TestHttpServer server([&serverPointer](const std::string& head,
			BSocket& socket) {
		std::string target = target_of(head);
		if (target == "/old")
			TestHttpServer::Answer(socket, "301 Moved Permanently",
				"Location: /new\r\n", "");
		else if (target == "/a") {
			std::string location = "Location: "
				+ serverPointer->Url("/b") + "\r\n";
			TestHttpServer::Answer(socket, "308 Permanent Redirect", location,
				"");
		} else if (target == "/b")
			TestHttpServer::Answer(socket, "302 Found", "Location: c\r\n", "");
		else
			serve_feed(head, socket);
	});
	serverPointer = &server;
	CHECK_STATUS(server.Start(), B_OK);
	TestHost host;
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;

	init_fetch(&request, &result, &calendar);
	CHECK_STATUS(fetch_url(host, server.Url("/old"), &request, &result), B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_OK);
	CHECK_STR_EQ(calendar.String(), kTestCalendar);
	CHECK_EQ(server.Requests(), (int32)2);
	CHECK_STR_EQ(target_of(server.Head(1)).c_str(), "/new");

	// An absolute and then a relative Location.
	init_fetch(&request, &result, &calendar);
	CHECK_STATUS(fetch_url(host, server.Url("/a"), &request, &result), B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_OK);
	CHECK_EQ(server.Requests(), (int32)5);
	CHECK_STR_EQ(target_of(server.Head(4)).c_str(), "/c");
	CHECK(host.LogsContain("2 redirects"));
}


TEST(HttpRedirectLimit)
{
	// /n<k> redirects to /n<k+1> up to /n<last>, which answers; /loop
	// redirects to itself.
	TestHttpServer server([](const std::string& head, BSocket& socket) {
		std::string target = target_of(head);
		if (target == "/loop") {
			TestHttpServer::Answer(socket, "302 Found", "Location: /loop\r\n",
				"");
			return;
		}
		int k = atoi(target.c_str() + 2);
		if (k < kIcalMaxRedirects) {
			BString location;
			location.SetToFormat("Location: /n%d\r\n", k + 1);
			TestHttpServer::Answer(socket, "307 Temporary Redirect",
				location.String(), "");
		} else
			serve_feed(head, socket);
	});
	CHECK_STATUS(server.Start(), B_OK);
	TestHost host;
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;

	// Exactly five redirects are followed.
	init_fetch(&request, &result, &calendar);
	CHECK_STATUS(fetch_url(host, server.Url("/n0"), &request, &result), B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_OK);
	CHECK_EQ(server.Requests(), (int32)(kIcalMaxRedirects + 1));

	// The sixth is refused.
	BString refused;
	init_fetch(&request, &result, &refused);
	CHECK_STATUS(fetch_url(host, server.Url("/loop"), &request, &result),
		B_ERROR);
	CHECK_EQ(result.error_class, (int32)CAL_ERR_HTTP);
	CHECK_STR_EQ(result.text, "The address redirects too many times");
	CHECK_EQ(server.Requests(), (int32)(2 * (kIcalMaxRedirects + 1)));
	CHECK(refused.IsEmpty());
}


// #pragma mark - fake transport


namespace {


std::vector<std::string> sFakeUrls;


// https://secure.example/... redirects as its path says; everything else
// answers 200 with the calendar.
status_t
fake_get(const IcalHttpRequest& request, IcalHttpResponse* response)
{
	*response = IcalHttpResponse();
	std::string url = request.url.String();
	sFakeUrls.push_back(url);
	response->httpStatus = 301;
	if (url == "https://secure.example/down")
		response->location = "http://secure.example/plain";
	else if (url == "https://secure.example/other")
		response->location = "https://other.example/feed";
	else if (url == "https://secure.example/ftp")
		response->location = "ftp://secure.example/feed";
	else if (url == "http://plain.example/up")
		response->location = "https://secure.example/feed";
	else if (url == "https://secure.example/nolocation")
		response->httpStatus = 302;
	else {
		response->httpStatus = 200;
		response->body = kTestCalendar;
	}
	return B_OK;
}


}	// namespace


TEST(HttpsToHttpRefused)
{
	TestHost host;
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;

	sFakeUrls.clear();
	init_fetch(&request, &result, &calendar);
	CHECK_STATUS(fetch_url(host, "https://secure.example/down", &request,
		&result, fake_get), B_NOT_ALLOWED);
	CHECK_EQ(result.error_class, (int32)CAL_ERR_HTTP);
	CHECK_STR_EQ(result.text, "The address redirects to an unencrypted page");
	CHECK_EQ(sFakeUrls.size(), (size_t)1);
	CHECK(calendar.IsEmpty());

	// https to https, and http up to https, are followed.
	sFakeUrls.clear();
	init_fetch(&request, &result, &calendar);
	CHECK_STATUS(fetch_url(host, "https://secure.example/other", &request,
		&result, fake_get), B_OK);
	CHECK_EQ(sFakeUrls.size(), (size_t)2);
	CHECK_STR_EQ(sFakeUrls[1].c_str(), "https://other.example/feed");

	sFakeUrls.clear();
	init_fetch(&request, &result, &calendar);
	CHECK_STATUS(fetch_url(host, "http://plain.example/up", &request, &result,
		fake_get), B_OK);
	CHECK_EQ(sFakeUrls.size(), (size_t)2);

	// Another scheme is refused; a redirect without Location is an error.
	init_fetch(&request, &result, &calendar);
	CHECK_STATUS(fetch_url(host, "https://secure.example/ftp", &request,
		&result, fake_get), B_NOT_ALLOWED);
	CHECK_STR_EQ(result.text,
		"The address redirects to an unsupported address");
	init_fetch(&request, &result, &calendar);
	CHECK_STATUS(fetch_url(host, "https://secure.example/nolocation",
		&request, &result, fake_get), B_ERROR);
	CHECK_STR_EQ(result.text, "HTTP error 302");

	CHECK(host.LogsContain("secure.example"));
	CHECK(!host.LogsContain("/down"));
	CHECK(!host.LogsContain("://"));
}


TEST(HttpErrorStatuses)
{
	time_t later = time(NULL) + 600;
	struct tm tm;
	gmtime_r(&later, &tm);
	char date[64];
	strftime(date, sizeof(date), "%a, %d %b %Y %H:%M:%S GMT", &tm);
	std::string dateHeader = std::string("Retry-After: ") + date + "\r\n";

	TestHttpServer server([&dateHeader](const std::string& head,
			BSocket& socket) {
		std::string target = target_of(head);
		std::string headers = "Content-Type: text/html\r\n";
		if (target == "/503")
			headers += "Retry-After: 120\r\n";
		else if (target == "/429")
			headers += dateHeader;
		std::string status = target.substr(1) + " Whatever";
		TestHttpServer::Answer(socket, status.c_str(), headers,
			"<html>error</html>");
	});
	CHECK_STATUS(server.Start(), B_OK);
	struct {
		const char*	path;
		const char*	text;
		int32		retryMin;
		int32		retryMax;
	} const table[] = {
		{ "/404", "Not found (HTTP 404)", 0, 0 },
		{ "/410", "The calendar no longer exists (HTTP 410)", 0, 0 },
		{ "/403", "The server refused access (HTTP 403)", 0, 0 },
		{ "/401", "The server refused access (HTTP 401)", 0, 0 },
		{ "/500", "HTTP error 500", 0, 0 },
		{ "/418", "HTTP error 418", 0, 0 },
		{ "/503", "The server is busy (HTTP 503)", 120, 120 },
		{ "/429", "The server is busy (HTTP 429)", 590, 600 },
	};
	TestHost host;
	for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
		CalFetchRequest request;
		CalFetchResult result;
		BString calendar;
		init_fetch(&request, &result, &calendar);
		CHECK_STATUS(fetch_url(host, server.Url(table[i].path), &request,
			&result), B_ERROR);
		CHECK_EQ(result.error_class, (int32)CAL_ERR_HTTP);
		CHECK_STR_EQ(result.text, table[i].text);
		CHECK(result.retry_after >= table[i].retryMin);
		CHECK(result.retry_after <= table[i].retryMax);
		CHECK(calendar.IsEmpty());
	}
}


TEST(HttpHtmlBodyRefused)
{
	TestHttpServer server([](const std::string&, BSocket& socket) {
		TestHttpServer::Answer(socket, "200 OK",
			"Content-Type: text/html\r\nETag: \"page\"\r\n",
			"<!DOCTYPE html>\n<html><body>Please sign in</body></html>\n");
	});
	CHECK_STATUS(server.Start(), B_OK);
	TestHost host;
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;
	init_fetch(&request, &result, &calendar);
	CHECK_STATUS(fetch_url(host, server.Url("/feed"), &request, &result),
		B_BAD_DATA);
	CHECK_EQ(result.error_class, (int32)CAL_ERR_FORMAT);
	CHECK_STR_EQ(result.text, "The address did not return a calendar");
	CHECK_STR_EQ(result.etag, "");
	CHECK(calendar.IsEmpty());
}


TEST(HttpOverLimitBody)
{
	std::string body = std::string(kTestCalendar) + std::string(5000, 'x');
	TestHttpServer server([&body](const std::string&, BSocket& socket) {
		TestHttpServer::Answer(socket, "200 OK", "", body);
	});
	CHECK_STATUS(server.Start(), B_OK);
	TestHost host;
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;
	init_fetch(&request, &result, &calendar);
	request.max_bytes = 1000;
	CHECK_STATUS(fetch_url(host, server.Url("/big"), &request, &result),
		B_BUFFER_OVERFLOW);
	CHECK_EQ(result.error_class, (int32)CAL_ERR_TOO_LARGE);
	CHECK(calendar.IsEmpty());

	// The same body fits a larger limit.
	init_fetch(&request, &result, &calendar);
	request.max_bytes = body.size();
	CHECK_STATUS(fetch_url(host, server.Url("/big"), &request, &result), B_OK);
	CHECK_EQ(calendar.Length(), (int32)body.size());
}


TEST(HttpSlowBodyDeadline)
{
	// Headers and the start of the body, then 10 bytes every 100 ms.
	TestHttpServer* trickler = NULL;
	TestHttpServer slow([&trickler](const std::string&, BSocket& socket) {
		const char* head = "HTTP/1.1 200 OK\r\nContent-Length: 100000\r\n"
			"Connection: close\r\n\r\nBEGIN:VCALENDAR\r\n";
		socket.Write(head, strlen(head));
		while (trickler->Wait(100000)) {
			if (socket.Write("xxxxxxxxxx", 10) < 0)
				break;
		}
	});
	trickler = &slow;
	CHECK_STATUS(slow.Start(), B_OK);
	TestHost host;
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;
	init_fetch(&request, &result, &calendar);
	bigtime_t start = system_time();
	request.deadline = start + 1500000;
	CHECK_STATUS(fetch_url(host, slow.Url("/slow"), &request, &result),
		B_TIMED_OUT);
	bigtime_t took = system_time() - start;
	CHECK_EQ(result.error_class, (int32)CAL_ERR_TIMEOUT);
	CHECK_STR_EQ(result.text, "The server did not answer in time");
	CHECK(took >= 1400000);
	CHECK(took < 4000000);
	CHECK(calendar.IsEmpty());
}


TEST(HttpCancel)
{
	TestHttpServer* silent = NULL;
	TestHttpServer server([&silent](const std::string&, BSocket&) {
		silent->Wait(30000000);
	});
	silent = &server;
	CHECK_STATUS(server.Start(), B_OK);

	// Through the host's cancel_requested.
	TestHost host;
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;
	init_fetch(&request, &result, &calendar);
	bigtime_t start = system_time();
	std::thread canceller([&host]() {
		snooze(300000);
		host.cancel = true;
	});
	status_t status = fetch_url(host, server.Url("/never"), &request, &result);
	canceller.join();
	CHECK_STATUS(status, B_CANCELED);
	CHECK_EQ(result.error_class, (int32)CAL_ERR_CANCELLED);
	CHECK(system_time() - start < 2000000);

	// Through the instance's flag (CalSourceOps::cancel).
	TestHost other;
	std::atomic<bool> flag(false);
	init_fetch(&request, &result, &calendar);
	start = system_time();
	std::thread flagger([&flag]() {
		snooze(300000);
		flag = true;
	});
	status = fetch_url(other, server.Url("/never"), &request, &result,
		IcalHttpGet, &flag);
	flagger.join();
	CHECK_STATUS(status, B_CANCELED);
	CHECK(system_time() - start < 2000000);
}


TEST(HttpConnectionRefused)
{
	// A port that was free a moment ago.
	BSocket probe;
	CHECK_STATUS(probe.Bind(BNetworkAddress("127.0.0.1", (uint16)0)), B_OK);
	uint16 port = probe.Local().Port();
	probe.Disconnect();
	BString url;
	url.SetToFormat("http://127.0.0.1:%u/feed", (unsigned)port);

	TestHost host;
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;
	init_fetch(&request, &result, &calendar);
	CHECK(fetch_url(host, url.String(), &request, &result) != B_OK);
	CHECK_EQ(result.error_class, (int32)CAL_ERR_NETWORK);
	CHECK_STR_EQ(result.text, "The server cannot be reached");
}
