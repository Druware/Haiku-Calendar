/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The runner of the calendar_searchui area and the helpers of
// SearchUiSupport.h. The Calendar's sources are linked as fixture objects
// (fixtures/fixtures.mk), main.cpp excepted.


#include "SearchUiSupport.h"

#include <Autolock.h>
#include <Directory.h>
#include <File.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <StringView.h>
#include <TextControl.h>
#include <TypeConstants.h>
#include <fs_index.h>

#include <EnhancedMail/PimFiles.h>

#include "UnitTest.h"


EM_TEST_APP("application/x-vnd.Druware-EmTest-calendar_searchui");


int64
sui_utc(int32 year, int32 month, int32 day, int32 hour, int32 minute)
{
	return CalUtcSeconds(CalDateTime(CalDate(year, month, day), hour,
		minute));
}


std::string
sui_scratch_dir(const char* name)
{
	std::string path = std::string(EM_BUILD_DIR)
		+ "/tests/scratch/calendar_searchui/" + name;
	std::string command = "rm -rf '" + path + "'";
	if (system(command.c_str()) != 0)
		return std::string();
	if (create_directory(path.c_str(), 0700) != B_OK)
		return std::string();
	return path;
}


bool
sui_make_dirs(const std::string& path)
{
	return create_directory(path.c_str(), 0700) == B_OK;
}


BString
sui_token()
{
	BString token("Qsu");
	uint64 seed = (uint64)system_time() ^ ((uint64)find_thread(NULL) << 20);
	for (int32 i = 0; i < 8; i++) {
		token << (char)((i % 2 == 0 ? 'a' : 'A') + seed % 26);
		seed /= 26;
	}
	return token;
}


status_t
sui_ensure_indices(const char* path)
{
	BNode node(path);
	node_ref ref;
	status_t status = node.InitCheck();
	if (status != B_OK || (status = node.GetNodeRef(&ref)) != B_OK)
		return status;
	const struct {
		const char*	name;
		uint32		type;
	} kIndices[] = {
		{ "CAL:summary", B_STRING_TYPE },
		{ "CAL:start", B_INT64_TYPE }
	};
	for (size_t i = 0; i < sizeof(kIndices) / sizeof(kIndices[0]); i++) {
		index_info info;
		if (fs_stat_index(ref.device, kIndices[i].name, &info) == 0) {
			if (info.type != kIndices[i].type)
				return B_BAD_TYPE;
			continue;
		}
		if (fs_create_index(ref.device, kIndices[i].name, kIndices[i].type,
				0) != 0)
			return B_ERROR;
	}
	return B_OK;
}


SuiFile::SuiFile()
	:
	uid(NULL),
	summary(NULL),
	location(NULL),
	start(0),
	end(0),
	allDay(false),
	recurrenceId(0),
	readonly(false),
	type(EM_PIM_EVENT_TYPE)
{
}


static status_t
write_string(BNode& node, const char* name, const char* value)
{
	if (value == NULL)
		return B_OK;
	BString text(value);
	return node.WriteAttrString(name, &text);
}


template<typename T>
static status_t
write_value(BNode& node, const char* name, type_code type, T value)
{
	ssize_t written = node.WriteAttr(name, type, 0, &value, sizeof(value));
	if (written == (ssize_t)sizeof(value))
		return B_OK;
	return written < 0 ? (status_t)written : B_IO_ERROR;
}


status_t
sui_write_event(const std::string& path, const SuiFile& event)
{
	BFile file(path.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	if (event.type[0] != '\0') {
		BNodeInfo info(&file);
		if ((status = info.SetType(event.type)) != B_OK)
			return status;
	}
	if ((status = write_string(file, "CAL:uid", event.uid)) != B_OK
		|| (status = write_string(file, "CAL:summary", event.summary))
			!= B_OK
		|| (status = write_string(file, "CAL:location", event.location))
			!= B_OK
		|| (status = write_value(file, "CAL:start", B_INT64_TYPE,
			event.start)) != B_OK
		|| (status = write_value(file, "CAL:end", B_INT64_TYPE, event.end))
			!= B_OK
		|| (status = write_value(file, "CAL:allday", B_BOOL_TYPE,
			event.allDay)) != B_OK) {
		return status;
	}
	if (event.recurrenceId > 0 && (status = write_value(file,
			"CAL:recurrence_id", B_INT64_TYPE, event.recurrenceId)) != B_OK)
		return status;
	if (event.readonly && (status = write_value(file, EM_ATTR_PIM_READONLY,
			B_INT32_TYPE, (int32)1)) != B_OK)
		return status;
	return B_OK;
}


entry_ref
sui_ref(const std::string& path)
{
	entry_ref ref;
	get_ref_for_path(path.c_str(), &ref);
	return ref;
}


std::string
sui_date(const CalDate& date)
{
	char text[32];
	snprintf(text, sizeof(text), "%04d-%02d-%02d", (int)date.year,
		(int)date.month, (int)date.day);
	return text;
}


// #pragma mark - SuiLocale


BString
SuiLocale::MonthName(int32 month, CalNameWidth width) const
{
	BString name;
	name << (width == CAL_NAME_FULL ? "Month" : "M") << month;
	return name;
}


BString
SuiLocale::WeekdayName(int32 weekday, CalNameWidth width) const
{
	BString name;
	name << (width == CAL_NAME_NARROW ? "w" : "W") << weekday;
	return name;
}


BString
SuiLocale::FormatDate(const CalDate& date, CalDateFormat format) const
{
	BString text;
	text << "date " << sui_date(date).c_str() << "/" << (int32)format;
	return text;
}


BString
SuiLocale::FormatTime(int32 hour, int32 minute) const
{
	char text[16];
	snprintf(text, sizeof(text), "%02d:%02d", (int)hour, (int)minute);
	return BString(text);
}


// #pragma mark - SuiView, SuiFactory, SuiEmptySource


SuiView::SuiView(const char* name, CalViewKind kind)
	:
	CalView(name),
	kind(kind),
	context(NULL),
	hasSelection(false),
	selectCalls(0)
{
}


void
SuiView::SetContext(CalContext* newContext)
{
	context = newContext;
}


void
SuiView::SetCursor(const CalDate& date)
{
	cursor = date;
}


void
SuiView::GetVisibleRange(int64* fromUtc, int64* toUtc) const
{
	CalDate first;
	CalDate end;
	CalPeriodDays((CalPeriod)kind, cursor, context->locale->FirstWeekday(),
		&first, &end);
	CalLocalRange(*context->zone, first, end, fromUtc, toUtc);
}


void
SuiView::SelectEvent(const CalKey* key)
{
	selectCalls++;
	hasSelection = key != NULL;
	selection = key != NULL ? *key : CalKey();
}


BString
SuiView::DescribeForTest() const
{
	BString text;
	text << "placeholder " << (int32)kind << " " << sui_date(cursor).c_str();
	return text;
}


CalView*
SuiFactory::CreateView(CalViewKind kind, const char* name)
{
	return new SuiView(name, kind);
}


status_t
SuiEmptySource::Fetch(int64 from, int64 to, std::vector<CalQueryHit>* hits)
{
	(void)from;
	(void)to;
	hits->clear();
	return B_OK;
}


status_t
SuiEmptySource::StartLive(int64 from, int64 to, const BMessenger& target,
	std::vector<CalQueryHit>* hits)
{
	(void)target;
	return Fetch(from, to, hits);
}


void
SuiEmptySource::StopLive()
{
}


// #pragma mark - SuiRecorder, SuiSink, SuiFontSize


SuiRecorder::SuiRecorder()
	:
	BLooper("searchui recorder")
{
}


void
SuiRecorder::MessageReceived(BMessage* message)
{
	BAutolock lock(fLock);
	fMessages.push_back(*message);
}


bool
SuiRecorder::QuitRequested()
{
	BAutolock lock(fLock);
	fMessages.push_back(BMessage(B_QUIT_REQUESTED));
	return false;
}


int32
SuiRecorder::Count(uint32 what)
{
	BAutolock lock(fLock);
	int32 count = 0;
	for (size_t i = 0; i < fMessages.size(); i++)
		count += fMessages[i].what == what;
	return count;
}


bool
SuiRecorder::Last(uint32 what, BMessage* message)
{
	BAutolock lock(fLock);
	for (size_t i = fMessages.size(); i-- > 0;) {
		if (fMessages[i].what == what) {
			*message = fMessages[i];
			return true;
		}
	}
	return false;
}


std::vector<BMessage>
SuiRecorder::All(uint32 what)
{
	BAutolock lock(fLock);
	std::vector<BMessage> found;
	for (size_t i = 0; i < fMessages.size(); i++) {
		if (fMessages[i].what == what)
			found.push_back(fMessages[i]);
	}
	return found;
}


void
SuiRecorder::Clear()
{
	BAutolock lock(fLock);
	fMessages.clear();
}


status_t
SuiSink::Send(BMessage* message)
{
	(void)message;
	return B_OK;
}


SuiFontSize::SuiFontSize(float size)
	:
	fSaved(be_plain_font)
{
	BFont font(be_plain_font);
	font.SetSize(size);
	*const_cast<BFont*>(be_plain_font) = font;
}


SuiFontSize::~SuiFontSize()
{
	*const_cast<BFont*>(be_plain_font) = fSaved;
}


bool
sui_sync(BLooper* looper)
{
	BMessage request('syNc');
	BMessage reply;
	return BMessenger(looper).SendMessage(&request, &reply, 5000000,
		5000000) == B_OK;
}


bool
sui_key(BWindow* window, char byte, int32 modifiers)
{
	BMessage message(B_KEY_DOWN);
	char bytes[2] = { byte, '\0' };
	message.AddInt64("when", system_time());
	message.AddString("bytes", bytes);
	message.AddInt8("byte", byte);
	message.AddInt32("modifiers", modifiers);
	message.AddInt32("raw_char", byte);
	// To the focus view itself: a message posted to the window is the
	// window's own (BWindow sends only messages for the preferred handler,
	// as the app_server's are, to the focus view).
	BMessenger focus;
	if (window->LockWithTimeout(5000000) != B_OK)
		return false;
	if (window->CurrentFocus() != NULL)
		focus = BMessenger(window->CurrentFocus());
	window->Unlock();
	return focus.IsValid() && focus.SendMessage(&message) == B_OK
		&& sui_sync(window);
}


// #pragma mark - SuiRig


SuiRig::SuiRig()
	:
	zone(kSuiOffset),
	clock(kSuiNow),
	sourceLooper(NULL),
	sources(NULL),
	store(NULL),
	application(NULL),
	window(NULL)
{
}


SuiRig::~SuiRig()
{
	Close();
	if (sources != NULL) {
		if (sourceLooper->Lock()) {
			sourceLooper->RemoveHandler(sources);
			sourceLooper->Quit();
		}
		delete sources;
	}
	if (store != NULL && store->Lock())
		store->Quit();
	if (application != NULL && application->Lock())
		application->Quit();
}


bool
SuiRig::Make(const char* name)
{
	dir = sui_scratch_dir(name);
	if (dir.empty())
		return false;
	root = dir + "/calendar";
	settingsDir = dir + "/settings";
	std::string team = root + "/Work/Team";
	std::string family = root + "/Home/Family";
	std::string outside = dir + "/outside/Cal";
	if (!sui_make_dirs(team) || !sui_make_dirs(family)
		|| !sui_make_dirs(outside) || !sui_make_dirs(settingsDir)) {
		return false;
	}
	if (sui_ensure_indices(dir.c_str()) != B_OK)
		return false;
	token = sui_token();
	BString title = token;
	title << " Standup";

	SuiFile standup;
	standup.uid = "uid-standup";
	standup.summary = title.String();
	standup.readonly = true;
	standup.start = sui_utc(2026, 11, 11, 9);
	standup.end = standup.start + 1800;
	standup.recurrenceId = standup.start;
	if (sui_write_event(team + "/standup-1.ics", standup) != B_OK)
		return false;
	standup.start = sui_utc(2026, 11, 12, 9);
	standup.end = standup.start + 1800;
	standup.recurrenceId = standup.start;
	if (sui_write_event(team + "/standup-2.ics", standup) != B_OK)
		return false;
	// The master: readonly, no recurrence id, never a row.
	standup.start = sui_utc(2026, 11, 4, 9);
	standup.end = standup.start + 1800;
	standup.recurrenceId = 0;
	if (sui_write_event(team + "/standup.ics", standup) != B_OK)
		return false;

	BString reviewTitle = token;
	reviewTitle << " Review";
	SuiFile review;
	review.uid = "uid-review";
	review.summary = reviewTitle.String();
	review.location = "Room 4";
	review.start = sui_utc(2026, 11, 12, 14);
	review.end = review.start + 3600;
	if (sui_write_event(team + "/review.ics", review) != B_OK)
		return false;
	review.uid = "uid-temporary";
	if (sui_write_event(team + "/.tmp-review.ics", review) != B_OK)
		return false;
	review.uid = "uid-text";
	review.type = "text/plain";
	if (sui_write_event(team + "/notes.txt", review) != B_OK)
		return false;

	BString clinic = token;
	clinic << " Clinic";
	SuiFile dentist;
	dentist.uid = "uid-dentist";
	dentist.summary = "Dentist";
	dentist.location = clinic.String();
	dentist.start = sui_utc(2026, 11, 9, 15);
	dentist.end = dentist.start + 3600;
	if (sui_write_event(family + "/dentist.ics", dentist) != B_OK)
		return false;

	BString tripTitle = token;
	tripTitle << " Trip";
	SuiFile trip;
	trip.uid = "uid-trip";
	trip.summary = tripTitle.String();
	trip.allDay = true;
	trip.start = sui_utc(2026, 11, 20);
	trip.end = sui_utc(2026, 11, 23);
	if (sui_write_event(family + "/trip.ics", trip) != B_OK)
		return false;

	SuiFile stray = trip;
	stray.uid = "uid-stray";
	if (sui_write_event(outside + "/stray.ics", stray) != B_OK)
		return false;

	store = new CalEventStore(new SuiEmptySource(), root.c_str(), &zone);
	store->SetTrashDirectories(std::vector<BString>());
	store->Run();

	sourceLooper = new BLooper("searchui sources");
	sources = new CalSourceModel(root.c_str());
	sourceLooper->AddHandler(sources);
	sourceLooper->Run();
	if (sources->Rescan() != B_OK)
		return false;

	settings.Load(settingsDir.c_str());

	context.store = store;
	context.zone = &zone;
	context.locale = &locale;
	context.clock = &clock;
	context.sources = sources;

	application = new SuiRecorder();
	application->Run();
	return true;
}


bool
SuiRig::Open()
{
	MainWindowContext windowContext;
	windowContext.calendar = &context;
	windowContext.settings = &settings;
	windowContext.settingsDirectory = settingsDir.c_str();
	windowContext.views = &factory;
	windowContext.sync = &sink;
	windowContext.application = BMessenger(application);
	window = new MainWindow(windowContext);
	window->Run();
	return true;
}


bool
SuiRig::Close()
{
	if (window == NULL)
		return true;
	BMessenger messenger(window);
	window = NULL;
	if (!messenger.IsValid())
		return true;
	messenger.SendMessage(B_QUIT_REQUESTED);
	return sui_wait([&]() { return !messenger.IsValid(); });
}


bool
SuiRig::Search(const char* text)
{
	bool found = false;
	if (!Locked([&]() {
			BTextControl* field = dynamic_cast<BTextControl*>(
				window->FindView(kUiMainToolbarSearch));
			if (field != NULL) {
				found = true;
				field->SetText(text);
				field->Invoke();
			}
		}))
		return false;
	return found && sui_sync(window);
}


bool
SuiRig::WaitForSummary(const char* text)
{
	BString last;
	bool done = sui_wait([&]() {
		Locked([&]() { last = window->SearchResults()->SummaryText(); });
		return last == text;
	});
	if (!done)
		fprintf(stderr, "summary \"%s\", expected \"%s\"\n", last.String(),
			text);
	return done;
}


BString
SuiRig::Describe()
{
	BString text;
	Locked([&]() { text = window->SearchResults()->DescribeForTest(); });
	return text;
}


BString
SuiRig::Status()
{
	BString text;
	Locked([&]() {
		BStringView* status = dynamic_cast<BStringView*>(
			window->FindView(kUiMainStatus));
		if (status != NULL)
			text = status->Text();
	});
	return text;
}
