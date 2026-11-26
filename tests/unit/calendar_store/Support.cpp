/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The Calendar's event model, reader, sources, queries and store (package
// CA-2) compiled into this runner as they are (the runner Makefile builds
// only the files of this directory), the mailstore tests' scratch helpers,
// and this area's own helpers (support/StoreTestSupport.h).


#include "../../../src/calendar/model/CalTime.cpp"
#include "../../../src/calendar/model/CalEvent.cpp"
#include "../../../src/calendar/model/CalEventReader.cpp"
#include "../../../src/calendar/model/CalSources.cpp"
#include "../../../src/calendar/model/CalQuery.cpp"
#include "../../../src/calendar/model/CalEventStore.cpp"

#include "../../support/ScratchUtil.cpp"

#include "support/StoreTestSupport.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <Autolock.h>
#include <Directory.h>
#include <NodeMonitor.h>
#include <Path.h>

#include <HaikuCalendar/ICalendar.h>

#include "UnitTest.h"


// Node monitoring, live queries and loopers need a BApplication.
EM_TEST_APP("application/x-vnd.Druware-EmTest-calendar_store");


std::string
ical_time(int64 utc, bool dateOnly)
{
	time_t when = (time_t)utc;
	struct tm fields;
	gmtime_r(&when, &fields);
	char buffer[32];
	if (dateOnly)
		strftime(buffer, sizeof(buffer), "%Y%m%d", &fields);
	else
		strftime(buffer, sizeof(buffer), "%Y%m%dT%H%M%SZ", &fields);
	return buffer;
}


std::string
event_ics(const char* uid, int64 start, int64 end, const char* summary,
	bool allDay, const char* extra)
{
	std::string text = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
		"PRODID:-//EmTest//EN\r\nBEGIN:VEVENT\r\n";
	text += std::string("UID:") + uid + "\r\n";
	text += "DTSTAMP:20261110T110000Z\r\n";
	text += std::string("SUMMARY:") + summary + "\r\n";
	if (allDay) {
		text += "DTSTART;VALUE=DATE:" + ical_time(start, true) + "\r\n";
		text += "DTEND;VALUE=DATE:" + ical_time(end, true) + "\r\n";
	} else {
		text += "DTSTART:" + ical_time(start) + "\r\n";
		text += "DTEND:" + ical_time(end) + "\r\n";
	}
	text += extra;
	text += "END:VEVENT\r\nEND:VCALENDAR\r\n";
	return text;
}


std::string
write_event(const std::string& directory, const char* name,
	const std::string& ics, const CalPimSyncAttributes& sync, bool replace,
	CalPimWritten* written)
{
	CalICalComponent calendar;
	BString error;
	if (CalICalendar::Parse(ics.data(), ics.size(), &calendar, &error)
			!= B_OK) {
		printf("    Parse: %s\n", error.String());
		return "";
	}
	// WriteEvent names its temporary after the account and refuses none.
	CalPimSyncAttributes attributes = sync;
	if (attributes.account.IsEmpty())
		attributes.account = kTestAccount;
	CalPimWritten result;
	status_t status = CalPimStore::WriteEvent(directory.c_str(), name,
		replace, calendar, "Calendar", attributes, &result, &error);
	if (status != B_OK) {
		printf("    WriteEvent %s: %s %s\n", name, strerror(status),
			error.String());
		return "";
	}
	if (written != NULL)
		*written = result;
	return path_of(result.ref);
}


std::string
make_directory(const std::string& path)
{
	status_t status = create_directory(path.c_str(), 0755);
	if (status != B_OK) {
		printf("    create_directory %s: %s\n", path.c_str(),
			strerror(status));
		return "";
	}
	return path;
}


bool
node_of(const std::string& path, node_ref* node)
{
	BNode file(path.c_str());
	return file.InitCheck() == B_OK && file.GetNodeRef(node) == B_OK;
}


bool
ref_of(const std::string& path, entry_ref* ref)
{
	return get_ref_for_path(path.c_str(), ref) == B_OK;
}


entry_ref
ref_in(const std::string& directory, const char* name)
{
	node_ref node;
	if (!node_of(directory, &node))
		return entry_ref();
	return entry_ref(node.device, node.node, name);
}


// #pragma mark - Collector


Collector::Collector(uint32 what, uint32 what2)
	:
	BLooper("test collector"),
	fWhat(what),
	fWhat2(what2)
{
}


void
Collector::MessageReceived(BMessage* message)
{
	if (fWhat != 0 && message->what != fWhat && message->what != fWhat2) {
		BLooper::MessageReceived(message);
		return;
	}
	std::lock_guard<std::mutex> _(fLock);
	fMessages.push_back(*message);
	fTimes.push_back(system_time());
}


int32
Collector::Count()
{
	std::lock_guard<std::mutex> _(fLock);
	return fMessages.size();
}


BMessage
Collector::At(int32 index)
{
	std::lock_guard<std::mutex> _(fLock);
	if (index < 0 || index >= (int32)fMessages.size())
		return BMessage();
	return fMessages[index];
}


bigtime_t
Collector::TimeOf(int32 index)
{
	std::lock_guard<std::mutex> _(fLock);
	if (index < 0 || index >= (int32)fTimes.size())
		return 0;
	return fTimes[index];
}


bool
Collector::WaitFor(int32 count, bigtime_t timeout)
{
	bigtime_t deadline = system_time() + timeout;
	while (Count() < count) {
		if (system_time() > deadline)
			return false;
		snooze(5000);
	}
	return true;
}


void
Collector::Clear()
{
	std::lock_guard<std::mutex> _(fLock);
	fMessages.clear();
	fTimes.clear();
}


Collector*
start_collector(uint32 what, uint32 what2)
{
	Collector* collector = new Collector(what, what2);
	collector->Run();
	return collector;
}


void
quit_looper(BLooper* looper)
{
	if (looper != NULL && looper->Lock())
		looper->Quit();
}


// #pragma mark - FakeCalQuerySource


FakeCalQuerySource::FakeCalQuerySource()
	:
	fIndicesPresent(true),
	fBlock(false),
	fBlocked(create_sem(0, "fake blocked")),
	fRelease(create_sem(0, "fake release")),
	fStarts(0),
	fLastFrom(0),
	fLastTo(0)
{
}


FakeCalQuerySource::~FakeCalQuerySource()
{
	delete_sem(fBlocked);
	delete_sem(fRelease);
}


status_t
FakeCalQuerySource::Fetch(int64 from, int64 to,
	std::vector<CalQueryHit>* hits)
{
	hits->clear();
	std::lock_guard<std::mutex> _(fLock);
	for (std::map<entry_ref, Item>::iterator i = fItems.begin();
			i != fItems.end(); i++) {
		const CalEvent& event = i->second.event;
		// Unreadable items still match (their attributes are the event's).
		if (event.end > from && event.start < to) {
			CalQueryHit hit;
			hit.ref = i->first;
			hit.node = event.node;
			hits->push_back(hit);
		}
	}
	return B_OK;
}


status_t
FakeCalQuerySource::StartLive(int64 from, int64 to, const BMessenger& target,
	std::vector<CalQueryHit>* hits)
{
	bool block;
	{
		std::lock_guard<std::mutex> _(fLock);
		fStarts++;
		fLastFrom = from;
		fLastTo = to;
		fTarget = target;
		block = fBlock;
		fBlock = false;
	}
	if (block) {
		release_sem(fBlocked);
		acquire_sem(fRelease);
	}
	return Fetch(from, to, hits);
}


void
FakeCalQuerySource::StopLive()
{
}


status_t
FakeCalQuerySource::Read(const entry_ref& ref, CalEvent* event)
{
	std::lock_guard<std::mutex> _(fLock);
	std::map<entry_ref, Item>::iterator found = fItems.find(ref);
	if (found == fItems.end())
		return B_ENTRY_NOT_FOUND;
	if (found->second.readStatus != B_OK)
		return found->second.readStatus;
	*event = found->second.event;
	return B_OK;
}


bool
FakeCalQuerySource::IndicesPresent()
{
	std::lock_guard<std::mutex> _(fLock);
	return fIndicesPresent;
}


void
FakeCalQuerySource::Put(const entry_ref& ref, ino_t node,
	const CalEvent& event, status_t readStatus)
{
	std::lock_guard<std::mutex> _(fLock);
	Item item;
	item.event = event;
	item.event.ref = ref;
	item.event.node = node_ref(ref.device, node);
	item.readStatus = readStatus;
	fItems[ref] = item;
}


void
FakeCalQuerySource::Erase(const entry_ref& ref)
{
	std::lock_guard<std::mutex> _(fLock);
	fItems.erase(ref);
}


void
FakeCalQuerySource::Rename(const entry_ref& from, const entry_ref& to)
{
	std::lock_guard<std::mutex> _(fLock);
	std::map<entry_ref, Item>::iterator found = fItems.find(from);
	if (found == fItems.end())
		return;
	Item item = found->second;
	fItems.erase(found);
	item.event.ref = to;
	fItems[to] = item;
}


bool
FakeCalQuerySource::Get(const entry_ref& ref, CalEvent* event)
{
	std::lock_guard<std::mutex> _(fLock);
	std::map<entry_ref, Item>::iterator found = fItems.find(ref);
	if (found == fItems.end())
		return false;
	*event = found->second.event;
	return true;
}


void
FakeCalQuerySource::SetIndicesPresent(bool present)
{
	std::lock_guard<std::mutex> _(fLock);
	fIndicesPresent = present;
}


void
FakeCalQuerySource::BlockNextStart()
{
	std::lock_guard<std::mutex> _(fLock);
	fBlock = true;
}


bool
FakeCalQuerySource::WaitUntilBlocked(bigtime_t timeout)
{
	return acquire_sem_etc(fBlocked, 1, B_RELATIVE_TIMEOUT, timeout) == B_OK;
}


void
FakeCalQuerySource::Release()
{
	release_sem(fRelease);
}


int32
FakeCalQuerySource::CountStarts()
{
	std::lock_guard<std::mutex> _(fLock);
	return fStarts;
}


void
FakeCalQuerySource::LastStart(int64* from, int64* to)
{
	std::lock_guard<std::mutex> _(fLock);
	*from = fLastFrom;
	*to = fLastTo;
}


BMessenger
FakeCalQuerySource::Target()
{
	std::lock_guard<std::mutex> _(fLock);
	return fTarget;
}


void
FakeCalQuerySource::SendCreated(const entry_ref& ref, ino_t node)
{
	BMessage message(B_QUERY_UPDATE);
	message.AddInt32("opcode", B_ENTRY_CREATED);
	message.AddInt32("device", ref.device);
	message.AddInt64("directory", ref.directory);
	message.AddInt64("node", node);
	message.AddString("name", ref.name);
	Target().SendMessage(&message);
}


void
FakeCalQuerySource::SendRemoved(const entry_ref& ref, ino_t node)
{
	BMessage message(B_QUERY_UPDATE);
	message.AddInt32("opcode", B_ENTRY_REMOVED);
	message.AddInt32("device", ref.device);
	message.AddInt64("directory", ref.directory);
	message.AddInt64("node", node);
	message.AddString("name", ref.name);
	Target().SendMessage(&message);
}


void
FakeCalQuerySource::SendMoved(const entry_ref& from, const entry_ref& to,
	ino_t node)
{
	BMessage message(B_QUERY_UPDATE);
	message.AddInt32("opcode", B_ENTRY_MOVED);
	message.AddInt32("device", to.device);
	message.AddInt64("from directory", from.directory);
	message.AddInt64("to directory", to.directory);
	message.AddInt64("node", node);
	message.AddString("name", to.name);
	message.AddString("from name", from.name);
	Target().SendMessage(&message);
}


void
FakeCalQuerySource::SendAttrChanged(const entry_ref& ref, ino_t node,
	const char* attribute)
{
	BMessage message(B_QUERY_UPDATE);
	message.AddInt32("opcode", B_ATTR_CHANGED);
	message.AddInt32("device", ref.device);
	message.AddInt64("directory", ref.directory);
	message.AddInt64("node", node);
	message.AddString("attr", attribute);
	message.AddInt32("cause", B_ATTR_CHANGED);
	Target().SendMessage(&message);
}


CalEvent
fake_event(const char* uid, int64 start, int64 end, const char* summary)
{
	CalEvent event;
	event.uid = uid;
	event.start = start;
	event.end = end;
	event.summary = summary;
	return event;
}
