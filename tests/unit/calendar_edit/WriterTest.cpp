/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalEventWriter over the kit helpers on scratch files (section 4.3 of
// docs/design/calendar-app.md, area calendar_edit): an update of a synced
// event keeps the identity, the base hash, CAL:last_modified, a user
// attribute and the name, sets PIM:dirty and never writes LAST-MODIFIED;
// the daemon's scan sees one DIRTY entry and no duplicate; a second edit
// works from the re-read version; a file a pull replaced is a mismatch and
// stays untouched; a view-only event is refused; create names the file
// uniquely and the scan sees a create (a local calendar's has no PIM:*);
// delete goes into a scratch Trash where FindInTrash finds it; an event of
// a local calendar moves to another calendar, a synced one may not.


#include <stdio.h>

#include <map>
#include <string>
#include <vector>

#include <Path.h>

#include <EnhancedMail/ICalendar.h>
#include <EnhancedMail/PimFiles.h>
#include <EnhancedMail/PimState.h>

#include "EditSupport.h"
#include "UnitTest.h"

#include "../../../src/calendar/model/CalClock.h"
#include "../../../src/calendar/model/CalEventWriter.h"
#include "../../../src/calendar/model/CalTime.h"


namespace {


const char* const kName = "2026-11-10 Lunch.ics";


bool
contains(const std::string& text, const char* part)
{
	return text.find(part) != std::string::npos;
}


struct Rig {
	CalFixedZone	zone;
	CalFixedClock	clock;
	CalEventWriter	writer;

	Rig()
		:
		zone(3600),
		clock(kEdNoon),
		writer(zone, clock)
	{
	}
};


}	// namespace


TEST(WriterUpdateKeepsIdentityAndMarksDirty)
{
	std::string dir = reset_scratch("calendar-edit-update");
	std::string original = ed_event_text("Lunch");
	std::string path = ed_store_synced(dir, kName, original);
	CHECK(!path.empty());
	BString serverHash = ed_attr_text(path, EM_ATTR_PIM_HASH).c_str();
	CHECK(serverHash == ed_hash(ed_content(path)));
	ino_t before = ed_inode(path);
	EmPimServiceState state;
	CHECK_STATUS(state.SetItem(ed_item(path)), B_OK);

	Rig rig;
	CalLoadedEvent loaded;
	CHECK_STATUS(rig.writer.Load(ed_ref(path), &loaded), B_OK);
	CHECK_STR_EQ(loaded.version.href.String(), kEdHref);
	CHECK(loaded.version.hash == serverHash);
	CHECK_EQ(loaded.version.node.node, before);
	CHECK_STR_EQ(loaded.calendarName.String(), "Calendar");
	CHECK_STR_EQ(loaded.sync.account.String(), kEdAccount);
	CHECK_STR_EQ(loaded.draft.title.String(), "Lunch");
	CHECK(!loaded.sync.readonly);

	CalEventDraft draft = loaded.draft;
	draft.title = "Lunch at one";
	draft.location = "Canteen";
	draft.alertMinutes = 10;
	CalWriteResult result;
	CHECK_STATUS(rig.writer.Update(ed_ref(path), draft, loaded.version,
		&result), B_OK);
	CHECK(result.error.IsEmpty());
	CHECK_EQ(result.kind, (int32)CAL_WRITE_EDIT);
	CHECK_EQ(path_of(result.ref), path);
	CHECK(result.previousRef == result.ref);

	// The name stays, the node changes; the content is the new one, with
	// the unknown property and without LAST-MODIFIED.
	CHECK(ed_inode(path) != before);
	std::string content = ed_content(path);
	CHECK_EQ(content, ed_written(result.after));
	CHECK_EQ(ed_written(result.before), ed_written(loaded.calendar));
	CHECK(contains(content, "SUMMARY:Lunch at one\r\n"));
	CHECK(contains(content, "LOCATION:Canteen\r\n"));
	CHECK(contains(content, "TRIGGER:-PT10M\r\n"));
	CHECK(contains(content, "X-EM-TEST;X-P=1:keep me\r\n"));
	CHECK(contains(content, "DTSTART:20261110T120000Z\r\n"));
	CHECK(!contains(content, "LAST-MODIFIED"));

	// The identity and the base hash as the pull left them; dirty; no
	// error; CAL:last_modified and the user's attribute kept.
	CHECK_EQ(ed_attr_text(path, EM_ATTR_PIM_ACCOUNT), std::string(kEdAccount));
	CHECK_EQ(ed_attr_text(path, EM_ATTR_PIM_HREF), std::string(kEdHref));
	CHECK_EQ(ed_attr_text(path, EM_ATTR_PIM_ETAG), std::string(kEdEtag));
	CHECK_EQ(ed_attr_number(path, EM_ATTR_PIM_MODIFIED), kEdNoon);
	CHECK_EQ(ed_attr_number(path, EM_ATTR_PIM_SYNTHESISED), (int64)1);
	CHECK_EQ(ed_attr_text(path, EM_ATTR_PIM_HASH),
		std::string(serverHash.String()));
	CHECK_EQ(ed_attr_number(path, EM_ATTR_PIM_DIRTY), (int64)1);
	CHECK(!ed_has_attr(path, EM_ATTR_PIM_ERROR));
	CHECK_EQ(ed_attr_number(path, "CAL:last_modified"), kEdLastModified);
	CHECK_EQ(ed_attr_text(path, "META:x"), std::string("fax"));
	CHECK_EQ(ed_attr_text(path, "CAL:summary"), std::string("Lunch at one"));
	CHECK_EQ(ed_attr_text(path, "CAL:calendar"), std::string("Calendar"));
	// The version for the next save.
	CHECK_EQ(result.version.node.node, ed_inode(path));
	CHECK(result.version.hash == serverHash);
	CHECK_STR_EQ(result.version.href.String(), kEdHref);

	// The daemon's scan: one DIRTY entry for the href, never a create or
	// an orphan; one file; adopting it leaves one item (no duplicate).
	CHECK_EQ(ed_entries(dir).size(), (size_t)1);
	EmPimScanRequest request = ed_scan_request(dir, &state);
	EmPimScanResult scan;
	CHECK_STATUS(EmPimStore::Scan(request, &scan), B_OK);
	CHECK_EQ(scan.entries.size(), (size_t)1);
	CHECK_EQ(scan.Count(EM_PIM_SCAN_DIRTY), (int32)1);
	CHECK_EQ(scan.Count(EM_PIM_SCAN_CREATE), (int32)0);
	CHECK_EQ(scan.Count(EM_PIM_SCAN_ORPHAN), (int32)0);
	CHECK_EQ(scan.Count(EM_PIM_SCAN_DUPLICATE), (int32)0);
	CHECK_EQ(scan.Count(EM_PIM_SCAN_MISSING), (int32)0);
	CHECK_STR_EQ(scan.entries[0].href.String(), kEdHref);
	CHECK((scan.entries[0].flags & EM_PIM_SCAN_DIRTY_CONTENT) != 0);
	int32 adopted = -1;
	CHECK_STATUS(EmPimStore::AdoptFromScan(scan, &state, &adopted), B_OK);
	CHECK_EQ(adopted, (int32)0);
	CHECK_EQ(state.CountItems(), (int32)1);
	CHECK_EQ(state.FindItem(kEdHref)->node, ed_inode(path));
	remove_scratch("calendar-edit-update");
}


TEST(WriterSecondEditFromReReadVersion)
{
	std::string dir = reset_scratch("calendar-edit-second");
	std::string path = ed_store_synced(dir, kName, ed_event_text("Lunch"));
	CHECK(!path.empty());
	Rig rig;
	CalLoadedEvent loaded;
	CHECK_STATUS(rig.writer.Load(ed_ref(path), &loaded), B_OK);

	CalEventDraft draft = loaded.draft;
	draft.title = "First";
	CalWriteResult first;
	CHECK_STATUS(rig.writer.Update(ed_ref(path), draft, loaded.version,
		&first), B_OK);
	// The version loaded before the first save is stale now.
	draft.title = "Stale";
	CalWriteResult stale;
	CHECK_STATUS(rig.writer.Update(ed_ref(path), draft, loaded.version,
		&stale), B_MISMATCHED_VALUES);
	CHECK(contains(ed_content(path), "SUMMARY:First\r\n"));
	// The re-read one works.
	draft.title = "Second";
	CalWriteResult second;
	CHECK_STATUS(rig.writer.Update(ed_ref(path), draft, first.version,
		&second), B_OK);
	CHECK(contains(ed_content(path), "SUMMARY:Second\r\n"));
	CHECK(contains(ed_written(second.before), "SUMMARY:First\r\n"));
	CHECK_EQ(ed_attr_number(path, EM_ATTR_PIM_DIRTY), (int64)1);
	CHECK_EQ(ed_attr_text(path, EM_ATTR_PIM_HREF), std::string(kEdHref));
	CHECK_EQ(ed_entries(dir).size(), (size_t)1);
	remove_scratch("calendar-edit-second");
}


TEST(WriterPulledFileIsMismatch)
{
	std::string dir = reset_scratch("calendar-edit-pulled");
	std::string path = ed_store_synced(dir, kName, ed_event_text("Lunch"));
	CHECK(!path.empty());
	Rig rig;
	CalLoadedEvent loaded;
	CHECK_STATUS(rig.writer.Load(ed_ref(path), &loaded), B_OK);

	// The daemon's pull replaces the file after the window loaded it.
	std::string pulled = ed_event_text("Lunch moved by the server");
	CHECK(ed_simulate_pull(path, pulled));
	ino_t node = ed_inode(path);
	std::string content = ed_content(path);

	CalEventDraft draft = loaded.draft;
	draft.title = "Mine";
	CalWriteResult result;
	CHECK_STATUS(rig.writer.Update(ed_ref(path), draft, loaded.version,
		&result), B_MISMATCHED_VALUES);
	CHECK_EQ(ed_inode(path), node);
	CHECK_EQ(ed_content(path), content);
	CHECK(!ed_has_attr(path, EM_ATTR_PIM_DIRTY));
	CHECK_EQ(ed_attr_text(path, EM_ATTR_PIM_ETAG), std::string("ck-ed-2"));

	// "Keep my version": the version read again, the draft kept; the save
	// is a checked edit on top of the server's version.
	EmPimEventVersion version;
	CHECK_STATUS(EmPimStore::ReadEventVersion(ed_ref(path), &version), B_OK);
	CHECK_STATUS(rig.writer.Update(ed_ref(path), draft, version, &result),
		B_OK);
	CHECK(contains(ed_content(path), "SUMMARY:Mine\r\n"));
	CHECK_EQ(ed_attr_number(path, EM_ATTR_PIM_DIRTY), (int64)1);
	CHECK(result.version.hash == ed_hash(content));
	remove_scratch("calendar-edit-pulled");
}


TEST(WriterViewOnlyIsRefused)
{
	std::string dir = reset_scratch("calendar-edit-readonly");
	std::string text = ed_event_text("Weekly",
		"RECURRENCE-ID:20261110T120000Z\r\n");
	std::string path = ed_store_synced(dir, kName, text, true);
	CHECK(!path.empty());
	ino_t node = ed_inode(path);
	std::string content = ed_content(path);
	Rig rig;
	CalLoadedEvent loaded;
	CHECK_STATUS(rig.writer.Load(ed_ref(path), &loaded), B_OK);
	CHECK(loaded.sync.readonly);

	CalEventDraft draft = loaded.draft;
	draft.title = "Changed";
	CalWriteResult result;
	CHECK_STATUS(rig.writer.Update(ed_ref(path), draft, loaded.version,
		&result), B_NOT_ALLOWED);
	CHECK_STATUS(rig.writer.Delete(ed_ref(path), &result), B_NOT_ALLOWED);
	CHECK_EQ(ed_inode(path), node);
	CHECK_EQ(ed_content(path), content);
	CHECK(!ed_has_attr(path, EM_ATTR_PIM_DIRTY));
	remove_scratch("calendar-edit-readonly");
}


TEST(WriterRefusesInvalidDraft)
{
	std::string dir = reset_scratch("calendar-edit-invalid");
	std::string path = ed_store_synced(dir, kName, ed_event_text("Lunch"));
	CHECK(!path.empty());
	ino_t node = ed_inode(path);
	Rig rig;
	CalLoadedEvent loaded;
	CHECK_STATUS(rig.writer.Load(ed_ref(path), &loaded), B_OK);
	CalEventDraft draft = loaded.draft;
	draft.end = CalDateTime(draft.start.date, draft.start.hour - 1);
	CalWriteResult result;
	CHECK_STATUS(rig.writer.Update(ed_ref(path), draft, loaded.version,
		&result), B_BAD_VALUE);
	CalSource source = ed_source(dir, "Calendar");
	CHECK_STATUS(rig.writer.Create(source, draft, &result), B_BAD_VALUE);
	CHECK_EQ(ed_inode(path), node);
	CHECK_EQ(ed_entries(dir).size(), (size_t)1);
	CHECK_STATUS(rig.writer.Load(ed_ref(path), NULL), B_BAD_VALUE);
	remove_scratch("calendar-edit-invalid");
}


TEST(WriterCreateInSyncedCalendar)
{
	std::string dir = reset_scratch("calendar-edit-create");
	CHECK_STATUS(EmPimStore::SetCollectionAttributes(dir.c_str(),
		kEdCollection, kEdNoon), B_OK);
	Rig rig;
	CalSource source = ed_source(dir, "Work");
	CalEventDraft draft;
	draft.title = "Lunch";
	draft.start = rig.zone.ToLocal(kEdNoon);
	draft.end = rig.zone.ToLocal(kEdNoon + 3600);
	draft.alertMinutes = 15;

	CalWriteResult first;
	CHECK_STATUS(rig.writer.Create(source, draft, &first), B_OK);
	CHECK_EQ(first.kind, (int32)CAL_WRITE_CREATE);
	std::string path = path_of(first.ref);
	CHECK_EQ(BPath(path.c_str()).Leaf(), std::string(kName));
	CalWriteResult second;
	CHECK_STATUS(rig.writer.Create(source, draft, &second), B_OK);
	std::string secondPath = path_of(second.ref);
	CHECK_EQ(BPath(secondPath.c_str()).Leaf(),
		std::string("2026-11-10 Lunch (2).ics"));

	// The app writes no PIM:* at all; the CAL:* attributes are derived.
	CHECK_EQ(ed_count_pim(path), (int32)0);
	CHECK_EQ(ed_attr_text(path, "CAL:calendar"), std::string("Work"));
	CHECK_EQ(ed_attr_text(path, "CAL:summary"), std::string("Lunch"));
	CHECK_EQ(ed_attr_number(path, "CAL:start"), kEdNoon);
	CHECK_EQ(ed_attr_number(path, "CAL:end"), kEdNoon + 3600);
	std::string uid = ed_attr_text(path, "CAL:uid");
	CHECK(uid.size() == 36);
	CHECK(uid != ed_attr_text(secondPath, "CAL:uid"));
	std::string content = ed_content(path);
	CHECK_EQ(content, ed_written(first.after));
	CHECK(contains(content, "DTSTAMP:20261110T120000Z\r\n"));
	CHECK(contains(content, "DTSTART:20261110T120000Z\r\n"));
	CHECK(contains(content, "DTEND:20261110T130000Z\r\n"));
	CHECK(contains(content, "TRIGGER:-PT15M\r\n"));
	CHECK(contains(content, "PRODID:-//Druware//EnhancedMail//EN\r\n"));
	CHECK(!contains(content, "LAST-MODIFIED"));
	CHECK_EQ(first.version.node.node, ed_inode(path));
	CHECK(first.version.href.IsEmpty());

	// The daemon's scan takes both as creates and stamps them.
	EmPimServiceState state;
	EmPimScanRequest request = ed_scan_request(dir, &state);
	EmPimScanResult scan;
	CHECK_STATUS(EmPimStore::Scan(request, &scan), B_OK);
	CHECK_EQ(scan.entries.size(), (size_t)2);
	CHECK_EQ(scan.Count(EM_PIM_SCAN_CREATE), (int32)2);
	CHECK_EQ(ed_attr_text(path, EM_ATTR_PIM_ACCOUNT), std::string(kEdAccount));
	remove_scratch("calendar-edit-create");
}


TEST(WriterCreateInLocalCalendar)
{
	std::string dir = reset_scratch("calendar-edit-local");
	Rig rig;
	CalSource source = ed_source(dir, "Home");
	CalEventDraft draft;
	draft.allDay = true;
	draft.start = CalDateTime(CalDate(2026, 11, 14));
	draft.end = CalDateTime(CalDate(2026, 11, 15));
	CalWriteResult result;
	CHECK_STATUS(rig.writer.Create(source, draft, &result), B_OK);
	std::string path = path_of(result.ref);
	// An untitled event: the kit's file name fallback, no SUMMARY written.
	CHECK_EQ(BPath(path.c_str()).Leaf(), std::string("2026-11-14 Event.ics"));
	CHECK_EQ(ed_count_pim(path), (int32)0);
	std::string content = ed_content(path);
	CHECK(!contains(content, "SUMMARY"));
	CHECK(contains(content, "DTSTART;VALUE=DATE:20261114\r\n"));
	CHECK(contains(content, "DTEND;VALUE=DATE:20261116\r\n"));
	CHECK_EQ(ed_attr_number(path, "CAL:allday"), (int64)1);

	// A missing directory.
	CalSource missing = ed_source(dir + "/missing", "Gone");
	CHECK_STATUS(rig.writer.Create(missing, draft, &result), B_BAD_VALUE);
	remove_scratch("calendar-edit-local");
}


TEST(WriterDeleteMovesToTrash)
{
	std::string root = reset_scratch("calendar-edit-delete");
	std::string dir = root + "/calendar";
	std::string trash = root + "/Trash";
	CHECK(ed_make_dir(dir));
	CHECK(ed_make_dir(trash));
	std::string path = ed_store_synced(dir, kName, ed_event_text("Lunch"));
	CHECK(!path.empty());
	Rig rig;
	rig.writer.SetTrashDirectory(trash.c_str());

	CalWriteResult result;
	CHECK_STATUS(rig.writer.Delete(ed_ref(path), &result), B_OK);
	CHECK_EQ(result.kind, (int32)CAL_WRITE_DELETE);
	CHECK(!path_exists(path));
	CHECK_EQ(ed_entries(dir).size(), (size_t)0);
	std::string trashed = path_of(result.ref);
	CHECK_EQ(trashed, trash + "/" + kName);
	CHECK_EQ(path_of(result.previousRef), path);
	// The identity travels with it, so the daemon pushes the deletion.
	CHECK_EQ(ed_attr_text(trashed, EM_ATTR_PIM_HREF), std::string(kEdHref));
	std::vector<BPath> directories;
	directories.push_back(BPath(trash.c_str()));
	std::map<BString, entry_ref> found;
	CHECK_STATUS(EmPimStore::FindInTrash(directories, kEdAccount, &found),
		B_OK);
	CHECK_EQ(found.size(), (size_t)1);
	CHECK(found.find(kEdHref) != found.end());
	CHECK_EQ(path_of(found[kEdHref]), trashed);

	// Gone: the error, not a crash.
	CHECK(rig.writer.Delete(ed_ref(path), &result) != B_OK);
	remove_scratch("calendar-edit-delete");
}


TEST(WriterMovesLocalEventToOtherCalendar)
{
	std::string root = reset_scratch("calendar-edit-relocate");
	std::string home = root + "/Home";
	std::string work = root + "/Work";
	CHECK(ed_make_dir(home));
	CHECK(ed_make_dir(work));
	Rig rig;
	CalSource homeSource = ed_source(home, "Home");
	CalSource workSource = ed_source(work, "Work");
	CalEventDraft draft;
	draft.title = "Lunch";
	draft.start = rig.zone.ToLocal(kEdNoon);
	draft.end = rig.zone.ToLocal(kEdNoon + 3600);
	CalWriteResult created;
	CHECK_STATUS(rig.writer.Create(homeSource, draft, &created), B_OK);
	// A file of that name in the target: the moved one gets " (2)".
	CHECK(write_file(work + "/" + kName, "taken"));

	CalLoadedEvent loaded;
	CHECK_STATUS(rig.writer.Load(created.ref, &loaded), B_OK);
	CHECK_STR_EQ(loaded.calendarName.String(), "Home");
	CalEventDraft edit = loaded.draft;
	edit.title = "Lunch at work";
	CalWriteResult moved;
	CHECK_STATUS(rig.writer.Update(created.ref, edit, loaded.version, &moved,
		&workSource), B_OK);
	std::string path = path_of(moved.ref);
	CHECK_EQ(path, work + "/2026-11-10 Lunch (2).ics");
	CHECK_EQ(path_of(moved.previousRef), home + "/" + kName);
	CHECK_EQ(ed_entries(home).size(), (size_t)0);
	CHECK_EQ(ed_attr_text(path, "CAL:calendar"), std::string("Work"));
	CHECK_EQ(ed_attr_text(path, "CAL:summary"), std::string("Lunch at work"));
	CHECK_EQ(ed_count_pim(path), (int32)0);
	CHECK_STR_EQ(moved.calendarNameBefore.String(), "Home");
	CHECK_STR_EQ(moved.calendarNameAfter.String(), "Work");
	// The same calendar given: no move.
	CalWriteResult stay;
	CHECK_STATUS(rig.writer.Update(moved.ref, edit, moved.version, &stay,
		&workSource), B_OK);
	CHECK(stay.ref == moved.ref);

	// A synced event may not change calendar: refused, untouched.
	std::string synced = ed_store_synced(home, kName, ed_event_text("Lunch"));
	CHECK(!synced.empty());
	ino_t node = ed_inode(synced);
	CHECK_STATUS(rig.writer.Load(ed_ref(synced), &loaded), B_OK);
	CalWriteResult refused;
	CHECK_STATUS(rig.writer.Update(ed_ref(synced), loaded.draft,
		loaded.version, &refused, &workSource), B_NOT_ALLOWED);
	CHECK(path_exists(synced));
	CHECK_EQ(ed_inode(synced), node);
	CHECK(!ed_has_attr(synced, EM_ATTR_PIM_DIRTY));
	CHECK_EQ(ed_entries(work).size(), (size_t)2);
	remove_scratch("calendar-edit-relocate");
}
