/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalSubscriptionIo.h"

#include <string.h>

#include <Catalog.h>
#include <Locker.h>
#include <Message.h>

#include <HaikuCalendar/Subscriptions.h>

#include "CalSettings.h"
#include "CalSyncClient.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "CalSubscriptionIo"


namespace {


// The type of every subscription the dialog makes (one add-on, section 9).
const char* const kIcalType = "ical";
const char* const kUrlSetting = "url";


// The texts of IcalNormaliseUrl (libcal is untranslated), marked so that
// the catalog has them.
const char* const kUrlErrors[] = {
	B_TRANSLATE_MARK("The address must start with https://, http://, "
		"webcal:// or a file path"),
	B_TRANSLATE_MARK("The address is longer than 2048 bytes"),
	B_TRANSLATE_MARK("The address contains control characters"),
	B_TRANSLATE_MARK("The home folder cannot be found"),
	B_TRANSLATE_MARK("The file path is not valid"),
	B_TRANSLATE_MARK("The address must not contain a user name or password"),
	B_TRANSLATE_MARK("The address has no host name")
};


BString
url_error_text(const BString& error)
{
	for (size_t i = 0; i < sizeof(kUrlErrors) / sizeof(kUrlErrors[0]); i++) {
		if (error == kUrlErrors[i])
			return BString(B_TRANSLATE_NOCOLLECT(kUrlErrors[i]));
	}
	return BString(B_TRANSLATE("The address cannot be used"));
}


BString
with_error(const char* text, status_t status)
{
	BString result(text);
	result.ReplaceFirst("%error%", strerror(status));
	return result;
}


class SettingsLocker {
public:
	SettingsLocker(BLocker* lock)
		:
		fLock(lock)
	{
		if (fLock != NULL)
			fLock->Lock();
	}

	~SettingsLocker()
	{
		if (fLock != NULL)
			fLock->Unlock();
	}

private:
	BLocker*	fLock;
};


}	// namespace


CalSubscriptionIo::CalSubscriptionIo(const char* settingsDirectory,
	CalSyncClient& sync, CalSettings& settings, BLocker* settingsLock)
	:
	BHandler("cal:io subscriptions"),
	fDirectory(settingsDirectory),
	fSync(sync),
	fSettings(settings),
	fSettingsLock(settingsLock)
{
}


void
CalSubscriptionIo::SetWindow(const BMessenger& window)
{
	fWindow = window;
}


void
CalSubscriptionIo::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kCalSubIoList:
		case kCalSubIoAdd:
		case kCalSubIoUpdate:
		case kCalSubIoRemove:
		case kCalSubIoRefresh:
			_Handle(message);
			break;
		default:
			BHandler::MessageReceived(message);
			break;
	}
}


/*static*/ BString
CalSubscriptionIo::KeyOf(const char* name)
{
	BString key("Subscriptions/");
	key << CalSubscriptions::DirectoryName(name);
	return key;
}


/*static*/ status_t
CalSubscriptionIo::Check(const char* name, const char* url, BString* error)
{
	BString trimmed(name);
	if (trimmed.Trim().IsEmpty()) {
		*error = B_TRANSLATE("Enter a name for the subscription.");
		return B_BAD_VALUE;
	}
	BString address(url);
	if (address.Trim().IsEmpty()) {
		*error = B_TRANSLATE("Enter the address of the calendar.");
		return B_BAD_VALUE;
	}
	BString normalised;
	BString urlError;
	if (IcalNormaliseUrl(address.String(), &normalised, &urlError) != B_OK) {
		*error = url_error_text(urlError);
		return B_BAD_VALUE;
	}
	return B_OK;
}


void
CalSubscriptionIo::_Handle(BMessage* request)
{
	CalSubscriptions list;
	BString error;
	BString hint;
	BString id;
	status_t status = list.Load(fDirectory.String());
	if (status == B_ENTRY_NOT_FOUND)
		status = B_OK;
	if (status != B_OK) {
		// Never written over: a newer version's file, or damage the user
		// may want to look at.
		error = B_TRANSLATE("The list of subscriptions cannot be read.");
	}

	bool changed = false;
	if (status == B_OK) {
		switch (request->what) {
			case kCalSubIoAdd:
				status = _Add(request, &list, &id, &error);
				changed = status == B_OK;
				break;
			case kCalSubIoUpdate:
				status = _Update(request, &list, &error);
				changed = status == B_OK;
				break;
			case kCalSubIoRemove:
				status = list.Remove(request->GetString(kCalSubFieldId, ""));
				if (status == B_NAME_NOT_FOUND) {
					error = B_TRANSLATE("This subscription does not exist "
						"any more.");
				} else if (status == B_OK) {
					status = list.Save(fDirectory.String());
					if (status != B_OK) {
						error = with_error(B_TRANSLATE("The subscriptions "
							"could not be saved: %error%"), status);
					}
					changed = status == B_OK;
				}
				break;
			case kCalSubIoRefresh:
				status = _Refresh(request->GetString(kCalSubFieldId, NULL),
					&hint);
				break;
			default:
				break;
		}
	}
	if (changed) {
		BMessage count(kCalMsgSubscriptionsChanged);
		count.AddInt32(kCalSubFieldCount, list.Count());
		fWindow.SendMessage(&count);
		hint = _Reload();
	}

	BMessage reply(kCalSubIoReply);
	reply.AddInt32(kCalSubFieldStatus, status);
	reply.AddString(kCalSubFieldError, error);
	reply.AddString(kCalSubFieldHint, hint);
	reply.AddString(kCalSubFieldId, id);
	_AddList(&reply, list);
	request->SendReply(&reply);
}


status_t
CalSubscriptionIo::_Add(const BMessage* request, CalSubscriptions* list,
	BString* id, BString* error)
{
	const char* name = request->GetString(kCalSubFieldName, "");
	const char* url = request->GetString(kCalSubFieldUrl, "");
	status_t status = Check(name, url, error);
	if (status != B_OK)
		return status;
	CalSubscription subscription;
	subscription.name = name;
	subscription.name.Trim();
	subscription.type = kIcalType;
	BString address(url);
	subscription.settings.AddString(kUrlSetting, address.Trim());
	subscription.interval = request->GetInt32(kCalSubFieldInterval,
		CalSubscriptions::kDefaultInterval);
	status = list->Add(&subscription);
	if (status == B_NAME_IN_USE) {
		*error = B_TRANSLATE("Another subscription has this name.");
		return status;
	}
	if (status != B_OK) {
		*error = B_TRANSLATE("This name or refresh interval cannot be used.");
		return status;
	}
	status = list->Save(fDirectory.String());
	if (status != B_OK) {
		*error = with_error(B_TRANSLATE("The subscriptions could not be "
			"saved: %error%"), status);
		return status;
	}
	*id = subscription.id;
	_SetColour(KeyOf(subscription.name).String(),
		request->GetInt32(kCalSubFieldColour, -1));
	return B_OK;
}


status_t
CalSubscriptionIo::_Update(const BMessage* request, CalSubscriptions* list,
	BString* error)
{
	const CalSubscription* found = list->FindById(
		request->GetString(kCalSubFieldId, ""));
	if (found == NULL) {
		*error = B_TRANSLATE("This subscription does not exist any more.");
		return B_NAME_NOT_FOUND;
	}
	const char* name = request->GetString(kCalSubFieldName, "");
	const char* url = request->GetString(kCalSubFieldUrl, "");
	status_t status = Check(name, url, error);
	if (status != B_OK)
		return status;
	// A copy: the add-on settings and the fields of other versions stay.
	CalSubscription subscription = *found;
	BString oldKey = KeyOf(subscription.name);
	subscription.name = name;
	subscription.name.Trim();
	BString address(url);
	subscription.settings.RemoveName(kUrlSetting);
	subscription.settings.AddString(kUrlSetting, address.Trim());
	subscription.interval = request->GetInt32(kCalSubFieldInterval,
		subscription.interval);
	status = list->Update(subscription);
	if (status == B_NAME_IN_USE) {
		*error = B_TRANSLATE("Another subscription has this name.");
		return status;
	}
	if (status != B_OK) {
		*error = B_TRANSLATE("This name or refresh interval cannot be used.");
		return status;
	}
	status = list->Save(fDirectory.String());
	if (status != B_OK) {
		*error = with_error(B_TRANSLATE("The subscriptions could not be "
			"saved: %error%"), status);
		return status;
	}
	BString newKey = KeyOf(subscription.name);
	{
		// The sync program renames the directory; its tick and colour go
		// with it (section 5.3).
		SettingsLocker locker(fSettingsLock);
		fSettings.RenameKey(oldKey.String(), newKey.String());
	}
	_SetColour(newKey.String(), request->GetInt32(kCalSubFieldColour, -1));
	return B_OK;
}


void
CalSubscriptionIo::_SetColour(const char* key, int32 colour)
{
	SettingsLocker locker(fSettingsLock);
	if (colour >= 0 && colour < CalSettings::kColourCount)
		fSettings.SetColourIndex(key, colour);
	else
		fSettings.ClearColourIndex(key);
}


// After a change: the sync program reads the list again. The hint when it
// cannot be reached.
BString
CalSubscriptionIo::_Reload()
{
	status_t status = fSync.EnsureRunning();
	if (status == B_OK)
		status = fSync.Reload();
	if (status != B_OK)
		return BString(B_TRANSLATE("The calendar sync program is not "
			"running."));
	return BString();
}


status_t
CalSubscriptionIo::_Refresh(const char* id, BString* hint)
{
	status_t status = fSync.EnsureRunning();
	if (status == B_OK)
		status = fSync.Refresh(id, false, true);
	if (status == B_BUSY)
		status = B_OK;	// already queued or running
	if (status == B_NAME_NOT_FOUND) {
		// The sync program has not read the list since the add.
		*hint = B_TRANSLATE("The subscription is not refreshed yet.");
	} else if (status != B_OK) {
		*hint = B_TRANSLATE("The calendar sync program is not running.");
	}
	return status;
}


void
CalSubscriptionIo::_AddList(BMessage* reply, const CalSubscriptions& list)
{
	SettingsLocker locker(fSettingsLock);
	for (int32 i = 0; i < list.Count(); i++) {
		const CalSubscription* subscription = list.At(i);
		BString key = KeyOf(subscription->name);
		BMessage item;
		item.AddString(kCalSubFieldId, subscription->id);
		item.AddString(kCalSubFieldName, subscription->name);
		item.AddString(kCalSubFieldUrl,
			subscription->settings.GetString(kUrlSetting, ""));
		item.AddInt32(kCalSubFieldInterval, subscription->interval);
		item.AddInt32(kCalSubFieldColour,
			fSettings.HasColourOverride(key.String())
				? fSettings.ColourIndex(key.String()) : -1);
		reply->AddMessage(kCalSubFieldSubscription, &item);
	}
}
