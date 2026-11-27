/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The ical add-on's local files (standalone-calendar.md 8.3): the
// modification time as the validator, the size limit, the content check,
// missing and unreadable files; and the content check itself (8.2).


#include <string>

#include <sys/stat.h>
#include <utime.h>

#include "IcalFetch.h"
#include "../../support/ScratchUtil.h"
#include "TestSupport.h"
#include "UnitTest.h"


namespace {


status_t
fetch_path(TestHost& host, const std::string& path, CalFetchRequest* request,
	CalFetchResult* result)
{
	IcalFetchContext context = { &host.host, NULL, IcalHttpGet };
	return IcalFetch(context, path.c_str(), request, result);
}


std::string
mtime_validator(const std::string& path)
{
	struct stat st;
	if (stat(path.c_str(), &st) != 0)
		return "";
	BString text;
	text.SetToFormat("mtime:%" B_PRId64, (int64)st.st_mtime);
	return text.String();
}


}	// namespace


TEST(FileFetchAndModificationTime)
{
	std::string dir = reset_scratch("FileFetchAndModificationTime");
	std::string path = dir + "/feed.ics";
	CHECK(write_file(path, kTestCalendar));
	struct utimbuf times = { 1790000000, 1790000000 };
	CHECK(utime(path.c_str(), &times) == 0);

	TestHost host;
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;
	init_fetch(&request, &result, &calendar);
	CHECK_STATUS(fetch_path(host, path, &request, &result), B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_OK);
	CHECK_STR_EQ(calendar.String(), kTestCalendar);
	CHECK_STR_EQ(result.last_modified, "mtime:1790000000");
	CHECK_STR_EQ(result.etag, "");

	// The same time: not modified, nothing read.
	BString again;
	init_fetch(&request, &result, &again, "", "mtime:1790000000");
	CHECK_STATUS(fetch_path(host, path, &request, &result), B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_NOT_MODIFIED);
	CHECK(again.IsEmpty());

	// A new time: read again, the new validator.
	times.modtime = 1790000100;
	CHECK(utime(path.c_str(), &times) == 0);
	init_fetch(&request, &result, &again, "", "mtime:1790000000");
	CHECK_STATUS(fetch_path(host, path, &request, &result), B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_OK);
	CHECK_STR_EQ(result.last_modified, mtime_validator(path).c_str());
	CHECK_STR_EQ(result.last_modified, "mtime:1790000100");

	// The log names neither the path nor the file.
	CHECK(!host.LogsContain(dir.c_str()));
	CHECK(!host.LogsContain("feed.ics"));
	CHECK(host.LogsContain("local file"));
	remove_scratch("FileFetchAndModificationTime");
}


TEST(FileSizeLimit)
{
	std::string dir = reset_scratch("FileSizeLimit");
	std::string path = dir + "/big.ics";
	std::string text = kTestCalendar;
	CHECK(write_file(path, text));

	TestHost host;
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;
	init_fetch(&request, &result, &calendar);
	request.max_bytes = text.size() - 1;
	CHECK_STATUS(fetch_path(host, path, &request, &result),
		B_BUFFER_OVERFLOW);
	CHECK_EQ(result.error_class, (int32)CAL_ERR_TOO_LARGE);
	CHECK(BString(result.text).StartsWith("The calendar is larger than"));
	CHECK(calendar.IsEmpty());

	// Exactly the limit is fine.
	init_fetch(&request, &result, &calendar);
	request.max_bytes = text.size();
	CHECK_STATUS(fetch_path(host, path, &request, &result), B_OK);
	CHECK_EQ(calendar.Length(), (int32)text.size());

	// The host's 16 MiB limit is named in MB.
	init_fetch(&request, &result, &calendar);
	std::string huge(16 * 1024 * 1024 + 1, ' ');
	CHECK(write_file(path, huge));
	CHECK_STATUS(fetch_path(host, path, &request, &result),
		B_BUFFER_OVERFLOW);
	CHECK_STR_EQ(result.text, "The calendar is larger than 16 MB");
	remove_scratch("FileSizeLimit");
}


TEST(FileMissingUnreadableNotACalendar)
{
	std::string dir = reset_scratch("FileMissingUnreadableNotACalendar");
	TestHost host;
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;

	init_fetch(&request, &result, &calendar);
	CHECK_STATUS(fetch_path(host, dir + "/missing.ics", &request, &result),
		B_ENTRY_NOT_FOUND);
	CHECK_EQ(result.error_class, (int32)CAL_ERR_LOCAL);
	CHECK_STR_EQ(result.text, "The file was not found");

	// A directory cannot be read as a file.
	init_fetch(&request, &result, &calendar);
	CHECK(fetch_path(host, dir, &request, &result) != B_OK);
	CHECK_EQ(result.error_class, (int32)CAL_ERR_LOCAL);
	CHECK_STR_EQ(result.text, "The file cannot be read");

	std::string page = dir + "/page.ics";
	CHECK(write_file(page, "<!DOCTYPE html><html>Sign in</html>"));
	init_fetch(&request, &result, &calendar);
	CHECK_STATUS(fetch_path(host, page, &request, &result), B_BAD_DATA);
	CHECK_EQ(result.error_class, (int32)CAL_ERR_FORMAT);
	CHECK_STR_EQ(result.text, "The address did not return a calendar");
	CHECK(calendar.IsEmpty());

	std::string empty = dir + "/empty.ics";
	CHECK(write_file(empty, ""));
	init_fetch(&request, &result, &calendar);
	CHECK_STATUS(fetch_path(host, empty, &request, &result), B_BAD_DATA);
	CHECK_EQ(result.error_class, (int32)CAL_ERR_FORMAT);
	remove_scratch("FileMissingUnreadableNotACalendar");
}


TEST(ContentCheck)
{
	CHECK(IcalLooksLikeCalendar("BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n"));
	CHECK(IcalLooksLikeCalendar("begin:vcalendar\n"));
	CHECK(IcalLooksLikeCalendar("\xef\xbb\xbf \r\n\tBEGIN:VCALENDAR"));
	CHECK(!IcalLooksLikeCalendar(""));
	CHECK(!IcalLooksLikeCalendar("   "));
	CHECK(!IcalLooksLikeCalendar("<html>BEGIN:VCALENDAR</html>"));
	CHECK(!IcalLooksLikeCalendar("BEGIN:VCARD\r\n"));
	CHECK(!IcalLooksLikeCalendar("BEGIN:VCALENDA"));
	CHECK(!IcalLooksLikeCalendar("\xef\xbb\xbf\xef\xbb\xbf" "BEGIN:VCALENDAR"));
}
