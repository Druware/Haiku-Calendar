/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalMirror (src/sync/Mirror, standalone-calendar.md 5.1, 5.2) over an
// injected fetch, area sync_mirror: create, unchanged (same nodes),
// replace (same name, new node), delete, a renamed directory, remove, a
// user's own files kept, duplicate files collapsed, a parse failure and an
// empty feed change nothing, a write fault at every point aborts and the
// next run converges, a 3000-event feed over the default parse limits,
// skipped events counted, and the directory attributes of 5.1 set and
// cleared. Every directory is a scratch directory of the build tree.


#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include <Entry.h>
#include <Node.h>

#include <HaikuCalendar/Log.h>
#include <HaikuCalendar/PimFiles.h>

#include "UnitTest.h"

#include "../../support/ScratchUtil.h"
#include "../../../src/sync/IcuZoneResolver.h"
#include "../../../src/sync/Mirror.h"


namespace {


const int64 kNow = 1794312000;
const char* const kEtag = "\"v1\"";
const char* const kModified = "Tue, 10 Nov 2026 12:00:00 GMT";


std::string
vevent(const std::string& uid, const std::string& summary,
	const std::string& start = "20261110T090000Z",
	const std::string& extra = "")
{
	std::string text = "BEGIN:VEVENT\r\n";
	if (!uid.empty())
		text += "UID:" + uid + "\r\n";
	return text + "DTSTAMP:20261101T000000Z\r\nDTSTART:" + start
		+ "\r\nSUMMARY:" + summary + "\r\n" + extra + "END:VEVENT\r\n";
}


std::string
feed(const std::string& events)
{
	return "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Test Feed//EN\r\n"
		+ events + "END:VCALENDAR\r\n";
}


std::string
three_events()
{
	return feed(vevent("a", "Alpha") + vevent("b", "Beta", "20261111T090000Z")
		+ vevent("c", "Gamma", "20261112T090000Z"));
}


// Answers with a canned fetch and records how it was asked.
class FakeSource : public CalMirrorSource {
public:
	FakeSource(const std::string& directory)
		:
		directory(directory),
		calls(0),
		busyDuringFetch(false)
	{
	}

	void Ok(const std::string& text, const char* etag = kEtag,
		const char* modified = kModified)
	{
		answer = CalMirrorFetch();
		answer.outcome = CalMirrorFetch::FETCH_OK;
		answer.data.SetTo(text.data(), (int32)text.size());
		answer.etag = etag;
		answer.lastModified = modified;
	}

	virtual void Fetch(const char* etag, const char* modified,
		CalMirrorFetch* result)
	{
		calls++;
		askedEtag = etag;
		askedModified = modified;
		int32 busy = 0;
		busyDuringFetch = read_int32_attr(directory, CAL_ATTR_SUB_BUSY, &busy)
			&& busy == 1;
		*result = answer;
	}

	std::string		directory;
	CalMirrorFetch	answer;
	int				calls;
	bool			busyDuringFetch;
	BString			askedEtag;
	BString			askedModified;
};


class RecordingSink : public CalLogSink {
public:
	virtual void Consume(int32 level, const char* /*component*/,
		status_t /*error*/, const char* message)
	{
		entries.push_back(std::make_pair(level, std::string(message)));
	}

	std::vector<std::pair<int32, std::string> > entries;
};


// The mirror directory of a test: <scratch>/Subscriptions/Feed.
std::string
mirror_dir(const char* test)
{
	std::string root = reset_scratch(test);
	std::string directory = root + "/Subscriptions/Feed";
	std::string command = "mkdir -p '" + directory + "'";
	if (system(command.c_str()) != 0)
		return "";
	return directory;
}


// Every entry name of a directory (dot files included) with its inode.
std::map<std::string, ino_t>
entries(const std::string& directory)
{
	std::map<std::string, ino_t> result;
	DIR* dir = opendir(directory.c_str());
	if (dir == NULL)
		return result;
	while (struct dirent* entry = readdir(dir)) {
		std::string name = entry->d_name;
		if (name == "." || name == "..")
			continue;
		struct stat st;
		if (stat((directory + "/" + name).c_str(), &st) == 0)
			result[name] = st.st_ino;
	}
	closedir(dir);
	return result;
}


bool
has_attr(const std::string& path, const char* name)
{
	std::map<std::string, AttrValue> attributes;
	return read_attributes(path, &attributes)
		&& attributes.find(name) != attributes.end();
}


bool
read_int64_attr(const std::string& path, const char* name, int64* value)
{
	std::map<std::string, AttrValue> attributes;
	if (!read_attributes(path, &attributes))
		return false;
	std::map<std::string, AttrValue>::const_iterator found
		= attributes.find(name);
	if (found == attributes.end() || found->second.type != B_INT64_TYPE
		|| found->second.data.size() != sizeof(int64))
		return false;
	memcpy(value, found->second.data.data(), sizeof(int64));
	return true;
}


std::string
string_attr(const std::string& path, const char* name)
{
	std::string value;
	if (!read_string_attr(path, name, &value))
		return "(absent)";
	return value;
}


int32
int32_attr(const std::string& path, const char* name)
{
	int32 value = -1;
	return read_int32_attr(path, name, &value) ? value : -1;
}


bool
contains(const std::string& path, const char* text)
{
	std::string content;
	return read_text_file(path, &content)
		&& content.find(text) != std::string::npos;
}


status_t
refresh(const std::string& directory, FakeSource& source,
	CalMirrorCounts* counts = NULL, int64 now = kNow)
{
	CalIcuZoneResolver resolver;
	return CalMirror::Refresh(directory.c_str(), source, &resolver, now,
		counts);
}


}	// namespace


TEST(MirrorCreatesOneFilePerEvent)
{
	std::string dir = mirror_dir("MirrorCreatesOneFilePerEvent");
	CHECK(!dir.empty());
	FakeSource source(dir);
	source.Ok(feed(vevent("a", "Alpha")
		+ vevent("b", "Beta", "20261111T090000Z")
		+ vevent("b", "Beta moved", "20261118T090000Z",
			"RECURRENCE-ID:20261111T090000Z\r\n")
		+ "BEGIN:VTODO\r\nUID:t\r\nEND:VTODO\r\n"));
	RecordingSink sink;
	CalLog::SetSink(&sink);
	CalMirrorCounts counts;
	status_t status = refresh(dir, source, &counts);
	CalLog::SetSink(NULL);
	CHECK_STATUS(status, B_OK);
	CHECK_EQ(counts.created, 3);
	CHECK_EQ(counts.skipped, 0);
	CHECK(source.busyDuringFetch);
	CHECK_STR_EQ(source.askedEtag.String(), "");

	std::map<std::string, ino_t> files = entries(dir);
	CHECK_EQ(files.size(), (size_t)3);
	std::string alpha = dir + "/2026-11-10 Alpha.ics";
	std::string beta = dir + "/2026-11-11 Beta.ics";
	std::string moved = dir + "/2026-11-18 Beta moved.ics";
	CHECK(path_exists(alpha) && path_exists(beta) && path_exists(moved));
	CHECK_EQ(int32_attr(alpha, CAL_ATTR_READONLY), 1);
	CHECK_EQ(string_attr(alpha, "CAL:uid"), std::string("a"));
	CHECK_EQ(string_attr(alpha, "CAL:calendar"), std::string("Feed"));
	CHECK(has_attr(moved, "CAL:recurrence_id"));
	CHECK(!has_attr(beta, "CAL:recurrence_id"));
	std::map<std::string, AttrValue> attributes;
	CHECK(read_attributes(alpha, &attributes));
	CHECK(attributes["BEOS:TYPE"].data == std::string("text/calendar", 14));
	for (std::map<std::string, AttrValue>::const_iterator it
			= attributes.begin(); it != attributes.end(); it++)
		CHECK(it->first.compare(0, 4, "PIM:") != 0);
	CHECK(contains(alpha, "PRODID:-//Test Feed//EN\r\n"));
	CHECK(!contains(alpha, "VTODO"));

	// Directory state (5.1).
	CHECK(!has_attr(dir, CAL_ATTR_SUB_BUSY));
	CHECK(!has_attr(dir, CAL_ATTR_SUB_ERROR));
	CHECK_EQ(int32_attr(dir, CAL_ATTR_SUB_FAILURES), 0);
	int64 value = 0;
	CHECK(read_int64_attr(dir, CAL_ATTR_PIM_LAST_SYNC, &value));
	CHECK_EQ(value, kNow);
	CHECK(read_int64_attr(dir, CAL_ATTR_SUB_ATTEMPT, &value));
	CHECK_EQ(value, kNow);
	CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_ETAG), std::string(kEtag));
	CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_MODIFIED), std::string(kModified));

	// One INFO line with the counts.
	int infos = 0;
	for (size_t i = 0; i < sink.entries.size(); i++) {
		if (sink.entries[i].first == kCalLogInfo) {
			infos++;
			CHECK_EQ(sink.entries[i].second, std::string("refreshed: "
				"3 created, 0 replaced, 0 deleted, 0 unchanged, 0 skipped"));
		}
	}
	CHECK_EQ(infos, 1);
}


TEST(MirrorUnchangedKeepsTheNodes)
{
	std::string dir = mirror_dir("MirrorUnchangedKeepsTheNodes");
	FakeSource source(dir);
	source.Ok(three_events());
	CHECK_STATUS(refresh(dir, source), B_OK);
	std::map<std::string, ino_t> before = entries(dir);
	CHECK_EQ(before.size(), (size_t)3);

	CalMirrorCounts counts;
	source.Ok(three_events(), "\"v2\"", "");
	CHECK_STATUS(refresh(dir, source, &counts, kNow + 60), B_OK);
	CHECK_STR_EQ(source.askedEtag.String(), kEtag);
	CHECK_STR_EQ(source.askedModified.String(), kModified);
	CHECK_EQ(counts.unchanged, 3);
	CHECK_EQ(counts.created + counts.replaced + counts.deleted, 0);
	CHECK(entries(dir) == before);
	CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_ETAG), std::string("\"v2\""));
	CHECK(!has_attr(dir, CAL_ATTR_SUB_MODIFIED));
	int64 value = 0;
	CHECK(read_int64_attr(dir, CAL_ATTR_PIM_LAST_SYNC, &value));
	CHECK_EQ(value, kNow + 60);
}


TEST(MirrorReplacesUnderTheSameName)
{
	std::string dir = mirror_dir("MirrorReplacesUnderTheSameName");
	FakeSource source(dir);
	source.Ok(three_events());
	CHECK_STATUS(refresh(dir, source), B_OK);
	std::map<std::string, ino_t> before = entries(dir);

	// Beta gets a new title and time: same file name, new node.
	source.Ok(feed(vevent("a", "Alpha")
		+ vevent("b", "Beta renamed", "20261111T100000Z")
		+ vevent("c", "Gamma", "20261112T090000Z")));
	CalMirrorCounts counts;
	CHECK_STATUS(refresh(dir, source, &counts), B_OK);
	CHECK_EQ(counts.replaced, 1);
	CHECK_EQ(counts.unchanged, 2);
	std::map<std::string, ino_t> after = entries(dir);
	CHECK_EQ(after.size(), (size_t)3);
	std::string beta = "2026-11-11 Beta.ics";
	CHECK(after.count(beta) == 1);
	CHECK(after[beta] != before[beta]);
	CHECK(after["2026-11-10 Alpha.ics"] == before["2026-11-10 Alpha.ics"]);
	CHECK_EQ(string_attr(dir + "/" + beta, "CAL:summary"),
		std::string("Beta renamed"));
	CHECK(contains(dir + "/" + beta, "SUMMARY:Beta renamed"));

	// Only an attribute differs (a stale CAL:summary): replaced too.
	BNode node((dir + "/" + beta).c_str());
	CHECK(node.WriteAttr("CAL:summary", B_STRING_TYPE, 0, "x", 2) == 2);
	CHECK_STATUS(refresh(dir, source, &counts), B_OK);
	CHECK_EQ(counts.replaced, 1);
	CHECK_EQ(string_attr(dir + "/" + beta, "CAL:summary"),
		std::string("Beta renamed"));
}


TEST(MirrorDeletesWhatTheFeedNoLongerHas)
{
	std::string dir = mirror_dir("MirrorDeletesWhatTheFeedNoLongerHas");
	FakeSource source(dir);
	source.Ok(three_events());
	CHECK_STATUS(refresh(dir, source), B_OK);

	source.Ok(feed(vevent("a", "Alpha")
		+ vevent("d", "Delta", "20261113T090000Z")));
	CalMirrorCounts counts;
	CHECK_STATUS(refresh(dir, source, &counts), B_OK);
	CHECK_EQ(counts.created, 1);
	CHECK_EQ(counts.deleted, 2);
	CHECK_EQ(counts.unchanged, 1);
	std::map<std::string, ino_t> after = entries(dir);
	CHECK_EQ(after.size(), (size_t)2);
	CHECK(after.count("2026-11-10 Alpha.ics") == 1);
	CHECK(after.count("2026-11-13 Delta.ics") == 1);
}


TEST(MirrorFollowsARenamedDirectory)
{
	std::string dir = mirror_dir("MirrorFollowsARenamedDirectory");
	FakeSource source(dir);
	source.Ok(three_events());
	CHECK_STATUS(refresh(dir, source), B_OK);
	std::map<std::string, ino_t> before = entries(dir);

	// The server renames the directory when the subscription is renamed
	// (5.3); the next refresh rewrites CAL:calendar under the same names.
	std::string renamed = dir.substr(0, dir.rfind('/')) + "/Renamed";
	CHECK(rename(dir.c_str(), renamed.c_str()) == 0);
	source.directory = renamed;
	CalMirrorCounts counts;
	CHECK_STATUS(refresh(renamed, source, &counts), B_OK);
	CHECK_EQ(counts.replaced, 3);
	std::map<std::string, ino_t> after = entries(renamed);
	CHECK_EQ(after.size(), (size_t)3);
	for (std::map<std::string, ino_t>::const_iterator it = after.begin();
			it != after.end(); it++) {
		CHECK(before.count(it->first) == 1);
		CHECK(it->second != before[it->first]);
		CHECK_EQ(string_attr(renamed + "/" + it->first, "CAL:calendar"),
			std::string("Renamed"));
	}
	CHECK_STATUS(refresh(renamed, source, &counts), B_OK);
	CHECK_EQ(counts.unchanged, 3);
}


TEST(MirrorRemoveDeletesOnlyTheMirror)
{
	std::string dir = mirror_dir("MirrorRemoveDeletesOnlyTheMirror");
	FakeSource source(dir);
	source.Ok(three_events());
	CHECK_STATUS(refresh(dir, source), B_OK);
	BNode node(dir.c_str());
	CHECK(node.WriteAttr(CAL_ATTR_SUBSCRIPTION, B_STRING_TYPE, 0, "id", 3)
		== 3);
	int32 one = 1;
	CHECK(node.WriteAttr(CAL_ATTR_READONLY, B_INT32_TYPE, 0, &one,
		sizeof(one)) == sizeof(one));

	// A user's file keeps the folder, which becomes an ordinary one.
	std::string mine = dir + "/mine.ics";
	CHECK(write_file(mine, feed(vevent("a", "Mine"))));
	CHECK_STATUS(CalMirror::Remove(dir.c_str()), B_OK);
	std::map<std::string, ino_t> after = entries(dir);
	CHECK_EQ(after.size(), (size_t)1);
	CHECK(after.count("mine.ics") == 1);
	const char* const gone[] = { CAL_ATTR_SUBSCRIPTION, CAL_ATTR_READONLY,
		CAL_ATTR_SUB_ETAG, CAL_ATTR_SUB_MODIFIED, CAL_ATTR_SUB_ATTEMPT,
		CAL_ATTR_SUB_FAILURES, CAL_ATTR_PIM_LAST_SYNC };
	for (size_t i = 0; i < sizeof(gone) / sizeof(gone[0]); i++)
		CHECK(!has_attr(dir, gone[i]));

	// Without one the folder goes.
	std::string other = mirror_dir("MirrorRemoveDeletesOnlyTheMirror2");
	FakeSource second(other);
	second.Ok(three_events());
	CHECK_STATUS(refresh(other, second), B_OK);
	CHECK_STATUS(CalMirror::Remove(other.c_str()), B_OK);
	CHECK(!path_exists(other));
	remove_scratch("MirrorRemoveDeletesOnlyTheMirror2");
}


TEST(MirrorLeavesTheUsersFilesAlone)
{
	std::string dir = mirror_dir("MirrorLeavesTheUsersFilesAlone");
	// A user's own file: same UID as a feed event and the name the feed's
	// event would get, but no CAL:readonly.
	std::string mine = dir + "/2026-11-10 Alpha.ics";
	std::string text = feed(vevent("a", "My Alpha"));
	CHECK(write_file(mine, text));
	BNode node(mine.c_str());
	CHECK(node.WriteAttr("CAL:uid", B_STRING_TYPE, 0, "a", 2) == 2);
	ino_t inode = entries(dir)["2026-11-10 Alpha.ics"];

	FakeSource source(dir);
	source.Ok(three_events());
	CalMirrorCounts counts;
	CHECK_STATUS(refresh(dir, source, &counts), B_OK);
	CHECK_EQ(counts.created, 3);
	std::map<std::string, ino_t> after = entries(dir);
	CHECK_EQ(after.size(), (size_t)4);
	CHECK(after["2026-11-10 Alpha.ics"] == inode);
	CHECK(after.count("2026-11-10 Alpha (2).ics") == 1);
	CHECK_EQ(int32_attr(dir + "/2026-11-10 Alpha (2).ics", CAL_ATTR_READONLY),
		1);

	// A feed without "a" deletes the mirror's copy only.
	source.Ok(feed(vevent("b", "Beta", "20261111T090000Z")));
	CHECK_STATUS(refresh(dir, source, &counts), B_OK);
	CHECK_EQ(counts.deleted, 2);
	after = entries(dir);
	CHECK_EQ(after.size(), (size_t)2);
	CHECK(after["2026-11-10 Alpha.ics"] == inode);
	std::string content;
	CHECK(read_text_file(mine, &content));
	CHECK(content == text);
	CHECK(!has_attr(mine, CAL_ATTR_READONLY));
}


TEST(MirrorCollapsesDuplicateFiles)
{
	std::string dir = mirror_dir("MirrorCollapsesDuplicateFiles");
	FakeSource source(dir);
	source.Ok(three_events());
	CHECK_STATUS(refresh(dir, source), B_OK);
	// What a crash between two writes of one key could leave: a second
	// marked file for "b" (Haiku's cp keeps the attributes).
	std::string command = "cp '" + dir + "/2026-11-11 Beta.ics' '" + dir
		+ "/2026-11-11 Beta (2).ics'";
	CHECK(system(command.c_str()) == 0);
	CHECK_EQ(int32_attr(dir + "/2026-11-11 Beta (2).ics", CAL_ATTR_READONLY),
		1);
	std::map<std::string, ino_t> before = entries(dir);

	// Duplicates in the feed: the last one is kept.
	source.Ok(feed(vevent("a", "Alpha")
		+ vevent("b", "Beta first", "20261111T090000Z")
		+ vevent("c", "Gamma", "20261112T090000Z")
		+ vevent("b", "Beta", "20261111T090000Z")));
	CalMirrorCounts counts;
	CHECK_STATUS(refresh(dir, source, &counts), B_OK);
	CHECK_EQ(counts.deleted, 1);
	CHECK_EQ(counts.unchanged, 3);
	// The first by name stays as it was: "Beta (2)" sorts before "Beta.".
	std::map<std::string, ino_t> after = entries(dir);
	CHECK_EQ(after.size(), (size_t)3);
	CHECK(after.count("2026-11-11 Beta.ics") == 0);
	CHECK(after["2026-11-11 Beta (2).ics"]
		== before["2026-11-11 Beta (2).ics"]);
}


TEST(MirrorParseFailureChangesNothing)
{
	std::string dir = mirror_dir("MirrorParseFailureChangesNothing");
	FakeSource source(dir);
	source.Ok(three_events());
	CHECK_STATUS(refresh(dir, source), B_OK);
	std::map<std::string, ino_t> before = entries(dir);

	source.Ok("BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:a\r\nnot a line\r\n"
		"END:VEVENT\r\nEND:VCALENDAR\r\n", "\"bad\"", "x");
	CHECK_STATUS(refresh(dir, source, NULL, kNow + 60), B_BAD_DATA);
	CHECK(entries(dir) == before);
	std::string error = string_attr(dir, CAL_ATTR_SUB_ERROR);
	CHECK(error.find("The feed is not valid iCalendar: ") == 0);
	CHECK(error.find("at line 4") != std::string::npos);
	CHECK_EQ(int32_attr(dir, CAL_ATTR_SUB_FAILURES), 1);
	CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_ETAG), std::string(kEtag));
	CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_MODIFIED), std::string(kModified));
	int64 value = 0;
	CHECK(read_int64_attr(dir, CAL_ATTR_PIM_LAST_SYNC, &value));
	CHECK_EQ(value, kNow);
	CHECK(read_int64_attr(dir, CAL_ATTR_SUB_ATTEMPT, &value));
	CHECK_EQ(value, kNow + 60);
	CHECK(!has_attr(dir, CAL_ATTR_SUB_BUSY));

	// Not iCalendar at all (an HTML page): the same.
	source.Ok("<html><body>Not found</body></html>");
	CHECK_STATUS(refresh(dir, source), B_BAD_DATA);
	CHECK(entries(dir) == before);
	CHECK_EQ(int32_attr(dir, CAL_ATTR_SUB_FAILURES), 2);
}


TEST(MirrorEmptyFeedChangesNothing)
{
	std::string dir = mirror_dir("MirrorEmptyFeedChangesNothing");
	FakeSource source(dir);
	source.Ok(three_events());
	CHECK_STATUS(refresh(dir, source), B_OK);
	std::map<std::string, ino_t> before = entries(dir);

	// Valid, without events; and with only an event that is skipped.
	source.Ok(feed("BEGIN:VTODO\r\nUID:t\r\nEND:VTODO\r\n"), "\"e\"");
	CHECK_STATUS(refresh(dir, source), B_BAD_DATA);
	CHECK(entries(dir) == before);
	CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_ERROR),
		std::string("The feed contains no events"));
	CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_ETAG), std::string(kEtag));
	source.Ok(feed(vevent("", "No uid")), "\"e\"");
	CHECK_STATUS(refresh(dir, source), B_BAD_DATA);
	CHECK(entries(dir) == before);
	CHECK_EQ(int32_attr(dir, CAL_ATTR_SUB_FAILURES), 2);

	// An empty feed into an empty mirror is no failure.
	std::string empty = mirror_dir("MirrorEmptyFeedChangesNothing2");
	FakeSource second(empty);
	second.Ok(feed(""));
	CHECK_STATUS(refresh(empty, second), B_OK);
	CHECK(entries(empty).empty());
	CHECK(!has_attr(empty, CAL_ATTR_SUB_ERROR));
	remove_scratch("MirrorEmptyFeedChangesNothing2");
}


TEST(MirrorFetchFailureAndNotModified)
{
	std::string dir = mirror_dir("MirrorFetchFailureAndNotModified");
	FakeSource source(dir);
	source.Ok(three_events());
	CHECK_STATUS(refresh(dir, source), B_OK);
	std::map<std::string, ino_t> before = entries(dir);

	source.answer = CalMirrorFetch();
	source.answer.outcome = CalMirrorFetch::FETCH_FAILED;
	source.answer.error = B_TIMED_OUT;
	source.answer.errorText = "The server did not answer";
	CHECK_STATUS(refresh(dir, source, NULL, kNow + 60), B_TIMED_OUT);
	CHECK(source.busyDuringFetch);
	CHECK_STATUS(refresh(dir, source, NULL, kNow + 120), B_TIMED_OUT);
	CHECK(entries(dir) == before);
	CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_ERROR),
		std::string("The server did not answer"));
	CHECK_EQ(int32_attr(dir, CAL_ATTR_SUB_FAILURES), 2);
	CHECK(!has_attr(dir, CAL_ATTR_SUB_BUSY));
	int64 value = 0;
	CHECK(read_int64_attr(dir, CAL_ATTR_PIM_LAST_SYNC, &value));
	CHECK_EQ(value, kNow);
	CHECK(read_int64_attr(dir, CAL_ATTR_SUB_ATTEMPT, &value));
	CHECK_EQ(value, kNow + 120);

	// A failure without a status or a text still is one.
	source.answer.error = B_OK;
	source.answer.errorText = "";
	CHECK_STATUS(refresh(dir, source), B_ERROR);
	CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_ERROR),
		std::string("The calendar could not be fetched"));

	// 304: a success that touches no file; the validators were asked.
	source.answer = CalMirrorFetch();
	source.answer.outcome = CalMirrorFetch::FETCH_NOT_MODIFIED;
	CHECK_STATUS(refresh(dir, source, NULL, kNow + 180), B_OK);
	CHECK_STR_EQ(source.askedEtag.String(), kEtag);
	CHECK(entries(dir) == before);
	CHECK(!has_attr(dir, CAL_ATTR_SUB_ERROR));
	CHECK_EQ(int32_attr(dir, CAL_ATTR_SUB_FAILURES), 0);
	CHECK(read_int64_attr(dir, CAL_ATTR_PIM_LAST_SYNC, &value));
	CHECK_EQ(value, kNow + 180);
	CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_ETAG), std::string(kEtag));

	// The error text is cut to 200 bytes.
	source.answer = CalMirrorFetch();
	source.answer.errorText = std::string(300, 'e').c_str();
	CHECK_STATUS(refresh(dir, source), B_ERROR);
	CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_ERROR).size(), (size_t)200);

	// Not a directory.
	CHECK_STATUS(CalMirror::Refresh((dir + "/missing").c_str(), source, NULL,
		kNow, NULL), B_BAD_VALUE);
	CHECK_STATUS(CalMirror::Refresh(NULL, source, NULL, kNow, NULL),
		B_BAD_VALUE);
}


TEST(MirrorWriteFaultAbortsAndTheNextRunConverges)
{
	for (int32 fault = CalPimStore::FAULT_AFTER_CREATE;
			fault < CalPimStore::FAULT_COUNT; fault++) {
		std::string dir = mirror_dir("MirrorWriteFault");
		FakeSource source(dir);
		source.Ok(feed(vevent("a", "Alpha") + vevent("z", "Zeta")));
		CHECK_STATUS(refresh(dir, source), B_OK);

		// Alpha is unchanged, so Beta's create is the first write; Zeta's
		// delete would come last.
		source.Ok(three_events(), "\"v2\"");
		CalMirrorCounts counts;
		CalPimStore::SetWriteFaultForTesting(fault);
		status_t status = refresh(dir, source, &counts, kNow + 60);
		CalPimStore::SetWriteFaultForTesting(CalPimStore::FAULT_NONE);
		CHECK_STATUS(status, B_INTERRUPTED);
		CHECK_EQ(counts.deleted, 0);
		CHECK(string_attr(dir, CAL_ATTR_SUB_ERROR).find(
			"The calendar could not be written: ") == 0);
		CHECK_EQ(int32_attr(dir, CAL_ATTR_SUB_FAILURES), 1);
		CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_ETAG), std::string(kEtag));
		CHECK(path_exists(dir + "/2026-11-10 Zeta.ics"));
		std::map<std::string, ino_t> left = entries(dir);
		bool temporary = false;
		for (std::map<std::string, ino_t>::const_iterator it = left.begin();
				it != left.end(); it++)
			temporary = temporary || it->first[0] == '.';
		CHECK(temporary == (fault != CalPimStore::FAULT_AFTER_RENAME));

		// The next run is asked with the old validators and converges.
		CHECK_STATUS(refresh(dir, source, &counts, kNow + 120), B_OK);
		CHECK_STR_EQ(source.askedEtag.String(), kEtag);
		std::map<std::string, ino_t> after = entries(dir);
		CHECK_EQ(after.size(), (size_t)3);
		CHECK(after.count("2026-11-10 Alpha.ics") == 1);
		CHECK(after.count("2026-11-11 Beta.ics") == 1);
		CHECK(after.count("2026-11-12 Gamma.ics") == 1);
		CHECK_EQ(int32_attr(dir, CAL_ATTR_SUB_FAILURES), 0);
		CHECK(!has_attr(dir, CAL_ATTR_SUB_ERROR));
		CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_ETAG), std::string("\"v2\""));
		CHECK_STATUS(refresh(dir, source, &counts, kNow + 180), B_OK);
		CHECK_EQ(counts.unchanged, 3);
	}
}


TEST_WITH_TIMEOUT(MirrorLargeFeedOverTheDefaultLimits, 900)
{
	std::string dir = mirror_dir("MirrorLargeFeedOverTheDefaultLimits");
	std::string events;
	for (int i = 0; i < 3000; i++) {
		char uid[32];
		char start[32];
		snprintf(uid, sizeof(uid), "event-%d", i);
		snprintf(start, sizeof(start), "2026%02d%02dT%02d0000Z",
			1 + (i / 28) % 12, 1 + i % 28, i % 24);
		events += vevent(uid, std::string("Event ") + uid, start,
			"DESCRIPTION:A feed event\r\nLOCATION:Here\r\n");
	}
	std::string text = feed(events);
	// Over the 20000 lines of the default limits.
	CalICalComponent root;
	BString error;
	CHECK_STATUS(CalICalendar::Parse(text.data(), text.size(), &root, &error),
		B_BAD_DATA);

	FakeSource source(dir);
	source.Ok(text);
	CalMirrorCounts counts;
	CHECK_STATUS(refresh(dir, source, &counts), B_OK);
	CHECK_EQ(counts.created, 3000);
	CHECK_EQ(entries(dir).size(), (size_t)3000);
	CHECK_STATUS(refresh(dir, source, &counts), B_OK);
	CHECK_EQ(counts.unchanged, 3000);
	remove_scratch("MirrorLargeFeedOverTheDefaultLimits");
}


TEST(MirrorCountsSkippedEvents)
{
	std::string dir = mirror_dir("MirrorCountsSkippedEvents");
	FakeSource source(dir);
	source.Ok(feed(vevent("", "No uid")
		+ vevent("z", "Mars", "x", "")
		+ "BEGIN:VEVENT\r\nUID:m\r\n"
			"DTSTART;TZID=Mars/Olympus:20261110T090000\r\nEND:VEVENT\r\n"
		+ "BEGIN:VEVENT\r\nUID:e\r\nDTSTART:20261110T090000Z\r\n"
			"DTEND:20261110T080000Z\r\nEND:VEVENT\r\n"
		+ "BEGIN:VEVENT\r\nUID:t\r\nSUMMARY:Tokyo\r\n"
			"DTSTART;TZID=Asia/Tokyo:20261110T090000\r\nEND:VEVENT\r\n"
		+ "BEGIN:VEVENT\r\nUID:w\r\nSUMMARY:Outlook\r\n"
			"DTSTART;TZID=Tokyo Standard Time:20261110T090000\r\n"
			"END:VEVENT\r\n"));
	CalMirrorCounts counts;
	CHECK_STATUS(refresh(dir, source, &counts), B_OK);
	CHECK_EQ(counts.created, 2);
	CHECK_EQ(counts.skipped, 4);
	CHECK_EQ(counts.skipReasons.size(), (size_t)3);
	CHECK_STR_EQ(counts.skipReasons[0].String(), "a VEVENT without UID");
	CHECK(counts.skipReasons[2].FindFirst("Mars/Olympus") >= 0);
	CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_ERROR),
		std::string("4 events skipped: a VEVENT without UID"));
	CHECK_EQ(int32_attr(dir, CAL_ATTR_SUB_FAILURES), 0);

	// The resolver gave both Tokyo times: 09:00 JST is 00:00 UTC.
	int64 start = 0;
	CHECK(read_int64_attr(dir + "/2026-11-10 Tokyo.ics", "CAL:start",
		&start));
	CHECK_EQ(start, (int64)1794268800);
	CHECK(read_int64_attr(dir + "/2026-11-10 Outlook.ics", "CAL:start",
		&start));
	CHECK_EQ(start, (int64)1794268800);
	CHECK_EQ(string_attr(dir + "/2026-11-10 Outlook.ics", "CAL:tz"),
		std::string("Tokyo Standard Time"));

	// Without a resolver the Tokyo events are skipped too.
	std::string other = mirror_dir("MirrorCountsSkippedEvents2");
	FakeSource second(other);
	second.answer = source.answer;
	CHECK_STATUS(CalMirror::Refresh(other.c_str(), second, NULL, kNow,
		&counts), B_OK);
	CHECK_EQ(counts.created, 0);
	CHECK_EQ(counts.skipped, 6);
	remove_scratch("MirrorCountsSkippedEvents2");

	// One skipped event is said in the singular.
	source.Ok(feed(vevent("a", "Alpha") + vevent("", "No uid")));
	CHECK_STATUS(refresh(dir, source, &counts), B_OK);
	CHECK_EQ(string_attr(dir, CAL_ATTR_SUB_ERROR),
		std::string("1 event skipped: a VEVENT without UID"));
}


TEST(MirrorSkipsAnOversizedEvent)
{
	std::string dir = mirror_dir("MirrorSkipsAnOversizedEvent");
	FakeSource source(dir);
	// Over kCalMaxFileBytes in properties of 1000 bytes (each line is
	// within the parser's 1 MiB).
	std::string big;
	for (int i = 0; i < 3300; i++)
		big += "X-BIG:" + std::string(1000, 'd') + "\r\n";
	source.Ok(feed(vevent("a", "Alpha") + vevent("b", "Big",
		"20261111T090000Z", big)));
	CalMirrorCounts counts;
	CHECK_STATUS(refresh(dir, source, &counts), B_OK);
	CHECK_EQ(counts.created, 1);
	CHECK_EQ(counts.skipped, 1);
	CHECK_STR_EQ(counts.skipReasons[0].String(),
		"an event larger than 3 MiB");
	CHECK_EQ(entries(dir).size(), (size_t)1);
}
