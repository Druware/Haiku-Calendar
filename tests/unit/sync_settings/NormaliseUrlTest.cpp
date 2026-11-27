/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// IcalNormaliseUrl: the address table of standalone-calendar.md 8.1 (area
// sync_settings; the function is shared by the dialog and the add-on).


#include <string>

#include <FindDirectory.h>
#include <Path.h>

#include <HaikuCalendar/Subscriptions.h>

#include "UnitTest.h"


TEST(NormaliseUrlAccepted)
{
	BPath home;
	CHECK_STATUS(find_directory(B_USER_DIRECTORY, &home), B_OK);
	std::string homeFile = std::string(home.Path()) + "/feeds/x.ics";
	struct {
		const char*	text;
		const char*	url;
	} const table[] = {
		{ "https://example.com/a.ics", "https://example.com/a.ics" },
		{ "http://example.com/a.ics", "http://example.com/a.ics" },
		{ "HTTPS://Example.com/A.ics", "https://Example.com/A.ics" },
		{ "Http://example.com", "http://example.com" },
		// webcal is https, never http.
		{ "webcal://example.com/a.ics", "https://example.com/a.ics" },
		{ "WebCal://example.com/a.ics", "https://example.com/a.ics" },
		{ "webcals://example.com/a.ics", "https://example.com/a.ics" },
		{ "  https://example.com/a.ics \n", "https://example.com/a.ics" },
		{ "https://example.com:8443/p?token=x@y#f",
			"https://example.com:8443/p?token=x@y#f" },
		{ "https://example.com?q=1", "https://example.com?q=1" },
		{ "https://[::1]:8080/a", "https://[::1]:8080/a" },
		// Local files: an absolute path.
		{ "file:///boot/home/x.ics", "/boot/home/x.ics" },
		{ "FILE:///boot/home/x.ics", "/boot/home/x.ics" },
		{ "file:///boot/home/my%20feed%2Fx.ics", "/boot/home/my feed/x.ics" },
		{ "/boot/home/my%20feed.ics", "/boot/home/my%20feed.ics" },
		{ "/boot/home/x.ics", "/boot/home/x.ics" },
		{ "~/feeds/x.ics", homeFile.c_str() },
	};
	for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
		BString out("junk");
		BString error("junk");
		CHECK_STATUS(IcalNormaliseUrl(table[i].text, &out, &error), B_OK);
		CHECK_STR_EQ(out.String(), table[i].url);
		CHECK(error.IsEmpty());
	}
}


TEST(NormaliseUrlRefused)
{
	const char* const kScheme = "The address must start with https://, "
		"http://, webcal:// or a file path";
	const char* const kNoHost = "The address has no host name";
	const char* const kUser = "The address must not contain a user name or "
		"password";
	const char* const kControl = "The address contains control characters";
	const char* const kPath = "The file path is not valid";
	struct {
		const char*	text;
		const char*	error;
	} const table[] = {
		{ "", kScheme },
		{ "   ", kScheme },
		{ "feeds/x.ics", kScheme },
		{ "./x.ics", kScheme },
		{ "~", kScheme },
		{ "~user/x.ics", kScheme },
		{ "ftp://example.com/x.ics", kScheme },
		{ "javascript:alert(1)", kScheme },
		{ "https:/example.com", kScheme },
		{ "webcal:example.com", kScheme },
		{ "file:boot/x.ics", kScheme },
		{ "file://host/x.ics", kScheme },
		{ "https://", kNoHost },
		{ "https:///x.ics", kNoHost },
		{ "https://?q", kNoHost },
		{ "https://:443/x", kNoHost },
		{ "webcal://", kNoHost },
		{ "https://user:secret@example.com/x.ics", kUser },
		{ "https://user@example.com", kUser },
		{ "https://example.com/a\tb.ics", kControl },
		{ "https://example.com/a\x01.ics", kControl },
		{ "https://example.com/\x7f", kControl },
		{ "https://exam\nple.com/", kControl },
		{ "file:///boot/x%2.ics", kPath },
		{ "file:///boot/x%zz.ics", kPath },
		{ "file:///boot/x%00.ics", kPath },
		{ "file:///boot/x%0a.ics", kPath },
	};
	for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
		BString out("junk");
		BString error;
		CHECK_STATUS(IcalNormaliseUrl(table[i].text, &out, &error),
			B_BAD_VALUE);
		CHECK_STR_EQ(error.String(), table[i].error);
		CHECK(out.IsEmpty());
	}

	BString out;
	BString error;
	CHECK_STATUS(IcalNormaliseUrl(NULL, &out, &error), B_BAD_VALUE);
	CHECK_STR_EQ(error.String(), kScheme);
	CHECK_STATUS(IcalNormaliseUrl("https://x", NULL, &error), B_BAD_VALUE);
	CHECK_STATUS(IcalNormaliseUrl("https://x", &out, NULL), B_BAD_VALUE);
}


TEST(NormaliseUrlLength)
{
	std::string prefix = "https://example.com/";
	std::string fits = prefix + std::string(kIcalMaxUrlBytes - prefix.size(),
		'a');
	BString out;
	BString error;
	CHECK_STATUS(IcalNormaliseUrl(fits.c_str(), &out, &error), B_OK);
	CHECK_EQ((size_t)out.Length(), kIcalMaxUrlBytes);
	// Surrounding white space does not count.
	CHECK_STATUS(IcalNormaliseUrl(("  " + fits + "  ").c_str(), &out,
		&error), B_OK);
	CHECK_STATUS(IcalNormaliseUrl((fits + "a").c_str(), &out, &error),
		B_BAD_VALUE);
	CHECK_STR_EQ(error.String(), "The address is longer than 2048 bytes");
}


TEST(NormaliseUrlErrorHoldsNoAddress)
{
	// A feed address is a credential (8.4): no error text repeats it.
	const char* const texts[] = {
		"https://user:tok3n@example.com/private-tok3n.ics",
		"ftp://example.com/private-tok3n.ics",
		"https://example.com/private-tok3n\t.ics",
		"file:///private-tok3n%zz",
	};
	for (size_t i = 0; i < sizeof(texts) / sizeof(texts[0]); i++) {
		BString out;
		BString error;
		CHECK_STATUS(IcalNormaliseUrl(texts[i], &out, &error), B_BAD_VALUE);
		CHECK(!error.IsEmpty());
		CHECK(error.FindFirst("tok3n") < 0);
		CHECK(error.FindFirst("example") < 0);
	}
}
