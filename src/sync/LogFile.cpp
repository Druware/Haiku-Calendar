/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "LogFile.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>


CalLogFile::CalLogFile()
	:
	fFile(-1),
	fSize(0)
{
	pthread_mutex_init(&fLock, NULL);
}


CalLogFile::~CalLogFile()
{
	if (fFile >= 0)
		close(fFile);
	pthread_mutex_destroy(&fLock);
}


status_t
CalLogFile::Open(const char* path)
{
	if (path == NULL || path[0] == '\0')
		return B_BAD_VALUE;
	pthread_mutex_lock(&fLock);
	fPath = path;
	struct stat st;
	if (stat(path, &st) == 0 && st.st_size > kMaxBytes)
		_Rotate();
	if (fFile < 0)
		fFile = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
	status_t status = fFile >= 0 ? B_OK : errno;
	fSize = fFile >= 0 && fstat(fFile, &st) == 0 ? st.st_size : 0;
	pthread_mutex_unlock(&fLock);
	return status;
}


void
CalLogFile::Consume(int32 level, const char* component, status_t error,
	const char* message)
{
	time_t now = time(NULL);
	struct tm utc;
	gmtime_r(&now, &utc);
	char line[1400];
	int length = snprintf(line, sizeof(line),
		"%04d-%02d-%02d %02d:%02d:%02d %s %s %s%s%s%s", utc.tm_year + 1900,
		utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec,
		CalLog::LevelName(level), component, message,
		error != B_OK ? " (" : "", error != B_OK ? strerror(error) : "",
		error != B_OK ? ")" : "");
	if (length < 0)
		return;
	// A cut line still ends with its newline.
	length = std::min<int>(length, sizeof(line) - 2);
	// One entry is one line, whatever an add-on passed.
	for (int i = 0; i < length; i++) {
		if ((unsigned char)line[i] < 0x20)
			line[i] = ' ';
	}
	line[length++] = '\n';

	pthread_mutex_lock(&fLock);
	if (fFile >= 0) {
		ssize_t written = write(fFile, line, length);
		if (written > 0)
			fSize += written;
		if (fSize > kMaxBytes) {
			_Rotate();
			fFile = open(fPath.String(),
				O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
			fSize = 0;
		}
	}
	pthread_mutex_unlock(&fLock);
}


// With fLock held; closes the file.
void
CalLogFile::_Rotate()
{
	if (fFile >= 0) {
		close(fFile);
		fFile = -1;
	}
	BString backup(fPath);
	backup << ".1";
	rename(fPath.String(), backup.String());
}
