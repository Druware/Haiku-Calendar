/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_CALENDAR_LOG_H
#define HAIKU_CALENDAR_LOG_H


// The log of the calendar programs (standalone-calendar.md 2.1), in place
// of the Enhanced Mail kit's EmLogger. There is no redactor: callers never
// pass a URL, a path or an event's text. With no sink installed, entries
// at or above the minimum level go to stderr as one line in dev builds
// and are dropped in release builds. Thread safe.


#include <SupportDefs.h>


enum CalLogLevel {
	kCalLogDebug = 0,
	kCalLogInfo,
	kCalLogWarning,
	kCalLogError
};


// Receives every entry at or above the minimum level, formatted, on the
// writer's thread.
class CalLogSink {
public:
	virtual					~CalLogSink();
	virtual	void			Consume(int32 level, const char* component,
								status_t error, const char* message) = 0;
};


class CalLog {
public:
	// The previous sink may be destroyed once this returns.
	static	void			SetSink(CalLogSink* sink);
	static	void			SetMinLevel(int32 level);	// default kCalLogInfo, dev builds kCalLogDebug

	static	const char*		LevelName(int32 level);		// "DEBUG" "INFO" "WARNING" "ERROR"
	// error B_OK when not applicable.
	static	void			Write(int32 level, const char* component,
								status_t error, const char* format, ...)
								__attribute__((format(printf, 4, 5)));
};


#endif	// HAIKU_CALENDAR_LOG_H
