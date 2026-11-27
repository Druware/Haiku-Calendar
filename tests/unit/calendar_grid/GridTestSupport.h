/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef GRID_TEST_SUPPORT_H
#define GRID_TEST_SUPPORT_H


// Helpers of the calendar_grid tests (package CA-7). The view is hosted
// alone in a window that runs without Show() (docs/spikes/
// settings-ui-testing.md), over a real CalEventStore whose query source is
// an in-memory fake (no BFS query, no file: the events have refs in a
// scratch calendar tree under the build directory, never ~/calendar). The
// clock, zone and locale are injected. Input goes through the view's
// PointerDown/Moved/Up and KeyPressed with the window locked; the requests
// it posts are collected by a GridRecorder looper; what it draws is read
// from DescribeForTest().


#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <mutex>
#include <string>
#include <vector>

#include <Directory.h>
#include <Entry.h>
#include <Font.h>
#include <Looper.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <Path.h>
#include <String.h>
#include <Window.h>

#include "../../../src/calendar/ViewInterface.h"
#include "../../../src/calendar/layout/CalGridLayout.h"
#include "../../../src/calendar/model/CalClock.h"
#include "../../../src/calendar/model/CalEvent.h"
#include "../../../src/calendar/model/CalEventReader.h"
#include "../../../src/calendar/model/CalEventStore.h"
#include "../../../src/calendar/model/CalQuery.h"
#include "../../../src/calendar/model/CalSources.h"
#include "../../../src/calendar/model/CalTime.h"
#include "../../../src/calendar/ui/TimeGridView.h"
#include "../calendar_time/support/FakeCalLocale.h"


// Polls condition every 10 ms for up to timeout.
template<typename Condition>
static bool
grid_wait(Condition condition, bigtime_t timeout = 5000000)
{
	bigtime_t deadline = system_time() + timeout;
	while (!condition()) {
		if (system_time() > deadline)
			return false;
		snooze(10000);
	}
	return true;
}


// An empty scratch directory build/<config>/tests/scratch/calendar_grid/
// <name> (with its parents), or "" when it cannot be made.
static inline std::string
grid_scratch(const char* name)
{
	std::string path = std::string(EM_BUILD_DIR)
		+ "/tests/scratch/calendar_grid/" + name;
	std::string command = "rm -rf '" + path + "'";
	if (system(command.c_str()) != 0)
		return std::string();
	if (create_directory(path.c_str(), 0700) != B_OK)
		return std::string();
	return path;
}


static inline void
grid_remove_scratch(const std::string& path)
{
	if (path.empty())
		return;
	std::string command = "rm -rf '" + path + "'";
	if (system(command.c_str()) != 0)
		printf("    could not remove %s\n", path.c_str());
}


// The rows of a DescribeForTest() text that start with kind, split at
// spaces.
static inline std::vector<std::vector<std::string> >
grid_rows(const BString& text, const char* kind)
{
	std::vector<std::vector<std::string> > rows;
	std::string all(text.String());
	size_t start = 0;
	while (start < all.size()) {
		size_t end = all.find('\n', start);
		if (end == std::string::npos)
			end = all.size();
		std::string line = all.substr(start, end - start);
		start = end + 1;
		std::vector<std::string> fields;
		size_t at = 0;
		while (at < line.size()) {
			size_t next = line.find(' ', at);
			if (next == std::string::npos)
				next = line.size();
			fields.push_back(line.substr(at, next - at));
			at = next + 1;
		}
		if (!fields.empty() && fields[0] == kind)
			rows.push_back(fields);
	}
	return rows;
}


static inline bool
grid_has_flag(const std::vector<std::string>& row, const char* flag)
{
	for (size_t i = 1; i < row.size(); i++) {
		if (row[i] == flag)
			return true;
	}
	return false;
}


// Collects every message it gets.
class GridRecorder : public BLooper {
public:
	GridRecorder()
		:
		BLooper("grid recorder")
	{
	}

	virtual void MessageReceived(BMessage* message)
	{
		std::lock_guard<std::mutex> lock(fLock);
		fMessages.push_back(*message);
	}

	int32 Count(uint32 what)
	{
		std::lock_guard<std::mutex> lock(fLock);
		int32 count = 0;
		for (size_t i = 0; i < fMessages.size(); i++)
			count += fMessages[i].what == what ? 1 : 0;
		return count;
	}

	int32 CountAll()
	{
		std::lock_guard<std::mutex> lock(fLock);
		return (int32)fMessages.size();
	}

	// The kCalMsgMoveEvent messages with commit true.
	int32 CountCommits()
	{
		std::lock_guard<std::mutex> lock(fLock);
		int32 count = 0;
		for (size_t i = 0; i < fMessages.size(); i++) {
			count += fMessages[i].what == kCalMsgMoveEvent
				&& fMessages[i].GetBool(kCalFieldCommit, false) ? 1 : 0;
		}
		return count;
	}

	// The last message of what; false when there is none.
	bool Last(uint32 what, BMessage* message)
	{
		std::lock_guard<std::mutex> lock(fLock);
		for (size_t i = fMessages.size(); i-- > 0;) {
			if (fMessages[i].what == what) {
				*message = fMessages[i];
				return true;
			}
		}
		return false;
	}

	bool WaitFor(uint32 what, int32 count, bigtime_t timeout = 3000000)
	{
		return grid_wait([&]() { return Count(what) >= count; }, timeout);
	}

	void Clear()
	{
		std::lock_guard<std::mutex> lock(fLock);
		fMessages.clear();
	}

private:
	std::mutex				fLock;
	std::vector<BMessage>	fMessages;
};


// A query source over events held in memory: Fetch and StartLive answer
// the ones that overlap the range; Read gives the event of a ref.
class GridFakeSource : public CalQuerySource {
public:
	void Put(const CalEvent& event)
	{
		std::lock_guard<std::mutex> lock(fLock);
		fEvents.push_back(event);
	}

	virtual status_t Fetch(int64 from, int64 to,
		std::vector<CalQueryHit>* hits)
	{
		std::lock_guard<std::mutex> lock(fLock);
		hits->clear();
		for (size_t i = 0; i < fEvents.size(); i++) {
			if (fEvents[i].end > from && fEvents[i].start < to) {
				CalQueryHit hit;
				hit.ref = fEvents[i].ref;
				hit.node = fEvents[i].node;
				hits->push_back(hit);
			}
		}
		return B_OK;
	}

	virtual status_t StartLive(int64 from, int64 to,
		const BMessenger& /*target*/, std::vector<CalQueryHit>* hits)
	{
		return Fetch(from, to, hits);
	}

	virtual void StopLive()
	{
	}

	virtual status_t Read(const entry_ref& ref, CalEvent* event)
	{
		std::lock_guard<std::mutex> lock(fLock);
		for (size_t i = 0; i < fEvents.size(); i++) {
			if (fEvents[i].ref == ref) {
				*event = fEvents[i];
				return B_OK;
			}
		}
		return B_ENTRY_NOT_FOUND;
	}

	virtual bool IndicesPresent()
	{
		return true;
	}

private:
	std::mutex				fLock;
	std::vector<CalEvent>	fEvents;
};


// 2026-11-08 is a Sunday: the US-like locale's week is 8 to 14 November.
static const CalDate kGridSunday(2026, 11, 8);


// The geometry of the view, read from its description.
struct GridGeometry {
	float		gridTop = 0;
	float		gutter = 0;
	float		layoutWidth = 0;
	float		hourHeight = 0;
	float		visibleHeight = 0;
	float		bandTop = 0;
	float		laneHeight = 0;
	int32		visibleLanes = 0;
	int32		lanes = 0;
	float		scroll = 0;
	float		bandScroll = 0;
	std::vector<float>	columnLeft;
	std::vector<float>	columnWidth;
};


class GridRig {
public:
	GridRig(const char* name, CalViewKind kind, const CalDate& cursor,
		int64 now, int32 zoneOffset = 0)
		:
		zone(zoneOffset),
		clock(now),
		locale(FakeCalLocale::UsLike()),
		store(NULL),
		sources(NULL),
		window(NULL),
		view(NULL),
		recorder(NULL),
		fKind(kind),
		fCursor(cursor),
		fNextNode(100)
	{
		root = grid_scratch(name);
		if (!root.empty()) {
			directory = root + "/acct/cal";
			if (create_directory(directory.c_str(), 0700) != B_OK)
				directory.clear();
		}
		fSource = new GridFakeSource;
	}

	~GridRig()
	{
		if (window != NULL && window->Lock())
			window->Quit();
		if (store != NULL && store->Lock())
			store->Quit();
		else if (store == NULL)
			delete fSource;
		if (recorder != NULL && recorder->Lock())
			recorder->Quit();
		delete sources;
		grid_remove_scratch(root);
	}

	// A timed event of the local wall-clock times of the zone; endDay
	// defaults to day.
	CalEvent& AddTimed(const char* uid, const CalDate& day, int32 startHour,
		int32 startMinute, int32 endHour, int32 endMinute,
		const CalDate* endDay = NULL)
	{
		CalEvent event = _Base(uid);
		event.start = zone.ToUtc(CalDateTime(day, startHour, startMinute));
		event.end = zone.ToUtc(CalDateTime(endDay != NULL ? *endDay : day,
			endHour, endMinute));
		fEvents.push_back(event);
		return fEvents.back();
	}

	CalEvent& AddAllDay(const char* uid, const CalDate& first, int32 days)
	{
		CalEvent event = _Base(uid);
		event.allDay = true;
		event.start = CalUtcSeconds(CalDateTime(first));
		event.end = CalUtcSeconds(CalDateTime(first.AddDays(days)));
		fEvents.push_back(event);
		return fEvents.back();
	}

	// An event read from a file with CalEventReader (a fixture's mirror,
	// under root); false when it cannot be read.
	bool AddFile(const std::string& path)
	{
		entry_ref ref;
		CalEvent event;
		if (get_ref_for_path(path.c_str(), &ref) != B_OK
			|| CalEventReader::Read(ref, &event) != B_OK)
			return false;
		fEvents.push_back(event);
		return true;
	}

	// Builds the store, the source model and the window with the view,
	// loads the shown range and waits until the view draws eventRows
	// event rows.
	bool Start(int32 eventRows)
	{
		if (directory.empty())
			return false;
		for (size_t i = 0; i < fEvents.size(); i++)
			fSource->Put(fEvents[i]);
		store = new CalEventStore(fSource, root.c_str(), &zone);
		store->Run();
		sources = new CalSourceModel(root.c_str());
		if (sources->Rescan() != B_OK)
			return false;
		recorder = new GridRecorder;
		recorder->Run();

		context.store = store;
		context.zone = &zone;
		context.locale = &locale;
		context.clock = &clock;
		context.sources = sources;

		window = new BWindow(BRect(0, 0, 799, 599), "grid test",
			B_TITLED_WINDOW, B_ASYNCHRONOUS_CONTROLS);
		view = new TimeGridView("grid", fKind);
		view->ResizeTo(799, 599);
		view->SetContext(&context);
		view->SetTarget(BMessenger(recorder));
		view->SetCursor(fCursor);
		window->AddChild(view);
		window->Run();
		if (!Locked([&]() {
				int64 from;
				int64 to;
				view->GetVisibleRange(&from, &to);
				store->SetVisibleRange(from, to);
			}))
			return false;
		return grid_wait([&]() {
			return (int32)Rows("event").size() == eventRows;
		});
	}

	template<typename Function>
	bool Locked(Function function)
	{
		if (window->LockWithTimeout(5000000) != B_OK)
			return false;
		function();
		window->Unlock();
		return true;
	}

	BString Describe()
	{
		BString text;
		Locked([&]() { text = view->DescribeForTest(); });
		return text;
	}

	std::vector<std::vector<std::string> > Rows(const char* kind)
	{
		return grid_rows(Describe(), kind);
	}

	// The event row of uid (the first piece), or an empty row.
	std::vector<std::string> EventRow(const char* uid, int32 piece = 0)
	{
		std::vector<std::vector<std::string> > rows = Rows("event");
		for (size_t i = 0; i < rows.size(); i++) {
			if (rows[i].size() > 1 && rows[i][1] == uid && piece-- == 0)
				return rows[i];
		}
		return std::vector<std::string>();
	}

	bool Geometry(GridGeometry* geometry)
	{
		BString text = Describe();
		std::vector<std::vector<std::string> > grid = grid_rows(text, "grid");
		std::vector<std::vector<std::string> > band = grid_rows(text, "band");
		std::vector<std::vector<std::string> > scroll
			= grid_rows(text, "scroll");
		std::vector<std::vector<std::string> > columns
			= grid_rows(text, "column");
		if (grid.size() != 1 || grid[0].size() != 6 || band.size() != 1
			|| band[0].size() != 5 || scroll.size() != 1
			|| scroll[0].size() != 3)
			return false;
		geometry->gridTop = atof(grid[0][1].c_str());
		geometry->gutter = atof(grid[0][2].c_str());
		geometry->layoutWidth = atof(grid[0][3].c_str());
		geometry->hourHeight = atof(grid[0][4].c_str());
		geometry->visibleHeight = atof(grid[0][5].c_str());
		geometry->bandTop = atof(band[0][1].c_str());
		geometry->laneHeight = atof(band[0][2].c_str());
		geometry->visibleLanes = atoi(band[0][3].c_str());
		geometry->lanes = atoi(band[0][4].c_str());
		geometry->scroll = atof(scroll[0][1].c_str());
		geometry->bandScroll = atof(scroll[0][2].c_str());
		geometry->columnLeft.clear();
		geometry->columnWidth.clear();
		for (size_t i = 0; i < columns.size(); i++) {
			geometry->columnLeft.push_back(atof(columns[i][2].c_str()));
			geometry->columnWidth.push_back(atof(columns[i][4].c_str()));
		}
		return true;
	}

	// A point of the hour grid in view coordinates: the middle of column
	// (0 = the first shown day), the middle of the given minute.
	BPoint GridPoint(int32 column, int32 minute)
	{
		GridGeometry geometry;
		if (!Geometry(&geometry) || column < 0
			|| column >= (int32)geometry.columnLeft.size())
			return BPoint(-1000, -1000);
		return BPoint(geometry.columnLeft[column]
				+ floorf(geometry.columnWidth[column] / 2),
			geometry.gridTop - geometry.scroll
				+ (minute + 0.5f) * geometry.hourHeight / 60);
	}

	// A point of the all-day band: the middle of column, the middle of
	// lane (counted from the top of the band's content).
	BPoint BandPoint(int32 column, int32 lane)
	{
		GridGeometry geometry;
		if (!Geometry(&geometry) || column < 0
			|| column >= (int32)geometry.columnLeft.size())
			return BPoint(-1000, -1000);
		return BPoint(geometry.columnLeft[column]
				+ floorf(geometry.columnWidth[column] / 2),
			geometry.bandTop - geometry.bandScroll
				+ (lane + 0.5f) * geometry.laneHeight);
	}

	// The middle of a row's frame (x y w h at fields 4 to 7).
	static BPoint Middle(const std::vector<std::string>& row)
	{
		if (row.size() < 8)
			return BPoint(-1000, -1000);
		return BPoint(atof(row[4].c_str()) + floorf(atof(row[6].c_str()) / 2),
			atof(row[5].c_str()) + floorf(atof(row[7].c_str()) / 2));
	}

	void Down(BPoint where, int32 clicks = 1, uint32 modifiers = 0)
	{
		Locked([&]() { view->PointerDown(where, clicks, modifiers); });
	}

	void Move(BPoint where, uint32 modifiers = 0)
	{
		Locked([&]() { view->PointerMoved(where, modifiers); });
	}

	void Up(BPoint where, uint32 modifiers = 0)
	{
		Locked([&]() { view->PointerUp(where, modifiers); });
	}

	void Key(char key, uint32 modifiers = 0)
	{
		char bytes[2] = { key, 0 };
		Locked([&]() { view->KeyPressed(bytes, 1, modifiers); });
	}

	// Waits until every message the view posted so far has arrived: the
	// view's own looper handles a round trip after them.
	void Settle()
	{
		snooze(50000);
	}

	CalFixedZone		zone;
	CalFixedClock		clock;
	FakeCalLocale		locale;
	std::string			root;
	std::string			directory;
	CalEventStore*		store;
	CalSourceModel*		sources;
	CalContext			context;
	BWindow*			window;
	TimeGridView*		view;
	GridRecorder*		recorder;

private:
	CalEvent _Base(const char* uid)
	{
		CalEvent event;
		BString name(uid);
		name << ".ics";
		BPath path(directory.c_str(), name.String());
		BEntry entry(path.Path());
		entry.GetRef(&event.ref);
		event.node.device = event.ref.device;
		event.node.node = fNextNode++;
		event.uid = uid;
		event.summary = uid;
		event.synced = true;
		return event;
	}

	CalViewKind			fKind;
	CalDate				fCursor;
	ino_t				fNextNode;
	GridFakeSource*		fSource;
	std::vector<CalEvent> fEvents;
};


// The fields of a request message.
static inline BString
grid_uid(const BMessage& message)
{
	return BString(message.GetString(kCalFieldUid, ""));
}


static inline int64
grid_start(const BMessage& message)
{
	return message.GetInt64(kCalFieldStart, -1);
}


static inline int64
grid_end(const BMessage& message)
{
	return message.GetInt64(kCalFieldEnd, -1);
}


static inline CalDate
grid_date(const BMessage& message)
{
	return CalDate(message.GetInt32(kCalFieldYear, 0),
		message.GetInt32(kCalFieldMonth, 0), message.GetInt32(kCalFieldDay, 0));
}


// UTC epoch seconds of a UTC civil time.
static inline int64
grid_utc(const CalDate& day, int32 hour, int32 minute = 0)
{
	return CalUtcSeconds(CalDateTime(day, hour, minute));
}


#endif	// GRID_TEST_SUPPORT_H
