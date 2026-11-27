/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "TestSupport.h"

#include <string.h>

#include <NetworkAddress.h>
#include <String.h>


const char* const kTestCalendar =
	"BEGIN:VCALENDAR\r\n"
	"VERSION:2.0\r\n"
	"PRODID:-//Druware//sync_ical test//EN\r\n"
	"BEGIN:VEVENT\r\n"
	"UID:test-1@example.com\r\n"
	"DTSTAMP:20261127T120000Z\r\n"
	"DTSTART:20261201T090000Z\r\n"
	"DTEND:20261201T100000Z\r\n"
	"SUMMARY:Test event\r\n"
	"END:VEVENT\r\n"
	"END:VCALENDAR\r\n";


// #pragma mark - TestHttpServer


TestHttpServer::TestHttpServer(Handler handler)
	:
	fHandler(handler),
	fPort(0),
	fThread(-1),
	fQuit(false)
{
}


TestHttpServer::~TestHttpServer()
{
	Stop();
}


status_t
TestHttpServer::Start()
{
	status_t status = fListener.Bind(BNetworkAddress("127.0.0.1", (uint16)0));
	if (status == B_OK)
		status = fListener.Listen();
	if (status != B_OK)
		return status;
	fPort = fListener.Local().Port();
	fThread = spawn_thread(_Main, "test http server", B_NORMAL_PRIORITY,
		this);
	if (fThread < 0)
		return fThread;
	return resume_thread(fThread);
}


void
TestHttpServer::Stop()
{
	if (fThread < 0)
		return;
	fQuit = true;
	// Wakes the blocking Accept.
	BSocket wake;
	wake.Connect(BNetworkAddress("127.0.0.1", fPort), 1000000);
	status_t exitValue;
	wait_for_thread(fThread, &exitValue);
	fThread = -1;
	fListener.Disconnect();
}


std::string
TestHttpServer::Url(const char* path) const
{
	BString url;
	url.SetToFormat("http://127.0.0.1:%u%s", (unsigned)fPort, path);
	return url.String();
}


int32
TestHttpServer::Requests() const
{
	std::lock_guard<std::mutex> lock(fLock);
	return (int32)fHeads.size();
}


std::string
TestHttpServer::Head(int32 index) const
{
	std::lock_guard<std::mutex> lock(fLock);
	return index >= 0 && index < (int32)fHeads.size() ? fHeads[index] : "";
}


bool
TestHttpServer::Wait(bigtime_t timeout)
{
	bigtime_t end = system_time() + timeout;
	while (!fQuit && system_time() < end)
		snooze(20000);
	return !fQuit;
}


void
TestHttpServer::Answer(BSocket& socket, const char* status,
	const std::string& headers, const std::string& body)
{
	BString text;
	text.SetToFormat("HTTP/1.1 %s\r\n%sContent-Length: %zu\r\n"
		"Connection: close\r\n\r\n", status, headers.c_str(), body.size());
	std::string all = std::string(text.String()) + body;
	socket.Write(all.data(), all.size());
}


status_t
TestHttpServer::_Main(void* data)
{
	TestHttpServer* self = (TestHttpServer*)data;
	while (!self->fQuit) {
		BAbstractSocket* accepted = NULL;
		if (self->fListener.Accept(accepted) != B_OK) {
			snooze(10000);
			continue;
		}
		BSocket* socket = static_cast<BSocket*>(accepted);
		if (self->fQuit) {
			delete socket;
			break;
		}
		std::string head;
		char buffer[1024];
		while (head.find("\r\n\r\n") == std::string::npos
			&& head.size() < 65536) {
			ssize_t read = socket->Read(buffer, sizeof(buffer));
			if (read <= 0)
				break;
			head.append(buffer, read);
		}
		{
			std::lock_guard<std::mutex> lock(self->fLock);
			self->fHeads.push_back(head);
		}
		self->fHandler(head, *socket);
		delete socket;
	}
	return B_OK;
}


// #pragma mark - TestHost


namespace {


void
host_log(const CalSourceHost* host, int32, const char* message)
{
	TestHost* self = (TestHost*)host->cookie;
	std::lock_guard<std::mutex> lock(self->lock);
	self->logs.push_back(message);
}


void
host_set_error(const CalSourceHost* host, const char* text)
{
	TestHost* self = (TestHost*)host->cookie;
	std::lock_guard<std::mutex> lock(self->lock);
	self->error = text;
}


bool
host_cancel_requested(const CalSourceHost* host)
{
	return ((TestHost*)host->cookie)->cancel;
}


}	// namespace


TestHost::TestHost()
	:
	cancel(false)
{
	memset(&host, 0, sizeof(host));
	host.size = sizeof(host);
	host.abi_version = CAL_SOURCE_ABI_VERSION;
	host.subscription_id = "6f1c2a9e-3b7d-4e21-9a55-0c8d1e2f3a4b";
	host.addon_id = "ical";
	host.cookie = this;
	host.log = host_log;
	host.set_error = host_set_error;
	host.cancel_requested = host_cancel_requested;
}


bool
TestHost::LogsContain(const char* text) const
{
	return AllLogs().find(text) != std::string::npos;
}


std::string
TestHost::AllLogs() const
{
	std::lock_guard<std::mutex> guard(lock);
	std::string all;
	for (size_t i = 0; i < logs.size(); i++)
		all += logs[i] + "\n";
	return all;
}


void
init_fetch(CalFetchRequest* request, CalFetchResult* result,
	BString* calendar, const char* etag, const char* lastModified)
{
	memset(request, 0, sizeof(*request));
	request->size = sizeof(*request);
	request->etag = etag;
	request->last_modified = lastModified;
	request->max_bytes = 16 * 1024 * 1024;
	request->deadline = system_time() + 150000000;
	memset(result, 0, sizeof(*result));
	result->size = sizeof(*result);
	result->calendar = calendar;
}
