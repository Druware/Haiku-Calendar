/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The month and year replicants and their host (docs/design/replicants.md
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
	BMessage changed(kCalMsgEventsChanged);
	view->MessageReceived(&changed);
	view->Draw(view->Bounds());
	view->Sync();
	*description = view->DescribeForTest();
	view->RemoveSelf();
	bitmap.Unlock();
	delete view;
	return loaded;
}


}	// namespace


TEST(ReplicantArchiveRoundTrip)
{
	Rig rig("archive");
	HostRef hostRef;
	CalReplicantHost* host = hostRef.host;
	CHECK(host != NULL);

	const char* classes[] = { "MonthView", "YearView" };
	for (int32 kind = 0; kind < 2; kind++) {
		CalView* original = kind == 0 ? (CalView*)new MonthView("m")
			: (CalView*)new YearView("y");
		original->ResizeTo(899, 599);
		BMessage deep;
		BMessage shallow;
		CHECK_STATUS(original->Archive(&deep, true), B_OK);
		CHECK_STATUS(original->Archive(&shallow, false), B_OK);
		CalViewKind viewKind = kind == 0 ? CAL_VIEW_MONTH : CAL_VIEW_YEAR;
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
		BArchivable* object = kind == 0 ? MonthView::Instantiate(&deep)
			: YearView::Instantiate(&deep);
		CalView* view = dynamic_cast<CalView*>(object);
		CHECK(view != NULL);
		CHECK_EQ(view->Style(), CAL_STYLE_DESKTOP);
		CHECK(view->Target() == host->Messenger());
		CHECK(dynamic_cast<BDragger*>(view->FindView("_dragger_")) != NULL);
		CHECK_EQ(view->Bounds().Width() + 1, size.width);
		CHECK_EQ((view->Flags() & B_NAVIGABLE), 0u);
		BString text = view->DescribeForTest();
		CHECK(text.FindFirst(kind == 0 ? "month 2026-11" : "year 2026")
			== 0);
		if (kind == 1) {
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
		CHECK((kind == 0 ? YearView::Instantiate(&deep)
			: MonthView::Instantiate(&deep)) == NULL);
	}
}


TEST(ReplicantIsTransparentAndTheWindowViewIsNot)
{
	Rig rig("flags");
	MonthView* month = replicant_of<MonthView>("month");
	CHECK(month != NULL);
	YearView* year = replicant_of<YearView>("year");
	CHECK(year != NULL);
	MonthView* window = new MonthView("window");
	{
		Desk desk(month);
		CHECK(desk.window->Lock());
		desk.desktop->AddChild(year);
		desk.desktop->AddChild(window);
		bool monthClear = transparent_tree(month);
		bool yearClear = transparent_tree(year);
		bool windowOpaque = (window->Flags() & B_TRANSPARENT_BACKGROUND) == 0;
		desk.window->Unlock();
		CHECK(monthClear);
		CHECK(yearClear);
		CHECK(windowOpaque);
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


TEST(ReplicantFollowsFilesAndSettings)
{
	Rig rig("updates");
	CalEvent first = rig.Event("first", CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 12), 9, 0)), CalUtcSeconds(CalDateTime(
		CalDate(2026, 11, 12), 10, 0)), false);
	sEvents.push_back(first);
	HostRef hostRef;
	CalReplicantHost* host = hostRef.host;
	CHECK(host != NULL);
	{
		Desk desk(replicant_of<MonthView>("month"));
		CHECK(wait_until([&]() {
			return desk.Describe().FindFirst("event first ") >= 0;
		}));

		// A file created while the replicant shows.
		CalEvent second = rig.Event("second", CalUtcSeconds(CalDateTime(
			CalDate(2026, 11, 13), 9, 0)), CalUtcSeconds(CalDateTime(
			CalDate(2026, 11, 13), 10, 0)), false);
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
