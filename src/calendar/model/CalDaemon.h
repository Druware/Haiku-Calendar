/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_DAEMON_H
#define CAL_DAEMON_H


// The Enhanced Mail daemon's names (its generated BuildConfig.h and
// Protocol.h), for the daemon mode the apps keep until it is removed
// (standalone-calendar.md section 4), and the old settings directory that
// calendar.settings is copied from once (section 3.3), which stays.


#include <SupportDefs.h>

#include <HaikuCalendar/BuildConfig.h>


#ifdef CAL_DEV_BUILD
static const char* const kCalOldSettingsDirName = "EnhancedMail-dev";
static const char* const kCalDaemonSignature
	= "application/x-vnd.Druware-EnhancedMailDaemon-dev";
static const char* const kCalDaemonRootName = "calendar-dev";
#else
static const char* const kCalOldSettingsDirName = "EnhancedMail";
static const char* const kCalDaemonSignature = "application/x-vnd.Be-POST";
static const char* const kCalDaemonRootName = "calendar";
#endif

// The daemon's "check now" request and its calendar service (EmService).
enum {
	kCalDaemonMsgCheckNow		= 'EmCn'
};
static const int32 kCalDaemonServiceCalendar = 1 << 3;


#endif	// CAL_DAEMON_H
