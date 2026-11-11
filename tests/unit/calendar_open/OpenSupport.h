/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CALENDAR_OPEN_SUPPORT_H
#define CALENDAR_OPEN_SUPPORT_H


// Helpers of the calendar_open tests (package CA-12). The import window is
// driven as docs/spikes/settings-ui-testing.md describes: built, Run()
// without Show(), locked with a timeout, its views found by name
// (UiNames.h). Its file work runs on a real cal:io looper holding a
// CalEventIo. Every tree is a scratch directory below the build tree
// (MailStoreTestUtil's reset_scratch): ~/calendar, ~/calendar-dev and
// ~/config are never touched, and the MIME tests use a fake database or a
// scratch type, never text/calendar.


#include <stdio.h>
#include <string.h>

#include <mutex>
#include <string>
#include <vector>

#include <Autolock.h>
#include <Locker.h>
#include <Looper.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <String.h>
#include <Window.h>

#include "../calendar_edit/EditSupport.h"
#include "../calendar_time/support/FakeCalLocale.h"
#include "../../../src/calendar/UiNames.h"
#include "../../../src/calendar/ViewInterface.h"
#include "../../../src/calendar/model/CalClock.h"
#include "../../../src/calendar/model/CalEventWriter.h"
#include "../../../src/calendar/model/CalImport.h"
#include "../../../src/calendar/model/CalSources.h"
#include "../../../src/calendar/model/CalSyncNudge.h"
#include "../../../src/calendar/model/CalTime.h"
#include "../../../src/calendar/model/CalUndo.h"
#include "../../../src/calendar/ui/EventWindow.h"


// The account and calendars of a rig, below its root.
static const char* const kOpnAccountDir = "Work";
static const char* const kOpnSyncedName = "Calendar";
static const char* const kOpnLocalName = "Home";

// 2026-11-10T12:00:00Z, the rigs' clock (kEdNoon of calendar_edit).
static const int64 kOpnNow = 1794312000;


template<typename Condition>
static bool
wait_until(Condition condition, bigtime_t timeout = 5000000)
{
	bigtime_t deadline = system_time() + timeout;
	while (!condition()) {
		if (system_time() > deadline)
			return false;
		snooze(10000);
	}
	return true;
}


// Runs function with looper locked; false if the lock is not had in 5 s.
template<typename Function>
static bool
with_lock(BLooper* looper, Function function)
{
	if (looper->LockWithTimeout(5000000) != B_OK)
		return false;
	function();
	looper->Unlock();
	return true;
}


// A calendar text: "BEGIN:VCALENDAR" ... "END:VCALENDAR" around body (CRLF
// line ends; body's lines end with "\n").
std::string		opn_calendar(const std::string& body);
// One VEVENT with UID uid, SUMMARY summary, DTSTART and DTEND as given
// (property lines without the name, e.g. ":20261110T120000Z" or
// ";VALUE=DATE:20261110"), and extra lines.
std::string		opn_event(const char* uid, const char* summary,
					const char* start, const char* end,
					const char* extra = "");
// Files of dir whose names end in ".ics".
std::vector<std::string> opn_ics_files(const std::string& dir);


// A looper that keeps the messages it gets (the application messenger).
class OpnRecorder : public BLooper {
public:
								OpnRecorder();

	virtual	void				MessageReceived(BMessage* message);

			std::vector<BMessage> Messages();
			int32				Count(uint32 what);

private:
			BLocker				fLock;
			std::vector<BMessage> fMessages;
};


class OpnNudgeSink : public CalNudgeSink {
public:
								OpnNudgeSink();

	virtual	status_t			Send(BMessage* message);

			int32				Count();

private:
			std::mutex			fLock;
			int32				fCount;
};


// One test's world: a scratch root with the account "Work" holding the
// synced calendar "Calendar" and the local calendar "Home", a downloads
// directory outside it, the source model, a fixed zone (UTC+1), clock and
// the en_GB-like fake locale, the cal:io looper with a CalEventIo, its
// writer, undo stack and nudge (interval 1 s), and a recorder for the
// application.
class OpnRig {
public:
								OpnRig();
								~OpnRig();

			bool				SetUp(const char* name);

			EventWindowContext	Context();
			// An import window for the file at path, running, not shown.
			ImportWindow*		Open(const std::string& path);

			int32				CountUndo();

			std::string			name;
			std::string			root;
			std::string			synced;
			std::string			local;
			std::string			downloads;
			CalFixedZone		zone;
			FakeCalLocale		locale;
			CalFixedClock		clock;
			CalSourceModel*		sources;
			CalEventWriter		writer;
			OpnNudgeSink		sink;
			CalSyncNudge		nudge;
			CalUndoStack		undo;
			BLooper*			io;
			CalEventIo*			handler;
			OpnRecorder*		app;
			BString				defaultCalendar;
};


// The state of an import window, read under its lock.
ImportWindowState	opn_state(ImportWindow* window);
bool				opn_wait_settled(ImportWindow* window);
bool				opn_wait_closed(ImportWindow* window,
						bigtime_t timeout = 5000000);
// Quits a window that is still open (end of a test).
void				opn_close(ImportWindow* window);
// The text of a view (BTextView or BTextControl), whether a control is
// enabled or visible, the rows of the events list, the marked calendar.
BString				opn_text(BWindow* window, const char* name);
bool				opn_enabled(BWindow* window, const char* name);
bool				opn_visible(BWindow* window, const char* name);
std::vector<std::string> opn_rows(BWindow* window);
BString				opn_marked(BWindow* window, const char* name);
bool				opn_choose_calendar(BWindow* window, const char* key);
bool				opn_click(BWindow* window, const char* name);


#endif	// CALENDAR_OPEN_SUPPORT_H
