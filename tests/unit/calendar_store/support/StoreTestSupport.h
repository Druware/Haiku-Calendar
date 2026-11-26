/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef STORE_TEST_SUPPORT_H
#define STORE_TEST_SUPPORT_H


// Helpers of the calendar_store area: event files written through the kit
// (CalPimStore::WriteEvent) in the build tree's scratch, a looper that
// collects messages, and a fake CalQuerySource that serves events from
// memory and sends B_QUERY_UPDATE messages shaped as BFS sends them (see
// src/calendar/model/CalQuery.h). Nothing here touches ~/calendar.


#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <Entry.h>
#include <Looper.h>
#include <Message.h>
#include <Messenger.h>
#include <Node.h>
#include <OS.h>
#include <String.h>

#include <HaikuCalendar/PimFiles.h>

#include "../../../../src/calendar/model/CalEvent.h"
#include "../../../../src/calendar/model/CalQuery.h"


// 2090-01-01T00:00:00Z: the box tests use times this far ahead so that the
// volume-wide queries meet no real event.
static const int64 kFarBase = 3786912000LL;
static const int64 kHour = 3600;
static const int64 kDay = 86400;


// "YYYYMMDDTHHMMSSZ" of a UTC instant, "YYYYMMDD" with dateOnly.
std::string	ical_time(int64 utc, bool dateOnly = false);

// A VCALENDAR with one VEVENT. extra is inserted before END:VEVENT
// (CRLF-terminated lines); allDay writes DATE values.
std::string	event_ics(const char* uid, int64 start, int64 end,
				const char* summary, bool allDay = false,
				const char* extra = "");

// Writes it with CalPimStore::WriteEvent into directory under name (replace
// as given); sync's attributes are written as the pull would, with
// kTestAccount as PIM:account when sync has none (WriteEvent needs an
// account for its temporary's name; without PIM:href the file is still not
// synced). The path, or "" (the failure is printed).
static const char* const kTestAccount = "em-00000000test";
std::string	write_event(const std::string& directory, const char* name,
				const std::string& ics, const CalPimSyncAttributes& sync,
				bool replace = false, CalPimWritten* written = NULL);

std::string	make_directory(const std::string& path);	// "" on failure
bool		node_of(const std::string& path, node_ref* node);
bool		ref_of(const std::string& path, entry_ref* ref);
// The entry_ref of name in the existing directory (the leaf may not exist).
entry_ref	ref_in(const std::string& directory, const char* name);


// Collects messages of the given codes (all when none is given); safe to
// read from the test thread.
class Collector : public BLooper {
public:
								Collector(uint32 what = 0, uint32 what2 = 0);

	virtual	void				MessageReceived(BMessage* message);

			int32				Count();
			BMessage			At(int32 index);
			bigtime_t			TimeOf(int32 index);
			// Until Count() >= count or timeout; whether it was reached.
			bool				WaitFor(int32 count, bigtime_t timeout);
			void				Clear();

private:
			uint32				fWhat;
			uint32				fWhat2;
			std::mutex			fLock;
			std::vector<BMessage> fMessages;
			std::vector<bigtime_t> fTimes;
};

// A started Collector; Quit with quit_looper.
Collector*	start_collector(uint32 what = 0, uint32 what2 = 0);
void		quit_looper(BLooper* looper);


// The fake source. Its events have real directories (scratch) but no
// files: the reader is replaced by a lookup by entry_ref.
class FakeCalQuerySource : public CalQuerySource {
public:
								FakeCalQuerySource();
	virtual						~FakeCalQuerySource();

	virtual	status_t			Fetch(int64 from, int64 to,
									std::vector<CalQueryHit>* hits);
	virtual	status_t			StartLive(int64 from, int64 to,
									const BMessenger& target,
									std::vector<CalQueryHit>* hits);
	virtual	void				StopLive();
	virtual	status_t			Read(const entry_ref& ref, CalEvent* event);
	virtual	bool				IndicesPresent();

	// An event under ref with the given node number; readStatus is what
	// Read answers for it (B_OK: the event).
			void				Put(const entry_ref& ref, ino_t node,
									const CalEvent& event,
									status_t readStatus = B_OK);
			void				Erase(const entry_ref& ref);
			void				Rename(const entry_ref& from,
									const entry_ref& to);
			bool				Get(const entry_ref& ref, CalEvent* event);

			void				SetIndicesPresent(bool present);
	// The next StartLive waits until Release() (supersede tests).
			void				BlockNextStart();
			bool				WaitUntilBlocked(bigtime_t timeout);
			void				Release();

			int32				CountStarts();
			void				LastStart(int64* from, int64* to);
			BMessenger			Target();

	// Live messages as BFS sends them, to the last StartLive target.
			void				SendCreated(const entry_ref& ref, ino_t node);
			void				SendRemoved(const entry_ref& ref, ino_t node);
			void				SendMoved(const entry_ref& from,
									const entry_ref& to, ino_t node);
			void				SendAttrChanged(const entry_ref& ref,
									ino_t node, const char* attribute);

private:
	struct Item {
		CalEvent	event;
		status_t	readStatus;
	};
			std::mutex			fLock;
			std::map<entry_ref, Item> fItems;
			bool				fIndicesPresent;
			bool				fBlock;
			sem_id				fBlocked;
			sem_id				fRelease;
			int32				fStarts;
			int64				fLastFrom;
			int64				fLastTo;
			BMessenger			fTarget;
};


// A CalEvent for the fake (uid, times, summary; the rest default).
CalEvent	fake_event(const char* uid, int64 start, int64 end,
				const char* summary = "");


#endif	// STORE_TEST_SUPPORT_H
