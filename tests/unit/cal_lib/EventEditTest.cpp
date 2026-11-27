/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The event editing helpers of CalPimStore (section 4.3 and package CA-0k
// of docs/design/calendar-app.md): ReadEventVersion, SaveEventEdit keeping
// the sync identity, the base hash and CAL:last_modified and setting the
// dirty mark (what the daemon's scan takes as DIRTY, never CREATE), why a
// plain WriteEvent is not enough, the dirty rule, the
// version check, the refusals, an event without identity, a crash at every
// boundary, and CreateLocalEvent. Everything lives in the build tree's
// scratch.


#include <HaikuCalendar/PimFiles.h>

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

#include <Directory.h>
#include <Entry.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <TypeConstants.h>

#include <HaikuCalendar/ICalendar.h>
#include <HaikuCalendar/PimTypes.h>

#include "../../support/ScratchUtil.h"
#include "UnitTest.h"


static const char* const kEvAccount = "em-00000000cafe";
static const char* const kEvCollection = "cal-1";
static const char* const kEvCalendar = "Calendar";
static const int64 kEvNoon = 1794312000;	// 2026-11-10T12:00:00Z
static const int64 kEvLastModified = kEvNoon - 600;
static const char* const kEvHref = "AAMkAGEvent1=";
static const char* const kEvEtag = "ck-1";
static const char* const kEvName = "2026-11-10 Lunch.ics";
static const char* const kEvTracker = "_trk/pinfo_le";


namespace {


struct EventFaultGuard {
	~EventFaultGuard()
	{
		CalPimStore::SetWriteFaultForTesting(CalPimStore::FAULT_NONE);
	}
};


// An event as the Graph pull writes it, with an unknown property that
// must round trip.
std::string
event_text(const char* summary, const char* extra = "")
{
	std::string text = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
		"PRODID:-//EmTest//EN\r\nBEGIN:VEVENT\r\nUID:uid-ev-1\r\n"
		"DTSTAMP:20261110T110000Z\r\n";
	text += std::string("SUMMARY:") + summary + "\r\n";
	text += "DTSTART:20261110T120000Z\r\nDTEND:20261110T130000Z\r\n"
		"X-EM-TEST;X-P=1:keep me\r\n";
	text += extra;
	text += "END:VEVENT\r\nEND:VCALENDAR\r\n";
	return text;
}


bool
parse_event(const std::string& text, CalICalComponent* calendar)
{
	BString error;
	status_t status = CalICalendar::Parse(text.data(), text.size(), calendar,
		&error);
	if (status != B_OK)
		printf("    Parse: %s\n", error.String());
	return status == B_OK;
}


CalICalComponent
calendar_of(const char* summary, const char* extra = "")
{
	CalICalComponent calendar;
	parse_event(event_text(summary, extra), &calendar);
	return calendar;
}


std::string
written_text(const CalICalComponent& calendar)
{
	BString text;
	BString error;
	if (CalICalendar::Write(calendar, &text, &error) != B_OK)
		return "";
	return std::string(text.String(), text.Length());
}


// The PIM:hash store_synced_event stores, as a sync would (the library
// computes none).
BString
hash_of(const std::string& text)
{
	BString hash("hash-");
	hash << (uint64)std::hash<std::string>()(text);
	return hash;
}


// An event as the pull writes it (identity, change key, modified,
// synthesised, and CAL:last_modified, which is not in the content), plus a
// PIM:error, a user attribute and a Tracker attribute; the path.
std::string
store_synced_event(const std::string& dir, const char* name,
	const char* summary, bool readonly = false, const char* extra = "")
{
	CalICalComponent calendar;
	if (!parse_event(event_text(summary, extra), &calendar))
		return "";
	CalPimSyncAttributes sync;
	sync.account = kEvAccount;
	sync.href = kEvHref;
	sync.etag = kEvEtag;
	sync.hasModified = true;
	sync.modified = kEvNoon;
	sync.synthesised = true;
	sync.readonly = readonly;
	sync.hash = hash_of(written_text(calendar));
	CalPimWritten written;
	BString error;
	if (CalPimStore::WriteEvent(dir.c_str(), name, false, calendar,
			kEvCalendar, sync, &written, &error) != B_OK) {
		printf("    WriteEvent: %s\n", error.String());
		return "";
	}
	std::string path = path_of(written.ref);
	BNode node(path.c_str());
	BString text("push failed");
	BString user("fax");
	static const char kTracker[] = { 1, 2, 3, 4 };
	int64 lastModified = kEvLastModified;
	if (node.InitCheck() != B_OK
		|| node.WriteAttr("CAL:last_modified", B_INT64_TYPE, 0,
			&lastModified, sizeof(lastModified))
			!= (ssize_t)sizeof(lastModified)
		|| node.WriteAttrString(CAL_ATTR_PIM_ERROR, &text) != B_OK
		|| node.WriteAttrString("META:x", &user) != B_OK
		|| node.WriteAttr(kEvTracker, B_RAW_TYPE, 0, kTracker,
			sizeof(kTracker)) != (ssize_t)sizeof(kTracker))
		return "";
	return path;
}


std::string
attr_text(const std::map<std::string, AttrValue>& attributes,
	const char* name)
{
	std::map<std::string, AttrValue>::const_iterator found
		= attributes.find(name);
	if (found == attributes.end() || found->second.type != B_STRING_TYPE)
		return "(absent)";
	std::string value = found->second.data;
	size_t nul = value.find('\0');
	if (nul != std::string::npos)
		value.resize(nul);
	return value;
}


int64
attr_number(const std::map<std::string, AttrValue>& attributes,
	const char* name)
{
	std::map<std::string, AttrValue>::const_iterator found
		= attributes.find(name);
	if (found == attributes.end())
		return -1;
	if (found->second.type == B_INT64_TYPE
		&& found->second.data.size() == sizeof(int64)) {
		int64 value;
		memcpy(&value, found->second.data.data(), sizeof(value));
		return value;
	}
	if (found->second.type == B_INT32_TYPE
		&& found->second.data.size() == sizeof(int32)) {
		int32 value;
		memcpy(&value, found->second.data.data(), sizeof(value));
		return value;
	}
	return -2;
}


bool
has_attr(const std::map<std::string, AttrValue>& attributes,
	const char* name)
{
	return attributes.find(name) != attributes.end();
}


// The number of PIM:* attributes.
int32
count_pim(const std::map<std::string, AttrValue>& attributes)
{
	int32 count = 0;
	std::map<std::string, AttrValue>::const_iterator i;
	for (i = attributes.begin(); i != attributes.end(); i++) {
		if (i->first.compare(0, 4, "PIM:") == 0)
			count++;
	}
	return count;
}


std::string
type_of(const std::string& path)
{
	BNode node(path.c_str());
	BNodeInfo info(&node);
	char type[B_MIME_TYPE_LENGTH];
	if (info.InitCheck() != B_OK || info.GetType(type) != B_OK)
		return "(none)";
	return type;
}


ino_t
inode_of(const std::string& path)
{
	struct stat st;
	if (stat(path.c_str(), &st) != 0)
		return 0;
	return st.st_ino;
}


// Every entry of dir, dot-files included.
std::vector<std::string>
entries_of(const std::string& dir)
{
	std::vector<std::string> names;
	BDirectory directory(dir.c_str());
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		if (entry.GetName(name) == B_OK)
			names.push_back(name);
	}
	return names;
}


entry_ref
ref_of(const std::string& path)
{
	entry_ref ref;
	get_ref_for_path(path.c_str(), &ref);
	return ref;
}


// The file is exactly as store_synced_event left it with content text.
bool
untouched(const std::string& path, ino_t node, const std::string& text)
{
	std::string content;
	std::map<std::string, AttrValue> attributes;
	return inode_of(path) == node && read_text_file(path, &content)
		&& content == text && read_attributes(path, &attributes)
		&& !has_attr(attributes, CAL_ATTR_PIM_DIRTY)
		&& attr_text(attributes, CAL_ATTR_PIM_HASH) == hash_of(text).String()
		&& attr_text(attributes, CAL_ATTR_PIM_ERROR) == "push failed";
}


}	// namespace


TEST(EventEditKeepsIdentityAndMarksDirty)
{
	std::string dir = reset_scratch("pim-event-edit");
	std::string path = store_synced_event(dir, kEvName, "Lunch");
	CHECK(!path.empty());
	std::string server = written_text(calendar_of("Lunch"));
	CHECK(!server.empty());
	ino_t before = inode_of(path);

	CalPimEventVersion version;
	CHECK_STATUS(CalPimStore::ReadEventVersion(ref_of(path), &version), B_OK);
	CHECK_STR_EQ(version.href.String(), kEvHref);
	CHECK(version.hash == hash_of(server));
	CHECK_EQ(version.node.node, before);
	CHECK_STATUS(CalPimStore::ReadEventVersion(ref_of(path), NULL),
		B_BAD_VALUE);

	CalICalComponent edited = calendar_of("Lunch at one",
		"LOCATION:Canteen\r\n");
	std::string editedText = written_text(edited);
	CHECK(!editedText.empty());
	CalPimWritten written;
	BString error;
	CHECK_STATUS(CalPimStore::SaveEventEdit(ref_of(path), version, edited,
		"Work", &written, &error), B_OK);
	CHECK(error.IsEmpty());

	// The same name and type, a new node, the content byte for byte (the
	// unknown property included).
	CHECK_EQ(path_of(written.ref), path);
	CHECK(inode_of(path) != before);
	CHECK_EQ(written.node.node, inode_of(path));
	CHECK_EQ(type_of(path), std::string(CAL_EVENT_TYPE));
	std::string content;
	CHECK(read_text_file(path, &content));
	CHECK_EQ(content, editedText);
	CHECK(content.find("X-EM-TEST;X-P=1:keep me\r\n") != std::string::npos);

	std::map<std::string, AttrValue> attributes;
	CHECK(read_attributes(path, &attributes));
	// The sync identity and the base hash as they were; dirty; no error.
	CHECK_EQ(attr_text(attributes, CAL_ATTR_PIM_ACCOUNT),
		std::string(kEvAccount));
	CHECK_EQ(attr_text(attributes, CAL_ATTR_PIM_HREF), std::string(kEvHref));
	CHECK_EQ(attr_text(attributes, CAL_ATTR_PIM_ETAG), std::string(kEvEtag));
	CHECK_EQ(attr_number(attributes, CAL_ATTR_PIM_MODIFIED), kEvNoon);
	CHECK_EQ(attr_number(attributes, CAL_ATTR_PIM_SYNTHESISED), (int64)1);
	CHECK_EQ(attr_text(attributes, CAL_ATTR_PIM_HASH),
		std::string(hash_of(server).String()));
	CHECK_EQ(attr_number(attributes, CAL_ATTR_PIM_DIRTY), (int64)1);
	CHECK(!has_attr(attributes, CAL_ATTR_PIM_ERROR));
	CHECK(!has_attr(attributes, CAL_ATTR_PIM_READONLY));
	// CAL:*: derived from the new content, CAL:last_modified kept.
	CHECK_EQ(attr_text(attributes, "CAL:summary"),
		std::string("Lunch at one"));
	CHECK_EQ(attr_text(attributes, "CAL:location"), std::string("Canteen"));
	CHECK_EQ(attr_text(attributes, "CAL:calendar"), std::string("Work"));
	CHECK_EQ(attr_text(attributes, "CAL:uid"), std::string("uid-ev-1"));
	CHECK_EQ(attr_number(attributes, "CAL:start"), kEvNoon);
	CHECK_EQ(attr_number(attributes, "CAL:end"), kEvNoon + 3600);
	CHECK_EQ(attr_number(attributes, "CAL:last_modified"), kEvLastModified);
	// The user's and Tracker's attributes survive.
	CHECK_EQ(attr_text(attributes, "META:x"), std::string("fax"));
	CHECK(has_attr(attributes, kEvTracker));
	CHECK_EQ(attributes[kEvTracker].type, (type_code)B_RAW_TYPE);
	CHECK_EQ(attributes[kEvTracker].data, std::string("\1\2\3\4"));
	// One event file, no temporary.
	CHECK_EQ(entries_of(dir).size(), (size_t)1);

	// What the daemon's next scan reads: the dirty mark, the href and
	// etag, the base hash and a content off it, a new node.
	CHECK_EQ(attr_text(attributes, CAL_ATTR_PIM_HREF), std::string(kEvHref));
	CHECK_EQ(attr_text(attributes, CAL_ATTR_PIM_ETAG), std::string(kEvEtag));
	CHECK_EQ(attr_text(attributes, CAL_ATTR_PIM_HASH),
		std::string(hash_of(server).String()));
	CHECK(hash_of(editedText) != hash_of(server));
	int32 dirtyMark = 0;
	CHECK(read_int32_attr(path, CAL_ATTR_PIM_DIRTY, &dirtyMark));
	CHECK_EQ(dirtyMark, (int32)1);
	remove_scratch("pim-event-edit");
}


// Why SaveEventEdit exists: WriteEvent with replace writes exactly the
// sync attributes it is given. A caller that knows only the account (an
// empty one is no valid temporary tag) drops the identity, so the daemon's
// scan would upload the edit as a new event and the server's one would
// look deleted (a duplicate).
TEST(EventEditPlainWriteEventLosesIdentity)
{
	std::string dir = reset_scratch("pim-event-naive");
	std::string path = store_synced_event(dir, kEvName, "Lunch");
	CHECK(!path.empty());
	std::string server = written_text(calendar_of("Lunch"));
	ino_t node = inode_of(path);

	CalPimWritten written;
	BString error;
	CHECK_STATUS(CalPimStore::WriteEvent(dir.c_str(), kEvName, true,
		calendar_of("Lunch at one"), kEvCalendar, CalPimSyncAttributes(),
		&written, &error), B_BAD_VALUE);
	CHECK(untouched(path, node, server));

	CalPimSyncAttributes naive;
	naive.account = kEvAccount;
	CHECK_STATUS(CalPimStore::WriteEvent(dir.c_str(), kEvName, true,
		calendar_of("Lunch at one"), kEvCalendar, naive, &written, &error),
		B_OK);
	std::map<std::string, AttrValue> attributes;
	CHECK(read_attributes(path, &attributes));
	CHECK(!has_attr(attributes, CAL_ATTR_PIM_HREF));
	CHECK(!has_attr(attributes, CAL_ATTR_PIM_ETAG));
	CHECK(!has_attr(attributes, CAL_ATTR_PIM_MODIFIED));
	CHECK(!has_attr(attributes, CAL_ATTR_PIM_DIRTY));
	CHECK(!has_attr(attributes, "CAL:last_modified"));
	// The base hash is gone too.
	CHECK(!has_attr(attributes, CAL_ATTR_PIM_HASH));
	remove_scratch("pim-event-naive");
}


TEST(EventEditDirtyRule)
{
	std::string dir = reset_scratch("pim-event-dirty");
	std::string path = store_synced_event(dir, kEvName, "Lunch");
	CHECK(!path.empty());
	std::string server = written_text(calendar_of("Lunch"));

	CalPimEventVersion version;
	CalPimWritten written;
	CHECK_STATUS(CalPimStore::ReadEventVersion(ref_of(path), &version), B_OK);
	CHECK_STATUS(CalPimStore::SaveEventEdit(ref_of(path), version,
		calendar_of("Dinner"), kEvCalendar, &written, NULL), B_OK);
	int32 dirty = 0;
	CHECK(read_int32_attr(path, CAL_ATTR_PIM_DIRTY, &dirty));
	CHECK_EQ(dirty, (int32)1);

	// Restored to the uploaded version: still dirty (no content hash is
	// computed to tell), the base hash kept.
	CHECK_STATUS(CalPimStore::ReadEventVersion(ref_of(path), &version), B_OK);
	CHECK_STATUS(CalPimStore::SaveEventEdit(ref_of(path), version,
		calendar_of("Lunch"), kEvCalendar, &written, NULL), B_OK);
	CHECK(read_int32_attr(path, CAL_ATTR_PIM_DIRTY, &dirty));
	CHECK_EQ(dirty, (int32)1);
	std::string hash;
	CHECK(read_string_attr(path, CAL_ATTR_PIM_HASH, &hash));
	CHECK_EQ(hash, std::string(hash_of(server).String()));

	// The same with a PIM:error: the error goes, the mark stays (the
	// failed version must be pushed again).
	{
		BNode node(path.c_str());
		BString text("push failed");
		CHECK_STATUS(node.WriteAttrString(CAL_ATTR_PIM_ERROR, &text), B_OK);
	}
	CHECK_STATUS(CalPimStore::ReadEventVersion(ref_of(path), &version), B_OK);
	CHECK_STATUS(CalPimStore::SaveEventEdit(ref_of(path), version,
		calendar_of("Lunch"), kEvCalendar, &written, NULL), B_OK);
	CHECK(read_int32_attr(path, CAL_ATTR_PIM_DIRTY, &dirty));
	CHECK_EQ(dirty, (int32)1);
	std::string value;
	CHECK(!read_string_attr(path, CAL_ATTR_PIM_ERROR, &value));

	// An event never uploaded (stamped, no href) stays dirty, whatever its
	// content.
	CalPimWritten created;
	CHECK_STATUS(CalPimStore::CreateLocalEvent(dir.c_str(), kEvAccount,
		calendar_of("Draft"), kEvCalendar, &created, NULL), B_OK);
	std::string draft = path_of(created.ref);
	CHECK_STATUS(CalPimStore::ReadEventVersion(created.ref, &version), B_OK);
	CHECK(version.href.IsEmpty() && version.hash.IsEmpty());
	CHECK_STATUS(CalPimStore::SaveEventEdit(created.ref, version,
		calendar_of("Draft"), kEvCalendar, &written, NULL), B_OK);
	CHECK(read_int32_attr(draft, CAL_ATTR_PIM_DIRTY, &dirty));
	CHECK_EQ(dirty, (int32)1);
	CHECK(read_string_attr(draft, CAL_ATTR_PIM_ACCOUNT, &value));
	CHECK_EQ(value, std::string(kEvAccount));
	CHECK(!read_string_attr(draft, CAL_ATTR_PIM_HREF, &value));
	CHECK(!read_string_attr(draft, CAL_ATTR_PIM_HASH, &value));
	remove_scratch("pim-event-dirty");
}


TEST(EventEditStaleVersionRefused)
{
	std::string dir = reset_scratch("pim-event-stale");
	std::string path = store_synced_event(dir, kEvName, "Lunch");
	CHECK(!path.empty());
	CalPimEventVersion loaded;
	CHECK_STATUS(CalPimStore::ReadEventVersion(ref_of(path), &loaded), B_OK);
	CalPimWritten written;
	BString error;

	// A pull replaced the file with the server's next version (the same
	// href, a new hash and node): refused, the pulled file untouched.
	CHECK(!store_synced_event(dir, "pulled.ics", "Lunch moved").empty());
	CHECK_STATUS(BEntry((dir + "/pulled.ics").c_str()).Rename(path.c_str(),
		true), B_OK);
	std::string pulled = written_text(calendar_of("Lunch moved"));
	ino_t node = inode_of(path);
	CHECK_STATUS(CalPimStore::SaveEventEdit(ref_of(path), loaded,
		calendar_of("Mine"), kEvCalendar, &written, &error),
		B_MISMATCHED_VALUES);
	CHECK(untouched(path, node, pulled));

	// Only the hash differs, only the href differs, only the node differs.
	CalPimEventVersion current;
	CHECK_STATUS(CalPimStore::ReadEventVersion(ref_of(path), &current), B_OK);
	CalPimEventVersion stale(current);
	stale.hash = loaded.hash;
	CHECK(stale.hash != current.hash);
	CHECK_STATUS(CalPimStore::SaveEventEdit(ref_of(path), stale,
		calendar_of("Mine"), kEvCalendar, &written, &error),
		B_MISMATCHED_VALUES);
	stale = current;
	stale.href = "AAMkAGOther=";
	CHECK_STATUS(CalPimStore::SaveEventEdit(ref_of(path), stale,
		calendar_of("Mine"), kEvCalendar, &written, &error),
		B_MISMATCHED_VALUES);
	stale = current;
	stale.node.node = current.node.node + 1;
	CHECK_STATUS(CalPimStore::SaveEventEdit(ref_of(path), stale,
		calendar_of("Mine"), kEvCalendar, &written, &error),
		B_MISMATCHED_VALUES);
	CHECK(untouched(path, node, pulled));
	CHECK_EQ(entries_of(dir).size(), (size_t)1);

	// The file is gone.
	entry_ref gone = ref_of(path);
	CHECK_STATUS(BEntry(path.c_str()).Remove(), B_OK);
	CHECK(CalPimStore::ReadEventVersion(gone, &current) != B_OK);
	CHECK(CalPimStore::SaveEventEdit(gone, loaded, calendar_of("Mine"),
		kEvCalendar, &written, &error) != B_OK);
	CHECK(entries_of(dir).empty());
	remove_scratch("pim-event-stale");
}


TEST(EventEditRefusals)
{
	std::string dir = reset_scratch("pim-event-refused");
	CalPimWritten written;
	BString error;

	// A series master as the pull writes it (PIM:readonly = 1).
	std::string series = store_synced_event(dir, "2026-11-10 Weekly.ics",
		"Weekly", true, "RRULE:FREQ=WEEKLY\r\n");
	CHECK(!series.empty());
	std::string seriesText = written_text(calendar_of("Weekly",
		"RRULE:FREQ=WEEKLY\r\n"));
	ino_t seriesNode = inode_of(series);
	CalPimEventVersion version;
	CHECK_STATUS(CalPimStore::ReadEventVersion(ref_of(series), &version),
		B_OK);
	CHECK_STATUS(CalPimStore::SaveEventEdit(ref_of(series), version,
		calendar_of("Weekly changed", "RRULE:FREQ=WEEKLY\r\n"), kEvCalendar,
		&written, &error), B_NOT_ALLOWED);
	CHECK(untouched(series, seriesNode, seriesText));
	remove_scratch("pim-event-refused");

	dir = reset_scratch("pim-event-refused");
	std::string path = store_synced_event(dir, kEvName, "Lunch");
	CHECK(!path.empty());
	std::string server = written_text(calendar_of("Lunch"));
	ino_t node = inode_of(path);
	CHECK_STATUS(CalPimStore::ReadEventVersion(ref_of(path), &version), B_OK);

	// Derive refuses an end before the start: its text, nothing written.
	CalICalComponent backwards;
	CHECK(parse_event("BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
		"PRODID:-//EmTest//EN\r\nBEGIN:VEVENT\r\nUID:uid-ev-1\r\n"
		"SUMMARY:Lunch\r\nDTSTART:20261110T130000Z\r\n"
		"DTEND:20261110T120000Z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n",
		&backwards));
	error = "";
	CHECK_STATUS(CalPimStore::SaveEventEdit(ref_of(path), version, backwards,
		kEvCalendar, &written, &error), B_BAD_DATA);
	CHECK(!error.IsEmpty());
	CHECK(untouched(path, node, server));

	// Write refuses a property name that is not a token.
	CalICalComponent badName = calendar_of("Lunch");
	CHECK(!badName.Components().empty());
	badName.Components()[0].AddProperty(CalICalProperty("BAD NAME", "x"));
	error = "";
	CHECK_STATUS(CalPimStore::SaveEventEdit(ref_of(path), version, badName,
		kEvCalendar, &written, &error), B_BAD_VALUE);
	CHECK(!error.IsEmpty());
	CHECK(untouched(path, node, server));

	// Content over kCalMaxFileBytes.
	CalICalComponent large = calendar_of("Lunch");
	CHECK(!large.Components().empty());
	std::string big(kCalMaxFileBytes, 'a');
	large.Components()[0].AddProperty(CalICalProperty("X-BIG", big.c_str()));
	CHECK_STATUS(CalPimStore::SaveEventEdit(ref_of(path), version, large,
		kEvCalendar, &written, &error), B_BUFFER_OVERFLOW);
	CHECK(untouched(path, node, server));
	CHECK_EQ(entries_of(dir).size(), (size_t)1);
	remove_scratch("pim-event-refused");
}


// An event of a local calendar (no PIM:account, no PIM:href) gets no
// PIM:* attribute from an edit; its other attributes survive.
TEST(EventEditWithoutIdentity)
{
	std::string dir = reset_scratch("pim-event-local");
	CalPimWritten created;
	CHECK_STATUS(CalPimStore::CreateLocalEvent(dir.c_str(), "",
		calendar_of("Dentist"), kEvCalendar, &created, NULL), B_OK);
	std::string path = path_of(created.ref);
	BString user("fax");
	{
		BNode node(path.c_str());
		CHECK_STATUS(node.WriteAttrString("META:x", &user), B_OK);
	}
	CalPimEventVersion version;
	CHECK_STATUS(CalPimStore::ReadEventVersion(created.ref, &version), B_OK);
	CHECK(version.href.IsEmpty() && version.hash.IsEmpty());

	CalPimWritten written;
	CHECK_STATUS(CalPimStore::SaveEventEdit(created.ref, version,
		calendar_of("Dentist at nine"), kEvCalendar, &written, NULL), B_OK);
	CHECK_EQ(path_of(written.ref), path);
	std::map<std::string, AttrValue> attributes;
	CHECK(read_attributes(path, &attributes));
	CHECK_EQ(count_pim(attributes), (int32)0);
	CHECK_EQ(attr_text(attributes, "CAL:summary"),
		std::string("Dentist at nine"));
	CHECK_EQ(attr_text(attributes, "META:x"), std::string("fax"));
	CHECK_EQ(type_of(path), std::string(CAL_EVENT_TYPE));
	// The temporary was tagged "local".
	CHECK_EQ(entries_of(dir).size(), (size_t)1);
	remove_scratch("pim-event-local");
}


TEST(EventEditCrashAtEveryBoundary)
{
	EventFaultGuard guard;
	std::string server = written_text(calendar_of("Lunch"));
	std::string edited = written_text(calendar_of("Lunch at one"));
	for (int32 fault = CalPimStore::FAULT_AFTER_CREATE;
			fault < CalPimStore::FAULT_COUNT; fault++) {
		bool renamed = fault == CalPimStore::FAULT_AFTER_RENAME;
		std::string dir = reset_scratch("pim-event-edit-crash");
		std::string path = store_synced_event(dir, kEvName, "Lunch");
		CHECK(!path.empty());
		ino_t node = inode_of(path);
		CalPimEventVersion version;
		CHECK_STATUS(CalPimStore::ReadEventVersion(ref_of(path), &version),
			B_OK);

		CalPimWritten written;
		CalPimStore::SetWriteFaultForTesting(fault);
		CHECK_STATUS(CalPimStore::SaveEventEdit(ref_of(path), version,
			calendar_of("Lunch at one"), kEvCalendar, &written, NULL),
			B_INTERRUPTED);
		if (renamed) {
			std::string content;
			CHECK(read_text_file(path, &content));
			CHECK_EQ(content, edited);
			std::map<std::string, AttrValue> attributes;
			CHECK(read_attributes(path, &attributes));
			CHECK_EQ(attr_text(attributes, CAL_ATTR_PIM_HREF),
				std::string(kEvHref));
			CHECK_EQ(attr_text(attributes, CAL_ATTR_PIM_HASH),
				std::string(hash_of(server).String()));
			CHECK_EQ(attr_number(attributes, CAL_ATTR_PIM_DIRTY), (int64)1);
			CHECK_EQ(attr_number(attributes, "CAL:last_modified"),
				kEvLastModified);
		} else
			CHECK(untouched(path, node, server));
		CHECK_EQ(CalPimStore::RemoveStaleTemporaries(dir.c_str(),
			kEvAccount), renamed ? (int32)0 : (int32)1);
		CHECK_EQ(entries_of(dir).size(), (size_t)1);
	}
	remove_scratch("pim-event-edit-crash");
}


TEST(EventCreateLocal)
{
	std::string dir = reset_scratch("pim-event-create");
	CalPimWritten written;
	BString error;
	CalICalComponent lunch = calendar_of("Lunch");
	CHECK_STATUS(CalPimStore::CreateLocalEvent(dir.c_str(), kEvAccount, lunch,
		kEvCalendar, &written, &error), B_OK);
	std::string first = path_of(written.ref);
	CHECK_EQ(first, dir + "/" + kEvName);
	CHECK_EQ(written.node.node, inode_of(first));
	CHECK_EQ(type_of(first), std::string(CAL_EVENT_TYPE));
	std::string content;
	CHECK(read_text_file(first, &content));
	CHECK_EQ(content, written_text(lunch));

	std::map<std::string, AttrValue> attributes;
	CHECK(read_attributes(first, &attributes));
	CHECK_EQ(attr_text(attributes, "CAL:summary"), std::string("Lunch"));
	CHECK_EQ(attr_text(attributes, "CAL:calendar"),
		std::string(kEvCalendar));
	CHECK_EQ(attr_number(attributes, "CAL:start"), kEvNoon);
	CHECK_EQ(attr_text(attributes, CAL_ATTR_PIM_ACCOUNT),
		std::string(kEvAccount));
	CHECK_EQ(attr_number(attributes, CAL_ATTR_PIM_DIRTY), (int64)1);
	CHECK_EQ(count_pim(attributes), (int32)2);

	// The same start and summary again: the " (2)" rule.
	CHECK_STATUS(CalPimStore::CreateLocalEvent(dir.c_str(), kEvAccount, lunch,
		kEvCalendar, &written, &error), B_OK);
	CHECK_EQ(path_of(written.ref), dir + "/2026-11-10 Lunch (2).ics");

	// Without an account: no PIM:* at all.
	CHECK_STATUS(CalPimStore::CreateLocalEvent(dir.c_str(), NULL,
		calendar_of("Unstamped"), kEvCalendar, &written, &error), B_OK);
	std::string unstamped = path_of(written.ref);
	CHECK_EQ(unstamped, dir + "/2026-11-10 Unstamped.ics");
	CHECK(read_attributes(unstamped, &attributes));
	CHECK_EQ(count_pim(attributes), (int32)0);
	CHECK_EQ(attr_text(attributes, "CAL:summary"), std::string("Unstamped"));

	// Refusals write nothing.
	size_t files = entries_of(dir).size();
	CHECK_EQ(files, (size_t)3);
	CHECK_STATUS(CalPimStore::CreateLocalEvent((dir + "/missing").c_str(),
		kEvAccount, lunch, kEvCalendar, &written, &error), B_BAD_VALUE);
	CHECK_STATUS(CalPimStore::CreateLocalEvent(NULL, kEvAccount, lunch,
		kEvCalendar, &written, &error), B_BAD_VALUE);
	CHECK_STATUS(CalPimStore::CreateLocalEvent(first.c_str(), kEvAccount,
		lunch, kEvCalendar, &written, &error), B_BAD_VALUE);
	CHECK_STATUS(CalPimStore::CreateLocalEvent(dir.c_str(), "bad/account",
		lunch, kEvCalendar, &written, &error), B_BAD_VALUE);
	CalICalComponent noStart;
	CHECK(parse_event("BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
		"PRODID:-//EmTest//EN\r\nBEGIN:VEVENT\r\nUID:uid-ev-2\r\n"
		"SUMMARY:Nothing\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n", &noStart));
	error = "";
	CHECK_STATUS(CalPimStore::CreateLocalEvent(dir.c_str(), kEvAccount,
		noStart, kEvCalendar, &written, &error), B_BAD_VALUE);
	CHECK(!error.IsEmpty());
	CalICalComponent large = calendar_of("Large");
	CHECK(!large.Components().empty());
	std::string big(kCalMaxFileBytes, 'a');
	large.Components()[0].AddProperty(CalICalProperty("X-BIG", big.c_str()));
	CHECK_STATUS(CalPimStore::CreateLocalEvent(dir.c_str(), kEvAccount, large,
		kEvCalendar, &written, &error), B_BUFFER_OVERFLOW);
	CHECK_EQ(entries_of(dir).size(), files);

	// What the daemon's scan takes as creates: no href on any of them.
	std::vector<std::string> names = entries_of(dir);
	for (size_t i = 0; i < names.size(); i++) {
		std::map<std::string, AttrValue> attributes;
		CHECK(read_attributes(dir + "/" + names[i], &attributes));
		CHECK(!has_attr(attributes, CAL_ATTR_PIM_HREF));
	}
	remove_scratch("pim-event-create");
}
