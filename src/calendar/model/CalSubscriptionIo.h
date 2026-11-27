/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_SUBSCRIPTION_IO_H
#define CAL_SUBSCRIPTION_IO_H


// The file work of the subscription windows (standalone-calendar.md
// section 9), on the cal:io looper so that no window thread writes a file
// or waits for the calendar sync program. Every request reads
// subscriptions.settings afresh through CalSubscriptions, applies the
// change, writes it atomically and answers with kCalSubIoReply. After a
// change it re-keys and sets the colour in the shared CalSettings (under
// its lock), tells the main window (kCalMsgSubscriptionsChanged), starts
// the sync program if needed (CalSyncClient::EnsureRunning) and sends it
// kCalSyncMsgReload. An unreadable file is never overwritten.
//
// Requests (fields kCalSubField*), each answered with kCalSubIoReply:
//   kCalSubIoList     -
//   kCalSubIoAdd      name, url, interval, colour (-1 automatic)
//   kCalSubIoUpdate   id, name, url, interval, colour
//   kCalSubIoRemove   id
//   kCalSubIoRefresh  optional id (absent: every subscription)
// The reply: int32 status; string error (for the user, "" on B_OK);
// string hint (a note that is not a failure of the request, "" if none:
// the sync program is not running); string id (the new one, after an
// add); and the list as it is now, one message "subscription" each with
// id, name, url, int32 interval and int32 colour (-1: automatic).
//
// The URL travels only in these messages and the settings file: it is
// never logged and never part of an error text.


#include <Handler.h>
#include <Messenger.h>
#include <String.h>


class BLocker;
class CalSettings;
class CalSubscriptions;
class CalSyncClient;


enum {
	kCalSubIoList				= 'SuLs',
	kCalSubIoAdd				= 'SuAd',
	kCalSubIoUpdate				= 'SuUp',
	kCalSubIoRemove				= 'SuRm',
	kCalSubIoRefresh			= 'SuRf',
	kCalSubIoReply				= 'SuRp',
	// To the main window after the list changed: int32 "count" (also sent
	// by the application at its start).
	kCalMsgSubscriptionsChanged	= 'CaSn'
};


static const char* const kCalSubFieldStatus = "status";
static const char* const kCalSubFieldError = "error";
static const char* const kCalSubFieldHint = "hint";
static const char* const kCalSubFieldId = "id";
static const char* const kCalSubFieldName = "name";
static const char* const kCalSubFieldUrl = "url";
static const char* const kCalSubFieldInterval = "interval";
static const char* const kCalSubFieldColour = "colour";
static const char* const kCalSubFieldSubscription = "subscription";
static const char* const kCalSubFieldCount = "count";


class CalSubscriptionIo : public BHandler {
public:
	// Nothing is owned; settingsLock may be NULL.
								CalSubscriptionIo(const char* settingsDirectory,
									CalSyncClient& sync, CalSettings& settings,
									BLocker* settingsLock);

	// Gets kCalMsgSubscriptionsChanged.
			void				SetWindow(const BMessenger& window);

	virtual	void				MessageReceived(BMessage* message);

	// The calendar key of a subscription's mirror:
	// "Subscriptions/<CalSubscriptions::DirectoryName(name)>".
	static	BString				KeyOf(const char* name);
	// What the dialog can check before a request: a name that is not
	// empty, an address IcalNormaliseUrl accepts. B_BAD_VALUE with a
	// translated text in *error otherwise (never the address).
	static	status_t			Check(const char* name, const char* url,
									BString* error);

private:
			void				_Handle(BMessage* request);
			status_t			_Add(const BMessage* request,
									CalSubscriptions* list, BString* id,
									BString* error);
			status_t			_Update(const BMessage* request,
									CalSubscriptions* list,
									BString* error);
			void				_SetColour(const char* key, int32 colour);
			BString				_Reload();
			status_t			_Refresh(const char* id, BString* hint);
			void				_AddList(BMessage* reply,
									const CalSubscriptions& list);

			BString				fDirectory;
			CalSyncClient&		fSync;
			CalSettings&		fSettings;
			BLocker*			fSettingsLock;
			BMessenger			fWindow;
};


#endif	// CAL_SUBSCRIPTION_IO_H
