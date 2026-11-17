/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalEventStore over the fake CalQuerySource (section 7 of
// docs/design/calendar-app.md, area calendar_store): the padded range and
// its reuse, a newer request superseding an unfinished one, filtering by
// calendar, Trash, dot files and depth, hidden calendars without a query,
// the 150 ms coalescing of live updates, the daemon's rewrite as one
// change keeping the key (also when the old node's removal comes late),
// attribute changes, moves to the Trash and back, the 5000-event cap, the
// skipped count, days in a zone west of UTC, and the index status.


#include <stdio.h>

#include <set>
#include <string>
#include <vector>

#include "../../support/MailStoreTestUtil.h"
#include "UnitTest.h"

#include "support/StoreTestSupport.h"
#include "../../../src/calendar/model/CalEventStore.h"
#include "../../../src/calendar/model/CalTime.h"


namespace {


const bigtime_t kWait = 5000000;
const bigtime_t kQuiet = 400000;		// longer than the coalescing delay
const int64 kT0 = kFarBase;
const int64 kWeek = 7 * kDay;


struct StoreRig {
	CalFixedZone			zone;
	std::string				name;
	std::string				scratch;
	std::string				root;
	std::string				cal1;
	std::string				cal2;
	std::string				account;
	std::string				bin;
	std::string				trash;
	FakeCalQuerySource*		source;
	CalEventStore*			store;
	Collector*				collector;

	StoreRig(const char* testName, int32 offset = 0)
		:
		zone(offset),
		name(testName)
	{
		scratch = reset_scratch(testName);
		root = make_directory(scratch + "/root");
		account = make_directory(root + "/acct");
		cal1 = make_directory(account + "/cal1");
		cal2 = make_directory(account + "/cal2");
		// A Trash directory where a calendar directory could be: only the
		// Trash rule keeps its files out.
		bin = make_directory(account + "/Bin");
		trash = make_directory(scratch + "/Trash");
		source = new FakeCalQuerySource;
		store = new CalEventStore(source, root.c_str(), &zone);
		std::vector<BString> trashDirectories;
		trashDirectories.push_back(trash.c_str());
		trashDirectories.push_back(bin.c_str());
		store->SetTrashDirectories(trashDirectories);
		collector = start_collector(kCalMsgEventsChanged);
		store->AddListener(BMessenger(collector));
		store->Run();
	}

	~StoreRig()
	{
		quit_looper(store);
		quit_looper(collector);
		remove_scratch(name.c_str());
	}

	bool Ready() const
	{
		return !cal1.empty() && !cal2.empty() && !bin.empty()
			&& !trash.empty();
	}

	// Asks for a range and waits for its notification.
	bool Load(int64 from, int64 to)
	{
		int32 count = collector->Count();
		store->SetVisibleRange(from, to);
		return collector->WaitFor(count + 1, kWait);
	}

	// Waits for one more notification after count.
	bool Next(int32 count, BMessage* message)
	{
		if (!collector->WaitFor(count + 1, kWait))
			return false;
		*message = collector->At(count);
		return true;
	}

	CalStoreStatus Status()
	{
		CalStoreStatus status;
		store->GetStatus(&status);
		return status;
	}

	// The uids of GetEvents(from, to), space-separated.
	std::string Uids(int64 from, int64 to)
	{
		std::vector<CalEvent> events;
		store->GetEvents(from, to, &events);
		return uids_of(events);
	}

	static std::string uids_of(const std::vector<CalEvent>& events)
	{
		std::string uids;
		for (size_t i = 0; i < events.size(); i++) {
			if (i > 0)
				uids += " ";
			uids += events[i].uid.String();
		}
		return uids;
	}
};


bool
is_change(const BMessage& message, bool live, int32 added, int32 removed,
	int32 changed)
{
	bool ok = message.what == kCalMsgEventsChanged
		&& message.GetBool(kCalFieldLive, !live) == live
		&& message.GetInt32(kCalFieldAdded, -1) == added
		&& message.GetInt32(kCalFieldRemoved, -1) == removed
		&& message.GetInt32(kCalFieldChanged, -1) == changed;
	if (!ok) {
		printf("    got live %d added %d removed %d changed %d\n",
			(int)message.GetBool(kCalFieldLive, false),
			(int)message.GetInt32(kCalFieldAdded, -1),
			(int)message.GetInt32(kCalFieldRemoved, -1),
			(int)message.GetInt32(kCalFieldChanged, -1));
	}
	return ok;
}


}	// namespace


TEST(CalEventStoreLoadsThePaddedRangeAndFilters)
{
	StoreRig rig("calendar_store-store-load");
	CHECK(rig.Ready());
	FakeCalQuerySource* source = rig.source;
	source->Put(ref_in(rig.cal1, "inside.ics"), 100,
		fake_event("inside", kT0 + kHour, kT0 + 2 * kHour));
	source->Put(ref_in(rig.cal2, "padding.ics"), 101,
		fake_event("padding", kT0 - 3 * kDay, kT0 - 3 * kDay + kHour));
	source->Put(ref_in(rig.cal1, "outside.ics"), 102,
		fake_event("outside", kT0 + 20 * kDay, kT0 + 20 * kDay + kHour));
	CalEvent master = fake_event("series", kT0 + kDay, kT0 + kDay + kHour);
	master.readonly = true;
	master.hasRrule = true;
	source->Put(ref_in(rig.cal1, "master.ics"), 103, master);
	CalEvent occurrence = fake_event("series", kT0 + 2 * kDay,
		kT0 + 2 * kDay + kHour);
	occurrence.readonly = true;
	occurrence.hasRecurrenceId = true;
	occurrence.recurrenceId = kT0 + 2 * kDay;
	source->Put(ref_in(rig.cal1, "occurrence.ics"), 104, occurrence);
	source->Put(ref_in(rig.account, "depth.ics"), 105,
		fake_event("depth", kT0, kT0 + kHour));
	source->Put(ref_in(rig.cal1, ".em-pim-tmp-x-1"), 106,
		fake_event("dot", kT0, kT0 + kHour));
	source->Put(ref_in(rig.trash, "trashed.ics"), 107,
		fake_event("trashed", kT0, kT0 + kHour));
	source->Put(ref_in(rig.bin, "binned.ics"), 108,
		fake_event("binned", kT0, kT0 + kHour));
	source->Put(ref_in(rig.cal1, "typed.ics"), 109,
		fake_event("typed", kT0, kT0 + kHour), B_BAD_TYPE);
	source->Put(ref_in(rig.cal1, "notimes.ics"), 110,
		fake_event("notimes", kT0, kT0 + kHour), B_NAME_NOT_FOUND);
	source->Put(ref_in(rig.cal1, "gone.ics"), 111,
		fake_event("gone", kT0, kT0 + kHour), B_ENTRY_NOT_FOUND);

	CHECK(rig.Load(kT0, kT0 + kWeek));
	BMessage message = rig.collector->At(0);
	CHECK(is_change(message, false, 0, 0, 0));
	CHECK_EQ(message.GetInt64(kCalFieldFrom, 0), kT0 - kWeek);
	CHECK_EQ(message.GetInt64(kCalFieldTo, 0), kT0 + 2 * kWeek);

	CHECK_EQ(source->CountStarts(), (int32)1);
	int64 from;
	int64 to;
	source->LastStart(&from, &to);
	CHECK_EQ(from, kT0 - kWeek);
	CHECK_EQ(to, kT0 + 2 * kWeek);

	CalStoreStatus status = rig.Status();
	CHECK(status.loaded);
	CHECK_EQ(status.from, kT0 - kWeek);
	CHECK_EQ(status.to, kT0 + 2 * kWeek);
	CHECK_EQ(status.count, (int32)4);		// the master is held
	CHECK_EQ(status.skipped, (int32)2);		// typed, notimes; gone is gone
	CHECK(!status.truncated);
	CHECK(!status.indicesMissing);
	CHECK_STATUS(status.queryStatus, B_OK);
	CHECK_EQ(status.fetches, (int32)1);

	CHECK_STR_EQ(rig.Uids(kT0 - kWeek, kT0 + 2 * kWeek).c_str(),
		"padding inside series");
	std::vector<CalEvent> events;
	rig.store->GetEvents(kT0, kT0 + kDay, &events);
	CHECK_EQ(events.size(), (size_t)1);
	CHECK_STR_EQ(events[0].sourceKey.String(), "acct/cal1");
	CHECK_EQ(events[0].node.node, (ino_t)100);
	CHECK(events[0].ref == ref_in(rig.cal1, "inside.ics"));

	CalEvent found;
	CHECK(rig.store->FindEvent(CalKey("padding"), &found));
	CHECK_STR_EQ(found.sourceKey.String(), "acct/cal2");
	// The master is found for the event window, never listed.
	CHECK(rig.store->FindEvent(CalKey("series"), &found));
	CHECK(found.IsSeriesMaster());
	CHECK(rig.store->FindEvent(CalKey("series", kT0 + 2 * kDay), &found));
	CHECK(!rig.store->FindEvent(CalKey("outside"), NULL));
	CHECK(!rig.store->FindEvent(CalKey("dot"), NULL));
	CHECK(!rig.store->FindEvent(CalKey("depth"), NULL));
	CHECK(!rig.store->FindEvent(CalKey("trashed"), NULL));
	CHECK(!rig.store->FindEvent(CalKey("binned"), NULL));
}


TEST(CalEventStoreQueriesOnlyWhenTheRangeLeavesThePadding)
{
	StoreRig rig("calendar_store-store-padding");
	CHECK(rig.Ready());
	CHECK(rig.Load(kT0, kT0 + kWeek));
	// Paging one week either way stays inside the padded range.
	rig.store->SetVisibleRange(kT0 + kWeek, kT0 + 2 * kWeek);
	rig.store->SetVisibleRange(kT0 - kWeek, kT0);
	CHECK(rig.Load(kT0 + 30 * kDay, kT0 + 37 * kDay));
	CHECK_EQ(rig.collector->Count(), (int32)2);
	CHECK_EQ(rig.source->CountStarts(), (int32)2);
	CHECK_EQ(rig.Status().fetches, (int32)2);
	int64 from;
	int64 to;
	rig.source->LastStart(&from, &to);
	CHECK_EQ(from, kT0 + 23 * kDay);
	CHECK_EQ(to, kT0 + 44 * kDay);

	// Invalid ranges are ignored.
	rig.store->SetVisibleRange(kT0 + kDay, kT0 + kDay);
	rig.store->SetVisibleRange(kT0 + kDay, kT0);
	snooze(kQuiet);
	CHECK_EQ(rig.collector->Count(), (int32)2);
	CHECK_EQ(rig.source->CountStarts(), (int32)2);
}


TEST(CalEventStoreDropsASupersededRequest)
{
	StoreRig rig("calendar_store-store-supersede");
	CHECK(rig.Ready());
	rig.source->Put(ref_in(rig.cal1, "a.ics"), 100,
		fake_event("in-a", kT0 + kHour, kT0 + 2 * kHour));
	rig.source->Put(ref_in(rig.cal1, "b.ics"), 101,
		fake_event("in-b", kT0 + 100 * kDay, kT0 + 100 * kDay + kHour));

	rig.source->BlockNextStart();
	rig.store->SetVisibleRange(kT0, kT0 + kDay);
	CHECK(rig.source->WaitUntilBlocked(kWait));
	rig.store->SetVisibleRange(kT0 + 100 * kDay, kT0 + 101 * kDay);
	rig.source->Release();

	CHECK(rig.collector->WaitFor(1, kWait));
	snooze(kQuiet);
	CHECK_EQ(rig.collector->Count(), (int32)1);
	CHECK_EQ(rig.source->CountStarts(), (int32)2);
	CalStoreStatus status = rig.Status();
	CHECK_EQ(status.fetches, (int32)1);
	CHECK_EQ(status.from, kT0 + 99 * kDay);
	CHECK_EQ(status.to, kT0 + 102 * kDay);
	CHECK(!rig.store->FindEvent(CalKey("in-a"), NULL));
	CHECK(rig.store->FindEvent(CalKey("in-b"), NULL));

	// Going back to the first range now queries it (the superseded fetch
	// left nothing behind).
	CHECK(rig.Load(kT0, kT0 + kDay));
	CHECK(rig.store->FindEvent(CalKey("in-a"), NULL));
	CHECK(!rig.store->FindEvent(CalKey("in-b"), NULL));
}


TEST(CalEventStoreHidesCalendarsWithoutQuerying)
{
	StoreRig rig("calendar_store-store-hidden");
	CHECK(rig.Ready());
	rig.source->Put(ref_in(rig.cal1, "one.ics"), 100,
		fake_event("one", kT0 + kHour, kT0 + 2 * kHour));
	rig.source->Put(ref_in(rig.cal2, "two.ics"), 101,
		fake_event("two", kT0 + 3 * kHour, kT0 + 4 * kHour));
	CHECK(rig.Load(kT0, kT0 + kDay));
	CHECK_STR_EQ(rig.Uids(kT0, kT0 + kDay).c_str(), "one two");

	std::set<BString> hidden;
	hidden.insert("acct/cal2");
	rig.store->SetHiddenSources(hidden);
	CHECK(rig.collector->WaitFor(2, kWait));
	CHECK(is_change(rig.collector->At(1), false, 0, 0, 0));
	CHECK_STR_EQ(rig.Uids(kT0, kT0 + kDay).c_str(), "one");
	CHECK(!rig.store->FindEvent(CalKey("two"), NULL));
	std::vector<int32> counts;
	rig.store->CountsByDay(CalDate(2090, 1, 1), CalDate(2090, 1, 2),
		&counts);
	CHECK_EQ(counts.size(), (size_t)1);
	CHECK_EQ(counts[0], (int32)1);

	rig.store->SetHiddenSources(std::set<BString>());
	CHECK(rig.collector->WaitFor(3, kWait));
	CHECK_STR_EQ(rig.Uids(kT0, kT0 + kDay).c_str(), "one two");
	CHECK_EQ(rig.source->CountStarts(), (int32)1);
}


TEST(CalEventStoreCoalescesLiveUpdates)
{
	StoreRig rig("calendar_store-store-coalesce");
	CHECK(rig.Ready());
	CHECK(rig.Load(kT0, kT0 + kDay));

	bigtime_t sent = system_time();
	for (int32 i = 0; i < 5; i++) {
		BString name;
		name.SetToFormat("new-%d.ics", (int)i);
		BString uid;
		uid.SetToFormat("new-%d", (int)i);
		entry_ref ref = ref_in(rig.cal1, name.String());
		rig.source->Put(ref, 200 + i,
			fake_event(uid.String(), kT0 + i * kHour, kT0 + i * kHour + 60));
		rig.source->SendCreated(ref, 200 + i);
	}
	BMessage message;
	CHECK(rig.Next(1, &message));
	CHECK(is_change(message, true, 5, 0, 0));
	CHECK(rig.collector->TimeOf(1) - sent >= 140000);
	snooze(kQuiet);
	CHECK_EQ(rig.collector->Count(), (int32)2);
	CHECK_EQ(rig.Status().batches, (int32)1);
	CHECK_STR_EQ(rig.Uids(kT0, kT0 + kDay).c_str(),
		"new-0 new-1 new-2 new-3 new-4");

	// Messages for the same node in one batch count once.
	entry_ref ref = ref_in(rig.cal1, "new-0.ics");
	rig.source->SendAttrChanged(ref, 200, "PIM:dirty");
	rig.source->SendAttrChanged(ref, 200, "PIM:etag");
	CHECK(rig.Next(2, &message));
	CHECK(is_change(message, true, 0, 0, 1));
	snooze(kQuiet);
	CHECK_EQ(rig.collector->Count(), (int32)3);
}


TEST(CalEventStoreTakesTheDaemonRewriteAsOneChange)
{
	StoreRig rig("calendar_store-store-rewrite");
	CHECK(rig.Ready());
	entry_ref final = ref_in(rig.cal1, "lunch.ics");
	entry_ref temporary = ref_in(rig.cal1, ".em-pim-tmp-em-1-1");
	rig.source->Put(final, 100,
		fake_event("lunch", kT0 + kHour, kT0 + 2 * kHour, "Lunch"));
	CHECK(rig.Load(kT0, kT0 + kDay));

	// With B_QUERY_WATCH_ALL: the temporary appears, the old node goes,
	// the temporary is renamed over the final name.
	rig.source->Put(temporary, 101,
		fake_event("lunch", kT0 + kHour, kT0 + 3 * kHour, "Long lunch"));
	rig.source->SendCreated(temporary, 101);
	rig.source->Erase(final);
	rig.source->Rename(temporary, final);
	rig.source->SendRemoved(final, 100);
	rig.source->SendMoved(temporary, final, 101);
	BMessage message;
	CHECK(rig.Next(1, &message));
	CHECK(is_change(message, true, 0, 0, 1));
	CalEvent event;
	CHECK(rig.store->FindEvent(CalKey("lunch"), &event));
	CHECK_EQ(event.node.node, (ino_t)101);
	CHECK_STR_EQ(event.summary.String(), "Long lunch");
	CHECK_EQ(event.end, kT0 + 3 * kHour);
	CHECK_STR_EQ(rig.Uids(kT0, kT0 + kDay).c_str(), "lunch");

	// Without it (the plain shape): removed and created around a rename.
	rig.source->Put(temporary, 102,
		fake_event("lunch", kT0 + kHour, kT0 + 4 * kHour, "Longer lunch"));
	rig.source->SendCreated(temporary, 102);
	rig.source->Erase(final);
	rig.source->Rename(temporary, final);
	rig.source->SendRemoved(final, 101);
	rig.source->SendRemoved(temporary, 102);
	rig.source->SendCreated(final, 102);
	CHECK(rig.Next(2, &message));
	CHECK(is_change(message, true, 0, 0, 1));
	CHECK(rig.store->FindEvent(CalKey("lunch"), &event));
	CHECK_EQ(event.node.node, (ino_t)102);
	CHECK_STR_EQ(event.summary.String(), "Longer lunch");
	CHECK_STR_EQ(rig.Uids(kT0, kT0 + kDay).c_str(), "lunch");
}


TEST(CalEventStoreKeepsTheNewNodeWhenTheOldRemovalComesLate)
{
	StoreRig rig("calendar_store-store-late");
	CHECK(rig.Ready());
	entry_ref final = ref_in(rig.cal1, "lunch.ics");
	entry_ref temporary = ref_in(rig.cal1, ".em-pim-tmp-em-1-1");
	rig.source->Put(final, 100,
		fake_event("lunch", kT0 + kHour, kT0 + 2 * kHour, "Lunch"));
	CHECK(rig.Load(kT0, kT0 + kDay));

	// The replaced node is held open elsewhere: only the rename arrives.
	rig.source->Erase(final);
	rig.source->Put(final, 101,
		fake_event("lunch", kT0 + kHour, kT0 + 2 * kHour, "Moved lunch"));
	rig.source->SendMoved(temporary, final, 101);
	BMessage message;
	CHECK(rig.Next(1, &message));
	CHECK(is_change(message, true, 0, 0, 1));
	std::vector<CalEvent> events;
	rig.store->GetEvents(kT0, kT0 + kDay, &events);
	CHECK_EQ(events.size(), (size_t)1);
	CHECK_EQ(events[0].node.node, (ino_t)101);

	// The old node's removal, under the same name, changes nothing.
	rig.source->SendRemoved(final, 100);
	snooze(kQuiet);
	CHECK_EQ(rig.collector->Count(), (int32)2);
	rig.store->GetEvents(kT0, kT0 + kDay, &events);
	CHECK_EQ(events.size(), (size_t)1);
	CHECK_EQ(events[0].node.node, (ino_t)101);
	CHECK_STR_EQ(events[0].summary.String(), "Moved lunch");
}


TEST(CalEventStoreReadsAnAttributeChangeAgain)
{
	StoreRig rig("calendar_store-store-attr");
	CHECK(rig.Ready());
	entry_ref ref = ref_in(rig.cal1, "a.ics");
	rig.source->Put(ref, 100, fake_event("a", kT0 + kHour, kT0 + 2 * kHour));
	CHECK(rig.Load(kT0, kT0 + kDay));

	CalEvent dirty = fake_event("a", kT0 + kHour, kT0 + 2 * kHour);
	dirty.dirty = true;
	dirty.error = "push failed";
	rig.source->Put(ref, 100, dirty);
	rig.source->SendAttrChanged(ref, 100, "PIM:dirty");
	BMessage message;
	CHECK(rig.Next(1, &message));
	CHECK(is_change(message, true, 0, 0, 1));
	CalEvent event;
	CHECK(rig.store->FindEvent(CalKey("a"), &event));
	CHECK(event.dirty);
	CHECK_STR_EQ(event.error.String(), "push failed");

	// A node the store never saw.
	rig.source->SendAttrChanged(ref_in(rig.cal1, "x.ics"), 999, "PIM:dirty");
	snooze(kQuiet);
	CHECK_EQ(rig.collector->Count(), (int32)2);

	// A file that matched the live query while outside the range held, then
	// moved into it: known, so its attribute change brings it in.
	entry_ref later = ref_in(rig.cal1, "later.ics");
	rig.source->Put(later, 101,
		fake_event("later", kT0 + 50 * kDay, kT0 + 50 * kDay + kHour));
	rig.source->SendCreated(later, 101);
	snooze(kQuiet);
	CHECK_EQ(rig.collector->Count(), (int32)2);
	rig.source->Put(later, 101,
		fake_event("later", kT0 + 5 * kHour, kT0 + 6 * kHour));
	rig.source->SendAttrChanged(later, 101, "CAL:start");
	CHECK(rig.Next(2, &message));
	CHECK(is_change(message, true, 1, 0, 0));

	// And out of it again: removed, though the file stays.
	rig.source->Put(later, 101,
		fake_event("later", kT0 + 50 * kDay, kT0 + 50 * kDay + kHour));
	rig.source->SendAttrChanged(later, 101, "CAL:start");
	CHECK(rig.Next(3, &message));
	CHECK(is_change(message, true, 0, 1, 0));
	CHECK_STR_EQ(rig.Uids(kT0, kT0 + kDay).c_str(), "a");
}


TEST(CalEventStoreFollowsMovesToTheTrashAndBack)
{
	StoreRig rig("calendar_store-store-trash");
	CHECK(rig.Ready());
	entry_ref ref = ref_in(rig.cal1, "a.ics");
	entry_ref trashed = ref_in(rig.trash, "a.ics");
	entry_ref other = ref_in(rig.cal2, "a.ics");
	entry_ref hidden = ref_in(rig.cal2, ".a.ics");
	rig.source->Put(ref, 100, fake_event("a", kT0 + kHour, kT0 + 2 * kHour));
	CHECK(rig.Load(kT0, kT0 + kDay));

	rig.source->Rename(ref, trashed);
	rig.source->SendMoved(ref, trashed, 100);
	BMessage message;
	CHECK(rig.Next(1, &message));
	CHECK(is_change(message, true, 0, 1, 0));
	CHECK_STR_EQ(rig.Uids(kT0, kT0 + kDay).c_str(), "");

	// Put back.
	rig.source->Rename(trashed, ref);
	rig.source->SendMoved(trashed, ref, 100);
	CHECK(rig.Next(2, &message));
	CHECK(is_change(message, true, 1, 0, 0));
	CHECK_STR_EQ(rig.Uids(kT0, kT0 + kDay).c_str(), "a");

	// Into another calendar: the same key, another source.
	rig.source->Rename(ref, other);
	rig.source->SendMoved(ref, other, 100);
	CHECK(rig.Next(3, &message));
	CHECK(is_change(message, true, 0, 0, 1));
	CalEvent event;
	CHECK(rig.store->FindEvent(CalKey("a"), &event));
	CHECK_STR_EQ(event.sourceKey.String(), "acct/cal2");
	CHECK(event.ref == other);

	// Renamed to a dot name: gone; then removed for good: nothing more.
	rig.source->Rename(other, hidden);
	rig.source->SendMoved(other, hidden, 100);
	CHECK(rig.Next(4, &message));
	CHECK(is_change(message, true, 0, 1, 0));
	rig.source->Erase(hidden);
	rig.source->SendRemoved(hidden, 100);
	snooze(kQuiet);
	CHECK_EQ(rig.collector->Count(), (int32)5);
}


TEST(CalEventStoreIgnoresDotFilesTrashAndOtherDepthsLive)
{
	StoreRig rig("calendar_store-store-ignore");
	CHECK(rig.Ready());
	CHECK(rig.Load(kT0, kT0 + kDay));
	struct {
		const std::string*	directory;
		const char*			name;
	} ignored[] = {
		{ &rig.cal1, ".em-pim-tmp-em-1-1" },
		{ &rig.account, "depth.ics" },
		{ &rig.root, "root.ics" },
		{ &rig.bin, "binned.ics" },
		{ &rig.trash, "trashed.ics" }
	};
	for (size_t i = 0; i < sizeof(ignored) / sizeof(ignored[0]); i++) {
		entry_ref ref = ref_in(*ignored[i].directory, ignored[i].name);
		rig.source->Put(ref, 300 + i, fake_event("ignored", kT0, kT0 + 60));
		rig.source->SendCreated(ref, 300 + i);
		rig.source->SendAttrChanged(ref, 300 + i, "PIM:dirty");
	}
	rig.source->SendRemoved(ref_in(rig.cal1, "never.ics"), 999);
	snooze(kQuiet);
	CHECK_EQ(rig.collector->Count(), (int32)1);
	CHECK(!rig.store->FindEvent(CalKey("ignored"), NULL));
}


TEST(CalEventStoreCutsAtTheLimit)
{
	StoreRig rig("calendar_store-store-limit");
	CHECK(rig.Ready());
	const int32 total = CalEventStore::kMaxEvents + 100;
	for (int32 i = 0; i < total; i++) {
		BString name;
		name.SetToFormat("e%05d.ics", (int)i);
		rig.source->Put(ref_in(rig.cal1, name.String()), 1000 + i,
			fake_event(name.String(), kT0 + i * 30, kT0 + i * 30 + 10));
	}
	CHECK(rig.Load(kT0, kT0 + kDay));
	CalStoreStatus status = rig.Status();
	CHECK(status.truncated);
	CHECK_EQ(status.count, CalEventStore::kMaxEvents);
	std::vector<CalEvent> events;
	rig.store->GetEvents(kT0 - kDay, kT0 + 2 * kDay, &events);
	CHECK_EQ(events.size(), (size_t)CalEventStore::kMaxEvents);
	CHECK_STR_EQ(events.front().uid.String(), "e00000.ics");
	CHECK_STR_EQ(events.back().uid.String(), "e04999.ics");

	// A removal while cut: the range is queried again and the next event
	// moves up.
	entry_ref first = ref_in(rig.cal1, "e00000.ics");
	rig.source->Erase(first);
	rig.source->SendRemoved(first, 1000);
	CHECK(rig.collector->WaitFor(3, kWait));
	CHECK(is_change(rig.collector->At(1), true, 0, 1, 0));
	CHECK(is_change(rig.collector->At(2), false, 0, 0, 0));
	status = rig.Status();
	CHECK_EQ(status.fetches, (int32)2);
	CHECK(status.truncated);
	CHECK_EQ(status.count, CalEventStore::kMaxEvents);
	rig.store->GetEvents(kT0 - kDay, kT0 + 2 * kDay, &events);
	CHECK_STR_EQ(events.front().uid.String(), "e00001.ics");
	CHECK_STR_EQ(events.back().uid.String(), "e05000.ics");

	// A live creation that sorts after the cut is not held.
	entry_ref late = ref_in(rig.cal1, "z-late.ics");
	rig.source->Put(late, 99999,
		fake_event("z-late", kT0 + 47 * kHour, kT0 + 47 * kHour + 60));
	rig.source->SendCreated(late, 99999);
	snooze(kQuiet);
	CHECK(!rig.store->FindEvent(CalKey("z-late"), NULL));
	CHECK_EQ(rig.Status().count, CalEventStore::kMaxEvents);
}


TEST(CalEventStoreDaysFollowTheZoneAndAllDayDates)
{
	// UTC-8: the local day of 10 November 2026 is 08:00Z to 08:00Z.
	StoreRig rig("calendar_store-store-days", -8 * 3600);
	CHECK(rig.Ready());
	const int64 midnight = 1794268800;		// 2026-11-10T00:00:00Z
	CalEvent allDay10 = fake_event("allday-10", midnight, midnight + kDay);
	allDay10.allDay = true;
	CalEvent allDay11 = fake_event("allday-11", midnight + kDay,
		midnight + 2 * kDay);
	allDay11.allDay = true;
	rig.source->Put(ref_in(rig.cal1, "a10.ics"), 100, allDay10);
	rig.source->Put(ref_in(rig.cal1, "a11.ics"), 101, allDay11);
	// 9 November 23:00 local.
	rig.source->Put(ref_in(rig.cal1, "late.ics"), 102,
		fake_event("late-9", midnight + 7 * kHour,
			midnight + 7 * kHour + 1800));
	// Local midnight starting the 10th, zero length.
	rig.source->Put(ref_in(rig.cal1, "zero.ics"), 103,
		fake_event("zero-10", midnight + 8 * kHour, midnight + 8 * kHour));
	// 12:00 local on the 10th.
	rig.source->Put(ref_in(rig.cal1, "noon.ics"), 104,
		fake_event("noon-10", midnight + 20 * kHour,
			midnight + 21 * kHour));
	// 23:00 on the 10th to 01:00 on the 11th, local.
	rig.source->Put(ref_in(rig.cal1, "night.ics"), 105,
		fake_event("night-10-11", midnight + kDay + 7 * kHour,
			midnight + kDay + 9 * kHour));

	int64 from;
	int64 to;
	CalDayRange(rig.zone, CalDate(2026, 11, 10), &from, &to);
	CHECK_EQ(from, midnight + 8 * kHour);
	CHECK(rig.Load(from, to));

	std::vector<CalEvent> events;
	rig.store->EventsOnDay(CalDate(2026, 11, 9), &events);
	CHECK_STR_EQ(StoreRig::uids_of(events).c_str(), "late-9");
	rig.store->EventsOnDay(CalDate(2026, 11, 10), &events);
	CHECK_STR_EQ(StoreRig::uids_of(events).c_str(),
		"allday-10 zero-10 noon-10 night-10-11");
	rig.store->EventsOnDay(CalDate(2026, 11, 11), &events);
	CHECK_STR_EQ(StoreRig::uids_of(events).c_str(),
		"allday-11 night-10-11");

	std::vector<int32> counts;
	rig.store->CountsByDay(CalDate(2026, 11, 9), CalDate(2026, 11, 12),
		&counts);
	CHECK_EQ(counts.size(), (size_t)3);
	CHECK_EQ(counts[0], (int32)1);
	CHECK_EQ(counts[1], (int32)4);
	CHECK_EQ(counts[2], (int32)2);
	rig.store->CountsByDay(CalDate(2026, 11, 12), CalDate(2026, 11, 9),
		&counts);
	CHECK_EQ(counts.size(), (size_t)0);
}


TEST(CalEventStoreReportsMissingIndices)
{
	StoreRig rig("calendar_store-store-indices");
	CHECK(rig.Ready());
	rig.source->SetIndicesPresent(false);
	CHECK(rig.Load(kT0, kT0 + kDay));
	CHECK(rig.Status().indicesMissing);
}
