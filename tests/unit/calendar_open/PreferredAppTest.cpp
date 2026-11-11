/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The opt-in binding of calendar files (CalPreferredApp, package CA-12,
// section 5.5): over a fake database, and over the real MIME database on a
// scratch type only. text/calendar is never changed by these tests; the
// last test reads its preferred application before and after the others'
// kind of work to show it.


#include <Mime.h>

#include <EnhancedMail/PimFiles.h>

#include "UnitTest.h"

#include "OpenSupport.h"
#include "../../../src/calendar/model/CalSettings.h"


namespace {


const char* const kScratchType = "text/x-vnd.Druware-EmTest-calendar-open";
const char* const kOurs = "application/x-vnd.Druware-EmTest-calendar_open";
const char* const kOther = "application/x-vnd.Haiku-StyledEdit";


// One type's preferred application, with failures on request.
class FakeMimeDatabase : public CalMimeDatabase {
public:
	FakeMimeDatabase()
		:
		getStatus(B_OK),
		setStatus(B_OK),
		gets(0),
		sets(0)
	{
	}

	virtual status_t GetPreferredApp(const char* type, BString* signature)
	{
		gets++;
		lastType = type;
		if (getStatus != B_OK)
			return getStatus;
		*signature = preferred;
		return B_OK;
	}

	virtual status_t SetPreferredApp(const char* type, const char* signature)
	{
		sets++;
		lastType = type;
		if (setStatus != B_OK)
			return setStatus;
		preferred = signature;
		return B_OK;
	}

	BString		preferred;
	status_t	getStatus;
	status_t	setStatus;
	int32		gets;
	int32		sets;
	BString		lastType;
};


// Removes the scratch type before and after a test.
struct ScratchType {
	ScratchType()
	{
		Remove();
	}

	~ScratchType()
	{
		Remove();
	}

	void Remove()
	{
		BMimeType mime(kScratchType);
		if (mime.InitCheck() == B_OK && mime.IsInstalled())
			mime.Delete();
	}
};


BString
system_preferred(const char* type)
{
	BString signature("(error)");
	CalSystemMimeDatabase database;
	if (database.GetPreferredApp(type, &signature) != B_OK)
		return BString("(error)");
	return signature;
}


}	// namespace


TEST(PreferredAppRemembersAndRestores)
{
	FakeMimeDatabase database;
	database.preferred = kOther;
	CalSettings settings;
	CHECK(!CalPreferredApp::InEffect(settings));

	CHECK_STATUS(CalPreferredApp::Use(database, kScratchType, kOurs,
		&settings), B_OK);
	CHECK(CalPreferredApp::InEffect(settings));
	CHECK_STR_EQ(settings.PreviousCalendarApp().String(), kOther);
	CHECK_STR_EQ(database.preferred.String(), kOurs);
	CHECK_STR_EQ(database.lastType.String(), kScratchType);

	// Again while in effect: set again, the remembered one kept.
	database.preferred = "application/x-vnd.someone-else";
	CHECK_STATUS(CalPreferredApp::Use(database, kScratchType, kOurs,
		&settings), B_OK);
	CHECK_STR_EQ(settings.PreviousCalendarApp().String(), kOther);
	CHECK_STR_EQ(database.preferred.String(), kOurs);

	bool restored = false;
	CHECK_STATUS(CalPreferredApp::StopUsing(database, kScratchType, kOurs,
		&settings, &restored), B_OK);
	CHECK(restored);
	CHECK(!CalPreferredApp::InEffect(settings));
	CHECK_STR_EQ(database.preferred.String(), kOther);

	// Not in effect: nothing is asked or changed.
	int32 gets = database.gets;
	int32 sets = database.sets;
	CHECK_STATUS(CalPreferredApp::StopUsing(database, kScratchType, kOurs,
		&settings, &restored), B_OK);
	CHECK(!restored);
	CHECK_EQ(database.gets, gets);
	CHECK_EQ(database.sets, sets);
}


TEST(PreferredAppRemembersNone)
{
	FakeMimeDatabase database;
	CalSettings settings;
	CHECK_STATUS(CalPreferredApp::Use(database, kScratchType, kOurs,
		&settings), B_OK);
	CHECK(CalPreferredApp::InEffect(settings));
	CHECK(settings.PreviousCalendarApp().IsEmpty());

	// The "remembered empty" form survives the settings file.
	OpnRig rig;
	CHECK(rig.SetUp("prefnone"));
	CHECK_STATUS(settings.Save(rig.downloads.c_str()), B_OK);
	CalSettings loaded;
	CHECK_STATUS(loaded.Load(rig.downloads.c_str()), B_OK);
	CHECK(CalPreferredApp::InEffect(loaded));
	CHECK(loaded.PreviousCalendarApp().IsEmpty());

	bool restored = false;
	CHECK_STATUS(CalPreferredApp::StopUsing(database, kScratchType, kOurs,
		&loaded, &restored), B_OK);
	CHECK(restored);
	CHECK(database.preferred.IsEmpty());
	CHECK(!CalPreferredApp::InEffect(loaded));

	// Ours already (case aside): there is nothing else to give back.
	CalSettings again;
	database.preferred = BString(kOurs).ToUpper();
	CHECK_STATUS(CalPreferredApp::Use(database, kScratchType, kOurs, &again),
		B_OK);
	CHECK(CalPreferredApp::InEffect(again));
	CHECK(again.PreviousCalendarApp().IsEmpty());
}


TEST(PreferredAppKeepsAChoiceMadeSince)
{
	FakeMimeDatabase database;
	database.preferred = kOther;
	CalSettings settings;
	CHECK_STATUS(CalPreferredApp::Use(database, kScratchType, kOurs,
		&settings), B_OK);
	// The user chose another program in FileTypes meanwhile.
	database.preferred = "application/x-vnd.chosen-later";
	int32 sets = database.sets;
	bool restored = true;
	CHECK_STATUS(CalPreferredApp::StopUsing(database, kScratchType, kOurs,
		&settings, &restored), B_OK);
	CHECK(!restored);
	CHECK_EQ(database.sets, sets);
	CHECK_STR_EQ(database.preferred.String(), "application/x-vnd.chosen-later");
	CHECK(!CalPreferredApp::InEffect(settings));
}


TEST(PreferredAppFailuresChangeNothing)
{
	FakeMimeDatabase database;
	database.preferred = kOther;
	CalSettings settings;

	database.getStatus = B_IO_ERROR;
	CHECK_STATUS(CalPreferredApp::Use(database, kScratchType, kOurs,
		&settings), B_IO_ERROR);
	CHECK(!CalPreferredApp::InEffect(settings));
	CHECK_EQ(database.sets, 0);

	database.getStatus = B_OK;
	database.setStatus = B_PERMISSION_DENIED;
	CHECK_STATUS(CalPreferredApp::Use(database, kScratchType, kOurs,
		&settings), B_PERMISSION_DENIED);
	CHECK(!CalPreferredApp::InEffect(settings));
	CHECK_STR_EQ(database.preferred.String(), kOther);

	database.setStatus = B_OK;
	CHECK_STATUS(CalPreferredApp::Use(database, kScratchType, kOurs,
		&settings), B_OK);
	database.setStatus = B_PERMISSION_DENIED;
	bool restored = true;
	CHECK_STATUS(CalPreferredApp::StopUsing(database, kScratchType, kOurs,
		&settings, &restored), B_PERMISSION_DENIED);
	CHECK(!restored);
	CHECK(CalPreferredApp::InEffect(settings));
	CHECK_STR_EQ(settings.PreviousCalendarApp().String(), kOther);
	database.setStatus = B_OK;
	database.getStatus = B_IO_ERROR;
	CHECK_STATUS(CalPreferredApp::StopUsing(database, kScratchType, kOurs,
		&settings, &restored), B_IO_ERROR);
	CHECK(CalPreferredApp::InEffect(settings));

	CHECK_STATUS(CalPreferredApp::Use(database, kScratchType, "", &settings),
		B_BAD_VALUE);
	CHECK_STATUS(CalPreferredApp::Use(database, kScratchType, kOurs, NULL),
		B_BAD_VALUE);
}


TEST(PreferredAppOnTheSystemDatabaseScratchTypeOnly)
{
	BString calendarBefore = system_preferred(EM_PIM_EVENT_TYPE);
	{
		ScratchType cleanup;
		BMimeType mime(kScratchType);
		CHECK_STATUS(mime.InitCheck(), B_OK);
		CHECK_STATUS(mime.Install(), B_OK);
		CalSystemMimeDatabase database;

		// None at first; removing what is not there is no error.
		BString preferred("x");
		CHECK_STATUS(database.GetPreferredApp(kScratchType, &preferred),
			B_OK);
		CHECK(preferred.IsEmpty());
		CHECK_STATUS(database.SetPreferredApp(kScratchType, ""), B_OK);

		CalSettings settings;
		CHECK_STATUS(CalPreferredApp::Use(database, kScratchType, kOurs,
			&settings), B_OK);
		CHECK(system_preferred(kScratchType).ICompare(kOurs) == 0);
		bool restored = false;
		CHECK_STATUS(CalPreferredApp::StopUsing(database, kScratchType,
			kOurs, &settings, &restored), B_OK);
		CHECK(restored);
		CHECK(system_preferred(kScratchType).IsEmpty());

		CHECK_STATUS(database.SetPreferredApp(kScratchType, kOther), B_OK);
		CHECK_STATUS(CalPreferredApp::Use(database, kScratchType, kOurs,
			&settings), B_OK);
		CHECK(settings.PreviousCalendarApp().ICompare(kOther) == 0);
		CHECK(system_preferred(kScratchType).ICompare(kOurs) == 0);
		CHECK_STATUS(CalPreferredApp::StopUsing(database, kScratchType,
			kOurs, &settings, &restored), B_OK);
		CHECK(restored);
		CHECK(system_preferred(kScratchType).ICompare(kOther) == 0);
	}
	BMimeType gone(kScratchType);
	CHECK(!gone.IsInstalled());
	CHECK(system_preferred(EM_PIM_EVENT_TYPE) == calendarBefore);
}
