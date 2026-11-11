/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CALENDAR_SHELL_SUPPORT_H
#define CALENDAR_SHELL_SUPPORT_H


// Helpers of the calendar_shell tests (package CA-6). Windows are driven as
// docs/spikes/settings-ui-testing.md describes: built, Run() without
// Show(), locked with a timeout, found by name (UiNames.h). The views are
// placeholders (the real ones are CA-7 and CA-8), the store runs over a
// fake query source, the zone, clock and locale are fixed, and every tree
// is a scratch directory under the build directory: ~/calendar,
// ~/calendar-dev and ~/config are never touched.


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <string>
#include <vector>

#include <Autolock.h>
#include <Directory.h>
#include <Entry.h>
#include <Font.h>
#include <Locker.h>
#include <Looper.h>
#include <Menu.h>
#include <MenuItem.h>
#include <Message.h>
#include <Messenger.h>
#include <Node.h>
#include <OS.h>
#include <Path.h>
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


// 2026-11-10 (a Tuesday) 10:20 UTC, 11:20 in the rigs' zone (UTC+1).
static const int64 kShellNow = 1794306000;
static const int32 kShellOffset = 3600;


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


// An empty scratch directory for one test, under the build directory.
std::string	shell_scratch_dir(const char* name);
std::string	shell_read_file(const std::string& path);
std::string	date_text(const CalDate& date);

// A calendar directory <root>/<account>/<calendar>; href "" for a local
// calendar (no PIM:collection_href), lastSync 0 for none.
bool		make_calendar(const std::string& root, const char* account,
				const char* calendar, const char* href = "",
				int64 lastSync = 0);

// Views of a window tree whose frame is empty or not inside the parent's
// bounds, skipping hidden views. Call with the window locked and laid out.
void		bad_frames(BView* view, std::vector<std::string>* bad);
// Every view name of a tree, and every kUiNameField of a menu tree.
void		view_names(BView* view, std::vector<std::string>* names);
void		item_names(BMenu* menu, std::vector<std::string>* names);
BMenuItem*	find_item(BWindow* window, const char* name);


// First weekday Monday, 24 hours, names and formats that say what they
// are: "M11" for November, "W2" for Tuesday, "date 2026-11-10/1".
class ShellLocale : public CalLocale {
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


// Stands in for the day, week, month and year views: records what the
// window tells it and shows the period of its kind.
class PlaceholderView : public CalView {
public:
							PlaceholderView(const char* name,
								CalViewKind kind);

	virtual	void			SetContext(CalContext* context);
	virtual	void			SetCursor(const CalDate& date);
	virtual	void			GetVisibleRange(int64* fromUtc,
								int64* toUtc) const;
	virtual	void			SelectEvent(const CalKey* key);
	virtual	BString			DescribeForTest() const;

			CalViewKind		kind;
			CalContext*		context;
			int32			contextCalls;
			int32			cursorCalls;
			CalDate			cursor;
};


class PlaceholderFactory : public CalViewFactory {
public:
							PlaceholderFactory();

	virtual	CalView*		CreateView(CalViewKind kind, const char* name);

			bool			skipYear;	// no view for the year
			int32			created;
};


// The query source of the rigs: events under real calendar directories
// whose files do not exist (Read looks them up by entry_ref).
class ShellQuerySource : public CalQuerySource {
public:
	virtual	status_t		Fetch(int64 from, int64 to,
								std::vector<CalQueryHit>* hits);
	virtual	status_t		StartLive(int64 from, int64 to,
								const BMessenger& target,
								std::vector<CalQueryHit>* hits);
	virtual	void			StopLive();
	virtual	status_t		Read(const entry_ref& ref, CalEvent* event);
	virtual	bool			IndicesPresent() { return indicesPresent; }

	// Before the store runs only.
			void			Put(const entry_ref& ref, ino_t node,
								const CalEvent& event);

			bool			indicesPresent = true;

private:
			struct Item {
				entry_ref	ref;
				node_ref	node;
				CalEvent	event;
			};

			BLocker			fLock;
			std::vector<Item> fItems;
};


// A looper that keeps the messages it gets (the window's application
// messenger in the tests).
class ShellRecorder : public BLooper {
public:
							ShellRecorder();

	virtual	void			MessageReceived(BMessage* message);
	// Records B_QUIT_REQUESTED like any other message and stays.
	virtual	bool			QuitRequested();

			std::vector<BMessage> Messages();
			int32			Count(uint32 what);
			bool			Last(uint32 what, BMessage* message);
			void			Clear();

private:
			BLocker			fLock;
			std::vector<BMessage> fMessages;
};


class RecordingSink : public CalNudgeSink {
public:
	virtual	status_t		Send(BMessage* message);

			status_t		answer = B_OK;
			std::vector<BMessage> sent;
};


// Sets the size of be_plain_font for the windows built while it lives.
class PlainFontSize {
public:
							PlainFontSize(float size);
							~PlainFontSize();

private:
			BFont			fSaved;
};


// One main window over a scratch tree: accounts Work (calendar "Team",
// synced) and Home (calendar "Family", local) with one event each on
// 2026-11-10, the store over ShellQuerySource, zone UTC+1, the clock at
// kShellNow, ShellLocale, placeholder views, a recorder as the
// application and a recording sync sink.
struct ShellRig {
							ShellRig();
							~ShellRig();

	// Makes the tree (scratch name), the model, the store and the
	// settings (loaded from the settings directory if a file is there).
			bool			Make(const char* name);
	// Builds the window and runs it, without Show().
			bool			Open();
	// Closes the window through QuitRequested and waits until it is gone.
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

	// The store's hidden set takes effect on its looper: waits until the
	// events of the day reflect it.
			bool			WaitForEvents(const CalDate& day, int32 count);
			int32			Fetches();

			std::string		dir;
			std::string		root;
			std::string		settingsDir;
			CalFixedZone	zone;
			CalFixedClock	clock;
			ShellLocale		locale;
			ShellQuerySource* source;
			BLooper*		sourceLooper;
			CalSourceModel*	sources;
			CalEventStore*	store;
			CalSettings		settings;
			CalContext		context;
			PlaceholderFactory factory;
			RecordingSink	sink;
			ShellRecorder*	application;
			MainWindow*		window;
};


#endif	// CALENDAR_SHELL_SUPPORT_H
