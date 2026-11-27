/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The built ical add-on (build/<config>/addons/sources/ical) through its
// entry points, as the server loads it: the info, the address table of
// cal_source_create (standalone-calendar.md 8.1), and fetches of a file
// and over HTTP with the client linked into the shared object.


#include <stdio.h>

#include <string>
#include <thread>

#include <FindDirectory.h>
#include <Message.h>
#include <Path.h>
#include <image.h>

#include "../../support/ScratchUtil.h"
#include "TestSupport.h"
#include "UnitTest.h"


namespace {


const char* const kAddOnPath = EM_BUILD_DIR "/addons/sources/ical";


struct AddOn {
	AddOn()
		:
		image(load_add_on(kAddOnPath)),
		version(NULL),
		info(NULL),
		create(NULL)
	{
		if (image < 0)
			return;
		get_image_symbol(image, CAL_SOURCE_SYMBOL_ABI_VERSION,
			B_SYMBOL_TYPE_TEXT, (void**)&version);
		get_image_symbol(image, CAL_SOURCE_SYMBOL_INFO, B_SYMBOL_TYPE_TEXT,
			(void**)&info);
		get_image_symbol(image, CAL_SOURCE_SYMBOL_CREATE, B_SYMBOL_TYPE_TEXT,
			(void**)&create);
	}

	~AddOn()
	{
		if (image >= 0)
			unload_add_on(image);
	}

	bool Ok() const
	{
		return image >= 0 && version != NULL && info != NULL
			&& create != NULL;
	}

	// cal_source_create with settings "url" = url (none when NULL).
	status_t Create(TestHost& host, const char* url,
		CalSourceInstance** instance, const CalSourceOps** ops)
	{
		BMessage settings;
		if (url != NULL)
			settings.AddString("url", url);
		*instance = NULL;
		*ops = NULL;
		return create(&host.host, &settings, instance, ops);
	}

	image_id					image;
	cal_source_abi_version_func	version;
	cal_source_info_func		info;
	cal_source_create_func		create;
};


}	// namespace


TEST(AddOnInfo)
{
	AddOn addOn;
	CHECK(addOn.Ok());
	CHECK_EQ(addOn.version(), (uint32)CAL_SOURCE_ABI_VERSION);
	const CalSourceInfo* info = addOn.info();
	CHECK(info != NULL);
	CHECK(CAL_HAS(info, min_interval));
	CHECK_EQ(info->abi_major, (uint32)CAL_SOURCE_ABI_MAJOR);
	CHECK_STR_EQ(info->id, "ical");
	CHECK_STR_EQ(info->schemes, "http,https,webcal,webcals,file");
	CHECK_STR_EQ(info->file_types, "text/calendar,.ics");
	CHECK_EQ(info->min_interval, (int32)900);
	// Only the entry points are exported (hidden visibility, the private
	// archives and libcal.a excluded).
	void* symbol = NULL;
	CHECK(get_image_symbol(addOn.image, "IcalNormaliseUrl",
		B_SYMBOL_TYPE_ANY, &symbol) != B_OK);
}


TEST(AddOnCreateAddressTable)
{
	AddOn addOn;
	CHECK(addOn.Ok());
	std::string tooLong = "https://example.com/" + std::string(2048, 'a');
	const char* const accepted[] = {
		"webcal://example.com/a.ics",
		"webcals://example.com/a.ics",
		"http://example.com/a.ics",
		"https://example.com/a.ics?token=t0k3n",
		"file:///boot/home/x.ics",
		"/boot/home/x.ics",
		"~/x.ics",
	};
	for (size_t i = 0; i < sizeof(accepted) / sizeof(accepted[0]); i++) {
		TestHost host;
		CalSourceInstance* instance;
		const CalSourceOps* ops;
		CHECK_STATUS(addOn.Create(host, accepted[i], &instance, &ops), B_OK);
		CHECK(instance != NULL && ops != NULL);
		CHECK(CAL_HAS(ops, destroy));
		CHECK(host.error.empty());
		ops->destroy(instance);
	}

	const char* const refused[] = {
		"",
		"feeds/x.ics",
		"https://user:secret@example.com/a.ics",
		"ftp://example.com/x.ics",
		"https://example.com/a\x01.ics",
		"https://",
		tooLong.c_str(),
		NULL,	// no "url" at all
	};
	for (size_t i = 0; i < sizeof(refused) / sizeof(refused[0]); i++) {
		TestHost host;
		CalSourceInstance* instance;
		const CalSourceOps* ops;
		CHECK_STATUS(addOn.Create(host, refused[i], &instance, &ops),
			B_BAD_VALUE);
		CHECK(instance == NULL);
		CHECK(!host.error.empty());
		// The text never holds the address.
		CHECK(host.error.find("example.com") == std::string::npos);
		CHECK(host.error.find("secret") == std::string::npos);
	}
}


TEST(AddOnFetchFile)
{
	std::string dir = reset_scratch("AddOnFetchFile");
	std::string path = dir + "/my feed.ics";
	CHECK(write_file(path, kTestCalendar));
	AddOn addOn;
	CHECK(addOn.Ok());
	TestHost host;
	CalSourceInstance* instance;
	const CalSourceOps* ops;
	std::string url = "file://" + dir + "/my%20feed.ics";
	CHECK_STATUS(addOn.Create(host, url.c_str(), &instance, &ops), B_OK);
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;
	init_fetch(&request, &result, &calendar);
	status_t status = ops->fetch(instance, &request, &result);
	ops->destroy(instance);
	CHECK_STATUS(status, B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_OK);
	CHECK_STR_EQ(calendar.String(), kTestCalendar);
	CHECK(BString(result.last_modified).StartsWith("mtime:"));
	CHECK(!host.LogsContain("feed"));
	remove_scratch("AddOnFetchFile");
}


TEST(AddOnFetchHttpAndCancel)
{
	TestHttpServer* serverPointer = NULL;
	TestHttpServer server([&serverPointer](const std::string& head,
			BSocket& socket) {
		if (head.find("GET /never ") == 0) {
			serverPointer->Wait(30000000);
			return;
		}
		TestHttpServer::Answer(socket, "200 OK", "ETag: \"e\"\r\n",
			kTestCalendar);
	});
	serverPointer = &server;
	CHECK_STATUS(server.Start(), B_OK);
	AddOn addOn;
	CHECK(addOn.Ok());

	TestHost host;
	CalSourceInstance* instance;
	const CalSourceOps* ops;
	CHECK_STATUS(addOn.Create(host, server.Url("/feed").c_str(), &instance,
		&ops), B_OK);
	CalFetchRequest request;
	CalFetchResult result;
	BString calendar;
	init_fetch(&request, &result, &calendar);
	status_t status = ops->fetch(instance, &request, &result);
	ops->destroy(instance);
	CHECK_STATUS(status, B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_OK);
	CHECK_STR_EQ(calendar.String(), kTestCalendar);
	CHECK_STR_EQ(result.etag, "\"e\"");

	// CalSourceOps::cancel from another thread ends a fetch that waits.
	CHECK_STATUS(addOn.Create(host, server.Url("/never").c_str(), &instance,
		&ops), B_OK);
	init_fetch(&request, &result, &calendar);
	bigtime_t start = system_time();
	std::thread canceller([ops, instance]() {
		snooze(300000);
		ops->cancel(instance);
	});
	status = ops->fetch(instance, &request, &result);
	canceller.join();
	ops->destroy(instance);
	CHECK_STATUS(status, B_CANCELED);
	CHECK_EQ(result.error_class, (int32)CAL_ERR_CANCELLED);
	CHECK(system_time() - start < 2000000);
	CHECK(!host.LogsContain("/feed"));
	CHECK(!host.LogsContain("/never"));
}


// #pragma mark - the internet (EM_IT_HOST set; standalone-calendar.md 11,
// phase 7 manual checks, packaging/TESTING.txt)


namespace {


// A public feed that sends Last-Modified, answers If-Modified-Since with
// 304 and redirects http:// to https:// (docs/spikes/standalone-calendar.md).
const char* const kRealFeedHost = "www.officeholidays.com";
const char* const kRealFeedPath = "/ics/usa";


status_t
fetch_once(AddOn& addOn, TestHost& host, const std::string& url,
	CalFetchResult* result, BString* calendar, const char* lastModified = "")
{
	CalSourceInstance* instance;
	const CalSourceOps* ops;
	status_t status = addOn.Create(host, url.c_str(), &instance, &ops);
	if (status != B_OK)
		return status;
	CalFetchRequest request;
	init_fetch(&request, result, calendar, "", lastModified);
	status = ops->fetch(instance, &request, result);
	ops->destroy(instance);
	return status;
}


}	// namespace


INTEGRATION_TEST_WITH_TIMEOUT(RealHttpsFeed, 600)
{
	AddOn addOn;
	CHECK(addOn.Ok());
	TestHost host;
	CalFetchResult result;
	BString calendar;
	std::string webcal = std::string("webcal://") + kRealFeedHost
		+ kRealFeedPath;
	CHECK_STATUS(fetch_once(addOn, host, webcal, &result, &calendar), B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_OK);
	CHECK(calendar.StartsWith("BEGIN:VCALENDAR"));
	CHECK(calendar.FindFirst("BEGIN:VEVENT") > 0);
	CHECK(result.last_modified[0] != '\0');
	printf("    feed: %" B_PRId32 " bytes, Last-Modified %s\n",
		calendar.Length(), result.last_modified);

	// The validator gives 304.
	std::string modified = result.last_modified;
	BString again;
	CHECK_STATUS(fetch_once(addOn, host, webcal, &result, &again,
		modified.c_str()), B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_NOT_MODIFIED);

	// http:// is redirected to https:// and followed.
	BString viaHttp;
	std::string http = std::string("http://") + kRealFeedHost + kRealFeedPath;
	CHECK_STATUS(fetch_once(addOn, host, http, &result, &viaHttp), B_OK);
	CHECK_EQ(result.outcome, (int32)CAL_FETCH_OK);
	CHECK(host.LogsContain("1 redirect"));

	CHECK(host.LogsContain(kRealFeedHost));
	CHECK(!host.LogsContain(kRealFeedPath));
	CHECK(!host.LogsContain("://"));
	printf("%s", host.AllLogs().c_str());
}


INTEGRATION_TEST_WITH_TIMEOUT(RealBadCertificatesRefused, 600)
{
	const char* const hosts[] = {
		"expired.badssl.com", "self-signed.badssl.com",
		"wrong.host.badssl.com", "untrusted-root.badssl.com",
	};
	AddOn addOn;
	CHECK(addOn.Ok());
	for (size_t i = 0; i < sizeof(hosts) / sizeof(hosts[0]); i++) {
		TestHost host;
		CalFetchResult result;
		BString calendar;
		std::string url = std::string("https://") + hosts[i] + "/";
		CHECK_STATUS(fetch_once(addOn, host, url, &result, &calendar),
			B_NOT_ALLOWED);
		CHECK_EQ(result.error_class, (int32)CAL_ERR_TLS);
		CHECK_STR_EQ(result.text, "The server's certificate was refused");
		CHECK(calendar.IsEmpty());
		printf("    %s: %s", hosts[i], host.AllLogs().c_str());
	}
}
