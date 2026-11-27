/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_SYNC_LOG_FILE_H
#define CAL_SYNC_LOG_FILE_H


// The sync server's CalLog sink (standalone-calendar.md 6.6): one line per
// entry, "YYYY-MM-DD HH:MM:SS LEVEL component message (status name)", the
// status part only for an error, written with one write(2) each (nothing
// is buffered). The time is UTC: the local zone would need localtime_r,
// which the server must not call while its zone resolver runs (5.7). The
// file is created mode 0600. When it is larger than kMaxBytes at Open and
// whenever a line takes it past kMaxBytes, it is renamed to <path>.1
// (replacing the old backup) and a new one is started. Thread safe.


#include <pthread.h>

#include <String.h>

#include <HaikuCalendar/Log.h>


class CalLogFile : public CalLogSink {
public:
	static constexpr off_t	kMaxBytes = 1024 * 1024;

							CalLogFile();
	virtual					~CalLogFile();

			status_t		Open(const char* path);

	virtual	void			Consume(int32 level, const char* component,
								status_t error, const char* message);

private:
			void			_Rotate();

			pthread_mutex_t	fLock;
			BString			fPath;
			int				fFile;
			off_t			fSize;
};


#endif	// CAL_SYNC_LOG_FILE_H
