/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef SYNC_ICAL_TEST_SUPPORT_H
#define SYNC_ICAL_TEST_SUPPORT_H


// Helpers of the sync_ical area: a tiny HTTP/1.1 server on 127.0.0.1 and a
// source host that records what the add-on says.


#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include <OS.h>
#include <Socket.h>

#include <HaikuCalendar/SourceAbi.h>


// Serves one connection at a time on its own thread: reads the request
// head, hands it to the handler, which writes the answer, then closes the
// connection. A handler that waits uses Wait(), which ends early once Stop
// is called.
class TestHttpServer {
public:
	typedef std::function<void(const std::string& head, BSocket& socket)>
		Handler;

								TestHttpServer(Handler handler);
								~TestHttpServer();

			status_t			Start();
			void				Stop();
			std::string			Url(const char* path) const;	// http://127.0.0.1:<port><path>
			int32				Requests() const;
			std::string			Head(int32 index) const;		// "" out of range
			bool				Wait(bigtime_t timeout);		// false once stopping

	// "HTTP/1.1 <status>" with the extra header lines, Content-Length and the
	// body.
	static	void				Answer(BSocket& socket, const char* status,
									const std::string& headers,
									const std::string& body);

private:
	static	status_t			_Main(void* self);

			Handler				fHandler;
			BSocket				fListener;
			uint16				fPort;
			thread_id			fThread;
			std::atomic<bool>	fQuit;
	mutable	std::mutex			fLock;
			std::vector<std::string> fHeads;
};


// A CalSourceHost whose log lines and set_error text are recorded.
struct TestHost {
								TestHost();

			CalSourceHost		host;
			std::atomic<bool>	cancel;			// cancel_requested
	mutable	std::mutex			lock;
			std::vector<std::string> logs;
			std::string			error;

			bool				LogsContain(const char* text) const;
			std::string			AllLogs() const;
};


// A CalFetchRequest of the host's defaults (16 MiB, now + 150 s) and a
// cleared result filled into calendar.
void	init_fetch(CalFetchRequest* request, CalFetchResult* result,
			BString* calendar, const char* etag = "",
			const char* lastModified = "");

// A minimal valid calendar of one event.
extern const char* const kTestCalendar;


#endif	// SYNC_ICAL_TEST_SUPPORT_H
