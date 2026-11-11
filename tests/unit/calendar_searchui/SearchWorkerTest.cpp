/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalSearchWorker (docs/design/calendar-app.md sections 3.6 and 3.7,
// package CA-10): the path filter (calendar root, the calendars searched,
// no dot-named part, no Trash), reading through the finder, grouping, the
// answer to the target, a newer search replacing an older one, Cancel, a
// failing finder, and the production finder over real files on the box.


#include <set>

#include <Autolock.h>
#include <Locker.h>
#include <Path.h>

#include "UnitTest.h"

#include "SearchUiSupport.h"


namespace {


// Answers Find from a table and Read from a map; the search of gateText
// waits in Find until the test opens the gate.
class FakeFinder : public CalSearchFinder {
public:
	FakeFinder()
		:
		findStatus(B_OK),
		fGate(create_sem(0, "searchui gate")),
		fFinds(0)
	{
	}

	virtual ~FakeFinder()
	{
		delete_sem(fGate);
	}

	virtual status_t Find(const char* text, std::vector<entry_ref>* refs)
	{
		bool gated;
		{
			BAutolock lock(fLock);
			fTexts.push_back(text);
			fFinds++;
			gated = gateText == text;
		}
		if (gated)
			acquire_sem_etc(fGate, 1, B_RELATIVE_TIMEOUT, 10000000);
		BAutolock lock(fLock);
		*refs = answer;
		return findStatus;
	}

	virtual status_t Read(const entry_ref& ref, CalEvent* event)
	{
		BAutolock lock(fLock);
		std::map<entry_ref, CalEvent>::const_iterator it = events.find(ref);
		if (it == events.end())
			return B_BAD_TYPE;
		*event = it->second;
		event->ref = ref;
		return B_OK;
	}

	void Open() { release_sem(fGate); }

	int32 Finds()
	{
		BAutolock lock(fLock);
		return fFinds;
	}

	std::vector<std::string> Texts()
	{
		BAutolock lock(fLock);
		return fTexts;
	}

	// Set before the worker runs.
	std::vector<entry_ref>			answer;
	std::map<entry_ref, CalEvent>	events;
	status_t						findStatus;
	std::string						gateText;

private:
	BLocker							fLock;
	sem_id							fGate;
	int32							fFinds;
	std::vector<std::string>		fTexts;
};


CalEvent
event_at(const char* uid, const char* summary, int64 start, int64 end)
{
	CalEvent event;
	event.uid = uid;
	event.summary = summary;
	event.start = start;
	event.end = end;
	return event;
}


struct WorkerRig {
	WorkerRig()
		:
		zone(kSuiOffset),
		finder(new FakeFinder()),
		worker(NULL),
		recorder(new SuiRecorder())
	{
		recorder->Run();
	}

	~WorkerRig()
	{
		if (worker != NULL) {
			finder->Open();
			worker->Cancel();
			if (worker->Lock())
				worker->Quit();
		} else
			delete finder;
		if (recorder->Lock())
			recorder->Quit();
	}

	bool Make(const char* name)
	{
		dir = sui_scratch_dir(name);
		if (dir.empty())
			return false;
		root = dir + "/calendar";
		return sui_make_dirs(root + "/Work/Team")
			&& sui_make_dirs(root + "/Work/Bin")
			&& sui_make_dirs(root + "/Work/.cache")
			&& sui_make_dirs(root + "/Home/Family")
			&& sui_make_dirs(root + "/Home/Off")
			&& sui_make_dirs(dir + "/outside/Cal");
	}

	// The file at path (its directory exists) is a hit; with event, the
	// finder can read it.
	void Hit(const std::string& path, const CalEvent* event)
	{
		entry_ref ref = sui_ref(path);
		finder->answer.push_back(ref);
		if (event != NULL)
			finder->events[ref] = *event;
	}

	void Start(const std::vector<BString>* trash = NULL)
	{
		worker = new CalSearchWorker(finder, root.c_str(), &zone);
		if (trash != NULL)
			worker->SetTrashDirectories(*trash);
		worker->Run();
	}

	std::set<BString> Calendars(const char* first, const char* second = NULL)
	{
		std::set<BString> calendars;
		calendars.insert(first);
		if (second != NULL)
			calendars.insert(second);
		return calendars;
	}

	bool WaitForResults(int32 count)
	{
		return sui_wait([&]() {
			return recorder->Count(kCalMsgSearchResults) >= count;
		});
	}

	std::string		dir;
	std::string		root;
	CalFixedZone	zone;
	FakeFinder*		finder;
	CalSearchWorker* worker;
	SuiRecorder*	recorder;
};


}	// namespace


TEST(SearchWorkerFiltersReadsAndGroups)
{
	WorkerRig rig;
	CHECK(rig.Make("worker-filter"));
	const std::string& root = rig.root;
	int64 day = sui_utc(2026, 11, 12);

	CalEvent review = event_at("uid-review", "Review", day + 14 * 3600,
		day + 15 * 3600);
	review.location = "Room 4";
	rig.Hit(root + "/Work/Team/review.ics", &review);
	CalEvent first = event_at("uid-series", "Standup", day + 9 * 3600,
		day + 9 * 3600 + 1800);
	first.readonly = true;
	first.hasRecurrenceId = true;
	first.recurrenceId = first.start;
	CalEvent second = first;
	second.start += kCalSecondsPerDay;
	second.end += kCalSecondsPerDay;
	second.recurrenceId = second.start;
	rig.Hit(root + "/Work/Team/standup-1.ics", &first);
	rig.Hit(root + "/Work/Team/standup-2.ics", &second);
	CalEvent master = event_at("uid-series", "Standup", day, day + 1800);
	master.readonly = true;
	rig.Hit(root + "/Work/Team/standup.ics", &master);
	CalEvent past = event_at("uid-past", "Dentist", day - 3 * kCalSecondsPerDay,
		day - 3 * kCalSecondsPerDay + 3600);
	rig.Hit(root + "/Home/Family/dentist.ics", &past);
	// Not read: the reader refuses it (not text/calendar, no times).
	rig.Hit(root + "/Work/Team/notes.txt", NULL);
	// Not kept: a calendar not searched, a Trash, a dot-named directory, a
	// file directly in an account directory, one outside the root.
	CalEvent other = event_at("uid-other", "Other", day, day + 3600);
	rig.Hit(root + "/Home/Off/off.ics", &other);
	rig.Hit(root + "/Work/Bin/binned.ics", &other);
	rig.Hit(root + "/Work/.cache/cached.ics", &other);
	rig.Hit(root + "/Work/loose.ics", &other);
	rig.Hit(rig.dir + "/outside/Cal/stray.ics", &other);

	std::vector<BString> trash;
	trash.push_back((root + "/Work/Bin").c_str());
	rig.Start(&trash);
	std::set<BString> calendars = rig.Calendars("Work/Team", "Home/Family");
	calendars.insert("Work/Bin");
	int32 generation = rig.worker->Search("needle", calendars, kSuiNow,
		BMessenger(rig.recorder));
	CHECK(generation > 0);
	CHECK(rig.WaitForResults(1));

	BMessage answer;
	CHECK(rig.recorder->Last(kCalMsgSearchResults, &answer));
	CHECK_EQ(answer.GetInt32(kCalFieldGeneration, 0), generation);
	CHECK_STATUS(answer.GetInt32(kCalFieldStatus, B_ERROR), B_OK);
	CHECK_EQ(rig.finder->Texts().size(), (size_t)1);
	CHECK_STR_EQ(rig.finder->Texts()[0].c_str(), "needle");

	CalSearchOutcome outcome;
	CHECK(rig.worker->GetResult(generation, &outcome));
	CHECK(!rig.worker->GetResult(generation + 1, &outcome));
	CHECK(rig.worker->GetResult(generation, &outcome));
	CHECK_STATUS(outcome.status, B_OK);
	CHECK_EQ(outcome.hits, (int32)11);
	CHECK_EQ(outcome.skipped, (int32)1);
	const std::vector<CalSearchRow>& rows = outcome.result.rows;
	CHECK_EQ(rows.size(), (size_t)3);
	// Upcoming first by start (the series by its nearest occurrence), then
	// the past one.
	CHECK_STR_EQ(rows[0].event.uid.String(), "uid-series");
	CHECK_EQ(rows[0].count, (int32)2);
	CHECK(rows[0].repeats);
	CHECK_EQ(rows[0].event.start, first.start);
	CHECK_STR_EQ(rows[0].event.sourceKey.String(), "Work/Team");
	CHECK_STR_EQ(rows[1].event.uid.String(), "uid-review");
	CHECK(!rows[1].repeats);
	CHECK_STR_EQ(rows[1].event.location.String(), "Room 4");
	CHECK(rows[1].event.ref == sui_ref(root + "/Work/Team/review.ics"));
	CHECK_STR_EQ(rows[2].event.uid.String(), "uid-past");
	CHECK_STR_EQ(rows[2].event.sourceKey.String(), "Home/Family");
	CHECK(!outcome.result.truncated);
	CHECK_EQ(rig.worker->CountRuns(), (int32)1);
}


TEST(SearchWorkerNewerSearchReplacesOlder)
{
	WorkerRig rig;
	CHECK(rig.Make("worker-newer"));
	CalEvent review = event_at("uid-review", "Review", kSuiNow + 3600,
		kSuiNow + 7200);
	rig.Hit(rig.root + "/Work/Team/review.ics", &review);
	rig.finder->gateText = "first";
	rig.Start();
	std::set<BString> calendars = rig.Calendars("Work/Team");
	BMessenger target(rig.recorder);

	int32 first = rig.worker->Search("first", calendars, kSuiNow, target);
	// The first search is inside Find when the others are asked for.
	CHECK(sui_wait([&]() { return rig.finder->Finds() == 1; }));
	int32 second = rig.worker->Search("second", calendars, kSuiNow, target);
	int32 third = rig.worker->Search("third", calendars, kSuiNow, target);
	CHECK(first < second);
	CHECK(second < third);
	rig.finder->Open();
	CHECK(rig.WaitForResults(1));
	CHECK(sui_sync(rig.worker));
	CHECK(sui_sync(rig.recorder));

	// Only the newest answered; the second never started, the first
	// stopped before it read a file.
	std::vector<BMessage> answers = rig.recorder->All(kCalMsgSearchResults);
	CHECK_EQ(answers.size(), (size_t)1);
	CHECK_EQ(answers[0].GetInt32(kCalFieldGeneration, 0), third);
	std::vector<std::string> texts = rig.finder->Texts();
	CHECK_EQ(texts.size(), (size_t)2);
	CHECK_STR_EQ(texts[0].c_str(), "first");
	CHECK_STR_EQ(texts[1].c_str(), "third");
	CHECK_EQ(rig.worker->CountRuns(), (int32)2);
	CalSearchOutcome outcome;
	CHECK(!rig.worker->GetResult(first, &outcome));
	CHECK(!rig.worker->GetResult(second, &outcome));
	CHECK(rig.worker->GetResult(third, &outcome));
	CHECK_EQ(outcome.result.rows.size(), (size_t)1);
}


TEST(SearchWorkerCancelAnswersNothing)
{
	WorkerRig rig;
	CHECK(rig.Make("worker-cancel"));
	CalEvent review = event_at("uid-review", "Review", kSuiNow + 3600,
		kSuiNow + 7200);
	rig.Hit(rig.root + "/Work/Team/review.ics", &review);
	rig.finder->gateText = "slow";
	rig.Start();
	int32 generation = rig.worker->Search("slow", rig.Calendars("Work/Team"),
		kSuiNow, BMessenger(rig.recorder));
	CHECK(sui_wait([&]() { return rig.finder->Finds() == 1; }));
	rig.worker->Cancel();
	rig.finder->Open();
	CHECK(sui_sync(rig.worker));
	CHECK(sui_sync(rig.recorder));
	CHECK_EQ(rig.recorder->Count(kCalMsgSearchResults), (int32)0);
	CalSearchOutcome outcome;
	CHECK(!rig.worker->GetResult(generation, &outcome));
}


TEST(SearchWorkerReportsAFailingFinder)
{
	WorkerRig rig;
	CHECK(rig.Make("worker-failure"));
	rig.finder->findStatus = B_DEVICE_NOT_FOUND;
	rig.Start();
	int32 generation = rig.worker->Search("anything",
		rig.Calendars("Work/Team"), kSuiNow, BMessenger(rig.recorder));
	CHECK(rig.WaitForResults(1));
	BMessage answer;
	CHECK(rig.recorder->Last(kCalMsgSearchResults, &answer));
	CHECK_EQ(answer.GetInt32(kCalFieldGeneration, 0), generation);
	CHECK_STATUS(answer.GetInt32(kCalFieldStatus, B_OK), B_DEVICE_NOT_FOUND);
	CalSearchOutcome outcome;
	CHECK(rig.worker->GetResult(generation, &outcome));
	CHECK_STATUS(outcome.status, B_DEVICE_NOT_FOUND);
	CHECK(outcome.result.rows.empty());
}


TEST(SearchWorkerOverRealFiles)
{
	// The production finder and reader: BFS answers the query on the
	// volume of the root, CalEventReader reads the attributes.
	SuiRig files;
	CHECK(files.Make("worker-real"));
	BString text(files.token);
	text.ToLower();

	CalBQuerySearchFinder finder(files.root.c_str());
	std::vector<entry_ref> refs;
	CHECK_STATUS(finder.Find(text.String(), &refs), B_OK);
	std::set<std::string> inside;
	for (size_t i = 0; i < refs.size(); i++) {
		BPath path(&refs[i]);
		std::string name = path.Path() != NULL ? path.Path() : "";
		if (name.compare(0, files.dir.size(), files.dir) == 0)
			inside.insert(name.substr(files.dir.size() + 1));
	}
	// The dot-named temporary is never a hit; the others match by title
	// or (the dentist) by location.
	std::string found;
	for (std::set<std::string>::const_iterator it = inside.begin();
			it != inside.end(); ++it)
		found += *it + ",";
	CHECK_STR_EQ(found.c_str(), "calendar/Home/Family/dentist.ics,"
		"calendar/Home/Family/trip.ics,calendar/Work/Team/notes.txt,"
		"calendar/Work/Team/review.ics,calendar/Work/Team/standup-1.ics,"
		"calendar/Work/Team/standup-2.ics,calendar/Work/Team/standup.ics,"
		"outside/Cal/stray.ics,");

	SuiRecorder* recorder = new SuiRecorder();
	recorder->Run();
	CalSearchWorker* worker = new CalSearchWorker(
		new CalBQuerySearchFinder(files.root.c_str()), files.root.c_str(),
		&files.zone);
	worker->SetTrashDirectories(std::vector<BString>());
	worker->Run();
	std::set<BString> calendars;
	calendars.insert("Work/Team");
	calendars.insert("Home/Family");
	int32 generation = worker->Search(text.String(), calendars, kSuiNow,
		BMessenger(recorder));
	bool answered = sui_wait([&]() {
		return recorder->Count(kCalMsgSearchResults) == 1;
	});
	CalSearchOutcome outcome;
	bool got = worker->GetResult(generation, &outcome);
	if (worker->Lock())
		worker->Quit();
	if (recorder->Lock())
		recorder->Quit();
	CHECK(answered);
	CHECK(got);
	CHECK_STATUS(outcome.status, B_OK);
	CHECK_EQ(outcome.skipped, (int32)1);	// notes.txt
	CHECK_EQ(outcome.result.rows.size(), (size_t)4);
	CHECK_STR_EQ(outcome.result.rows[0].event.uid.String(), "uid-standup");
	CHECK_EQ(outcome.result.rows[0].count, (int32)2);
	CHECK_STR_EQ(outcome.result.rows[1].event.uid.String(), "uid-review");
	CHECK_STR_EQ(outcome.result.rows[2].event.uid.String(), "uid-trip");
	CHECK(outcome.result.rows[2].event.allDay);
	CHECK_STR_EQ(outcome.result.rows[3].event.uid.String(), "uid-dentist");

	// A root that does not exist (before the daemon's first sync).
	CalBQuerySearchFinder missing((files.dir + "/none").c_str());
	CHECK_STATUS(missing.Find(text.String(), &refs), B_ENTRY_NOT_FOUND);
	CHECK(refs.empty());
}
