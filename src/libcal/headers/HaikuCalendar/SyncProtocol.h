/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_CALENDAR_SYNC_PROTOCOL_H
#define HAIKU_CALENDAR_SYNC_PROTOCOL_H


// The messages of the calendar sync server calendar_sync
// (kCalSyncSignature; standalone-calendar.md section 6.3). The server
// answers each with B_REPLY carrying int32 kCalSyncFieldError. Status is
// not a message: the server writes the directory attributes of section 5.1
// and the apps' node monitor sees them. B_QUIT_REQUESTED stops it. Header
// only.


#include <SupportDefs.h>


enum {
	// Refresh now. Optional string kCalSyncFieldId (a subscription id;
	// absent means all) and bool kCalSyncFieldForce (ignore the
	// validators). Reply error: B_OK queued, B_NAME_NOT_FOUND an unknown
	// id, B_BUSY already queued or running (still fine).
	kCalSyncMsgRefresh	= 'CsRf',
	// subscriptions.settings changed: re-read it, reconcile the
	// directories, refresh the new and changed ones. No fields.
	kCalSyncMsgReload	= 'CsRl'
};


static const char* const kCalSyncFieldId = "id";
static const char* const kCalSyncFieldForce = "force";
static const char* const kCalSyncFieldError = "error";


#endif	// HAIKU_CALENDAR_SYNC_PROTOCOL_H
