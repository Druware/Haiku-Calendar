/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include <HaikuCalendar/Log.h>

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <atomic>

#include <HaikuCalendar/BuildConfig.h>


namespace {


#ifdef CAL_DEV_BUILD
const int32 kDefaultMinLevel = kCalLogDebug;
#else
const int32 kDefaultMinLevel = kCalLogInfo;
#endif

pthread_rwlock_t sSinkLock = PTHREAD_RWLOCK_INITIALIZER;
CalLogSink* sSink = NULL;
std::atomic<int32> sMinLevel(kDefaultMinLevel);


#ifdef CAL_DEV_BUILD
// write(2), not the stdio print calls (tools/check-provenance.sh rule 4).
void
write_stderr(const char* data, size_t length)
{
	while (length > 0) {
		ssize_t written = write(STDERR_FILENO, data, length);
		if (written <= 0)
			return;
		data += written;
		length -= written;
	}
}
#endif


}	// namespace


CalLogSink::~CalLogSink()
{
}


/*static*/ void
CalLog::SetSink(CalLogSink* sink)
{
	// The write lock waits until no thread is inside a sink's Consume().
	pthread_rwlock_wrlock(&sSinkLock);
	sSink = sink;
	pthread_rwlock_unlock(&sSinkLock);
}


/*static*/ void
CalLog::SetMinLevel(int32 level)
{
	sMinLevel = level;
}


/*static*/ const char*
CalLog::LevelName(int32 level)
{
	switch (level) {
		case kCalLogDebug:
			return "DEBUG";
		case kCalLogInfo:
			return "INFO";
		case kCalLogWarning:
			return "WARNING";
		case kCalLogError:
			return "ERROR";
	}
	return "UNKNOWN";
}


/*static*/ void
CalLog::Write(int32 level, const char* component, status_t error,
	const char* format, ...)
{
	if (level < sMinLevel)
		return;
	// shortcut: a message is cut at 1 KiB; enough for the fixed texts the
	// callers pass.
	char message[1024];
	va_list args;
	va_start(args, format);
	if (vsnprintf(message, sizeof(message), format != NULL ? format : "",
			args) < 0)
		message[0] = '\0';
	va_end(args);
	if (component == NULL)
		component = "";

	pthread_rwlock_rdlock(&sSinkLock);
	CalLogSink* sink = sSink;
	if (sink != NULL)
		sink->Consume(level, component, error, message);
	pthread_rwlock_unlock(&sSinkLock);
#ifdef CAL_DEV_BUILD
	if (sink == NULL) {
		char line[1200];
		int length;
		if (error != B_OK) {
			length = snprintf(line, sizeof(line), "%s %s: %s (%s)\n",
				LevelName(level), component, message, strerror(error));
		} else {
			length = snprintf(line, sizeof(line), "%s %s: %s\n",
				LevelName(level), component, message);
		}
		if (length > 0)
			write_stderr(line, strnlen(line, sizeof(line)));
	}
#endif
}
