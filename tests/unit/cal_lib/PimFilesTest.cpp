/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalPimStore, the event subset of the Enhanced Mail kit's PimFilesTest
// (sections 3.4 and 3.10 of the kit's docs/design/phase5.md): names and
// clash suffixes, the atomic write with attributes and a crash at every
// boundary, attribute carry-over and stale removal, the indexed-string cap,
// attribute changes and the Trash. Everything lives in the build tree's
// scratch (a BFS volume on the box); the Trash used is a scratch
// directory, never the user's.


#include <HaikuCalendar/PimFiles.h>

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <TypeConstants.h>

#include <HaikuCalendar/ICalendar.h>
#include <HaikuCalendar/PimTypes.h>

#include "../../support/ScratchUtil.h"
#include "UnitTest.h"


static const char* const kAccount = "em-00000000cafe";
static const char* const kOther = "em-00000000beef";
static const int64 kNoon = 1794312000;	// 2026-11-10T12:00:00Z


namespace {


struct FaultGuard {
	~FaultGuard()
	{
		CalPimStore::SetWriteFaultForTesting(CalPimStore::FAULT_NONE);
	}
};


std::string
ics_text(const char* uid, const char* summary, const char* extra = "")
{
	std::string text = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
		"PRODID:-//EmTest//EN\r\nBEGIN:VEVENT\r\n";
	text += std::string("UID:") + uid + "\r\n";
	text += std::string("SUMMARY:") + summary + "\r\n";
	text += "DTSTART:20261110T120000Z\r\nDTEND:20261110T130000Z\r\n";
	text += extra;
	text += "END:VEVENT\r\nEND:VCALENDAR\r\n";
	return text;
}


bool
parse_ics(const std::string& text, CalICalComponent* calendar)
{
	BString error;
	return CalICalendar::Parse(text.data(), text.size(), calendar, &error)
		== B_OK;
}


CalPimSyncAttributes
sync_for(const char* href, const char* etag)
{
	CalPimSyncAttributes sync;
	sync.account = kAccount;
	if (href != NULL)
		sync.href = href;
	if (etag != NULL)
		sync.etag = etag;
	sync.synthesised = true;
	sync.hasModified = true;
	sync.modified = kNoon;
	return sync;
}


std::string
store_event(const std::string& dir, const char* name, const char* href,
	const char* summary = "Lunch", const char* extra = "")
{
	CalICalComponent calendar;
	if (!parse_ics(ics_text(href != NULL ? href : "uid-x", summary, extra),
			&calendar))
		return "";
	CalPimWritten written;
	BString error;
	if (CalPimStore::WriteEvent(dir.c_str(), name, false, calendar,
			"Calendar", sync_for(href, "ek-1"), &written, &error) != B_OK) {
		printf("    WriteEvent: %s\n", error.String());
		return "";
	}
	return path_of(written.ref);
}


std::string
attr_string(const std::map<std::string, AttrValue>& attributes,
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


bool
write_string_attr(const std::string& path, const char* name,
	const char* value)
{
	BNode node(path.c_str());
	BString text(value);
	return node.InitCheck() == B_OK
		&& node.WriteAttrString(name, &text) == B_OK;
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


int
count_temporaries(const std::string& dir)
{
	BDirectory directory(dir.c_str());
	BEntry entry;
	int count = 0;
	while (directory.GetNextEntry(&entry) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		if (entry.GetName(name) == B_OK
			&& strncmp(name, ".em-pim-tmp-", 12) == 0)
			count++;
	}
	return count;
}


// A string attribute of a file; "(absent)" if it has none.
std::string
attr_value_string(const std::string& path, const char* name)
{
	BNode node(path.c_str());
	BString value;
	if (node.InitCheck() != B_OK || node.ReadAttrString(name, &value) != B_OK)
		return "(absent)";
	return value.String();
}


}	// namespace


// #pragma mark - names


TEST(PimNamesSanitiseAndFallbacks)
{
	CHECK_STR_EQ(CalPimStore::SanitiseName("a/b\x01" "c\x7f", "F").String(),
		"a_b_c_");
	CHECK_STR_EQ(CalPimStore::SanitiseName("  .hidden  ", "F").String(),
		"_hidden");
	CHECK_STR_EQ(CalPimStore::SanitiseName("", "Fallback").String(),
		"Fallback");
	CHECK_STR_EQ(CalPimStore::SanitiseName("   ", "Fallback").String(),
		"Fallback");
	CHECK_STR_EQ(CalPimStore::SanitiseName(NULL, "Fallback").String(),
		"Fallback");
	CHECK_STR_EQ(CalPimStore::SanitiseName("caf\xc3\xa9", "F").String(),
		"caf\xc3\xa9");
	// Invalid UTF-8: a stray continuation, a truncated sequence, an
	// overlong form, a surrogate.
	CHECK_STR_EQ(CalPimStore::SanitiseName("a\x80" "b", "F").String(), "a_b");
	CHECK_STR_EQ(CalPimStore::SanitiseName("a\xe2\x82", "F").String(), "a__");
	CHECK_STR_EQ(CalPimStore::SanitiseName("\xc0\xaf", "F").String(), "__");
	CHECK_STR_EQ(CalPimStore::SanitiseName("\xed\xa0\x80", "F").String(),
		"___");

	// Cut to 200 bytes at a character boundary.
	std::string longName;
	for (int i = 0; i < 150; i++)
		longName += "\xc3\xa9";
	BString cut = CalPimStore::SanitiseName(longName.c_str(), "F");
	CHECK_EQ(cut.Length(), (int32)200);
	cut = CalPimStore::SanitiseName(("x" + longName).c_str(), "F");
	CHECK_EQ(cut.Length(), (int32)199);

	CHECK_STR_EQ(CalPimStore::EventFileName(kNoon, "Lunch").String(),
		"2026-11-10 Lunch.ics");
	CHECK_STR_EQ(CalPimStore::EventFileName(kNoon + 43199, "").String(),
		"2026-11-10 Event.ics");
	CHECK_STR_EQ(CalPimStore::EventFileName(kNoon + 43200, "x/y").String(),
		"2026-11-11 x_y.ics");
	BString eventName = CalPimStore::EventFileName(kNoon, longName.c_str());
	CHECK(eventName.Length() <= 200);
	CHECK(eventName.EndsWith(".ics"));

	CHECK_EQ(CalPimStore::ContentHash("abc", 3),
		BString("ba7816bf8f01cfea414140de5dae2223"
			"b00361a396177a9cb410ff61f20015ad"));
}


TEST(PimNamesUniqueSuffixes)
{
	std::string dir = reset_scratch("pim-names");
	BString name;
	CHECK_STATUS(CalPimStore::UniqueName(dir.c_str(), "Ann", "", NULL, &name),
		B_OK);
	CHECK_STR_EQ(name.String(), "Ann");
	CHECK(write_file(dir + "/Ann", "x"));
	CHECK_STATUS(CalPimStore::UniqueName(dir.c_str(), "Ann", "", NULL, &name),
		B_OK);
	CHECK_STR_EQ(name.String(), "Ann (2)");
	CHECK(write_file(dir + "/Ann (2)", "x"));
	std::set<BString> reserved;
	reserved.insert("Ann (3)");
	CHECK_STATUS(CalPimStore::UniqueName(dir.c_str(), "Ann", "", &reserved,
		&name), B_OK);
	CHECK_STR_EQ(name.String(), "Ann (4)");

	CHECK(write_file(dir + "/2026-11-10 Lunch.ics", "x"));
	CHECK_STATUS(CalPimStore::UniqueName(dir.c_str(), "2026-11-10 Lunch",
		".ics", NULL, &name), B_OK);
	CHECK_STR_EQ(name.String(), "2026-11-10 Lunch (2).ics");

	// The stem is cut so that the whole name with its suffix fits.
	std::string stem(250, 's');
	CHECK_STATUS(CalPimStore::UniqueName(dir.c_str(), stem.c_str(), ".ics",
		NULL, &name), B_OK);
	CHECK_EQ(name.Length(), (int32)200);
	CHECK(write_file(dir + "/" + name.String(), "x"));
	CHECK_STATUS(CalPimStore::UniqueName(dir.c_str(), stem.c_str(), ".ics",
		NULL, &name), B_OK);
	CHECK_EQ(name.Length(), (int32)200);
	CHECK(name.EndsWith(" (2).ics"));

	CHECK_STATUS(CalPimStore::UniqueName(dir.c_str(), "", "", NULL, &name),
		B_BAD_VALUE);
	CHECK_STATUS(CalPimStore::UniqueName(dir.c_str(), "a", "/x", NULL, &name),
		B_BAD_VALUE);

	// The collection attributes of a calendar directory.
	std::string calendar = dir + "/Calendar";
	CHECK_STATUS(create_directory(calendar.c_str(), 0755), B_OK);
	CHECK_STATUS(CalPimStore::SetCollectionAttributes(calendar.c_str(),
		"cal-2", kNoon), B_OK);
	CHECK_EQ(attr_value_string(calendar, CAL_ATTR_PIM_COLLECTION_HREF),
		std::string("cal-2"));
	{
		BNode node(calendar.c_str());
		int64 lastSync = 0;
		CHECK(node.ReadAttr(CAL_ATTR_PIM_LAST_SYNC, B_INT64_TYPE, 0,
			&lastSync, sizeof(lastSync)) == (ssize_t)sizeof(lastSync));
		CHECK_EQ(lastSync, kNoon);
	}
	CHECK_STATUS(CalPimStore::SetCollectionAttributes(calendar.c_str(), "",
		kNoon), B_BAD_VALUE);
	remove_scratch("pim-names");
}


// #pragma mark - writing


TEST(PimWriteReplaceCarriesForeignAttributes)
{
	std::string dir = reset_scratch("pim-write-replace");
	// An event rewrite drops the stale CAL:* names, the PIM:* sync
	// attributes not written again, and keeps the rest.
	std::string events = dir + "/events";
	CHECK_STATUS(create_directory(events.c_str(), 0755), B_OK);
	std::string event = store_event(events, "2026-11-10 Lunch.ics", "e-1",
		"Lunch", "LOCATION:Cafe\r\n");
	CHECK(!event.empty());
	CHECK(write_string_attr(event, "user:tag", "mine"));
	CHECK(write_string_attr(event, CAL_ATTR_PIM_ERROR, "an old push error"));
	{
		BNode node(event.c_str());
		int32 one = 1;
		CHECK(node.WriteAttr(CAL_ATTR_PIM_DIRTY, B_INT32_TYPE, 0, &one,
			sizeof(one)) == (ssize_t)sizeof(one));
	}
	ino_t before = inode_of(event);
	CalICalComponent calendar;
	CHECK(parse_ics(ics_text("e-1", "Lunch moved"), &calendar));
	CalPimWritten written;
	BString error;
	CHECK_STATUS(CalPimStore::WriteEvent(events.c_str(),
		"2026-11-10 Lunch.ics", true, calendar, "Calendar",
		sync_for("e-1", "ek-2"), &written, &error), B_OK);
	CHECK_EQ(path_of(written.ref), event);
	CHECK(inode_of(event) != before);
	CHECK_EQ(written.node.node, inode_of(event));
	std::map<std::string, AttrValue> attributes;
	CHECK(read_attributes(event, &attributes));
	CHECK_EQ(attr_string(attributes, "CAL:summary"),
		std::string("Lunch moved"));
	CHECK_EQ(attr_string(attributes, "CAL:location"), std::string("(absent)"));
	CHECK_EQ(attr_string(attributes, "user:tag"), std::string("mine"));
	CHECK_EQ(attr_string(attributes, "CAL:calendar"), std::string("Calendar"));
	CHECK_EQ(attr_string(attributes, CAL_ATTR_PIM_ETAG), std::string("ek-2"));
	CHECK(attributes.find(CAL_ATTR_PIM_DIRTY) == attributes.end());
	CHECK(attributes.find(CAL_ATTR_PIM_ERROR) == attributes.end());
	CHECK(attributes.find("CAL:start") != attributes.end());
	CHECK_EQ(attributes["CAL:start"].type, (type_code)B_INT64_TYPE);
	int64 start = 0;
	memcpy(&start, attributes["CAL:start"].data.data(), sizeof(start));
	CHECK_EQ(start, kNoon);
	CHECK_EQ(type_of(event), std::string(CAL_EVENT_TYPE));
	std::string content;
	CHECK(read_text_file(event, &content));
	CHECK_EQ(attr_string(attributes, CAL_ATTR_PIM_HASH),
		std::string(CalPimStore::ContentHash(content.data(), content.size())
			.String()));

	// The same name again without replace.
	CHECK_STATUS(CalPimStore::WriteEvent(events.c_str(),
		"2026-11-10 Lunch.ics", false, calendar, "Calendar",
		sync_for("e-1", "ek-2"), &written, &error), B_FILE_EXISTS);
	remove_scratch("pim-write-replace");
}


TEST(PimWriteCrashAtEveryBoundary)
{
	FaultGuard guard;
	for (int32 fault = CalPimStore::FAULT_AFTER_CREATE;
			fault < CalPimStore::FAULT_COUNT; fault++) {
		bool renamed = fault == CalPimStore::FAULT_AFTER_RENAME;
		std::string dir = reset_scratch("pim-write-crash");
		CalICalComponent calendar;
		CHECK(parse_ics(ics_text("e-1", "Lunch"), &calendar));

		// A create interrupted: no file of that name, or the whole one.
		CalPimStore::SetWriteFaultForTesting(fault);
		CalPimWritten written;
		BString error;
		CHECK_STATUS(CalPimStore::WriteEvent(dir.c_str(), "a.ics", false,
			calendar, "Calendar", sync_for("e-1", "ek-1"), &written, &error),
			B_INTERRUPTED);
		CHECK_EQ(path_exists(dir + "/a.ics"), renamed);
		CHECK_EQ(count_temporaries(dir), renamed ? 0 : 1);
		if (renamed) {
			std::map<std::string, AttrValue> attributes;
			CHECK(read_attributes(dir + "/a.ics", &attributes));
			CHECK_EQ(attr_string(attributes, CAL_ATTR_PIM_HREF),
				std::string("e-1"));
			CHECK_EQ(attr_string(attributes, "CAL:summary"),
				std::string("Lunch"));
		}

		// Another account's temporary is not ours to remove.
		CHECK(write_file(dir + "/.em-pim-tmp-" + kOther + "-1", "x"));
		CHECK_EQ(CalPimStore::RemoveStaleTemporaries(dir.c_str(), kAccount),
			renamed ? (int32)0 : (int32)1);
		CHECK_EQ(count_temporaries(dir), 1);
		CHECK(path_exists(dir + "/.em-pim-tmp-" + kOther + "-1"));

		// A replace interrupted: the old version with its attributes, or
		// the new one.
		std::string path = store_event(dir, "b.ics", "e-2", "Dinner");
		CHECK(!path.empty());
		CHECK(write_string_attr(path, "user:tag", "tag"));
		std::string oldContent;
		CHECK(read_text_file(path, &oldContent));
		CalICalComponent newer;
		CHECK(parse_ics(ics_text("e-2", "Supper"), &newer));
		std::string newContent;
		{
			BString text;
			CHECK_STATUS(CalICalendar::Write(newer, &text, &error), B_OK);
			newContent = text.String();
		}
		CalPimStore::SetWriteFaultForTesting(fault);
		CHECK_STATUS(CalPimStore::WriteEvent(dir.c_str(), "b.ics", true, newer,
			"Calendar", sync_for("e-2", "ek-2"), &written, &error),
			B_INTERRUPTED);
		std::string content;
		CHECK(read_text_file(path, &content));
		std::map<std::string, AttrValue> attributes;
		CHECK(read_attributes(path, &attributes));
		CHECK_EQ(attr_string(attributes, "user:tag"), std::string("tag"));
		if (renamed) {
			CHECK(content == newContent);
			CHECK_EQ(attr_string(attributes, "CAL:summary"),
				std::string("Supper"));
			CHECK_EQ(attr_string(attributes, CAL_ATTR_PIM_ETAG),
				std::string("ek-2"));
		} else {
			CHECK(content == oldContent);
			CHECK_EQ(attr_string(attributes, "CAL:summary"),
				std::string("Dinner"));
			CHECK_EQ(attr_string(attributes, CAL_ATTR_PIM_ETAG),
				std::string("ek-1"));
		}
		CHECK_EQ(CalPimStore::RemoveStaleTemporaries(dir.c_str(), kAccount),
			renamed ? (int32)0 : (int32)1);

		// The fault fired once: the next write completes.
		CHECK_STATUS(CalPimStore::WriteEvent(dir.c_str(), "b.ics", true, newer,
			"Calendar", sync_for("e-2", "ek-3"), &written, &error), B_OK);
	}
	remove_scratch("pim-write-crash");
}


TEST(PimWriteBadRequestsAndLimits)
{
	std::string dir = reset_scratch("pim-write-limits");
	CalPimFileWrite request;
	request.directory = dir.c_str();
	request.name = "item";
	request.mimeType = CAL_EVENT_TYPE;
	request.content = "text";
	request.tag = kAccount;
	CalPimWritten written;
	CHECK_STATUS(CalPimStore::WriteFile(request, &written), B_OK);

	CalPimFileWrite bad(request);
	bad.name = "a/b";
	CHECK_STATUS(CalPimStore::WriteFile(bad, &written), B_BAD_VALUE);
	bad.name = ".hidden";
	CHECK_STATUS(CalPimStore::WriteFile(bad, &written), B_BAD_VALUE);
	bad.name = "";
	CHECK_STATUS(CalPimStore::WriteFile(bad, &written), B_BAD_VALUE);
	bad = request;
	bad.name = "other";
	bad.mimeType = "";
	CHECK_STATUS(CalPimStore::WriteFile(bad, &written), B_BAD_VALUE);
	bad = request;
	bad.name = "other";
	bad.tag = "../x";
	CHECK_STATUS(CalPimStore::WriteFile(bad, &written), B_BAD_VALUE);
	bad = request;
	bad.name = "other";
	bad.attributes.AddFloat("X:float", 1.5f);
	CHECK_STATUS(CalPimStore::WriteFile(bad, &written), B_BAD_VALUE);
	bad = request;
	bad.name = "other";
	bad.attributes.AddString("X:twice", "a");
	bad.attributes.AddString("X:twice", "b");
	CHECK_STATUS(CalPimStore::WriteFile(bad, &written), B_BAD_VALUE);
	bad = request;
	bad.directory = (dir + "/missing").c_str();
	CHECK_STATUS(CalPimStore::WriteFile(bad, &written), B_ENTRY_NOT_FOUND);
	CHECK(!path_exists(dir + "/other"));

	// Content over 3 MB.
	bad = request;
	bad.name = "big";
	std::string big(kCalMaxFileBytes + 1, 'b');
	bad.content = big.c_str();
	CHECK_STATUS(CalPimStore::WriteFile(bad, &written), B_BUFFER_OVERFLOW);
	std::string fits(kCalMaxFileBytes, 'b');
	bad.content = fits.c_str();
	CHECK_STATUS(CalPimStore::WriteFile(bad, &written), B_OK);

	// Replacing something that is not a regular file.
	CHECK_STATUS(create_directory((dir + "/folder").c_str(), 0755), B_OK);
	bad = request;
	bad.name = "folder";
	bad.replace = true;
	CHECK_STATUS(CalPimStore::WriteFile(bad, &written), B_NOT_ALLOWED);

	// A replaced node whose attributes are over the carry-over limit.
	{
		BNode node((dir + "/item").c_str());
		std::string huge(kCalMaxCarriedBytes + 1, 'h');
		CHECK(node.WriteAttr("user:huge", B_RAW_TYPE, 0, huge.data(),
			huge.size()) == (ssize_t)huge.size());
	}
	bad = request;
	bad.replace = true;
	CHECK_STATUS(CalPimStore::WriteFile(bad, &written), B_BUFFER_OVERFLOW);
	CHECK_EQ(count_temporaries(dir), 0);
	remove_scratch("pim-write-limits");
}


TEST(PimWriteCapsIndexedStrings)
{
	std::string dir = reset_scratch("pim-write-cap");
	CalPimWritten written;
	std::map<std::string, AttrValue> attributes;

	// Events: CAL:summary and CAL:uid are capped, CAL:location is not.
	std::string longText(400, 's');
	std::string uid(300, 'u');
	CalICalComponent calendar;
	std::string extra = "LOCATION:" + longText + "\r\n";
	CHECK(parse_ics(ics_text(uid.c_str(), longText.c_str(), extra.c_str()),
		&calendar));
	BString error;
	CHECK_STATUS(CalPimStore::WriteEvent(dir.c_str(), "event.ics", false,
		calendar, "Calendar", sync_for("e-1", "ek-1"), &written, &error),
		B_OK);
	CHECK(read_attributes(dir + "/event.ics", &attributes));
	CHECK_EQ(attr_string(attributes, "CAL:summary").size(),
		(size_t)kCalIndexedStringLimit);
	CHECK_EQ(attr_string(attributes, "CAL:uid").size(),
		(size_t)kCalIndexedStringLimit);
	CHECK_EQ(attr_string(attributes, "CAL:location").size(), (size_t)400);
	// The content keeps the full text.
	std::string content;
	CHECK(read_text_file(dir + "/event.ics", &content));
	CHECK(content.find(longText.substr(0, 60)) != std::string::npos);
	remove_scratch("pim-write-cap");
}


TEST(PimWriteEventFailureWritesNothing)
{
	std::string dir = reset_scratch("pim-write-event-bad");
	CalICalComponent calendar;
	std::string text = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\n"
		"UID:x\r\nDTSTART;TZID=Mars/Olympus:20261110T120000\r\n"
		"END:VEVENT\r\nEND:VCALENDAR\r\n";
	CHECK(parse_ics(text, &calendar));
	CalPimWritten written;
	BString error;
	CHECK_STATUS(CalPimStore::WriteEvent(dir.c_str(), "x.ics", false, calendar,
		"Calendar", sync_for("e-1", "ek-1"), &written, &error),
		B_NOT_SUPPORTED);
	CHECK(!error.IsEmpty());
	CHECK(!path_exists(dir + "/x.ics"));
	CHECK_EQ(count_temporaries(dir), 0);
	remove_scratch("pim-write-event-bad");
}


// #pragma mark - attribute changes


TEST(PimAttributeChanges)
{
	std::string dir = reset_scratch("pim-attributes");
	std::string path = store_event(dir, "a.ics", "e-1");
	CHECK(!path.empty());
	entry_ref ref;
	CHECK_STATUS(get_ref_for_path(path.c_str(), &ref), B_OK);
	CalPimSyncAttributes sync;

	CHECK_STATUS(CalPimStore::SetDirty(ref, true), B_OK);
	CHECK_STATUS(CalPimStore::ReadSyncAttributes(ref, &sync), B_OK);
	CHECK(sync.dirty);
	CHECK_STATUS(CalPimStore::SetDirty(ref, false), B_OK);
	CHECK_STATUS(CalPimStore::SetDirty(ref, false), B_OK);	// absent is fine
	CHECK_STATUS(CalPimStore::ReadSyncAttributes(ref, &sync), B_OK);
	CHECK(!sync.dirty);

	std::string longError(300, 'e');
	CHECK_STATUS(CalPimStore::SetError(ref, longError.c_str()), B_OK);
	CHECK_STATUS(CalPimStore::ReadSyncAttributes(ref, &sync), B_OK);
	CHECK_EQ(sync.error.Length(), (int32)200);
	CHECK_STATUS(CalPimStore::SetError(ref, NULL), B_OK);
	CHECK_STATUS(CalPimStore::ReadSyncAttributes(ref, &sync), B_OK);
	CHECK(sync.error.IsEmpty());

	// A wrong type is reported, not taken.
	{
		BNode node(path.c_str());
		int32 value = 5;
		CHECK(node.WriteAttr(CAL_ATTR_PIM_HREF, B_INT32_TYPE, 0, &value,
			sizeof(value)) == (ssize_t)sizeof(value));
	}
	CHECK_STATUS(CalPimStore::ReadSyncAttributes(ref, &sync), B_BAD_TYPE);

	remove_scratch("pim-attributes");
}


// #pragma mark - Trash


TEST(PimTrashMove)
{
	std::string dir = reset_scratch("pim-trash");
	std::string events = dir + "/calendar";
	std::string trash = dir + "/trash";
	CHECK_STATUS(create_directory(events.c_str(), 0755), B_OK);
	CHECK_STATUS(create_directory(trash.c_str(), 0755), B_OK);

	std::string lunch = store_event(events, "Lunch.ics", "e-1");
	CHECK(!lunch.empty());

	// Moved to the Trash: keeps its attributes and gets Put Back's path.
	entry_ref ref;
	entry_ref moved;
	CHECK_STATUS(get_ref_for_path(lunch.c_str(), &ref), B_OK);
	CHECK_STATUS(CalPimStore::MoveToTrash(ref, trash.c_str(), &moved), B_OK);
	CHECK_EQ(path_of(moved), trash + "/Lunch.ics");
	CHECK(!path_exists(lunch));
	std::string original;
	CHECK(read_string_attr(trash + "/Lunch.ics", "_trk/original_path",
		&original));
	CHECK_EQ(original, lunch);
	std::string href;
	CHECK(read_string_attr(trash + "/Lunch.ics", CAL_ATTR_PIM_HREF, &href));
	CHECK_EQ(href, std::string("e-1"));

	// A second "Lunch.ics" in the Trash gets a suffix.
	std::string lunch2 = store_event(events, "Lunch.ics", "e-3");
	CHECK_STATUS(get_ref_for_path(lunch2.c_str(), &ref), B_OK);
	CHECK_STATUS(CalPimStore::MoveToTrash(ref, trash.c_str(), &moved), B_OK);
	CHECK_EQ(path_of(moved), trash + "/Lunch (2).ics");

	// The system list: only directories that exist (nothing is created).
	std::vector<BPath> system;
	CHECK_STATUS(CalPimStore::TrashDirectories(&system), B_OK);
	for (size_t i = 0; i < system.size(); i++) {
		struct stat st;
		CHECK(stat(system[i].Path(), &st) == 0 && S_ISDIR(st.st_mode));
	}
	remove_scratch("pim-trash");
}
