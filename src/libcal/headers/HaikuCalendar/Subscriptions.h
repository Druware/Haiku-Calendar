/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_CALENDAR_SUBSCRIPTIONS_H
#define HAIKU_CALENDAR_SUBSCRIPTIONS_H


// subscriptions.settings, the list of calendar subscriptions
// (standalone-calendar.md section 5.3): a flattened BMessage in the
// settings directory, written by the Calendar only (the desired state) and
// read by the sync server. Written atomically (a dot-named temporary with
// mode 0600, fsync, rename): it holds feed addresses, which can be
// secrets. The file is a trust boundary: every field read is checked, and
// unknown fields (top level and per subscription) are kept and written
// back. UI-free; not thread safe (one owner).
//
//   int32   "version"       1
//   message "subscription"  repeated, in list order:
//       string  "id"        a UUID (CalNewUuid), never changes
//       string  "name"      what the user typed; the directory is
//                           DirectoryName(name)
//       string  "type"      the source add-on id, "ical" for the first one
//       message "settings"  private to the add-on; for "ical": string "url"
//       int32   "interval"  refresh interval in seconds


#include <vector>

#include <Message.h>
#include <String.h>
#include <SupportDefs.h>


struct CalSubscription {
								CalSubscription();

	BString						id;
	BString						name;
	BString						type;
	BMessage					settings;
	int32						interval;
	BMessage					unknown;	// fields of other versions
};


class CalSubscriptions {
public:
	static	const char* const	kFileName;		// "subscriptions.settings"
	static constexpr off_t		kMaxFileSize = 1024 * 1024;
	static constexpr int32		kDefaultInterval = 3600;			// 1 hour
	static constexpr int32		kMinInterval = 900;				// 15 minutes
	static constexpr int32		kMaxInterval = 30 * 24 * 3600;	// 30 days
	static constexpr size_t		kMaxNameBytes = 200;

								CalSubscriptions();

	// Reads <directory>/subscriptions.settings. On any failure (no file, a
	// file that is empty, too large, not a flattened message or not version
	// 1) the list is empty and the error is returned: B_ENTRY_NOT_FOUND for
	// no file, B_BAD_DATA for an unusable one. A subscription with an
	// invalid id, name or type, or with the id or directory name of an
	// earlier one, is dropped (and so gone at the next save); an invalid
	// interval becomes kDefaultInterval.
			status_t			Load(const char* directory);
	// Writes <directory>/subscriptions.settings atomically, creating the
	// directory (mode 0700) when it is missing. On failure the old file is
	// untouched and the temporary removed.
			status_t			Save(const char* directory) const;

			int32				Count() const;
			const CalSubscription* At(int32 index) const;		// NULL out of range
			const CalSubscription* FindById(const char* id) const;

	// Appends a copy of *subscription with a new id, which is also set in
	// *subscription. B_BAD_VALUE for an empty or invalid name, an invalid
	// type or an interval outside kMinInterval .. kMaxInterval;
	// B_NAME_IN_USE when its DirectoryName equals another's, ignoring
	// case.
			status_t			Add(CalSubscription* subscription);
	// Replaces the subscription with the same id, checked as Add (against
	// the others). B_NAME_NOT_FOUND for an unknown id.
			status_t			Update(const CalSubscription& subscription);
			status_t			Remove(const char* id);	// B_NAME_NOT_FOUND for an unknown id

	// The directory below ~/Calendar/Subscriptions:
	// CalPimStore::SanitiseName(name, "Subscription").
	static	BString				DirectoryName(const char* name);

private:
			status_t			_Check(const CalSubscription& subscription,
									int32 skip) const;

			BMessage			fUnknown;		// fields of other versions
			std::vector<CalSubscription> fList;
};


// The address of an "ical" subscription (standalone-calendar.md 8.1),
// shared by the dialog and the add-on so the two agree. Trims text, then:
// webcal:// and webcals:// become https:// (never http); http:// and
// https:// are kept; file:// followed by an absolute path (percent-
// decoded), an absolute path and ~/... (expanded with the home directory)
// are local files, returned as an absolute path. B_BAD_VALUE with a text
// for the user in *error for anything else: an empty or relative address,
// another scheme, no host, a user name or password, control characters,
// more than kIcalMaxUrlBytes. The error text never holds the address.
static const size_t kIcalMaxUrlBytes = 2048;
status_t	IcalNormaliseUrl(const char* text, BString* out, BString* error);


#endif	// HAIKU_CALENDAR_SUBSCRIPTIONS_H
