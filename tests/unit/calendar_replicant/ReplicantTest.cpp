/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The day, week, month and year replicants and their host (docs/design/replicants.md
// sections 3, 4 and 7, area calendar_replicant): the archive round trip,
// calling Instantiate directly; the transparent flags; transparent drawing
// into a bitmap (B_OP_ALPHA, B_ALPHA_OVERLAY); a file change and a
// settings change reaching the view through the host; clicks producing the
// launch messages; the locale poll; no thread left after the last Release.
//
// The host is configured (CalReplicantHost::SetConfig) with a scratch root
// and settings directory, a fixed clock and zone, a fake query source and
// a launcher that records instead of starting the Calendar. ~/Calendar and
// ~/config are never touched.


#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

#include <Bitmap.h>
#include <Directory.h>
#include <Dragger.h>
#include <Entry.h>
#include <Node.h>
#include <NodeMonitor.h>
#include <OS.h>
#include <Window.h>

#include <HaikuCalendar/BuildConfig.h>

#include "UnitTest.h"

#include "../calendar_time/support/FakeCalLocale.h"
#include "../../support/ScratchUtil.h"
#include "../../../src/calendar/CalReplicantHost.h"
#include "../../../src/calendar/model/CalClock.h"
#include "../../../src/calendar/model/CalColour.h"
#include "../../../src/calendar/model/CalEvent.h"
#include "../../../src/calendar/model/CalEventStore.h"
#include "../../../src/calendar/model/CalQuery.h"
#include "../../../src/calendar/model/CalSettings.h"
#include "../../../src/calendar/model/CalSources.h"
#include "../../../src/calendar/model/CalTime.h"
#include "../../../src/calendar/ui/CalReplicant.h"
#include "../../../src/calendar/ui/MonthView.h"
#include "../../../src/calendar/ui/TimeGridView.h"
#include "../../../src/calendar/ui/YearView.h"


EM_TEST_APP("application/x-vnd.Druware-EmTest-calendar_replicant");


namespace {


const int64 kNow = 1794312000;		// 2026-11-10T12:00:00Z
const char* const kKey = "Account/Work";


template<typename Condition>
bool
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


// Serves events from memory; the live target is the store's.
class FakeSource : public CalQuerySource {
public:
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
		const BMessenger& target, std::vector<CalQueryHit>* hits)
	{
		{
			std::lock_guard<std::mutex> lock(fLock);
			fTarget = target;
		}
		return Fetch(from, to, hits);
	}

	virtual void StopLive()
	{
		std::lock_guard<std::mutex> lock(fLock);
		fTarget = BMessenger();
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

	void Put(const CalEvent& event)
	{
		std::lock_guard<std::mutex> lock(fLock);
		fEvents.push_back(event);
	}

	// A created file, as the live query reports it.
	bool SendCreated(const CalEvent& event)
	{
		BMessenger target;
		{
			std::lock_guard<std::mutex> lock(fLock);
			target = fTarget;
		}
		BMessage message(B_QUERY_UPDATE);
		message.AddInt32("opcode", B_ENTRY_CREATED);
		message.AddInt32("device", event.node.device);
		message.AddInt64("directory", event.ref.directory);
		message.AddInt64("node", event.node.node);
		message.AddString("name", event.ref.name);
		return target.SendMessage(&message) == B_OK;
	}

private:
	std::mutex				fLock;
	std::vector<CalEvent>	fEvents;
	BMessenger				fTarget;
};


// What the host is made of in these tests.
std::vector<CalEvent> sEvents;			// given to the next source
FakeSource* sSource = NULL;				// the current host's
int32 sFirstWeekday = 0;
std::mutex sLaunchLock;
std::vector<std::pair<BString, BMessage> > sLaunches;


CalQuerySource*
make_source(const char* /*root*/)
{
	sSource = new FakeSource;
	for (size_t i = 0; i < sEvents.size(); i++)
		sSource->Put(sEvents[i]);
	return sSource;
}


CalClock*
make_clock()
{
	return new CalFixedClock(kNow);
}


CalZone*
make_zone()
{
	return new CalFixedZone(0);
}


CalLocale*
make_locale()
{
	return new FakeCalLocale(false, sFirstWeekday, false);
}


status_t
record_launch(const char* signature, BMessage* message)
{
	std::lock_guard<std::mutex> lock(sLaunchLock);
	sLaunches.push_back(std::make_pair(BString(signature), *message));
	return B_OK;
}


std::vector<std::pair<BString, BMessage> >
launches()
{
	std::lock_guard<std::mutex> lock(sLaunchLock);
	return sLaunches;
}


// A scratch tree (root/Account/Work, settings) and the host's
// configuration over it.
struct Rig {
	Rig(const char* name)
		:
		nextNode(1000)
	{
		scratch = reset_scratch(name);
		root = scratch + "/root";
		calendar = root + "/" + kKey;
		settings = scratch + "/settings";
		create_directory(calendar.c_str(), 0755);
		create_directory(settings.c_str(), 0700);

		sEvents.clear();
		sSource = NULL;
		sFirstWeekday = 0;
		{
			std::lock_guard<std::mutex> lock(sLaunchLock);
			sLaunches.clear();
		}
		CalReplicantHostConfig config;
		config.root = root.c_str();
		config.settingsDirectory = settings.c_str();
		config.makeSource = make_source;
		config.makeClock = make_clock;
		config.makeZone = make_zone;
		config.makeLocale = make_locale;
		config.launch = record_launch;
		CalReplicantHost::SetConfig(config);
	}

	CalEvent Event(const char* uid, int64 start, int64 end, bool allDay)
	{
		CalEvent event;
		node_ref directory;
		BNode(calendar.c_str()).GetNodeRef(&directory);
		BString name(uid);
		name << ".ics";
		event.ref = entry_ref(directory.device, directory.node,
			name.String());
		event.node = node_ref(directory.device, nextNode++);
		event.uid = uid;
		event.summary = "A";
		event.start = start;
		event.end = end;
		event.allDay = allDay;
		event.sourceKey = kKey;
		return event;
	}

	std::string		scratch;
	std::string		root;
	std::string		calendar;
	std::string		settings;
	ino_t			nextNode;
};


// One reference to the host for a test, released however the test ends
// (a leaked reference would keep this host for the next tests).
struct HostRef {
	HostRef() : host(CalReplicantHost::Acquire()) {}
	~HostRef()
	{
		if (host != NULL)
			CalReplicantHost::Release();
	}

	CalReplicantHost*	host;
};


// The replicant of a view as the shelf makes it: the archive of a window
// view, then Instantiate.
template<typename View>
View*
replicant_of(const char* name)
{
	View* original = new View(name);
	original->ResizeTo(899, 599);
	BMessage archive;
	View* view = NULL;
	if (original->Archive(&archive, true) == B_OK)
		view = dynamic_cast<View*>(View::Instantiate(&archive));
	delete original;
	return view;
}


// The same for any kind: the window view of the kind, archived, then the
// class's Instantiate.
CalView*
replicant(CalViewKind kind)
{
	switch (kind) {
		case CAL_VIEW_MONTH:
			return replicant_of<MonthView>("month");
		case CAL_VIEW_YEAR:
			return replicant_of<YearView>("year");
		default:
		{
			TimeGridView original("grid", kind);
			original.ResizeTo(899, 599);
			BMessage archive;
			if (original.Archive(&archive, true) != B_OK)
				return NULL;
			return dynamic_cast<CalView*>(
				TimeGridView::Instantiate(&archive));
		}
	}
}


// A running, hidden window whose top view stands in for the Desktop (its
// high colour is the desktop text colour), holding view.
struct Desk {
	Desk(BView* view)
	{
		window = new BWindow(BRect(0, 0, 1199, 899), "desk",
			B_TITLED_WINDOW, B_ASYNCHRONOUS_CONTROLS);
		desktop = new BView(window->Bounds(), "desktop", B_FOLLOW_ALL,
			B_WILL_DRAW);
		desktop->SetHighColor(255, 255, 255);
		window->AddChild(desktop);
		desktop->AddChild(view);
		window->Run();
		this->view = view;
		messenger = BMessenger(view);
	}

	~Desk()
	{
		// Deletes the views: the last one releases the host.
		if (window->Lock())
			window->Quit();
	}

	BString Describe()
	{
		BString text;
		if (window->LockWithTimeout(5000000) != B_OK)
			return text;
		text = static_cast<CalView*>(view)->DescribeForTest();
		window->Unlock();
		return text;
	}

	bool Sync()
	{
		for (int32 i = 0; i < 2; i++) {
			BMessage request('syNc');
			BMessage reply;
			if (BMessenger(window).SendMessage(&request, &reply, 5000000,
					5000000) != B_OK)
				return false;
		}
		return true;
	}

	void Click(BPoint where)
	{
		BMessage message(B_MOUSE_DOWN);
		message.AddInt64("when", system_time());
		message.AddPoint("be:view_where", where);
		message.AddPoint("where", where);
		message.AddInt32("buttons", B_PRIMARY_MOUSE_BUTTON);
		message.AddInt32("modifiers", 0);
		message.AddInt32("clicks", 1);
		messenger.SendMessage(&message);
		Sync();
	}

	// A press and release at where (the view's coordinates) on the child
	// of a TimeGridView that holds it (the header or the grid take the
	// mouse there, not the view).
	void ClickGrid(BPoint where)
	{
		if (!window->Lock())
			return;
		BView* target = NULL;
		BPoint local;
		for (int32 i = 0; BView* child = view->ChildAt(i); i++) {
			if (child->Frame().Contains(where)
				&& dynamic_cast<BDragger*>(child) == NULL) {
				target = child;
				local = child->ConvertFromParent(where);
				break;
			}
		}
		window->Unlock();
		if (target == NULL)
			return;
		uint32 whats[] = { B_MOUSE_DOWN, B_MOUSE_UP };
		for (int32 i = 0; i < 2; i++) {
			BMessage message(whats[i]);
			message.AddInt64("when", system_time());
			message.AddPoint("be:view_where", local);
			message.AddPoint("where", local);
			message.AddInt32("buttons", i == 0 ? B_PRIMARY_MOUSE_BUTTON : 0);
			message.AddInt32("modifiers", 0);
			message.AddInt32("clicks", 1);
			BMessenger(target).SendMessage(&message);
		}
		Sync();
	}

	BWindow*		window;
	BView*			desktop;
	BView*			view;
	BMessenger		messenger;
};


std::vector<std::string>
rows(const BString& text, const char* prefix)
{
	std::vector<std::string> found;
	std::string all(text.String());
	size_t start = 0;
	while (start < all.size()) {
		size_t end = all.find('\n', start);
		if (end == std::string::npos)
			end = all.size();
		std::string line = all.substr(start, end - start);
		if (line.compare(0, strlen(prefix), prefix) == 0)
			found.push_back(line);
		start = end + 1;
	}
	return found;
}


std::vector<std::string>
words(const std::string& row)
{
	std::vector<std::string> found;
	size_t start = 0;
	while (start < row.size()) {
		size_t end = row.find(' ', start);
		if (end == std::string::npos)
			end = row.size();
		if (end > start)
			found.push_back(row.substr(start, end - start));
		start = end + 1;
	}
	return found;
}


// The frame x y w h of words[first ..].
BRect
frame_of(const std::vector<std::string>& w, size_t first)
{
	float x = atof(w[first].c_str());
	float y = atof(w[first + 1].c_str());
	return BRect(x, y, x + atof(w[first + 2].c_str()) - 1,
		y + atof(w[first + 3].c_str()) - 1);
}


BPoint
centre(const BRect& frame)
{
	return BPoint(floorf((frame.left + frame.right) / 2),
		floorf((frame.top + frame.bottom) / 2));
}


bool
transparent_tree(BView* view)
{
	if ((view->Flags() & B_TRANSPARENT_BACKGROUND) == 0
		|| !(view->ViewColor() == B_TRANSPARENT_COLOR))
		return false;
	for (int32 i = 0; BView* child = view->ChildAt(i); i++) {
		if (!transparent_tree(child))
			return false;
	}
	return true;
}


int32
thread_count()
{
	team_info info;
	get_team_info(B_CURRENT_TEAM, &info);
	return info.thread_count;
}


// The wallpaper the bitmap tests draw over.
const rgb_color kSentinel = { 0x30, 0x70, 0x50, 0xff };


rgb_color
pixel(BBitmap& bitmap, BPoint where)
{
	const uint8* bits = (const uint8*)bitmap.Bits()
		+ (int32)where.y * bitmap.BytesPerRow() + (int32)where.x * 4;
	return make_color(bits[2], bits[1], bits[0], bits[3]);
}


bool
same_rgb(rgb_color a, rgb_color b)
{
	return a.red == b.red && a.green == b.green && a.blue == b.blue;
}


// Each channel of value within [a, b] (either order) and value neither:
// a blend of the two.
bool
between(rgb_color value, rgb_color a, rgb_color b)
{
	const uint8 v[3] = { value.red, value.green, value.blue };
	const uint8 x[3] = { a.red, a.green, a.blue };
	const uint8 y[3] = { b.red, b.green, b.blue };
	for (int32 i = 0; i < 3; i++) {
		if (v[i] < std::min(x[i], y[i]) || v[i] > std::max(x[i], y[i]))
			return false;
	}
	return !same_rgb(value, a) && !same_rgb(value, b);
}


// Removes and deletes view and its children, the deepest first (the caller
// holds the bitmap's lock).
void
remove_views_bottom_up(BView* view)
{
	while (BView* child = view->ChildAt(0))
		remove_views_bottom_up(child);
	view->RemoveSelf();
	delete view;
}


// Draws view into a B_RGB32 bitmap filled with kSentinel once the host's
// store holds count events (the offscreen window runs no looper, so the
// view is told by hand).
bool
draw_into(BBitmap& bitmap, CalView* view, CalReplicantHost* host,
	size_t count, rgb_color text, BString* description)
{
	uint8* bits = (uint8*)bitmap.Bits();
	for (int32 i = 0; i + 3 < (int32)bitmap.BitsLength(); i += 4) {
		bits[i] = kSentinel.blue;
		bits[i + 1] = kSentinel.green;
		bits[i + 2] = kSentinel.red;
		bits[i + 3] = kSentinel.alpha;
	}
	if (!bitmap.Lock())
		return false;
	bitmap.AddChild(view);
	bitmap.Unlock();
	bool loaded = wait_until([&]() {
		std::vector<CalEvent> events;
		host->Context()->store->GetEvents(0, kNow * 2, &events);
		return events.size() >= count;
	});
	if (!bitmap.Lock())
		return false;
	if (MonthView* month = dynamic_cast<MonthView*>(view))
		month->SetDesktopTextColour(text);
	if (YearView* year = dynamic_cast<YearView*>(view))
		year->SetDesktopTextColour(text);
	TimeGridView* grid = dynamic_cast<TimeGridView*>(view);
	if (grid != NULL)
		grid->SetDesktopTextColour(text);
	BMessage changed(kCalMsgEventsChanged);
	view->MessageReceived(&changed);
	view->Draw(view->Bounds());
	if (grid != NULL) {
		// The header and the grid draw the time grid.
		for (int32 i = 0; BView* child = view->ChildAt(i); i++)
			child->Draw(child->Bounds());
	}
	view->Sync();
	*description = view->DescribeForTest();
	// Children first (RenkuOS/Source#704: a bitmap's BScrollBar).
	remove_views_bottom_up(view);
	bitmap.Unlock();
	return loaded;
}


}	// namespace


TEST(ReplicantArchiveRoundTrip)
{
	Rig rig("archive");
	HostRef hostRef;
	CalReplicantHost* host = hostRef.host;
	CHECK(host != NULL);

	const CalViewKind kinds[] = { CAL_VIEW_MONTH, CAL_VIEW_YEAR,
		CAL_VIEW_DAY, CAL_VIEW_WEEK };
	const char* classes[] = { "MonthView", "YearView", "TimeGridView",
		"TimeGridView" };
	// The first row of DescribeForTest: today's month, year, day, week
	// (Sunday first).
	const char* shown[] = { "month 2026-11", "year 2026",
		"view day 2026-11-10 1", "view week 2026-11-08 7" };
	typedef BArchivable* (*Instantiator)(BMessage*);
	const Instantiator instantiate[] = { MonthView::Instantiate,
		YearView::Instantiate, TimeGridView::Instantiate,
		TimeGridView::Instantiate };
	for (int32 kind = 0; kind < 4; kind++) {
		CalViewKind viewKind = kinds[kind];
		CalView* original;
		if (viewKind == CAL_VIEW_MONTH)
			original = new MonthView("m");
		else if (viewKind == CAL_VIEW_YEAR)
			original = new YearView("y");
		else
			original = new TimeGridView("g", viewKind);
		original->ResizeTo(899, 599);
		BMessage deep;
		BMessage shallow;
		CHECK_STATUS(original->Archive(&deep, true), B_OK);
		CHECK_STATUS(original->Archive(&shallow, false), B_OK);
		BSize size = CalReplicantSize(viewKind, original);
		delete original;

		CHECK(deep.HasSameData(shallow));
		CHECK_STR_EQ(deep.GetString("class", ""), classes[kind]);
		CHECK_STR_EQ(deep.GetString("add_on", ""), kCalCalendarSignature);
		CHECK_EQ(deep.GetInt32(kCalFieldReplicantVersion, 0), 1);
		CHECK_EQ(deep.GetInt32(kCalFieldReplicantView, -1),
			(int32)viewKind);
		CHECK(!deep.HasMessage("_views"));
		BRect frame = deep.GetRect("_frame", BRect());
		CHECK_EQ(frame.Width() + 1, size.width);
		CHECK_EQ(frame.Height() + 1, size.height);
		CHECK(size.width > 100 && size.width != 900);

		// Instantiate, as the shelf's instantiate_object would call it.
		BArchivable* object = instantiate[kind](&deep);
		CalView* view = dynamic_cast<CalView*>(object);
		CHECK(view != NULL);
		CHECK_EQ(view->Style(), CAL_STYLE_DESKTOP);
		CHECK(view->Target() == host->Messenger());
		CHECK(dynamic_cast<BDragger*>(view->FindView("_dragger_")) != NULL);
		CHECK_EQ(view->Bounds().Width() + 1, size.width);
		CHECK_EQ((view->Flags() & B_NAVIGABLE), 0u);
		BString text = view->DescribeForTest();
		if (text.FindFirst(shown[kind]) != 0)
			printf("    %s\n", text.String());
		CHECK(text.FindFirst(shown[kind]) == 0);
		if (TimeGridView* grid = dynamic_cast<TimeGridView*>(view)) {
			CHECK_EQ((int32)grid->Kind(), (int32)viewKind);
			// No scroll bar: the wheel scrolls the grid.
			CHECK(view->FindView("timegrid.scroll") == NULL);
		}
		if (viewKind == CAL_VIEW_YEAR) {
			// The twelve months fit, four by three.
			std::vector<std::string> year = words(rows(text, "year ")[0]);
			CHECK_STR_EQ(year[3].c_str(), "4");
			CHECK_STR_EQ(year[5].c_str(), "3");
			CHECK(atof(year[7].c_str()) <= size.height);
		}
		delete view;

		// By name, through the images loaded (add_on removed: the runner is
		// not the Calendar).
		BMessage anonymous(deep);
		anonymous.RemoveName("add_on");
		object = instantiate_object(&anonymous);
		CHECK(dynamic_cast<CalView*>(object) != NULL);
		delete object;

		// A newer version and another class are refused.
		BMessage newer(deep);
		newer.ReplaceInt32(kCalFieldReplicantVersion, 99);
		CHECK(MonthView::Instantiate(&newer) == NULL);
		CHECK(YearView::Instantiate(&newer) == NULL);
		CHECK(TimeGridView::Instantiate(&newer) == NULL);
		CHECK((viewKind == CAL_VIEW_MONTH ? YearView::Instantiate(&deep)
			: MonthView::Instantiate(&deep)) == NULL);
		if (viewKind == CAL_VIEW_MONTH)
			CHECK(TimeGridView::Instantiate(&deep) == NULL);
	}

	// A time grid's archive without cal:view is a week.
	TimeGridView original("g", CAL_VIEW_DAY);
	BMessage archive;
	CHECK_STATUS(original.Archive(&archive, true), B_OK);
	archive.RemoveName(kCalFieldReplicantView);
	TimeGridView* week = dynamic_cast<TimeGridView*>(
		TimeGridView::Instantiate(&archive));
	CHECK(week != NULL);
	CHECK_EQ((int32)week->Kind(), (int32)CAL_VIEW_WEEK);
	delete week;
}


TEST(ReplicantIsTransparentAndTheWindowViewIsNot)
{
	Rig rig("flags");
	MonthView* month = replicant_of<MonthView>("month");
	CHECK(month != NULL);
	YearView* year = replicant_of<YearView>("year");
	CHECK(year != NULL);
	CalView* day = replicant(CAL_VIEW_DAY);
	CHECK(day != NULL);
	CalView* week = replicant(CAL_VIEW_WEEK);
	CHECK(week != NULL);
	MonthView* window = new MonthView("window");
	TimeGridView* windowGrid = new TimeGridView("window grid");
	windowGrid->ResizeTo(599, 399);
	{
		Desk desk(month);
		CHECK(desk.window->Lock());
		desk.desktop->AddChild(year);
		desk.desktop->AddChild(day);
		desk.desktop->AddChild(week);
		desk.desktop->AddChild(window);
		desk.desktop->AddChild(windowGrid);
		bool monthClear = transparent_tree(month);
		bool yearClear = transparent_tree(year);
		bool dayClear = transparent_tree(day);
		bool weekClear = transparent_tree(week);
		bool windowOpaque = (window->Flags() & B_TRANSPARENT_BACKGROUND) == 0;
		bool gridOpaque = (windowGrid->Flags() & B_TRANSPARENT_BACKGROUND) == 0
			&& !(windowGrid->ViewColor() == B_TRANSPARENT_COLOR);
		// In the window the scroll bar ends above the dragger.
		BView* bar = windowGrid->FindView("timegrid.scroll");
		BView* dragger = windowGrid->FindView("_dragger_");
		BRect barFrame = bar != NULL ? bar->Frame() : BRect();
		BRect draggerFrame = dragger != NULL ? dragger->Frame() : BRect();
		BRect gridBounds = windowGrid->Bounds();
		desk.window->Unlock();
		CHECK(monthClear);
		CHECK(yearClear);
		CHECK(dayClear);
		CHECK(weekClear);
		CHECK(windowOpaque);
		CHECK(gridOpaque);
		CHECK(bar != NULL && dragger != NULL);
		CHECK(barFrame.bottom < draggerFrame.top);
		CHECK(barFrame.Intersects(BRect(draggerFrame.left, barFrame.top,
			draggerFrame.right, barFrame.bottom)));
		CHECK_EQ(draggerFrame.right, gridBounds.right);
		CHECK_EQ(draggerFrame.bottom, gridBounds.bottom);
	}
}


TEST(ReplicantDrawsOverTheDesktop)
{
	Rig rig("draw");
	// An all-day bar on today and nothing in the last week.
	sEvents.push_back(rig.Event("bar", CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 10))), CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 11))), true));
	HostRef hostRef;
	CalReplicantHost* host = hostRef.host;
	CHECK(host != NULL);
	rgb_color white = make_color(255, 255, 255);

	// Month: desktop style. The bar is its calendar's fill blended over
	// the wallpaper.
	BBitmap bitmap(BRect(0, 0, 899, 699), B_RGB32, true);
	CHECK_STATUS(bitmap.InitCheck(), B_OK);
	BString text;
	CHECK(draw_into(bitmap, replicant_of<MonthView>("month"), host, 1, white,
		&text));
	std::vector<std::string> bar = rows(text, "event bar ");
	CHECK_EQ(bar.size(), 1u);
	std::vector<std::string> w = words(bar[0]);
	BRect chip = frame_of(w, 4);
	rgb_color fill = CalCalendarFillColour(
		CalColourIndex(kKey, -1));
	rgb_color inside = pixel(bitmap, BPoint(chip.right - 4,
		floorf((chip.top + chip.bottom) / 2)));
	if (!between(inside, fill, kSentinel)) {
		printf("    chip %d,%d,%d, fill %d,%d,%d\n", inside.red,
			inside.green, inside.blue, fill.red, fill.green, fill.blue);
	}
	CHECK(between(inside, fill, kSentinel));
	std::vector<std::string> month = words(rows(text, "month ")[0]);
	int32 weeks = atoi(month[3].c_str());
	BRect grid = frame_of(words(rows(text, "grid ")[0]), 1);
	float cellWidth = (grid.Width() + 1) / 7;
	float cellHeight = (grid.Height() + 1) / weeks;
	BPoint empty(floorf(grid.left + 3.5f * cellWidth),
		floorf(grid.top + (weeks - 0.3f) * cellHeight));
	CHECK(same_rgb(pixel(bitmap, empty), kSentinel));

	// The same in the window style: opaque everywhere.
	MonthView* plain = new MonthView("plain");
	plain->ResizeTo(899, 699);
	plain->SetContext(host->Context());
	plain->SetCursor(CalDate(2026, 11, 10));
	CHECK(draw_into(bitmap, plain, host, 1, white, &text));
	CHECK(!same_rgb(pixel(bitmap, empty), kSentinel));

	// Year: the gap left of January stays clear; the month's name is
	// drawn with a halo that blends into the wallpaper.
	BBitmap yearBitmap(BRect(0, 0, 1199, 899), B_RGB32, true);
	CHECK_STATUS(yearBitmap.InitCheck(), B_OK);
	CHECK(draw_into(yearBitmap, replicant_of<YearView>("year"), host, 1,
		white, &text));
	BRect january = frame_of(words(rows(text, "month 1 ")[0]), 2);
	BPoint gap(floorf(january.left / 2), centre(january).y);
	CHECK(same_rgb(pixel(yearBitmap, gap), kSentinel));
	bool halo = false;
	for (float x = january.left; x <= january.right && !halo; x++) {
		for (float y = january.top; y < january.top + 20 && !halo; y++) {
			rgb_color value = pixel(yearBitmap, BPoint(x, y));
			halo = between(value, white, kSentinel)
				|| between(value, make_color(0, 0, 0), kSentinel);
		}
	}
	CHECK(halo);
	CHECK_EQ(rows(text, "dot 2026-11-10").size(), 1u);

	YearView* plainYear = new YearView("plain");
	plainYear->ResizeTo(1199, 899);
	plainYear->SetContext(host->Context());
	plainYear->SetCursor(CalDate(2026, 11, 10));
	CHECK(draw_into(yearBitmap, plainYear, host, 1, white, &text));
	CHECK(!same_rgb(pixel(yearBitmap, gap), kSentinel));
}


TEST(TimeGridReplicantDrawsOverTheDesktop)
{
	Rig rig("draw-grid");
	// Today: an all-day bar and a chip from 11:00 to 12:00 (the grid is
	// scrolled to 10:00, now minus two hours).
	sEvents.push_back(rig.Event("bar", CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 10))), CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 11))), true));
	sEvents.push_back(rig.Event("chip", CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 10), 11, 0)), CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 10), 12, 0)), false));
	HostRef hostRef;
	CalReplicantHost* host = hostRef.host;
	CHECK(host != NULL);
	rgb_color white = make_color(255, 255, 255);
	rgb_color fill = CalCalendarFillColour(CalColourIndex(kKey, -1));

	const CalViewKind kinds[] = { CAL_VIEW_DAY, CAL_VIEW_WEEK };
	for (int32 k = 0; k < 2; k++) {
		BBitmap bitmap(BRect(0, 0, 1199, 899), B_RGB32, true);
		CHECK_STATUS(bitmap.InitCheck(), B_OK);
		CalView* view = replicant(kinds[k]);
		CHECK(view != NULL);
		BRect frame = view->Frame();
		BString text;
		CHECK(draw_into(bitmap, view, host, 2, white, &text));
		CHECK(frame.Width() < 1199 && frame.Height() < 899);

		std::vector<std::string> chipRow = rows(text, "event chip ");
		std::vector<std::string> barRow = rows(text, "event bar ");
		CHECK_EQ(chipRow.size(), 1u);
		CHECK_EQ(barRow.size(), 1u);
		if (chipRow.empty() || barRow.empty())
			continue;
		BRect chip = frame_of(words(chipRow[0]), 4);
		BRect bar = frame_of(words(barRow[0]), 4);
		// Translucent: the fill blended over the wallpaper.
		rgb_color inside = pixel(bitmap, BPoint(chip.right - 4,
			chip.bottom - 3));
		if (!between(inside, fill, kSentinel)) {
			printf("    chip %d,%d,%d, fill %d,%d,%d\n", inside.red,
				inside.green, inside.blue, fill.red, fill.green, fill.blue);
		}
		CHECK(between(inside, fill, kSentinel));
		CHECK(between(pixel(bitmap, BPoint(bar.right - 4, centre(bar).y)),
			fill, kSentinel));

		// "grid <top> <gutter> <width> <hour height> <visible>",
		// "scroll <grid top> <band top>": now minus two hours on top, and
		// a quarter past ten in today's column is the wallpaper.
		std::vector<std::string> grid = words(rows(text, "grid ")[0]);
		float top = atof(grid[1].c_str());
		float hour = atof(grid[4].c_str());
		std::vector<std::string> scroll = words(rows(text, "scroll ")[0]);
		CHECK_EQ(atof(scroll[1].c_str()), 10 * hour);
		BRect today = frame_of(words(rows(text, "column 2026-11-10")[0]), 2);
		BPoint empty(centre(today).x, top + floorf(hour / 4));
		CHECK(same_rgb(pixel(bitmap, empty), kSentinel));
		// Above the dates and the band: the wallpaper too, left of the
		// first weekday's name.
		CHECK(same_rgb(pixel(bitmap, BPoint(1, 1)), kSentinel));

		// The hour labels have a halo.
		float gutter = atof(grid[2].c_str());
		bool halo = false;
		for (float x = 0; x < gutter && !halo; x++) {
			for (float y = top; y < top + 2 * hour && !halo; y++) {
				rgb_color value = pixel(bitmap, BPoint(x, y));
				halo = between(value, white, kSentinel)
					|| between(value, make_color(0, 0, 0), kSentinel);
			}
		}
		CHECK(halo);
		// No cursor, no selection.
		CHECK(text.FindFirst(" selected") < 0);

		// The window style is opaque everywhere.
		TimeGridView* plain = new TimeGridView("plain", kinds[k]);
		plain->ResizeTo(frame.Width(), frame.Height());
		plain->SetContext(host->Context());
		plain->SetCursor(CalDate(2026, 11, 10));
		CHECK(draw_into(bitmap, plain, host, 2, white, &text));
		CHECK(!same_rgb(pixel(bitmap, BPoint(1, 1)), kSentinel));
		grid = words(rows(text, "grid ")[0]);
		top = atof(grid[1].c_str());
		today = frame_of(words(rows(text, "column 2026-11-10")[0]), 2);
		CHECK(!same_rgb(pixel(bitmap, BPoint(centre(today).x,
			top + floorf(hour / 4))), kSentinel));
	}
}


TEST(ReplicantFollowsFilesAndSettings)
{
	const CalViewKind kinds[] = { CAL_VIEW_MONTH, CAL_VIEW_DAY,
		CAL_VIEW_WEEK };
	const char* names[] = { "updates-month", "updates-day", "updates-week" };
	for (int32 k = 0; k < 3; k++) {
		// Today, so that the day shows them too.
		Rig rig(names[k]);
		CalEvent first = rig.Event("first", CalUtcSeconds(CalDateTime(
			CalDate(2026, 11, 10), 9, 0)), CalUtcSeconds(CalDateTime(
			CalDate(2026, 11, 10), 10, 0)), false);
		sEvents.push_back(first);
		HostRef hostRef;
		CalReplicantHost* host = hostRef.host;
		CHECK(host != NULL);
		Desk desk(replicant(kinds[k]));
		CHECK(wait_until([&]() {
			return desk.Describe().FindFirst("event first ") >= 0;
		}));

		// A file created while the replicant shows (on another day in the
		// month, whose small cells fold two events into "2 more").
		CalDate secondDay(2026, 11, kinds[k] == CAL_VIEW_MONTH ? 12 : 10);
		CalEvent second = rig.Event("second", CalUtcSeconds(CalDateTime(
			secondDay, 14, 0)), CalUtcSeconds(CalDateTime(secondDay, 15, 0)),
			false);
		CHECK(sSource != NULL);
		sSource->Put(second);
		CHECK(sSource->SendCreated(second));
		CHECK(wait_until([&]() {
			return desk.Describe().FindFirst("event second ") >= 0;
		}));

		// The Calendar unticks the calendar and saves its settings.
		CalSettings settings;
		settings.SetEnabled(kKey, false);
		CHECK_STATUS(settings.Save(rig.settings.c_str()), B_OK);
		CHECK(wait_until([&]() {
			return desk.Describe().FindFirst("event ") < 0;
		}));

		// Ticked again, in another colour.
		settings.SetEnabled(kKey, true);
		CHECK_STATUS(settings.SetColourIndex(kKey, 5), B_OK);
		CHECK_STATUS(settings.Save(rig.settings.c_str()), B_OK);
		CHECK(wait_until([&]() {
			CalSource source;
			return host->Context()->sources->FindSource(kKey, &source)
				&& source.colourIndex == 5
				&& desk.Describe().FindFirst("event second ") >= 0;
		}));
	}
}


TEST(ReplicantClicksLaunchTheCalendar)
{
	Rig rig("clicks");
	sEvents.push_back(rig.Event("bar", CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 10))), CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 11))), true));
	HostRef hostRef;
	CalReplicantHost* host = hostRef.host;
	CHECK(host != NULL);
	{
		Desk desk(replicant_of<MonthView>("month"));
		BString text;
		CHECK(wait_until([&]() {
			text = desk.Describe();
			return text.FindFirst("event bar ") >= 0;
		}));
		BRect chip = frame_of(words(rows(text, "event bar ")[0]), 4);
		BRect grid = frame_of(words(rows(text, "grid ")[0]), 1);

		desk.Click(BPoint(chip.right - 4, centre(chip).y));
		CHECK(wait_until([&]() { return launches().size() == 1; }));
		std::pair<BString, BMessage> open = launches()[0];
		CHECK_STR_EQ(open.first.String(), kCalCalendarSignature);
		CHECK_EQ(open.second.what, (uint32)kCalMsgOpenEvent);
		CHECK_STR_EQ(open.second.GetString(kCalFieldUid, ""), "bar");
		entry_ref ref;
		CHECK_STATUS(open.second.FindRef("ref", &ref), B_OK);
		CHECK_STR_EQ(ref.name, "bar.ics");

		// The last week's middle cell: that day in the day view.
		std::vector<std::string> month = words(rows(text, "month ")[0]);
		int32 weeks = atoi(month[3].c_str());
		desk.Click(BPoint(grid.left + 3.5f * (grid.Width() + 1) / 7,
			grid.bottom - 3));
		CHECK(wait_until([&]() { return launches().size() == 2; }));
		BMessage day = launches()[1].second;
		CHECK_EQ(day.what, (uint32)kCalMsgShowDate);
		CHECK_EQ(day.GetInt32(kCalFieldView, -1), (int32)CAL_VIEW_DAY);
		// "month 2026-11 weeks <n> first yyyy-mm-dd ...": the grid's first
		// day.
		CalDate first(atoi(month[5].substr(0, 4).c_str()),
			atoi(month[5].substr(5, 2).c_str()),
			atoi(month[5].substr(8, 2).c_str()));
		CalDate expected = first.AddDays((weeks - 1) * 7 + 3);
		CHECK_EQ(day.GetInt32(kCalFieldYear, 0), expected.year);
		CHECK_EQ(day.GetInt32(kCalFieldMonth, 0), expected.month);
		CHECK_EQ(day.GetInt32(kCalFieldDay, 0), expected.day);

		// The title: the month view.
		desk.Click(BPoint(10, 3));
		CHECK(wait_until([&]() { return launches().size() == 3; }));
		BMessage title = launches()[2].second;
		CHECK_EQ(title.what, (uint32)kCalMsgShowDate);
		CHECK_EQ(title.GetInt32(kCalFieldView, -1), (int32)CAL_VIEW_MONTH);
		CHECK_EQ(title.GetInt32(kCalFieldMonth, 0), 11);
	}
	{
		Desk desk(replicant_of<YearView>("year"));
		BString text;
		CHECK(wait_until([&]() {
			text = desk.Describe();
			return text.FindFirst("dot 2026-11-10") >= 0;
		}));
		BRect cell = frame_of(words(rows(text, "dot 2026-11-10")[0]), 2);
		desk.Click(centre(cell));
		CHECK(wait_until([&]() { return launches().size() == 4; }));
		BMessage day = launches()[3].second;
		CHECK_EQ(day.what, (uint32)kCalMsgShowDate);
		CHECK_EQ(day.GetInt32(kCalFieldView, -1), (int32)CAL_VIEW_DAY);
		CHECK_EQ(day.GetInt32(kCalFieldDay, 0), 10);
	}
	// Nothing else was asked for (no selection, no edit).
	snooze(100000);
	CHECK_EQ(launches().size(), 4u);
}


TEST(TimeGridReplicantClicksLaunchTheCalendar)
{
	Rig rig("grid-clicks");
	sEvents.push_back(rig.Event("bar", CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 10))), CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 11))), true));
	sEvents.push_back(rig.Event("chip", CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 10), 11, 0)), CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 10), 12, 0)), false));
	HostRef hostRef;
	CHECK(hostRef.host != NULL);
	size_t expected = 0;
	auto last = [&]() { return launches()[expected - 1].second; };
	auto expect_day = [&](const CalDate& date) {
		CHECK(wait_until([&]() { return launches().size() == expected; }));
		BMessage message = last();
		CHECK_EQ(message.what, (uint32)kCalMsgShowDate);
		CHECK_EQ(message.GetInt32(kCalFieldView, -1), (int32)CAL_VIEW_DAY);
		CHECK_EQ(message.GetInt32(kCalFieldYear, 0), date.year);
		CHECK_EQ(message.GetInt32(kCalFieldMonth, 0), date.month);
		CHECK_EQ(message.GetInt32(kCalFieldDay, 0), date.day);
	};
	auto expect_open = [&](const char* uid) {
		CHECK(wait_until([&]() { return launches().size() == expected; }));
		BMessage message = last();
		CHECK_STR_EQ(launches()[expected - 1].first.String(),
			kCalCalendarSignature);
		CHECK_EQ(message.what, (uint32)kCalMsgOpenEvent);
		CHECK_STR_EQ(message.GetString(kCalFieldUid, ""), uid);
		entry_ref ref;
		CHECK_STATUS(message.FindRef("ref", &ref), B_OK);
		BString name(uid);
		name << ".ics";
		CHECK_STR_EQ(ref.name, name.String());
	};

	const CalViewKind kinds[] = { CAL_VIEW_DAY, CAL_VIEW_WEEK };
	for (int32 k = 0; k < 2; k++) {
		Desk desk(replicant(kinds[k]));
		BString text;
		CHECK(wait_until([&]() {
			text = desk.Describe();
			return text.FindFirst("event chip ") >= 0
				&& text.FindFirst("event bar ") >= 0;
		}));
		BRect chip = frame_of(words(rows(text, "event chip ")[0]), 4);
		BRect bar = frame_of(words(rows(text, "event bar ")[0]), 4);
		std::vector<std::string> grid = words(rows(text, "grid ")[0]);
		float top = atof(grid[1].c_str());
		float hour = atof(grid[4].c_str());

		// An event, in the grid and in the band: its event window.
		desk.ClickGrid(BPoint(chip.right - 4, centre(chip).y));
		expected++;
		expect_open("chip");
		desk.ClickGrid(BPoint(bar.right - 4, centre(bar).y));
		expected++;
		expect_open("bar");

		// An empty slot, and a date: that day in the day view.
		std::vector<std::string> columns = rows(text, "column ");
		const std::string& lastColumn = columns.back();
		BRect column = frame_of(words(lastColumn), 2);
		CalDate date(atoi(lastColumn.substr(7, 4).c_str()),
			atoi(lastColumn.substr(12, 2).c_str()),
			atoi(lastColumn.substr(15, 2).c_str()));
		CHECK_EQ(date.day, kinds[k] == CAL_VIEW_DAY ? 10 : 14);
		desk.ClickGrid(BPoint(centre(column).x, top + floorf(hour / 4)));
		expected++;
		expect_day(date);
		desk.ClickGrid(BPoint(centre(column).x, 3));
		expected++;
		expect_day(date);

		// The wheel scrolls the grid by an hour a notch.
		CHECK(rows(text, "scroll 0 ").empty());
		float before = atof(words(rows(text, "scroll ")[0])[1].c_str());
		if (desk.window->Lock()) {
			BView* body = desk.view->FindView("timegrid.grid");
			desk.window->Unlock();
			BMessage wheel(B_MOUSE_WHEEL_CHANGED);
			wheel.AddFloat("be:wheel_delta_x", 0);
			wheel.AddFloat("be:wheel_delta_y", 1);
			BMessenger(body).SendMessage(&wheel);
			desk.Sync();
		}
		float after = atof(words(rows(desk.Describe(), "scroll ")[0])[1]
			.c_str());
		CHECK_EQ(after, before + hour);

		// No keys: no selection to step to, delete or open.
		if (desk.window->Lock()) {
			TimeGridView* view = static_cast<TimeGridView*>(desk.view);
			const char keys[] = { B_TAB, B_DELETE, B_RETURN, B_ESCAPE,
				B_RIGHT_ARROW };
			for (size_t i = 0; i < sizeof(keys); i++)
				view->KeyPressed(&keys[i], 1, 0);
			desk.window->Unlock();
		}
		desk.Sync();
	}
	// Nothing else was asked for (no selection, no edit, no key).
	snooze(100000);
	CHECK_EQ(launches().size(), expected);
}


TEST(ReplicantHostPollsTheLocale)
{
	Rig rig("locale");
	HostRef hostRef;
	CalReplicantHost* host = hostRef.host;
	CHECK(host != NULL);
	CHECK_EQ(host->Context()->locale->FirstWeekday(), 0);
	// An unchanged locale is kept.
	const CalLocale* before = host->Context()->locale;
	host->PostMessage(CalReplicantHost::kMsgTick);
	BMessage reply;
	CHECK_STATUS(host->Messenger().SendMessage('syNc', &reply), B_OK);
	CHECK(host->Context()->locale == before);
	sFirstWeekday = 1;
	host->PostMessage(CalReplicantHost::kMsgTick);
	CHECK(wait_until([&]() {
		return host->Context()->locale->FirstWeekday() == 1;
	}));
}


TEST(ReplicantHostLeavesNoThread)
{
	Rig rig("threads");
	int32 before = thread_count();
	for (int32 i = 0; i < 10; i++) {
		{
			HostRef first;
			HostRef second;
			CHECK(first.host != NULL);
			CHECK(second.host == first.host);
			CHECK(thread_count() > before);
		}
		CHECK_EQ(thread_count(), before);
	}
}
