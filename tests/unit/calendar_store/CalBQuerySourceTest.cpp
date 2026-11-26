/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The production CalBQuerySource and the store over it, against real files
// in the build tree's scratch on the box's BFS volume (section 7 of
// docs/design/calendar-app.md, area calendar_store). These cases settle
// section 11 items 1 and 2 of the design and pin what src/calendar/model/
// CalQuery.h states: the compound range query answers exactly the
// overlapping files, as the single-predicate fallback does; the live
// query's messages for a creation, an attribute change, the daemon's
// rewrite (also with the old node held open), a rename, a move to the
// Trash and a removal, with B_QUERY_WATCH_ALL and without; what a node
// watch sees of a replacement. Event times are in 2090 so that the
// volume-wide queries meet no real event. The CAL:start and CAL:end
// indices are created on the scratch volume when missing (the daemon
// creates the same ones); a volume that cannot have them skips.


#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include <NodeMonitor.h>
#include <Path.h>
#include <Query.h>
#include <TypeConstants.h>
#include <Volume.h>
#include <fs_index.h>
#include <fs_query.h>

#include <HaikuCalendar/PimFiles.h>

#include "../../support/ScratchUtil.h"
#include "UnitTest.h"

#include "support/StoreTestSupport.h"
#include "../../../src/calendar/model/CalEventStore.h"
#include "../../../src/calendar/model/CalQuery.h"
#include "../../../src/calendar/model/CalTime.h"


namespace {


const bigtime_t kWait = 5000000;
const bigtime_t kQuiet = 500000;
const int64 kFrom = kFarBase + 10 * kDay;
const int64 kTo = kFrom + kDay;


bool
ensure_indices(const std::string& path, dev_t* device)
{
	if (CalBQuerySource::DeviceOf(path.c_str(), device) != B_OK)
		return false;
	const char* names[] = { "CAL:start", "CAL:end" };
	for (size_t i = 0; i < 2; i++) {
		index_info info;
		if (fs_stat_index(*device, names[i], &info) == 0)
			continue;
		if (fs_create_index(*device, names[i], B_INT64_TYPE, 0) != 0) {
			printf("    cannot create the %s index: %s\n", names[i],
				strerror(errno));
			return false;
		}
	}
	return true;
}


struct Update {
	int32		opcode;
	ino_t		node;
	std::string	name;
	std::string	fromName;
	ino_t		directory;		// B_ENTRY_MOVED: the "to directory"
	ino_t		fromDirectory;
	std::string	attribute;
};


const char*
opcode_name(int32 opcode)
{
	switch (opcode) {
		case B_ENTRY_CREATED:
			return "created";
		case B_ENTRY_REMOVED:
			return "removed";
		case B_ENTRY_MOVED:
			return "moved";
		case B_ATTR_CHANGED:
			return "attr";
		case B_STAT_CHANGED:
			return "stat";
		default:
			return "?";
	}
}


// The live query's (or a node watch's) messages about the directories
// given, in arrival order.
std::vector<Update>
updates_of(Collector* collector, const std::set<ino_t>& directories)
{
	std::vector<Update> updates;
	for (int32 i = 0; i < collector->Count(); i++) {
		BMessage message = collector->At(i);
		Update update;
		update.opcode = message.GetInt32("opcode", -1);
		update.node = message.GetInt64("node", -1);
		update.name = message.GetString("name", "");
		update.fromName = message.GetString("from name", "");
		update.attribute = message.GetString("attr", "");
		if (update.opcode == B_ENTRY_MOVED) {
			update.directory = message.GetInt64("to directory", -1);
			update.fromDirectory = message.GetInt64("from directory", -1);
		} else {
			update.directory = message.GetInt64("directory", -1);
			update.fromDirectory = -1;
		}
		if (directories.empty()
			|| directories.count(update.directory) > 0
			|| directories.count(update.fromDirectory) > 0)
			updates.push_back(update);
	}
	return updates;
}


std::string
text_of(const std::vector<Update>& updates)
{
	std::string text;
	for (size_t i = 0; i < updates.size(); i++) {
		char line[512];
		snprintf(line, sizeof(line), "%s%s %s%s%s node %lld%s%s",
			i > 0 ? "; " : "", opcode_name(updates[i].opcode),
			updates[i].fromName.c_str(),
			updates[i].fromName.empty() ? "" : " -> ",
			updates[i].name.c_str(), (long long)updates[i].node,
			updates[i].attribute.empty() ? "" : " attr ",
			updates[i].attribute.c_str());
		text += line;
	}
	return text;
}


bool
is_dot(const std::string& name)
{
	return !name.empty() && name[0] == '.';
}


// Until an update of opcode for node (and name, when given) arrives.
bool
wait_for_update(Collector* collector, const std::set<ino_t>& directories,
	int32 opcode, ino_t node, const char* name = NULL)
{
	bigtime_t deadline = system_time() + kWait;
	while (system_time() < deadline) {
		std::vector<Update> updates = updates_of(collector, directories);
		for (size_t i = 0; i < updates.size(); i++) {
			if (updates[i].opcode == opcode && updates[i].node == node
				&& (name == NULL || updates[i].name == name))
				return true;
		}
		snooze(10000);
	}
	printf("    no %s for node %lld; got: %s\n", opcode_name(opcode),
		(long long)node, text_of(updates_of(collector, directories)).c_str());
	return false;
}


std::vector<std::string>
names_below(const std::vector<CalQueryHit>& hits, const std::string& prefix)
{
	std::vector<std::string> names;
	for (size_t i = 0; i < hits.size(); i++) {
		BPath path(&hits[i].ref);
		if (path.InitCheck() != B_OK)
			continue;
		std::string text = path.Path();
		if (text.compare(0, prefix.size() + 1, prefix + "/") == 0)
			names.push_back(text.substr(prefix.size() + 1));
	}
	std::sort(names.begin(), names.end());
	return names;
}


std::string
joined(const std::vector<std::string>& names)
{
	std::string text;
	for (size_t i = 0; i < names.size(); i++)
		text += (i > 0 ? " " : "") + names[i];
	return text;
}


// The scratch tree of one case: <scratch>/root/acct/cal and
// <scratch>/Trash.
struct Tree {
	std::string	name;
	std::string	scratch;
	std::string	root;
	std::string	cal;
	std::string	trash;
	ino_t		calNode;
	ino_t		trashNode;
	dev_t		device;
	bool		indexed;

	Tree(const char* testName)
		:
		name(testName),
		calNode(-1),
		trashNode(-1),
		device(-1),
		indexed(false)
	{
		scratch = reset_scratch(testName);
		root = make_directory(scratch + "/root");
		make_directory(root + "/acct");
		cal = make_directory(root + "/acct/cal");
		trash = make_directory(scratch + "/Trash");
		node_ref node;
		if (node_of(cal, &node))
			calNode = node.node;
		if (node_of(trash, &node))
			trashNode = node.node;
		indexed = ensure_indices(scratch, &device);
	}

	~Tree()
	{
		remove_scratch(name.c_str());
	}

	bool Ready() const
	{
		return calNode >= 0 && trashNode >= 0;
	}

	std::set<ino_t> Directories() const
	{
		std::set<ino_t> directories;
		directories.insert(calNode);
		directories.insert(trashNode);
		return directories;
	}

	std::string Write(const char* file, const char* uid, int64 start,
		int64 end, bool replace = false, const char* summary = "Event",
		CalPimSyncAttributes sync = CalPimSyncAttributes())
	{
		return write_event(cal, file, event_ics(uid, start, end, summary),
			sync, replace);
	}
};


ino_t
inode_of(const std::string& path)
{
	node_ref node;
	return node_of(path, &node) ? node.node : -1;
}


}	// namespace


TEST(CalBQuerySourceRangeIsExactBothWays)
{
	Tree tree("calendar_store-bquery-range");
	CHECK(tree.Ready());
	if (!tree.indexed)
		SKIP("the scratch volume cannot have the CAL:start index");

	CHECK(!tree.Write("before.ics", "before", kFrom - 2 * kHour, kFrom)
		.empty());
	CHECK(!tree.Write("inside.ics", "inside", kFrom + kHour,
		kFrom + 2 * kHour).empty());
	CHECK(!tree.Write("straddle-from.ics", "straddle-from", kFrom - kHour,
		kFrom + kHour).empty());
	CHECK(!tree.Write("straddle-to.ics", "straddle-to", kTo - kHour,
		kTo + kHour).empty());
	CHECK(!tree.Write("spanning.ics", "spanning", kFrom - kDay, kTo + kDay)
		.empty());
	CHECK(!tree.Write("zero.ics", "zero", kFrom + 3 * kHour,
		kFrom + 3 * kHour).empty());
	CHECK(!tree.Write("at-end.ics", "at-end", kTo, kTo + kHour).empty());
	CHECK(!tree.Write("far.ics", "far", kFrom + 1000 * kDay,
		kFrom + 1000 * kDay + kHour).empty());
	CHECK(!write_event(tree.trash, "trashed.ics",
		event_ics("trashed", kFrom + kHour, kFrom + 2 * kHour, "T"),
		CalPimSyncAttributes()).empty());
	std::string visible = tree.Write("dot.ics", "dot", kFrom + kHour,
		kFrom + 2 * kHour);
	CHECK(!visible.empty());
	CHECK(rename(visible.c_str(), (tree.cal + "/.dot.ics").c_str()) == 0);

	const char* expected = "Trash/trashed.ics root/acct/cal/.dot.ics "
		"root/acct/cal/inside.ics root/acct/cal/spanning.ics "
		"root/acct/cal/straddle-from.ics root/acct/cal/straddle-to.ics "
		"root/acct/cal/zero.ics";
	CalBQuerySource compound(tree.device, CAL_QUERY_COMPOUND);
	CHECK(compound.IndicesPresent());
	std::vector<CalQueryHit> hits;
	CHECK_STATUS(compound.Fetch(kFrom, kTo, &hits), B_OK);
	CHECK_STR_EQ(joined(names_below(hits, tree.scratch)).c_str(), expected);
	for (size_t i = 0; i < hits.size(); i++) {
		BPath path(&hits[i].ref);
		if (strncmp(path.Path(), tree.scratch.c_str(), tree.scratch.size())
				== 0)
			CHECK_EQ(hits[i].node.node, inode_of(path.Path()));
	}

	CalBQuerySource single(tree.device, CAL_QUERY_SINGLE);
	CHECK(single.Mode() == CAL_QUERY_SINGLE);
	std::vector<CalQueryHit> singleHits;
	CHECK_STATUS(single.Fetch(kFrom, kTo, &singleHits), B_OK);
	CHECK_STR_EQ(joined(names_below(singleHits, tree.scratch)).c_str(),
		expected);

	// The filter keeps the calendar's own, visible files.
	std::vector<BString> trash;
	trash.push_back(tree.trash.c_str());
	CalHitFilter filter(tree.root.c_str(), trash);
	std::vector<CalQueryHit> kept;
	for (size_t i = 0; i < hits.size(); i++) {
		BString key;
		if (filter.Accept(hits[i].ref, &key)) {
			CHECK_STR_EQ(key.String(), "acct/cal");
			kept.push_back(hits[i]);
		}
	}
	CHECK_STR_EQ(joined(names_below(kept, tree.root)).c_str(),
		"acct/cal/inside.ics acct/cal/spanning.ics "
		"acct/cal/straddle-from.ics acct/cal/straddle-to.ics "
		"acct/cal/zero.ics");

	// The device of a path that does not exist.
	dev_t device;
	CHECK(CalBQuerySource::DeviceOf((tree.scratch + "/none").c_str(),
		&device) != B_OK);
}


TEST(CalBQuerySourceLiveShapesWithWatchAll)
{
	Tree tree("calendar_store-bquery-live");
	CHECK(tree.Ready());
	if (!tree.indexed)
		SKIP("the scratch volume cannot have the CAL:start index");
	std::set<ino_t> directories = tree.Directories();
	Collector* collector = start_collector(B_QUERY_UPDATE);
	CalBQuerySource source(tree.device);
	std::vector<CalQueryHit> hits;
	CHECK_STATUS(source.StartLive(kFrom, kTo, BMessenger(collector), &hits),
		B_OK);
	CHECK_STR_EQ(joined(names_below(hits, tree.scratch)).c_str(), "");

	// A new file (CalPimStore::WriteFile): the temporary starts to match
	// once its attributes are written, then it is renamed: one move.
	std::string path = tree.Write("a.ics", "a", kFrom + kHour,
		kFrom + 2 * kHour);
	CHECK(!path.empty());
	ino_t first = inode_of(path);
	CHECK(wait_for_update(collector, directories, B_ENTRY_MOVED, first,
		"a.ics"));
	snooze(kQuiet);
	std::vector<Update> updates = updates_of(collector, directories);
	printf("    create: %s\n", text_of(updates).c_str());
	CHECK(updates.size() >= 2);
	CHECK_EQ(updates.front().opcode, (int32)B_ENTRY_CREATED);
	CHECK(is_dot(updates.front().name));
	CHECK_EQ(updates.front().node, first);
	CHECK_EQ(updates.back().opcode, (int32)B_ENTRY_MOVED);
	CHECK(updates.back().fromName == updates.front().name);
	CHECK_EQ(updates.back().directory, tree.calNode);
	CHECK_EQ(updates.back().fromDirectory, tree.calNode);
	for (size_t i = 1; i + 1 < updates.size(); i++) {
		CHECK_EQ(updates[i].opcode, (int32)B_ATTR_CHANGED);
		CHECK_EQ(updates[i].node, first);
	}

	// An attribute change of a file that matches before and after.
	collector->Clear();
	entry_ref ref;
	CHECK(ref_of(path, &ref));
	CHECK_STATUS(CalPimStore::SetDirty(ref, true), B_OK);
	CHECK(wait_for_update(collector, directories, B_ATTR_CHANGED, first));
	snooze(kQuiet);
	updates = updates_of(collector, directories);
	CHECK_EQ(updates.size(), (size_t)1);
	CHECK_STR_EQ(updates[0].attribute.c_str(), CAL_ATTR_PIM_DIRTY);
	CHECK_EQ(updates[0].directory, tree.calNode);
	CHECK(updates[0].name.empty());
	// Writing the same value again is no change at all.
	collector->Clear();
	CHECK_STATUS(CalPimStore::SetDirty(ref, true), B_OK);
	snooze(kQuiet);
	CHECK_EQ(updates_of(collector, directories).size(), (size_t)0);

	// The daemon's rewrite: the temporary appears, the replaced node goes
	// under the final name, the temporary is moved over it.
	collector->Clear();
	CHECK(!tree.Write("a.ics", "a", kFrom + kHour, kFrom + 3 * kHour, true,
		"Rewritten").empty());
	ino_t second = inode_of(path);
	CHECK(second != first);
	CHECK(wait_for_update(collector, directories, B_ENTRY_MOVED, second,
		"a.ics"));
	CHECK(wait_for_update(collector, directories, B_ENTRY_REMOVED, first,
		"a.ics"));
	snooze(kQuiet);
	updates = updates_of(collector, directories);
	printf("    rewrite: %s\n", text_of(updates).c_str());
	CHECK_EQ(updates.front().opcode, (int32)B_ENTRY_CREATED);
	CHECK(is_dot(updates.front().name));
	CHECK_EQ(updates.front().node, second);
	size_t removedAt = updates.size();
	size_t movedAt = updates.size();
	for (size_t i = 0; i < updates.size(); i++) {
		if (updates[i].opcode == B_ENTRY_REMOVED)
			removedAt = i;
		else if (updates[i].opcode == B_ENTRY_MOVED)
			movedAt = i;
		else {
			CHECK(updates[i].node == second);
			CHECK(updates[i].opcode == B_ENTRY_CREATED
				|| updates[i].opcode == B_ATTR_CHANGED);
		}
	}
	// Nobody held the old node: it went before the rename completed.
	CHECK(removedAt < movedAt);
	CHECK_EQ(movedAt, updates.size() - 1);

	// The same with the old node held open: its removal waits for the
	// close and comes after the new node arrived under the same name.
	collector->Clear();
	BNode* holder = new BNode(path.c_str());
	CHECK_STATUS(holder->InitCheck(), B_OK);
	CHECK(!tree.Write("a.ics", "a", kFrom + kHour, kFrom + 4 * kHour, true,
		"Held").empty());
	ino_t third = inode_of(path);
	CHECK(wait_for_update(collector, directories, B_ENTRY_MOVED, third,
		"a.ics"));
	snooze(kQuiet);
	updates = updates_of(collector, directories);
	for (size_t i = 0; i < updates.size(); i++)
		CHECK(updates[i].node == third);
	delete holder;
	CHECK(wait_for_update(collector, directories, B_ENTRY_REMOVED, second,
		"a.ics"));
	printf("    held rewrite: %s\n",
		text_of(updates_of(collector, directories)).c_str());

	// A rename in the directory, then a move into the Trash.
	collector->Clear();
	std::string renamed = tree.cal + "/b.ics";
	CHECK(rename(path.c_str(), renamed.c_str()) == 0);
	CHECK(wait_for_update(collector, directories, B_ENTRY_MOVED, third,
		"b.ics"));
	snooze(kQuiet);
	updates = updates_of(collector, directories);
	CHECK_EQ(updates.size(), (size_t)1);
	CHECK_STR_EQ(updates[0].fromName.c_str(), "a.ics");

	collector->Clear();
	CHECK(ref_of(renamed, &ref));
	entry_ref trashed;
	CHECK_STATUS(CalPimStore::MoveToTrash(ref, tree.trash.c_str(), &trashed),
		B_OK);
	CHECK(wait_for_update(collector, directories, B_ENTRY_MOVED, third,
		trashed.name));
	snooze(kQuiet);
	updates = updates_of(collector, directories);
	printf("    trash: %s\n", text_of(updates).c_str());
	CHECK_EQ(updates.back().directory, tree.trashNode);
	CHECK_EQ(updates.back().fromDirectory, tree.calNode);

	// Deleted.
	collector->Clear();
	CHECK(unlink(path_of(trashed).c_str()) == 0);
	CHECK(wait_for_update(collector, directories, B_ENTRY_REMOVED, third));

	// A file that does not match: its attribute changes say nothing.
	collector->Clear();
	std::string far = tree.Write("far.ics", "far", kTo + 10 * kDay,
		kTo + 10 * kDay + kHour);
	CHECK(!far.empty());
	CHECK(ref_of(far, &ref));
	CHECK_STATUS(CalPimStore::SetDirty(ref, true), B_OK);
	snooze(kQuiet);
	CHECK_EQ(updates_of(collector, directories).size(), (size_t)0);

	source.StopLive();
	quit_looper(collector);
}


TEST(CalBQueryPlainLiveQueryShapes)
{
	Tree tree("calendar_store-bquery-plain");
	CHECK(tree.Ready());
	if (!tree.indexed)
		SKIP("the scratch volume cannot have the CAL:start index");
	std::set<ino_t> directories = tree.Directories();
	Collector* collector = start_collector(B_QUERY_UPDATE);
	BVolume volume(tree.device);
	BQuery query;
	BString predicate;
	predicate.SetToFormat("((CAL:end>%lld)&&(CAL:start<%lld))",
		(long long)kFrom, (long long)kTo);
	CHECK_STATUS(query.SetVolume(&volume), B_OK);
	CHECK_STATUS(query.SetPredicate(predicate.String()), B_OK);
	CHECK_STATUS(query.SetTarget(BMessenger(collector)), B_OK);
	CHECK_STATUS(query.Fetch(), B_OK);

	// The temporary is created and removed; the final name is created.
	std::string path = tree.Write("a.ics", "a", kFrom + kHour,
		kFrom + 2 * kHour);
	CHECK(!path.empty());
	ino_t node = inode_of(path);
	CHECK(wait_for_update(collector, directories, B_ENTRY_CREATED, node,
		"a.ics"));
	snooze(kQuiet);
	std::vector<Update> updates = updates_of(collector, directories);
	printf("    plain create: %s\n", text_of(updates).c_str());
	CHECK_EQ(updates.size(), (size_t)3);
	CHECK_EQ(updates[0].opcode, (int32)B_ENTRY_CREATED);
	CHECK(is_dot(updates[0].name));
	CHECK_EQ(updates[1].opcode, (int32)B_ENTRY_REMOVED);
	CHECK(updates[1].name == updates[0].name);
	CHECK_EQ(updates[2].opcode, (int32)B_ENTRY_CREATED);
	for (size_t i = 0; i < updates.size(); i++)
		CHECK_EQ(updates[i].node, node);

	// No word of an attribute change while the file matches.
	collector->Clear();
	entry_ref ref;
	CHECK(ref_of(path, &ref));
	CHECK_STATUS(CalPimStore::SetDirty(ref, true), B_OK);
	CHECK_STATUS(CalPimStore::SetError(ref, "failed"), B_OK);
	snooze(kQuiet);
	CHECK_EQ(updates_of(collector, directories).size(), (size_t)0);

	// A rename: removed under the old name, created under the new one.
	CHECK(rename(path.c_str(), (tree.cal + "/b.ics").c_str()) == 0);
	CHECK(wait_for_update(collector, directories, B_ENTRY_CREATED, node,
		"b.ics"));
	snooze(kQuiet);
	updates = updates_of(collector, directories);
	CHECK_EQ(updates.size(), (size_t)2);
	CHECK_EQ(updates[0].opcode, (int32)B_ENTRY_REMOVED);
	CHECK_STR_EQ(updates[0].name.c_str(), "a.ics");

	// An attribute change that ends the match is a removal.
	collector->Clear();
	{
		BNode file((tree.cal + "/b.ics").c_str());
		int64 end = kFrom - kHour;
		int64 start = kFrom - 2 * kHour;
		CHECK_EQ(file.WriteAttr("CAL:start", B_INT64_TYPE, 0, &start,
			sizeof(start)), (ssize_t)sizeof(start));
		CHECK_EQ(file.WriteAttr("CAL:end", B_INT64_TYPE, 0, &end,
			sizeof(end)), (ssize_t)sizeof(end));
	}
	CHECK(wait_for_update(collector, directories, B_ENTRY_REMOVED, node,
		"b.ics"));
	query.Clear();
	quit_looper(collector);
}


TEST(CalNodeWatchOnAReplacedNode)
{
	Tree tree("calendar_store-bquery-watch");
	CHECK(tree.Ready());
	std::string path = tree.Write("a.ics", "a", kFrom + kHour,
		kFrom + 2 * kHour);
	CHECK(!path.empty());
	node_ref old;
	CHECK(node_of(path, &old));

	Collector* statAttr = start_collector(B_NODE_MONITOR);
	Collector* name = start_collector(B_NODE_MONITOR);
	CHECK_STATUS(watch_node(&old, B_WATCH_STAT | B_WATCH_ATTR,
		BMessenger(statAttr)), B_OK);
	CHECK_STATUS(watch_node(&old, B_WATCH_NAME, BMessenger(name)), B_OK);

	CHECK(!tree.Write("a.ics", "a", kFrom + kHour, kFrom + 3 * kHour, true)
		.empty());
	CHECK(wait_for_update(name, std::set<ino_t>(), B_ENTRY_REMOVED,
		old.node, "a.ics"));
	snooze(kQuiet);
	std::vector<Update> updates = updates_of(statAttr, std::set<ino_t>());
	printf("    stat|attr watch: %s\n", text_of(updates).c_str());
	for (size_t i = 0; i < updates.size(); i++)
		CHECK(updates[i].opcode != B_ENTRY_REMOVED);

	stop_watching(BMessenger(statAttr));
	stop_watching(BMessenger(name));
	quit_looper(statAttr);
	quit_looper(name);
}


TEST(CalEventStoreFollowsRealFiles)
{
	Tree tree("calendar_store-bquery-store");
	CHECK(tree.Ready());
	if (!tree.indexed)
		SKIP("the scratch volume cannot have the CAL:start index");
	CalPimSyncAttributes sync;
	sync.account = "em-00000000cafe";
	sync.href = "AAMk-a=";
	sync.etag = "ck-1";
	std::string a = tree.Write("a.ics", "a", kFrom + kHour,
		kFrom + 2 * kHour, false, "Alpha", sync);
	std::string b = tree.Write("b.ics", "b", kFrom + 3 * kHour,
		kFrom + 4 * kHour, false, "Beta");
	CalPimSyncAttributes series;
	series.readonly = true;
	CHECK(!write_event(tree.cal, "master.ics",
		event_ics("s", kFrom + kHour, kFrom + 2 * kHour, "Series", false,
			"RRULE:FREQ=DAILY\r\n"), series).empty());
	CHECK(!a.empty());
	CHECK(!b.empty());

	CalFixedZone zone(0);
	CalEventStore* store = new CalEventStore(
		new CalBQuerySource(tree.device), tree.root.c_str(), &zone);
	std::vector<BString> trash;
	trash.push_back(tree.trash.c_str());
	store->SetTrashDirectories(trash);
	Collector* collector = start_collector(kCalMsgEventsChanged);
	store->AddListener(BMessenger(collector));
	store->Run();

	store->SetVisibleRange(kFrom, kTo);
	CHECK(collector->WaitFor(1, kWait));
	std::vector<CalEvent> events;
	store->GetEvents(kFrom, kTo, &events);
	CHECK_EQ(events.size(), (size_t)2);
	CHECK_STR_EQ(events[0].uid.String(), "a");
	CHECK(events[0].synced);
	CHECK_STR_EQ(events[1].uid.String(), "b");
	CHECK(store->FindEvent(CalKey("s"), NULL));
	CalStoreStatus status;
	store->GetStatus(&status);
	CHECK(!status.indicesMissing);
	CHECK_EQ(status.count, (int32)3);

	// The daemon rewrites a with new content and the same identity.
	CHECK(!tree.Write("a.ics", "a", kFrom + kHour, kFrom + 5 * kHour, true,
		"Alpha long", sync).empty());
	CHECK(collector->WaitFor(2, kWait));
	BMessage message = collector->At(1);
	CHECK(message.GetBool(kCalFieldLive, false));
	CHECK_EQ(message.GetInt32(kCalFieldChanged, -1), (int32)1);
	CHECK_EQ(message.GetInt32(kCalFieldAdded, -1), (int32)0);
	CHECK_EQ(message.GetInt32(kCalFieldRemoved, -1), (int32)0);
	CalEvent event;
	CHECK(store->FindEvent(CalKey("a"), &event));
	CHECK_STR_EQ(event.summary.String(), "Alpha long");
	CHECK_EQ(event.node.node, inode_of(a));
	store->GetEvents(kFrom, kTo, &events);
	CHECK_EQ(events.size(), (size_t)2);

	// Marked dirty: an attribute change only.
	entry_ref ref;
	CHECK(ref_of(a, &ref));
	CHECK_STATUS(CalPimStore::SetDirty(ref, true), B_OK);
	CHECK(collector->WaitFor(3, kWait));
	CHECK_EQ(collector->At(2).GetInt32(kCalFieldChanged, -1), (int32)1);
	CHECK(store->FindEvent(CalKey("a"), &event));
	CHECK(event.dirty);

	// Moved to the Trash.
	CHECK(ref_of(b, &ref));
	CHECK_STATUS(CalPimStore::MoveToTrash(ref, tree.trash.c_str(), NULL),
		B_OK);
	bigtime_t deadline = system_time() + kWait;
	while (store->FindEvent(CalKey("b"), NULL)) {
		CHECK(system_time() < deadline);
		snooze(10000);
	}

	// A new file arrives.
	CHECK(!tree.Write("c.ics", "c", kFrom + 6 * kHour, kFrom + 7 * kHour)
		.empty());
	deadline = system_time() + kWait;
	while (!store->FindEvent(CalKey("c"), NULL)) {
		CHECK(system_time() < deadline);
		snooze(10000);
	}
	store->GetEvents(kFrom, kTo, &events);
	CHECK_EQ(events.size(), (size_t)2);

	quit_looper(store);
	quit_looper(collector);
}
