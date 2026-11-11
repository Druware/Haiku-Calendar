/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CALENDAR_SEARCHUI_SUPPORT_H
#define CALENDAR_SEARCHUI_SUPPORT_H


// Helpers of the calendar_searchui tests (package CA-10). Windows are
// driven as in calendar_shell (docs/spikes/settings-ui-testing.md): built,
// Run() without Show(), locked with a timeout, found by name. The searches
// of the window tests run over real event files in a scratch tree under the
// build directory (BFS answers the query), with a token unique to the run
// in every title or location searched for; ~/calendar, ~/calendar-dev and
// ~/config are never touched. The day, week, month and year views are
// placeholders, the store runs over a query source that finds nothing (the
// search does not use it), and the zone, clock and locale are fixed.


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <string>
#include <vector>

#include <Entry.h>
#include <Font.h>
#include <Locker.h>
#include <Looper.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <String.h>
#include <View.h>
#include <Window.h>

#include "../../../src/calendar/MainWindow.h"
#include "../../../src/calendar/UiNames.h"
#include "../../../src/calendar/ViewInterface.h"
#include "../../../src/calendar/model/CalClock.h"
#include "../../../src/calendar/model/CalEvent.h"
#include "../../../src/calendar/model/CalEventStore.h"
#include "../../../src/calendar/model/CalLocale.h"
#include "../../../src/calendar/model/CalQuery.h"
#include "../../../src/calendar/model/CalSettings.h"
#include "../../../src/calendar/model/CalSources.h"
#include "../../../src/calendar/model/CalSyncNudge.h"
#include "../../../src/calendar/model/CalTime.h"
#include "../../../src/calendar/ui/SearchResultsView.h"


// 2026-11-10 (a Tuesday) 10:20 UTC, 11:20 in the rigs' zone (UTC+1).
static const int64 kSuiNow = 1794306000;
static const int32 kSuiOffset = 3600;


template<typename Condition>
static bool
sui_wait(Condition condition, bigtime_t timeout = 10000000)
{
	bigtime_t deadline = system_time() + timeout;
	while (!condition()) {
		if (system_time() > deadline)
			return false;
		snooze(10000);
	}
	return true;
}


// UTC epoch seconds of a UTC date and time.
int64		sui_utc(int32 year, int32 month, int32 day, int32 hour = 0,
				int32 minute = 0);

// An empty scratch directory for one test, under the build directory.
std::string	sui_scratch_dir(const char* name);
bool		sui_make_dirs(const std::string& path);
// Letters only, different for every run; mixed case.
BString		sui_token();
// The CAL:summary and CAL:start indices the daemon creates on query
// volumes, made when missing on the volume of path. B_OK when both exist.
status_t	sui_ensure_indices(const char* path);

// An event file as the daemon leaves it, attributes only: BEOS:TYPE (type,
// "" for none), CAL:uid, CAL:summary, CAL:location (each written when not
// NULL), CAL:start, CAL:end, CAL:allday, CAL:recurrence_id (when
// recurrenceId > 0) and PIM:readonly (when readonly).
struct SuiFile {
								SuiFile();

	const char*		uid;
	const char*		summary;
	const char*		location;
	int64			start;
	int64			end;
	bool			allDay;
	int64			recurrenceId;
	bool			readonly;
	const char*		type;
};

status_t	sui_write_event(const std::string& path, const SuiFile& file);
entry_ref	sui_ref(const std::string& path);
std::string	sui_date(const CalDate& date);


// "date yyyy-mm-dd/<format>" and "hh:mm"; Monday first, 24 hours.
class SuiLocale : public CalLocale {
public:
	virtual	int32			FirstWeekday() const { return 1; }
	virtual	bool			Use24HourClock() const { return true; }
	virtual	bool			DayBeforeMonth() const { return true; }
	virtual	BString			MonthName(int32 month, CalNameWidth width) const;
	virtual	BString			WeekdayName(int32 weekday,
								CalNameWidth width) const;
	virtual	BString			FormatDate(const CalDate& date,
								CalDateFormat format) const;
	virtual	BString			FormatTime(int32 hour, int32 minute) const;
};


// Stands in for the views: records the cursor and the selection.
class SuiView : public CalView {
public:
							SuiView(const char* name, CalViewKind kind);

	virtual	void			SetContext(CalContext* context);
	virtual	void			SetCursor(const CalDate& date);
	virtual	void			GetVisibleRange(int64* fromUtc,
								int64* toUtc) const;
	virtual	void			SelectEvent(const CalKey* key);
	virtual	BString			DescribeForTest() const;

			CalViewKind		kind;
			CalContext*		context;
			CalDate			cursor;
			bool			hasSelection;
			CalKey			selection;
			int32			selectCalls;
};


class SuiFactory : public CalViewFactory {
public:
	virtual	CalView*		CreateView(CalViewKind kind, const char* name);
};


// Finds nothing: the window's store is not what the search uses.
class SuiEmptySource : public CalQuerySource {
public:
	virtual	status_t		Fetch(int64 from, int64 to,
								std::vector<CalQueryHit>* hits);
	virtual	status_t		StartLive(int64 from, int64 to,
								const BMessenger& target,
								std::vector<CalQueryHit>* hits);
	virtual	void			StopLive();
};


// A looper that keeps the messages it gets.
class SuiRecorder : public BLooper {
public:
							SuiRecorder();

	virtual	void			MessageReceived(BMessage* message);
	virtual	bool			QuitRequested();

			int32			Count(uint32 what);
			bool			Last(uint32 what, BMessage* message);
			std::vector<BMessage> All(uint32 what);
			void			Clear();

private:
			BLocker			fLock;
			std::vector<BMessage> fMessages;
};


class SuiSink : public CalNudgeSink {
public:
	virtual	status_t		Send(BMessage* message);
};


// Sets the size of be_plain_font for the windows built while it lives.
class SuiFontSize {
public:
							SuiFontSize(float size);
							~SuiFontSize();

private:
			BFont			fSaved;
};


// Every message posted to looper before this has been handled (a
// synchronous ping; a looper answers what it does not know).
bool		sui_sync(BLooper* looper);
// A B_KEY_DOWN for the focus view of window (false without one).
bool		sui_key(BWindow* window, char byte, int32 modifiers = 0);


// One main window over a scratch tree with real event files:
//   Work/Team:    standup-1.ics, standup-2.ics (occurrences of one series,
//                 PIM:readonly, on 11 and 12 November 09:00 UTC),
//                 standup.ics (its master, readonly, no recurrence id),
//                 review.ics (12 November 14:00, location "Room 4"),
//                 .tmp-review.ics (a daemon temporary), notes.txt (not
//                 text/calendar)
//   Home/Family:  dentist.ics (9 November, in the past, the token in its
//                 location only), trip.ics (all-day 20 to 22 November)
//   outside/Cal/stray.ics, a file outside the calendar root
// Every title or location searched carries the run's token.
struct SuiRig {
							SuiRig();
							~SuiRig();

			bool			Make(const char* name);
			bool			Open();
			bool			Close();

	template<typename Function>
			bool			Locked(Function function)
							{
								if (window == NULL || window->LockWithTimeout(
										5000000) != B_OK)
									return false;
								function();
								window->Unlock();
								return true;
							}

	// Types text into the search field and invokes it (Return).
			bool			Search(const char* text);
	// Waits until the results' summary is text.
			bool			WaitForSummary(const char* text);
			BString			Describe();
			BString			Status();

			std::string		dir;
			std::string		root;
			std::string		settingsDir;
			BString			token;
			CalFixedZone	zone;
			CalFixedClock	clock;
			SuiLocale		locale;
			BLooper*		sourceLooper;
			CalSourceModel*	sources;
			CalEventStore*	store;
			CalSettings		settings;
			CalContext		context;
			SuiFactory		factory;
			SuiSink			sink;
			SuiRecorder*	application;
			MainWindow*		window;
};


#endif	// CALENDAR_SEARCHUI_SUPPORT_H
