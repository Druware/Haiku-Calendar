/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalBQuerySearch against real files: the BFS answers to the search
// predicate on the box (case-insensitivity and the escaping, UNVERIFIED
// item 4 of docs/design/calendar-app.md section 11; the location without an
// index), area calendar_search. The files live in a scratch directory of
// the build tree and carry a token unique to the run in their summary or
// location, and only hits inside that directory are looked at, so files of
// other trees on the volume do not disturb the answers.


#include <stdio.h>
#include <string.h>
#include <time.h>

#include <set>
#include <string>
#include <vector>

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Node.h>
#include <OS.h>
#include <String.h>
#include <TypeConstants.h>
#include <Volume.h>
#include <fs_index.h>

#include "UnitTest.h"

#include "../../../src/calendar/model/CalSearch.h"
#include "support/SearchTestSupport.h"


namespace {


// A token of letters only (so that case folding applies to all of it),
// different for every run.
BString
run_token()
{
	BString token("Qzx");
	uint64 seed = (uint64)system_time() ^ ((uint64)find_thread(NULL) << 20);
	for (int32 i = 0; i < 8; i++) {
		token << (char)('a' + seed % 26);
		seed /= 26;
	}
	return token;
}


// The CAL:summary (string) and CAL:start (int64) indices the daemon creates
// on query volumes; the tests make them when missing. B_OK when both exist.
status_t
ensure_indices(dev_t device)
{
	const struct {
		const char*	name;
		uint32		type;
	} kIndices[] = {
		{ "CAL:summary", B_STRING_TYPE },
		{ "CAL:start", B_INT64_TYPE }
	};
	for (size_t i = 0; i < sizeof(kIndices) / sizeof(kIndices[0]); i++) {
		index_info info;
		if (fs_stat_index(device, kIndices[i].name, &info) == 0) {
			if (info.type != kIndices[i].type)
				return B_BAD_TYPE;
			continue;
		}
		if (fs_create_index(device, kIndices[i].name, kIndices[i].type, 0)
				!= 0) {
			return B_ERROR;
		}
	}
	return B_OK;
}


struct Fixture {
	std::string		directory;
	node_ref		node;
	BVolume			volume;
	BString			token;
	status_t		status;
	BString			reason;		// why the cases are skipped
};


void
set_up(Fixture* fixture, const char* name)
{
	fixture->status = B_ERROR;
	fixture->directory = search_scratch(name);
	if (fixture->directory.empty()) {
		fixture->reason = "cannot make the scratch directory";
		return;
	}
	BDirectory directory(fixture->directory.c_str());
	if (directory.InitCheck() != B_OK
		|| directory.GetNodeRef(&fixture->node) != B_OK) {
		fixture->reason = "cannot open the scratch directory";
		return;
	}
	if (fixture->volume.SetTo(fixture->node.device) != B_OK
		|| !fixture->volume.KnowsQuery()) {
		fixture->reason = "the scratch volume has no queries";
		return;
	}
	status_t status = ensure_indices(fixture->node.device);
	if (status != B_OK) {
		fixture->reason.SetToFormat("the scratch volume lacks the CAL:summary"
			" or CAL:start index and cannot get it (%s)", strerror(status));
		return;
	}
	fixture->token = run_token();
	fixture->status = B_OK;
}


// An event file: CAL:summary (NULL: none), CAL:location (NULL: none) and
// CAL:start (written unless noStart).
status_t
make_file(const Fixture& fixture, const char* name, const char* summary,
	const char* location, bool noStart = false)
{
	std::string path = fixture.directory + "/" + name;
	BFile file(path.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	if (summary != NULL) {
		BString value(summary);
		if ((status = file.WriteAttrString("CAL:summary", &value)) != B_OK)
			return status;
	}
	if (location != NULL) {
		BString value(location);
		if ((status = file.WriteAttrString("CAL:location", &value)) != B_OK)
			return status;
	}
	if (!noStart) {
		int64 start = 1794398400;
		ssize_t written = file.WriteAttr("CAL:start", B_INT64_TYPE, 0,
			&start, sizeof(start));
		if (written != (ssize_t)sizeof(start))
			return written < 0 ? (status_t)written : B_IO_ERROR;
	}
	return B_OK;
}


// The names of the hits inside the fixture's directory, sorted; the hits
// elsewhere are dropped. *count counts every hit inside it, to see
// duplicates.
status_t
find_names(const Fixture& fixture, const char* text,
	std::vector<std::string>* names, int32* count = NULL)
{
	names->clear();
	std::vector<entry_ref> refs;
	status_t status = CalBQuerySearch::Find(fixture.volume, text, &refs);
	if (status != B_OK)
		return status;
	std::multiset<std::string> inside;
	for (size_t i = 0; i < refs.size(); i++) {
		if (refs[i].device == fixture.node.device
			&& refs[i].directory == fixture.node.node) {
			inside.insert(refs[i].name);
		}
	}
	if (count != NULL)
		*count = (int32)inside.size();
	names->assign(inside.begin(), inside.end());
	return B_OK;
}


std::string
joined(const std::vector<std::string>& names)
{
	std::string result;
	for (size_t i = 0; i < names.size(); i++) {
		if (i > 0)
			result += ",";
		result += names[i];
	}
	return result;
}


}	// namespace


TEST_WITH_TIMEOUT(CalBQuerySearchCaseAndFields, 300)
{
	Fixture fixture;
	set_up(&fixture, "query-fields");
	if (fixture.status != B_OK)
		SKIP(fixture.reason.String());
	const char* token = fixture.token.String();
	BString upper(fixture.token);
	upper.ToUpper();
	BString lower(fixture.token);
	lower.ToLower();

	BString text;
	text.SetToFormat("Team Review %s", token);
	CHECK_STATUS(make_file(fixture, "summary.ics", text.String(), NULL),
		B_OK);
	text.SetToFormat("%s planning", upper.String());
	CHECK_STATUS(make_file(fixture, "upper.ics", text.String(), "Room 4"),
		B_OK);
	text.SetToFormat("Caf\xc3\xa9 %s", token);
	CHECK_STATUS(make_file(fixture, "location.ics", "Lunch", text.String()),
		B_OK);
	text.SetToFormat("%s both", token);
	CHECK_STATUS(make_file(fixture, "both.ics", text.String(),
		text.String()), B_OK);
	CHECK_STATUS(make_file(fixture, "other.ics", "Unrelated", "Elsewhere"),
		B_OK);
	text.SetToFormat("%s hidden", token);
	CHECK_STATUS(make_file(fixture, ".dot-temporary.ics", text.String(),
		NULL), B_OK);

	std::vector<std::string> names;
	int32 count = 0;
	// The token in any case finds every file that has it in the summary or
	// the location; a file matching both is reported once; the dot file
	// never.
	CHECK_STATUS(find_names(fixture, lower.String(), &names, &count), B_OK);
	CHECK_STR_EQ(joined(names).c_str(),
		"both.ics,location.ics,summary.ics,upper.ics");
	CHECK_EQ(count, (int32)4);
	CHECK_STATUS(find_names(fixture, upper.String(), &names), B_OK);
	CHECK_STR_EQ(joined(names).c_str(),
		"both.ics,location.ics,summary.ics,upper.ics");

	// Inner spaces match any run: words in order.
	text.SetToFormat("team %s", lower.String());
	CHECK_STATUS(find_names(fixture, text.String(), &names), B_OK);
	CHECK_STR_EQ(joined(names).c_str(), "summary.ics");
	text.SetToFormat("%s team", lower.String());
	CHECK_STATUS(find_names(fixture, text.String(), &names), B_OK);
	CHECK_STR_EQ(joined(names).c_str(), "");

	// A non-ASCII letter in another case, through the unindexed location.
	text.SetToFormat("CAF\xc3\x89 %s", token);
	CHECK_STATUS(find_names(fixture, text.String(), &names), B_OK);
	CHECK_STR_EQ(joined(names).c_str(), "location.ics");

	// Refused text runs no query.
	std::vector<entry_ref> refs;
	CHECK_STATUS(CalBQuerySearch::Find(fixture.volume, " ** ", &refs),
		B_BAD_VALUE);
	CHECK(refs.empty());
	CHECK_STATUS(CalBQuerySearch::Find(fixture.volume, token, NULL),
		B_BAD_VALUE);
}


TEST_WITH_TIMEOUT(CalBQuerySearchEscapes, 300)
{
	Fixture fixture;
	set_up(&fixture, "query-escapes");
	if (fixture.status != B_OK)
		SKIP(fixture.reason.String());
	const char* token = fixture.token.String();

	struct File {
		const char*	name;
		const char*	suffix;		// the summary is "<token> <suffix>"
	};
	const File kFiles[] = {
		{ "star.ics", "a*b" },
		{ "star-like.ics", "axxb" },
		{ "question.ics", "c?d" },
		{ "question-like.ics", "cxd" },
		{ "set.ics", "[e]" },
		{ "set-like.ics", "e" },
		{ "quote.ics", "say \"hi\" it's" },
		{ "backslash.ics", "C:\\dir" },
	};
	for (size_t i = 0; i < sizeof(kFiles) / sizeof(kFiles[0]); i++) {
		BString summary;
		summary.SetToFormat("%s %s", token, kFiles[i].suffix);
		CHECK_STATUS(make_file(fixture, kFiles[i].name, summary.String(),
			NULL), B_OK);
	}

	struct Case {
		const char*	suffix;		// searched as "<token> <suffix>"
		const char*	names;
	};
	const Case kCases[] = {
		{ "a*b", "star.ics" },
		{ "c?d", "question.ics" },
		{ "[e]", "set.ics" },
		{ "say \"hi\"", "quote.ics" },
		{ "it's", "quote.ics" },
		{ "c:\\dir", "backslash.ics" },
		// a plain letter after the token: "a*b", "axxb" and "say"
		{ "a", "quote.ics,star-like.ics,star.ics" },
	};
	for (size_t i = 0; i < sizeof(kCases) / sizeof(kCases[0]); i++) {
		BString text;
		text.SetToFormat("%s %s", token, kCases[i].suffix);
		std::vector<std::string> names;
		status_t status = find_names(fixture, text.String(), &names);
		if (status != B_OK || joined(names) != kCases[i].names) {
			BString pattern;
			CalSearch::BuildPattern(text.String(), &pattern);
			printf("  case %zu: \"%s\" (pattern \"%s\") -> %s: \"%s\"\n", i,
				text.String(), pattern.String(), strerror(status),
				joined(names).c_str());
		}
		CHECK_STATUS(status, B_OK);
		CHECK_STR_EQ(joined(names).c_str(), kCases[i].names);
	}
}


TEST_WITH_TIMEOUT(CalBQuerySearchLongText, 300)
{
	// A text longer than the file system's limit for a query value is cut
	// and still answers.
	Fixture fixture;
	set_up(&fixture, "query-long");
	if (fixture.status != B_OK)
		SKIP(fixture.reason.String());
	BString summary(fixture.token);
	for (int32 i = 0; i < 200; i++)
		summary << "x";
	CHECK_STATUS(make_file(fixture, "long.ics", summary.String(), NULL),
		B_OK);
	BString text(summary);
	for (int32 i = 0; i < 100; i++)
		text << "y";
	std::vector<std::string> names;
	CHECK_STATUS(find_names(fixture, text.String(), &names), B_OK);
	CHECK_STR_EQ(joined(names).c_str(), "long.ics");
}


TEST_WITH_TIMEOUT(CalBQuerySearchLocationNeedsStart, 300)
{
	// The location half walks the CAL:start index: a file without
	// CAL:start (which the store's reader skips anyway) is found by its
	// summary only.
	Fixture fixture;
	set_up(&fixture, "query-no-start");
	if (fixture.status != B_OK)
		SKIP(fixture.reason.String());
	BString text;
	text.SetToFormat("Room %s", fixture.token.String());
	CHECK_STATUS(make_file(fixture, "location-only.ics", "Meeting",
		text.String(), true), B_OK);
	CHECK_STATUS(make_file(fixture, "summary-only.ics", text.String(), NULL,
		true), B_OK);
	std::vector<std::string> names;
	CHECK_STATUS(find_names(fixture, fixture.token.String(), &names), B_OK);
	CHECK_STR_EQ(joined(names).c_str(), "summary-only.ics");
}
