/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalLog: a sink gets the formatted entry, the minimum level filters, and
// the level names.


#include <string>
#include <vector>

#include <HaikuCalendar/Log.h>

#include "UnitTest.h"


namespace {


struct Entry {
	int32		level;
	std::string	component;
	status_t	error;
	std::string	message;
};


class Recorder : public CalLogSink {
public:
	virtual	void			Consume(int32 level, const char* component,
								status_t error, const char* message)
	{
		Entry entry = { level, component, error, message };
		entries.push_back(entry);
	}

			std::vector<Entry>	entries;
};


}	// namespace


TEST(LogSinkAndMinLevel)
{
	Recorder recorder;
	CalLog::SetSink(&recorder);
	CalLog::SetMinLevel(kCalLogInfo);
	CalLog::Write(kCalLogDebug, "test", B_OK, "dropped");
	CalLog::Write(kCalLogWarning, "test.part", B_BAD_VALUE, "value %d of %s",
		7, "nine");
	CalLog::Write(kCalLogError, NULL, B_OK, "%s", "");
	CalLog::SetSink(NULL);
	CalLog::SetMinLevel(kCalLogDebug);

	CHECK_EQ(recorder.entries.size(), (size_t)2);
	CHECK_EQ(recorder.entries[0].level, (int32)kCalLogWarning);
	CHECK_EQ(recorder.entries[0].component, std::string("test.part"));
	CHECK_EQ(recorder.entries[0].error, (status_t)B_BAD_VALUE);
	CHECK_EQ(recorder.entries[0].message, std::string("value 7 of nine"));
	CHECK_EQ(recorder.entries[1].component, std::string(""));
	CHECK_EQ(recorder.entries[1].message, std::string(""));

	CHECK_STR_EQ(CalLog::LevelName(kCalLogDebug), "DEBUG");
	CHECK_STR_EQ(CalLog::LevelName(kCalLogInfo), "INFO");
	CHECK_STR_EQ(CalLog::LevelName(kCalLogWarning), "WARNING");
	CHECK_STR_EQ(CalLog::LevelName(kCalLogError), "ERROR");
	CHECK_STR_EQ(CalLog::LevelName(99), "UNKNOWN");
}
