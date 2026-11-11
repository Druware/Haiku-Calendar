/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "MonthTestSupport.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <AppDefs.h>
#include <Directory.h>
#include <Node.h>
#include <NodeMonitor.h>
#include <View.h>

#include "UnitTest.h"

#include "../mailstore/MailStoreTestUtil.h"
#include "../../../src/calendar/model/CalEventReader.h"
#include "../../../src/calendar/ui/MonthView.h"


// The views post to their window and listen to the store; loopers need a
// BApplication.
EM_TEST_APP("application/x-vnd.Druware-EmTest-calendar_month");


int64
mo_utc(int32 year, int32 month, int32 day, int32 hour, int32 minute)
{
	return CalUtcSeconds(CalDateTime(CalDate(year, month, day), hour,
		minute));
}


BString
mo_date(const CalDate& date)
{
	BString text;
	text.SetToFormat("%04" B_PRId32 "-%02" B_PRId32 "-%02" B_PRId32,
		date.year, date.month, date.day);
	return text;
}


BString
mo_time(const CalZone& zone, int64 utc, bool allDay)
{
	if (allDay)
		return mo_date(CalUtcFields(utc).date);
	CalDateTime local = zone.ToLocal(utc);
	BString text = mo_date(local.date);
	BString clock;
	clock.SetToFormat("T%02" B_PRId32 ":%02" B_PRId32, local.hour,
		local.minute);
	text << clock;
	return text;
}


// #pragma mark - MonthFakeSource


MonthFakeSource::MonthFakeSource()
{
}


status_t
MonthFakeSource::Fetch(int64 from, int64 to, std::vector<CalQueryHit>* hits)
{
	std::lock_guard<std::mutex> lock(fLock);
	hits->clear();
	for (std::map<entry_ref, Item>::const_iterator i = fItems.begin();
			i != fItems.end(); i++) {
		if (i->second.event.end > from && i->second.event.start < to) {
			CalQueryHit hit;
			hit.ref = i->second.event.ref;
			hit.node = i->second.event.node;
			hits->push_back(hit);
		}
	}
	return B_OK;
}


status_t
MonthFakeSource::StartLive(int64 from, int64 to, const BMessenger& target,
	std::vector<CalQueryHit>* hits)
{
	{
		std::lock_guard<std::mutex> lock(fLock);
		fTarget = target;
	}
	return Fetch(from, to, hits);
}


void
MonthFakeSource::StopLive()
{
	std::lock_guard<std::mutex> lock(fLock);
	fTarget = BMessenger();
}


status_t
MonthFakeSource::Read(const entry_ref& ref, CalEvent* event)
{
	Item item;
	{
		std::lock_guard<std::mutex> lock(fLock);
		std::map<entry_ref, Item>::const_iterator found = fItems.find(ref);
		if (found == fItems.end())
			return B_ENTRY_NOT_FOUND;
		item = found->second;
	}
	if (item.fromFile)
		return CalEventReader::Read(ref, event);
	*event = item.event;
	return B_OK;
}


void
MonthFakeSource::Put(const CalEvent& event)
{
	std::lock_guard<std::mutex> lock(fLock);
	Item item;
	item.event = event;
	item.fromFile = false;
	fItems[event.ref] = item;
}


void
MonthFakeSource::PutFile(const entry_ref& ref, const node_ref& node,
	int64 start, int64 end)
{
	std::lock_guard<std::mutex> lock(fLock);
	Item item;
	item.event.ref = ref;
	item.event.node = node;
	item.event.start = start;
	item.event.end = end;
	item.fromFile = true;
	fItems[ref] = item;
}


void
MonthFakeSource::Change(const CalEvent& event)
{
	Put(event);
}


bool
MonthFakeSource::SendAttrChanged(const node_ref& node)
{
	BMessenger target;
	{
		std::lock_guard<std::mutex> lock(fLock);
		target = fTarget;
	}
	BMessage message(B_QUERY_UPDATE);
	message.AddInt32("opcode", B_ATTR_CHANGED);
	message.AddInt32("device", node.device);
	message.AddInt64("node", node.node);
	message.AddString("attr", "CAL:start");
	return target.SendMessage(&message) == B_OK;
}


bool
MonthFakeSource::SendCreated(const entry_ref& ref, const node_ref& node)
{
	BMessenger target;
	{
		std::lock_guard<std::mutex> lock(fLock);
		target = fTarget;
	}
	BMessage message(B_QUERY_UPDATE);
	message.AddInt32("opcode", B_ENTRY_CREATED);
	message.AddInt32("device", node.device);
	message.AddInt64("directory", ref.directory);
	message.AddInt64("node", node.node);
	message.AddString("name", ref.name);
	return target.SendMessage(&message) == B_OK;
}


// #pragma mark - RecordingWindow


RecordingWindow::RecordingWindow(BRect frame)
	:
	BWindow(frame, "calendar_month", B_TITLED_WINDOW,
		B_ASYNCHRONOUS_CONTROLS)
{
}


void
RecordingWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSync:
			message->SendReply(kMsgSync);
			break;
		case kCalMsgOpenEvent:
		case kCalMsgNewEvent:
		case kCalMsgMoveEvent:
		case kCalMsgShowDate:
		case kCalMsgSelection:
		case MonthView::kMsgDeleteEvent:
		case MonthView::kMsgStatusNote:
		{
			std::lock_guard<std::mutex> lock(fLock);
			fRequests.push_back(*message);
			break;
		}
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


std::vector<BMessage>
RecordingWindow::Requests()
{
	std::lock_guard<std::mutex> lock(fLock);
	return fRequests;
}


std::vector<BMessage>
RecordingWindow::Requests(uint32 what)
{
	std::lock_guard<std::mutex> lock(fLock);
	std::vector<BMessage> requests;
	for (size_t i = 0; i < fRequests.size(); i++) {
		if (fRequests[i].what == what)
			requests.push_back(fRequests[i]);
	}
	return requests;
}


void
RecordingWindow::ClearRequests()
{
	std::lock_guard<std::mutex> lock(fLock);
	fRequests.clear();
}


// #pragma mark - ViewRig


ViewRig::ViewRig(const char* name, CalView* view, const CalZone* zone,
	const FakeCalLocale& locale, int64 now, float width, float height)
	:
	zone(zone),
	locale(locale),
	clock(now),
	source(NULL),
	store(NULL),
	window(NULL),
	view(view),
	nextNode(1000)
{
	scratch = reset_scratch(name);
	root = scratch + "/root";
	calendar = root + "/Account/Work";
	sourceKey = "Account/Work";
	if (create_directory(calendar.c_str(), 0755) != B_OK)
		printf("    cannot create %s\n", calendar.c_str());

	source = new MonthFakeSource;
	store = new CalEventStore(source, root.c_str(), zone);
	store->Run();

	context.store = store;
	context.zone = zone;
	context.locale = &this->locale;
	context.clock = &clock;
	context.sources = NULL;

	window = new RecordingWindow(BRect(0, 0, width - 1, height - 1));
	window->AddChild(view);
	view->MoveTo(0, 0);
	view->ResizeTo(width - 1, height - 1);
	view->SetContext(&context);
	viewMessenger = BMessenger(view);
	window->Run();
	windowMessenger = BMessenger(window);
}


ViewRig::~ViewRig()
{
	if (window->Lock())
		window->Quit();
	if (store->Lock())
		store->Quit();
}


bool
ViewRig::Load()
{
	int64 from = 0;
	int64 to = 0;
	if (window->LockWithTimeout(5000000) != B_OK)
		return false;
	view->GetVisibleRange(&from, &to);
	window->Unlock();
	if (to <= from)
		return false;
	store->SetVisibleRange(from, to);

	bigtime_t deadline = system_time() + 5000000;
	while (true) {
		CalStoreStatus status;
		store->GetStatus(&status);
		if (status.loaded && status.from <= from && status.to >= to)
			break;
		if (system_time() > deadline)
			return false;
		snooze(5000);
	}
	// The store has the range; have the view read it now (its own
	// notification may still be on the way) and wait until it did.
	BMessage changed(kCalMsgEventsChanged);
	if (viewMessenger.SendMessage(&changed) != B_OK)
		return false;
	return Sync();
}


bool
ViewRig::Sync()
{
	// Twice: requests the view posts while handling a message are queued
	// behind the first answer.
	for (int32 i = 0; i < 2; i++) {
		BMessage sync(RecordingWindow::kMsgSync);
		BMessage reply;
		if (windowMessenger.SendMessage(&sync, &reply, 5000000, 5000000)
				!= B_OK)
			return false;
	}
	return true;
}


CalEvent
ViewRig::Event(const char* uid, int64 start, int64 end, bool allDay,
	const char* summary)
{
	CalEvent event;
	node_ref directory;
	BNode node(calendar.c_str());
	node.GetNodeRef(&directory);
	BString name(uid);
	name << ".ics";
	event.ref = entry_ref(directory.device, directory.node, name.String());
	event.node = node_ref(directory.device, nextNode++);
	event.uid = uid;
	event.summary = summary != NULL ? summary : uid;
	event.start = start;
	event.end = end;
	event.allDay = allDay;
	event.synced = true;
	return event;
}


BString
ViewRig::Describe()
{
	BString text;
	if (window->LockWithTimeout(5000000) != B_OK)
		return text;
	text = view->DescribeForTest();
	window->Unlock();
	return text;
}


void
ViewRig::SetCursor(const CalDate& date)
{
	if (window->LockWithTimeout(5000000) != B_OK)
		return;
	view->SetCursor(date);
	window->Unlock();
}


void
ViewRig::Resize(float width, float height)
{
	if (window->LockWithTimeout(5000000) != B_OK)
		return;
	window->ResizeTo(width - 1, height - 1);
	view->ResizeTo(width - 1, height - 1);
	window->Unlock();
}


void
ViewRig::SetFontSize(float size)
{
	if (window->LockWithTimeout(5000000) != B_OK)
		return;
	view->SetFontSize(size);
	view->Invalidate();
	window->Unlock();
}


namespace {


void
send_mouse(const BMessenger& target, uint32 what, BPoint where,
	int32 clicks)
{
	BMessage message(what);
	message.AddInt64("when", system_time());
	message.AddPoint("be:view_where", where);
	message.AddPoint("where", where);
	message.AddInt32("buttons", what == B_MOUSE_UP ? 0
		: B_PRIMARY_MOUSE_BUTTON);
	message.AddInt32("modifiers", 0);
	if (what == B_MOUSE_DOWN)
		message.AddInt32("clicks", clicks);
	if (what == B_MOUSE_MOVED)
		message.AddInt32("be:transit", B_INSIDE_VIEW);
	target.SendMessage(&message);
}


}	// namespace


void
ViewRig::MouseDown(BPoint where, int32 clicks)
{
	send_mouse(viewMessenger, B_MOUSE_DOWN, where, clicks);
	Sync();
}


void
ViewRig::MouseMoved(BPoint where)
{
	send_mouse(viewMessenger, B_MOUSE_MOVED, where, 0);
	Sync();
}


void
ViewRig::MouseUp(BPoint where)
{
	send_mouse(viewMessenger, B_MOUSE_UP, where, 0);
	Sync();
}


void
ViewRig::Click(BPoint where, int32 clicks)
{
	MouseDown(where, clicks);
	MouseUp(where);
}


void
ViewRig::DoubleClick(BPoint where)
{
	Click(where, 1);
	Click(where, 2);
}


void
ViewRig::Key(char byte, int32 modifiers)
{
	BMessage message(B_KEY_DOWN);
	char bytes[2] = { byte, '\0' };
	message.AddInt64("when", system_time());
	message.AddString("bytes", bytes);
	message.AddInt8("byte", byte);
	message.AddInt32("modifiers", modifiers);
	message.AddInt32("raw_char", byte);
	viewMessenger.SendMessage(&message);
	Sync();
}


// #pragma mark - descriptions


std::vector<std::string>
mo_rows(const BString& description, const char* prefix)
{
	std::vector<std::string> rows;
	std::string text(description.String());
	size_t length = strlen(prefix);
	size_t start = 0;
	while (start < text.size()) {
		size_t end = text.find('\n', start);
		if (end == std::string::npos)
			end = text.size();
		std::string line = text.substr(start, end - start);
		if (line.compare(0, length, prefix) == 0)
			rows.push_back(line);
		start = end + 1;
	}
	return rows;
}


std::vector<std::string>
mo_words(const std::string& row)
{
	std::vector<std::string> words;
	size_t start = 0;
	while (start < row.size()) {
		size_t end = row.find(' ', start);
		if (end == std::string::npos)
			end = row.size();
		if (end > start)
			words.push_back(row.substr(start, end - start));
		start = end + 1;
	}
	return words;
}


bool
mo_event_frame(const BString& description, const char* uid, BRect* frame,
	int32 index)
{
	std::vector<std::string> rows = mo_rows(description, "event ");
	for (size_t i = 0; i < rows.size(); i++) {
		std::vector<std::string> words = mo_words(rows[i]);
		if (words.size() < 8 || words[1] != uid)
			continue;
		if (index-- > 0)
			continue;
		float x = atof(words[4].c_str());
		float y = atof(words[5].c_str());
		float w = atof(words[6].c_str());
		float h = atof(words[7].c_str());
		frame->Set(x, y, x + w - 1, y + h - 1);
		return true;
	}
	return false;
}


bool
mo_reference_layout(ViewRig& rig, CalMonthLayout* layout,
	std::vector<CalEvent>* events)
{
	BString description = rig.Describe();
	std::vector<std::string> months = mo_rows(description, "month ");
	std::vector<std::string> grids = mo_rows(description, "grid ");
	if (months.empty() || grids.empty())
		return false;
	std::vector<std::string> month = mo_words(months[0]);
	std::vector<std::string> grid = mo_words(grids[0]);
	if (month.size() < 2 || grid.size() < 9)
		return false;

	int64 from = 0;
	int64 to = 0;
	if (rig.window->LockWithTimeout(5000000) != B_OK)
		return false;
	rig.view->GetVisibleRange(&from, &to);
	rig.window->Unlock();
	rig.store->GetEvents(from, to, events);

	CalMonthInput input;
	input.year = atoi(month[1].substr(0, 4).c_str());
	input.month = atoi(month[1].substr(5, 2).c_str());
	input.firstWeekday = rig.locale.FirstWeekday();
	float x = atof(grid[1].c_str());
	float y = atof(grid[2].c_str());
	input.frame.Set(x, y, x + atof(grid[3].c_str()) - 1,
		y + atof(grid[4].c_str()) - 1);
	input.numberHeight = atof(grid[6].c_str());
	input.rowHeight = atof(grid[8].c_str());
	std::vector<CalLayoutEvent> layoutEvents;
	for (size_t i = 0; i < events->size(); i++) {
		const CalEvent& event = (*events)[i];
		CalLayoutEvent layoutEvent = { event.start, event.end, event.allDay,
			event.Key() };
		layoutEvents.push_back(layoutEvent);
	}
	CalLayoutMonth(input, *rig.zone, layoutEvents, layout);
	return true;
}


bool
mo_cell_point(ViewRig& rig, const CalDate& date, BPoint* where)
{
	CalMonthLayout layout;
	std::vector<CalEvent> events;
	if (!mo_reference_layout(rig, &layout, &events))
		return false;
	int32 index = layout.CellIndex(date);
	if (index < 0)
		return false;
	const BRect& frame = layout.cells[index].frame;
	*where = BPoint(frame.right - 3,
		frame.top + floorf(layout.numberHeight / 2));
	return true;
}


bool
mo_cell_centre(ViewRig& rig, const CalDate& date, BPoint* where)
{
	CalMonthLayout layout;
	std::vector<CalEvent> events;
	if (!mo_reference_layout(rig, &layout, &events))
		return false;
	int32 index = layout.CellIndex(date);
	if (index < 0)
		return false;
	*where = mo_centre(layout.cells[index].frame);
	return true;
}


BString
mo_uid(const BMessage& message)
{
	return BString(message.GetString(kCalFieldUid, ""));
}


CalDate
mo_message_date(const BMessage& message)
{
	return CalDate(message.GetInt32(kCalFieldYear, 0),
		message.GetInt32(kCalFieldMonth, 0),
		message.GetInt32(kCalFieldDay, 0));
}
