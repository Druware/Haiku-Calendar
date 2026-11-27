/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include <HaikuCalendar/Subscriptions.h>

#include <ctype.h>
#include <string.h>
#include <sys/stat.h>

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Path.h>

#include <HaikuCalendar/Log.h>
#include <HaikuCalendar/PimFiles.h>
#include <HaikuCalendar/Util.h>


const char* const CalSubscriptions::kFileName = "subscriptions.settings";


namespace {


const char* const kTempName = ".subscriptions.settings.tmp";
const int32 kVersion = 1;

const char* const kFieldVersion = "version";
const char* const kFieldSubscription = "subscription";
const char* const kFieldId = "id";
const char* const kFieldName = "name";
const char* const kFieldType = "type";
const char* const kFieldSettings = "settings";
const char* const kFieldInterval = "interval";

const char* const kKnownSubscriptionFields[] = {
	kFieldId, kFieldName, kFieldType, kFieldSettings, kFieldInterval
};


// 8-4-4-4-12 hexadecimal digits.
bool
valid_id(const char* id)
{
	if (strlen(id) != 36)
		return false;
	for (int i = 0; i < 36; i++) {
		bool dash = i == 8 || i == 13 || i == 18 || i == 23;
		if (dash ? id[i] != '-' : !isxdigit((unsigned char)id[i]))
			return false;
	}
	return true;
}


// An add-on id: [a-z0-9][a-z0-9._-]{0,63} (standalone-calendar.md 7.1).
bool
valid_type(const char* type)
{
	size_t length = strlen(type);
	if (length == 0 || length > 64)
		return false;
	for (size_t i = 0; i < length; i++) {
		char c = type[i];
		bool plain = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
		if (!plain && (i == 0 || (c != '.' && c != '_' && c != '-')))
			return false;
	}
	return true;
}


bool
valid_name(const BString& name)
{
	BString trimmed(name);
	trimmed.Trim();
	return !trimmed.IsEmpty()
		&& (size_t)name.Length() <= CalSubscriptions::kMaxNameBytes
		&& CalIsValidUtf8(name.String(), name.Length());
}


bool
valid_interval(int32 interval)
{
	return interval >= CalSubscriptions::kMinInterval
		&& interval <= CalSubscriptions::kMaxInterval;
}


}	// namespace


CalSubscription::CalSubscription()
	:
	interval(CalSubscriptions::kDefaultInterval)
{
}


CalSubscriptions::CalSubscriptions()
{
}


status_t
CalSubscriptions::Load(const char* directory)
{
	fUnknown.MakeEmpty();
	fList.clear();
	if (directory == NULL || directory[0] == '\0')
		return B_BAD_VALUE;

	BPath path(directory, kFileName);
	status_t status = path.InitCheck();
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_READ_ONLY);
	status = file.InitCheck();
	if (status != B_OK)
		return status;
	off_t size = 0;
	status = file.GetSize(&size);
	if (status != B_OK)
		return status;
	if (size <= 0 || size > kMaxFileSize)
		return B_BAD_DATA;
	BMessage loaded;
	int32 version = 0;
	if (loaded.Unflatten(&file) != B_OK
		|| loaded.FindInt32(kFieldVersion, &version) != B_OK
		|| version != kVersion)
		return B_BAD_DATA;

	int32 dropped = 0;
	BMessage entry;
	for (int32 i = 0; loaded.FindMessage(kFieldSubscription, i, &entry)
			== B_OK; i++) {
		CalSubscription subscription;
		const char* text;
		if (entry.FindString(kFieldId, &text) == B_OK)
			subscription.id = text;
		if (entry.FindString(kFieldName, &text) == B_OK)
			subscription.name = text;
		if (entry.FindString(kFieldType, &text) == B_OK)
			subscription.type = text;
		entry.FindMessage(kFieldSettings, &subscription.settings);
		int32 interval;
		if (entry.FindInt32(kFieldInterval, &interval) == B_OK
			&& valid_interval(interval))
			subscription.interval = interval;
		for (size_t k = 0; k < sizeof(kKnownSubscriptionFields)
				/ sizeof(kKnownSubscriptionFields[0]); k++) {
			entry.RemoveName(kKnownSubscriptionFields[k]);
		}
		subscription.unknown = entry;

		if (!valid_id(subscription.id.String())
			|| FindById(subscription.id.String()) != NULL
			|| _Check(subscription, -1) != B_OK) {
			dropped++;
			continue;
		}
		fList.push_back(subscription);
	}
	if (dropped > 0) {
		CalLog::Write(kCalLogWarning, "cal.subscriptions", B_BAD_DATA,
			"%" B_PRId32 " invalid subscriptions ignored", dropped);
	}

	loaded.RemoveName(kFieldVersion);
	loaded.RemoveName(kFieldSubscription);
	fUnknown = loaded;
	return B_OK;
}


status_t
CalSubscriptions::Save(const char* directory) const
{
	if (directory == NULL || directory[0] == '\0')
		return B_BAD_VALUE;
	status_t status = create_directory(directory, 0700);
	if (status != B_OK)
		return status;

	BMessage settings(fUnknown);
	settings.AddInt32(kFieldVersion, kVersion);
	for (size_t i = 0; i < fList.size(); i++) {
		const CalSubscription& subscription = fList[i];
		BMessage entry(subscription.unknown);
		entry.AddString(kFieldId, subscription.id);
		entry.AddString(kFieldName, subscription.name);
		entry.AddString(kFieldType, subscription.type);
		entry.AddMessage(kFieldSettings, &subscription.settings);
		entry.AddInt32(kFieldInterval, subscription.interval);
		settings.AddMessage(kFieldSubscription, &entry);
	}

	BPath path(directory, kFileName);
	BPath temp(directory, kTempName);
	if ((status = path.InitCheck()) != B_OK
		|| (status = temp.InitCheck()) != B_OK) {
		return status;
	}
	BFile file(temp.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status = file.InitCheck();
	if (status == B_OK)
		status = file.SetPermissions(S_IRUSR | S_IWUSR);
	if (status == B_OK)
		status = settings.Flatten(&file);
	if (status == B_OK)
		status = file.Sync();
	file.Unset();
	BEntry entry(temp.Path());
	if (status == B_OK)
		status = entry.Rename(path.Path(), true);
	if (status != B_OK)
		entry.Remove();
	return status;
}


int32
CalSubscriptions::Count() const
{
	return (int32)fList.size();
}


const CalSubscription*
CalSubscriptions::At(int32 index) const
{
	if (index < 0 || index >= Count())
		return NULL;
	return &fList[index];
}


const CalSubscription*
CalSubscriptions::FindById(const char* id) const
{
	for (size_t i = 0; id != NULL && i < fList.size(); i++) {
		if (fList[i].id == id)
			return &fList[i];
	}
	return NULL;
}


status_t
CalSubscriptions::Add(CalSubscription* subscription)
{
	if (subscription == NULL)
		return B_BAD_VALUE;
	status_t status = _Check(*subscription, -1);
	if (status != B_OK)
		return status;
	subscription->id = CalNewUuid();
	fList.push_back(*subscription);
	return B_OK;
}


status_t
CalSubscriptions::Update(const CalSubscription& subscription)
{
	for (size_t i = 0; i < fList.size(); i++) {
		if (fList[i].id != subscription.id)
			continue;
		status_t status = _Check(subscription, (int32)i);
		if (status == B_OK)
			fList[i] = subscription;
		return status;
	}
	return B_NAME_NOT_FOUND;
}


status_t
CalSubscriptions::Remove(const char* id)
{
	for (size_t i = 0; id != NULL && i < fList.size(); i++) {
		if (fList[i].id == id) {
			fList.erase(fList.begin() + i);
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


/*static*/ BString
CalSubscriptions::DirectoryName(const char* name)
{
	return CalPimStore::SanitiseName(name, "Subscription");
}


// Name, type and interval of subscription, and its directory name against
// every entry but the one at skip.
status_t
CalSubscriptions::_Check(const CalSubscription& subscription, int32 skip)
	const
{
	if (!valid_name(subscription.name)
		|| !valid_type(subscription.type.String())
		|| !valid_interval(subscription.interval))
		return B_BAD_VALUE;
	BString directory = DirectoryName(subscription.name);
	for (size_t i = 0; i < fList.size(); i++) {
		if ((int32)i != skip
			&& DirectoryName(fList[i].name).ICompare(directory) == 0)
			return B_NAME_IN_USE;
	}
	return B_OK;
}


// #pragma mark - IcalNormaliseUrl


namespace {


const char* const kBadAddress = "The address must start with https://, "
	"http://, webcal:// or a file path";


bool
has_prefix(const BString& text, const char* prefix)
{
	return text.ICompare(prefix, strlen(prefix)) == 0;
}


int
hex_value(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}


// %XX to bytes; false for a broken escape or a decoded control character.
bool
percent_decode(const char* text, BString* out)
{
	out->Truncate(0);
	for (const char* p = text; *p != '\0'; p++) {
		unsigned char c = *p;
		if (c == '%') {
			int high = hex_value(p[1]);
			int low = high < 0 ? -1 : hex_value(p[2]);
			if (low < 0)
				return false;
			c = (unsigned char)(high * 16 + low);
			p += 2;
		}
		if (c < 0x20 || c == 0x7f)
			return false;
		out->Append((const char*)&c, 1);
	}
	return true;
}


}	// namespace


status_t
IcalNormaliseUrl(const char* text, BString* out, BString* error)
{
	if (out == NULL || error == NULL)
		return B_BAD_VALUE;
	out->Truncate(0);
	error->Truncate(0);
	BString url(text != NULL ? text : "");
	url.Trim();
	if ((size_t)url.Length() > kIcalMaxUrlBytes) {
		*error = "The address is longer than 2048 bytes";
		return B_BAD_VALUE;
	}
	for (int32 i = 0; i < url.Length(); i++) {
		unsigned char c = url.ByteAt(i);
		if (c < 0x20 || c == 0x7f) {
			*error = "The address contains control characters";
			return B_BAD_VALUE;
		}
	}

	// Local files.
	const char* path = NULL;
	bool encoded = false;	// only file:// addresses are percent-encoded
	BString home;
	if (has_prefix(url, "file://")) {
		path = url.String() + strlen("file://");
		encoded = true;
		if (path[0] != '/') {
			*error = kBadAddress;
			return B_BAD_VALUE;
		}
	} else if (url.ByteAt(0) == '/')
		path = url.String();
	else if (url.StartsWith("~/")) {
		BPath homePath;
		if (find_directory(B_USER_DIRECTORY, &homePath) != B_OK) {
			*error = "The home folder cannot be found";
			return B_BAD_VALUE;
		}
		home << homePath.Path() << (url.String() + 1);
		path = home.String();
	}
	if (path != NULL) {
		if (encoded) {
			if (!percent_decode(path, out)) {
				out->Truncate(0);
				*error = "The file path is not valid";
				return B_BAD_VALUE;
			}
		} else
			*out = path;
		return B_OK;
	}

	// Network addresses; webcal is always https (no silent downgrade).
	BString rest;
	if (has_prefix(url, "https://"))
		rest = url.String() + strlen("https://");
	else if (has_prefix(url, "http://"))
		rest = url.String() + strlen("http://");
	else if (has_prefix(url, "webcals://"))
		rest = url.String() + strlen("webcals://");
	else if (has_prefix(url, "webcal://"))
		rest = url.String() + strlen("webcal://");
	else {
		*error = kBadAddress;
		return B_BAD_VALUE;
	}
	int32 end = rest.FindFirst('/');
	int32 query = rest.FindFirst('?');
	int32 fragment = rest.FindFirst('#');
	if (end < 0 || (query >= 0 && query < end))
		end = query;
	if (end < 0 || (fragment >= 0 && fragment < end))
		end = fragment;
	BString authority;
	rest.CopyInto(authority, 0, end < 0 ? rest.Length() : end);
	if (authority.FindFirst('@') >= 0) {
		*error = "The address must not contain a user name or password";
		return B_BAD_VALUE;
	}
	if (authority.IsEmpty() || authority.ByteAt(0) == ':') {
		*error = "The address has no host name";
		return B_BAD_VALUE;
	}
	*out << (has_prefix(url, "http://") ? "http://" : "https://") << rest;
	return B_OK;
}
