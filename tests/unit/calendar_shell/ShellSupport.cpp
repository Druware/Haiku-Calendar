/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The runner of the calendar_shell area and the helpers of ShellSupport.h.
// The Calendar's sources are linked as fixture objects (fixtures/
// fixtures.mk), main.cpp excepted.


#include "ShellSupport.h"

#include <ListView.h>
#include <MenuBar.h>

#include <HaikuCalendar/PimFiles.h>

#include "UnitTest.h"


EM_TEST_APP("application/x-vnd.Druware-EmTest-calendar_shell");


std::string
shell_scratch_dir(const char* name)
{
	std::string path = std::string(EM_BUILD_DIR)
		+ "/tests/scratch/calendar_shell/" + name;
	std::string command = "rm -rf '" + path + "'";
	if (system(command.c_str()) != 0)
		return std::string();
	if (create_directory(path.c_str(), 0700) != B_OK)
		return std::string();
	return path;
}


std::string
shell_read_file(const std::string& path)
{
	std::string content;
	FILE* file = fopen(path.c_str(), "r");
	if (file == NULL)
		return content;
	char buffer[4096];
	size_t length;
	while ((length = fread(buffer, 1, sizeof(buffer), file)) > 0)
		content.append(buffer, length);
	fclose(file);
	return content;
}


std::string
date_text(const CalDate& date)
{
	char text[32];
	snprintf(text, sizeof(text), "%04d-%02d-%02d", (int)date.year,
		(int)date.month, (int)date.day);
	return text;
}


bool
make_calendar(const std::string& root, const char* account,
	const char* calendar, const char* href, int64 lastSync)
{
	std::string path = root + "/" + account + "/" + calendar;
	if (create_directory(path.c_str(), 0700) != B_OK)
		return false;
	BNode node(path.c_str());
	if (node.InitCheck() != B_OK)
		return false;
	if (href[0] != '\0') {
		BString value(href);
		if (node.WriteAttrString(CAL_ATTR_PIM_COLLECTION_HREF, &value)
				!= B_OK)
			return false;
	}
	if (lastSync != 0 && node.WriteAttr(CAL_ATTR_PIM_LAST_SYNC,
			B_INT64_TYPE, 0, &lastSync, sizeof(lastSync))
				!= (ssize_t)sizeof(lastSync))
		return false;
	return true;
}


void
bad_frames(BView* view, std::vector<std::string>* bad)
{
	for (int32 i = 0; i < view->CountChildren(); i++) {
		BView* child = view->ChildAt(i);
		if (child->IsHidden(child))
			continue;
		BRect frame = child->Frame();
		if (!frame.IsValid() || frame.Width() < 1 || frame.Height() < 1
				|| !view->Bounds().Contains(frame)) {
			char text[200];
			snprintf(text, sizeof(text), "%s (%.0f,%.0f)-(%.0f,%.0f) in "
				"%.0fx%.0f", child->Name() != NULL ? child->Name()
				: "(unnamed)", frame.left, frame.top, frame.right,
				frame.bottom, view->Bounds().Width(),
				view->Bounds().Height());
			bad->push_back(text);
		}
		bad_frames(child, bad);
	}
}


void
view_names(BView* view, std::vector<std::string>* names)
{
	for (int32 i = 0; i < view->CountChildren(); i++) {
		BView* child = view->ChildAt(i);
		if (child->Name() != NULL)
			names->push_back(child->Name());
		if (BMenuBar* bar = dynamic_cast<BMenuBar*>(child))
			item_names(bar, names);
		view_names(child, names);
	}
}


void
item_names(BMenu* menu, std::vector<std::string>* names)
{
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		if (item->Message() != NULL && item->Message()->HasString(
				kUiNameField))
			names->push_back(item->Message()->GetString(kUiNameField, ""));
		if (item->Submenu() != NULL)
			item_names(item->Submenu(), names);
	}
}


static BMenuItem*
find_item_in(BMenu* menu, const char* name)
{
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		if (item->Message() != NULL && strcmp(item->Message()->GetString(
				kUiNameField, ""), name) == 0)
			return item;
		if (item->Submenu() != NULL) {
			BMenuItem* found = find_item_in(item->Submenu(), name);
			if (found != NULL)
				return found;
		}
	}
	return NULL;
}


BMenuItem*
find_item(BWindow* window, const char* name)
{
	BMenuBar* bar = dynamic_cast<BMenuBar*>(window->FindView(kUiMainMenuBar));
	return bar != NULL ? find_item_in(bar, name) : NULL;
}


// #pragma mark - ShellLocale


BString
ShellLocale::MonthName(int32 month, CalNameWidth width) const
{
	BString name;
	name << (width == CAL_NAME_FULL ? "Month" : "M") << month;
	return name;
}


BString
ShellLocale::WeekdayName(int32 weekday, CalNameWidth width) const
{
	BString name;
	name << (width == CAL_NAME_NARROW ? "w" : "W") << weekday;
	return name;
}


BString
ShellLocale::FormatDate(const CalDate& date, CalDateFormat format) const
{
	BString text;
	text << "date " << date_text(date).c_str() << "/" << (int32)format;
	return text;
}


BString
ShellLocale::FormatTime(int32 hour, int32 minute) const
{
	char text[16];
	snprintf(text, sizeof(text), "%02d:%02d", (int)hour, (int)minute);
	return BString(text);
}


// #pragma mark - PlaceholderView


PlaceholderView::PlaceholderView(const char* name, CalViewKind kind)
	:
	CalView(name),
	kind(kind),
	context(NULL),
	contextCalls(0),
	cursorCalls(0)
{
}


void
PlaceholderView::SetContext(CalContext* newContext)
{
	context = newContext;
	contextCalls++;
}


void
PlaceholderView::SetCursor(const CalDate& date)
{
	cursor = date;
	cursorCalls++;
}


void
PlaceholderView::GetVisibleRange(int64* fromUtc, int64* toUtc) const
{
	CalDate first;
	CalDate end;
	CalPeriodDays((CalPeriod)kind, cursor, context->locale->FirstWeekday(),
		&first, &end);
	CalLocalRange(*context->zone, first, end, fromUtc, toUtc);
}


void
PlaceholderView::SelectEvent(const CalKey* key)
{
	(void)key;
}


BString
PlaceholderView::DescribeForTest() const
{
	BString text;
	text << "placeholder " << (int32)kind << " " << date_text(cursor).c_str();
	return text;
}


PlaceholderFactory::PlaceholderFactory()
	:
	skipYear(false),
	created(0)
{
}


CalView*
PlaceholderFactory::CreateView(CalViewKind kind, const char* name)
{
	if (skipYear && kind == CAL_VIEW_YEAR)
		return NULL;
	created++;
	return new PlaceholderView(name, kind);
}


// #pragma mark - ShellQuerySource


status_t
ShellQuerySource::Fetch(int64 from, int64 to, std::vector<CalQueryHit>* hits)
{
	BAutolock lock(fLock);
	hits->clear();
	for (size_t i = 0; i < fItems.size(); i++) {
		const CalEvent& event = fItems[i].event;
		if (event.end > from && event.start < to) {
			CalQueryHit hit;
			hit.ref = fItems[i].ref;
			hit.node = fItems[i].node;
			hits->push_back(hit);
		}
	}
	return B_OK;
}


status_t
ShellQuerySource::StartLive(int64 from, int64 to, const BMessenger& target,
	std::vector<CalQueryHit>* hits)
{
	(void)target;
	return Fetch(from, to, hits);
}


void
ShellQuerySource::StopLive()
{
}


status_t
ShellQuerySource::Read(const entry_ref& ref, CalEvent* event)
{
	BAutolock lock(fLock);
	for (size_t i = 0; i < fItems.size(); i++) {
		if (fItems[i].ref == ref) {
			*event = fItems[i].event;
			event->ref = ref;
			event->node = fItems[i].node;
			return B_OK;
		}
	}
	return B_ENTRY_NOT_FOUND;
}


void
ShellQuerySource::Put(const entry_ref& ref, ino_t node,
	const CalEvent& event)
{
	BAutolock lock(fLock);
	Item item;
	item.ref = ref;
	item.node.device = ref.device;
	item.node.node = node;
	item.event = event;
	fItems.push_back(item);
}


// #pragma mark - ShellRecorder, RecordingSink, PlainFontSize


ShellRecorder::ShellRecorder()
	:
	BLooper("shell recorder")
{
}


void
ShellRecorder::MessageReceived(BMessage* message)
{
	BAutolock lock(fLock);
	fMessages.push_back(*message);
}


bool
ShellRecorder::QuitRequested()
{
	BAutolock lock(fLock);
	fMessages.push_back(BMessage(B_QUIT_REQUESTED));
	return false;
}


std::vector<BMessage>
ShellRecorder::Messages()
{
	BAutolock lock(fLock);
	return fMessages;
}


int32
ShellRecorder::Count(uint32 what)
{
	BAutolock lock(fLock);
	int32 count = 0;
	for (size_t i = 0; i < fMessages.size(); i++)
		count += fMessages[i].what == what;
	return count;
}


bool
ShellRecorder::Last(uint32 what, BMessage* message)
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


void
ShellRecorder::Clear()
{
	BAutolock lock(fLock);
	fMessages.clear();
}


status_t
RecordingSink::Send(BMessage* message)
{
	sent.push_back(*message);
	return answer;
}


PlainFontSize::PlainFontSize(float size)
	:
	fSaved(be_plain_font)
{
	BFont font(be_plain_font);
	font.SetSize(size);
	*const_cast<BFont*>(be_plain_font) = font;
}


PlainFontSize::~PlainFontSize()
{
	*const_cast<BFont*>(be_plain_font) = fSaved;
}


// #pragma mark - ShellRig


ShellRig::ShellRig()
	:
	zone(kShellOffset),
	clock(kShellNow),
	source(NULL),
	sourceLooper(NULL),
	sources(NULL),
	store(NULL),
	application(NULL),
	window(NULL)
{
}


ShellRig::~ShellRig()
{
	Close();
	if (sources != NULL) {
		sources->StopMonitoring();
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


static entry_ref
event_ref(const std::string& directory, const char* name)
{
	entry_ref ref;
	get_ref_for_path((directory + "/" + name).c_str(), &ref);
	return ref;
}


static CalEvent
timed_event(const char* uid, const char* summary, int64 start, int64 end)
{
	CalEvent event;
	event.uid = uid;
	event.summary = summary;
	event.start = start;
	event.end = end;
	return event;
}


bool
ShellRig::Make(const char* name)
{
	dir = shell_scratch_dir(name);
	if (dir.empty())
		return false;
	root = dir + "/calendar";
	settingsDir = dir + "/settings";
	if (create_directory((root + "/Work").c_str(), 0700) != B_OK
			|| create_directory((root + "/Home").c_str(), 0700) != B_OK
			|| create_directory(settingsDir.c_str(), 0700) != B_OK)
		return false;
	// Synced an hour before kShellNow.
	if (!make_calendar(root, "Work", "Team", "AAMkTeam", kShellNow - 3600)
			|| !make_calendar(root, "Home", "Family"))
		return false;

	source = new ShellQuerySource();
	// 2026-11-10 09:00-10:00 and 14:00-15:00 UTC.
	int64 day = kShellNow - (kShellNow % kCalSecondsPerDay);
	source->Put(event_ref(root + "/Work/Team", "standup.ics"), 9001,
		timed_event("uid-standup", "Standup", day + 9 * 3600,
			day + 10 * 3600));
	source->Put(event_ref(root + "/Home/Family", "dentist.ics"), 9002,
		timed_event("uid-dentist", "Dentist", day + 14 * 3600,
			day + 15 * 3600));
	store = new CalEventStore(source, root.c_str(), &zone);
	store->SetTrashDirectories(std::vector<BString>());
	store->Run();

	sourceLooper = new BLooper("shell sources");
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

	application = new ShellRecorder();
	application->Run();
	return true;
}


bool
ShellRig::Open()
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
ShellRig::Close()
{
	if (window == NULL)
		return true;
	BMessenger messenger(window);
	window = NULL;
	if (!messenger.IsValid())
		return true;
	messenger.SendMessage(B_QUIT_REQUESTED);
	return wait_until([&]() { return !messenger.IsValid(); });
}


bool
ShellRig::WaitForEvents(const CalDate& day, int32 count)
{
	return wait_until([&]() {
		std::vector<CalEvent> events;
		store->EventsOnDay(day, &events);
		return (int32)events.size() == count;
	});
}


int32
ShellRig::Fetches()
{
	CalStoreStatus status;
	store->GetStatus(&status);
	return status.fetches;
}
