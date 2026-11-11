/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "SearchResultsView.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include <Autolock.h>
#include <Catalog.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <LayoutBuilder.h>
#include <ListItem.h>
#include <ListView.h>
#include <ScrollView.h>
#include <StringFormat.h>
#include <StringView.h>
#include <Volume.h>
#include <Window.h>

#include "../ViewInterface.h"
#include "../model/CalColour.h"
#include "../model/CalEventReader.h"
#include "../model/CalLocale.h"
#include "../model/CalQuery.h"
#include "../model/CalSources.h"
#include "../model/CalTime.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SearchResultsView"


namespace {


// The messenger of a request (internal to the worker).
const char* const kFieldTarget = "target";

// How long the worker waits for a full window port before it drops a
// result (the window is closing).
const bigtime_t kPostTimeout = 1000000;


float
font_line_height(const BFont& font)
{
	font_height height;
	font.GetHeight(&height);
	return ceilf(height.ascent + height.descent + height.leading);
}


BString
date_text(const CalDate& date)
{
	char text[32];
	snprintf(text, sizeof(text), "%04d-%02d-%02d", (int)date.year,
		(int)date.month, (int)date.day);
	return BString(text);
}


// One row of the list: the calendar's colour, the title, and the date,
// location and repeat note below it.
class SearchResultItem : public BListItem {
public:
	SearchResultItem(const BString& title, const BString& details,
		int32 colourIndex)
		:
		BListItem(),
		fTitle(title),
		fDetails(details),
		fColourIndex(colourIndex)
	{
	}

	const BString& Title() const { return fTitle; }
	const BString& Details() const { return fDetails; }
	int32 ColourIndex() const { return fColourIndex; }

	virtual void Update(BView* owner, const BFont* font)
	{
		BListItem::Update(owner, font);
		float line = font_line_height(*font);
		SetHeight(ceilf(line * 2 + line * 0.5f));
	}

	virtual void DrawItem(BView* owner, BRect frame, bool complete)
	{
		rgb_color background = ui_color(IsSelected()
			? B_LIST_SELECTED_BACKGROUND_COLOR : B_LIST_BACKGROUND_COLOR);
		if (IsSelected() || complete) {
			owner->SetLowColor(background);
			owner->FillRect(frame, B_SOLID_LOW);
		}
		owner->SetLowColor(background);

		BFont plain;
		owner->GetFont(&plain);
		font_height plainHeight;
		plain.GetHeight(&plainHeight);
		float line = font_line_height(plain);
		float inset = floorf(line * 0.25f);

		float dot = floorf(line * 0.6f);
		float dotLeft = frame.left + inset + 2;
		float dotTop = floorf(frame.top + inset + (line - dot) / 2);
		owner->SetHighColor(CalCalendarStripeColour(fColourIndex));
		owner->FillEllipse(BRect(dotLeft, dotTop, dotLeft + dot - 1,
			dotTop + dot - 1));

		float textLeft = dotLeft + dot + inset * 2;
		float width = std::max(0.0f, frame.right - textLeft - inset);
		rgb_color text = ui_color(IsSelected()
			? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_LIST_ITEM_TEXT_COLOR);

		BFont bold(be_bold_font);
		bold.SetSize(plain.Size());
		owner->SetFont(&bold);
		BString title(fTitle);
		owner->TruncateString(&title, B_TRUNCATE_END, width);
		owner->SetHighColor(text);
		owner->DrawString(title.String(), BPoint(textLeft,
			frame.top + inset + plainHeight.ascent));

		owner->SetFont(&plain);
		BString details(fDetails);
		owner->TruncateString(&details, B_TRUNCATE_END, width);
		// Dimmer than the title: towards the background in either scheme.
		owner->SetHighColor(IsSelected() ? text : tint_color(text,
			text.Brightness() > 127 ? B_DARKEN_1_TINT : B_LIGHTEN_1_TINT));
		owner->DrawString(details.String(), BPoint(textLeft,
			frame.top + inset + line + plainHeight.ascent));
	}

private:
	BString		fTitle;
	BString		fDetails;
	int32		fColourIndex;
};


}	// namespace


// The list of the view: selection, invocation and Escape go to the view,
// at the moment they happen.
class SearchResultsList : public BListView {
public:
	SearchResultsList(const char* name, SearchResultsView* owner)
		:
		BListView(name, B_SINGLE_SELECTION_LIST),
		fOwner(owner)
	{
	}

	virtual void SelectionChanged()
	{
		BListView::SelectionChanged();
		fOwner->_RowSelected(CurrentSelection());
	}

	virtual status_t Invoke(BMessage* message = NULL)
	{
		(void)message;
		// A selection change comes here too (InvokeNotify with
		// B_CONTROL_MODIFIED); only Return and a double click open.
		if (InvokeKind() == B_CONTROL_INVOKED)
			fOwner->_RowInvoked(CurrentSelection());
		return B_OK;
	}

	virtual void KeyDown(const char* bytes, int32 numBytes)
	{
		if (numBytes == 1 && bytes[0] == B_ESCAPE) {
			fOwner->_Dismiss();
			return;
		}
		// With nothing selected, Down starts at the first row and Up at the
		// last (BListView keeps its anchor across new rows).
		if (numBytes == 1 && CurrentSelection() < 0 && CountItems() > 0
			&& (bytes[0] == B_DOWN_ARROW || bytes[0] == B_UP_ARROW)) {
			Select(bytes[0] == B_DOWN_ARROW ? 0 : CountItems() - 1);
			ScrollToSelection();
			return;
		}
		BListView::KeyDown(bytes, numBytes);
	}

private:
	SearchResultsView*	fOwner;
};


// #pragma mark - CalSearchFinder


CalSearchFinder::~CalSearchFinder()
{
}


status_t
CalSearchFinder::Read(const entry_ref& ref, CalEvent* event)
{
	return CalEventReader::Read(ref, event);
}


CalBQuerySearchFinder::CalBQuerySearchFinder(const char* root)
	:
	fRoot(root)
{
}


status_t
CalBQuerySearchFinder::Find(const char* text, std::vector<entry_ref>* refs)
{
	refs->clear();
	dev_t device;
	status_t status = CalBQuerySource::DeviceOf(fRoot.String(), &device);
	if (status != B_OK)
		return status;
	BVolume volume(device);
	return CalBQuerySearch::Find(volume, text, refs);
}


// #pragma mark - CalSearchWorker


CalSearchOutcome::CalSearchOutcome()
	:
	status(B_OK),
	hits(0),
	skipped(0)
{
	result.totalRows = 0;
	result.truncated = false;
}


CalSearchWorker::CalSearchWorker(CalSearchFinder* finder, const char* root,
	const CalZone* zone)
	:
	BLooper("cal:search"),
	fFinder(finder),
	fRoot(root),
	fZone(zone),
	fTrashSet(false),
	fGeneration(0),
	fResultGeneration(0),
	fRuns(0)
{
}


CalSearchWorker::~CalSearchWorker()
{
	delete fFinder;
}


void
CalSearchWorker::SetTrashDirectories(const std::vector<BString>& trash)
{
	BAutolock lock(fLock);
	fTrash = trash;
	fTrashSet = true;
}


int32
CalSearchWorker::Search(const char* text, const std::set<BString>& calendars,
	int64 now, const BMessenger& target)
{
	int32 generation;
	{
		BAutolock lock(fLock);
		generation = ++fGeneration;
	}
	BMessage request(kCalMsgSearchRequest);
	request.AddString(kCalFieldText, text);
	request.AddInt32(kCalFieldGeneration, generation);
	request.AddInt64(kCalFieldNow, now);
	for (std::set<BString>::const_iterator it = calendars.begin();
			it != calendars.end(); ++it) {
		request.AddString(kCalFieldCalendar, *it);
	}
	request.AddMessenger(kFieldTarget, target);
	PostMessage(&request);
	return generation;
}


void
CalSearchWorker::Cancel()
{
	BAutolock lock(fLock);
	fGeneration++;
}


bool
CalSearchWorker::GetResult(int32 generation, CalSearchOutcome* outcome) const
{
	BAutolock lock(fLock);
	if (generation <= 0 || generation != fResultGeneration)
		return false;
	*outcome = fOutcome;
	return true;
}


int32
CalSearchWorker::CountRuns() const
{
	BAutolock lock(fLock);
	return fRuns;
}


void
CalSearchWorker::MessageReceived(BMessage* message)
{
	if (message->what == kCalMsgSearchRequest) {
		_Run(message);
		return;
	}
	BLooper::MessageReceived(message);
}


bool
CalSearchWorker::_IsCurrent(int32 generation) const
{
	BAutolock lock(fLock);
	return generation == fGeneration;
}


void
CalSearchWorker::_Run(BMessage* request)
{
	int32 generation = request->GetInt32(kCalFieldGeneration, 0);
	std::vector<BString> trash;
	{
		BAutolock lock(fLock);
		// A newer request is waiting behind this one.
		if (generation != fGeneration)
			return;
		fRuns++;
		if (!fTrashSet) {
			fTrash = CalHitFilter::SystemTrashDirectories();
			fTrashSet = true;
		}
		trash = fTrash;
	}
	const char* text = request->GetString(kCalFieldText, "");
	int64 now = request->GetInt64(kCalFieldNow, 0);
	std::set<BString> calendars;
	const char* key;
	for (int32 i = 0; request->FindString(kCalFieldCalendar, i, &key)
			== B_OK; i++) {
		calendars.insert(key);
	}
	BMessenger target;
	request->FindMessenger(kFieldTarget, &target);

	CalSearchOutcome outcome;
	std::vector<entry_ref> refs;
	outcome.status = fFinder->Find(text, &refs);
	outcome.hits = (int32)refs.size();
	if (outcome.status == B_OK) {
		CalHitFilter filter(fRoot.String(), trash);
		std::vector<CalEvent> events;
		for (size_t i = 0; i < refs.size(); i++) {
			if (!_IsCurrent(generation))
				return;
			BString sourceKey;
			if (!filter.Accept(refs[i], &sourceKey)
				|| calendars.find(sourceKey) == calendars.end()) {
				continue;
			}
			CalEvent event;
			if (fFinder->Read(refs[i], &event) != B_OK) {
				outcome.skipped++;
				continue;
			}
			event.sourceKey = sourceKey;
			events.push_back(event);
		}
		CalSearch::Group(events, now, *fZone, &outcome.result);
	}

	{
		BAutolock lock(fLock);
		if (generation != fGeneration)
			return;
		fOutcome = outcome;
		fResultGeneration = generation;
	}
	BMessage results(kCalMsgSearchResults);
	results.AddInt32(kCalFieldGeneration, generation);
	results.AddInt32(kCalFieldStatus, outcome.status);
	// A target that is gone or does not read its port any more (a closing
	// window) loses the answer; nobody is left to show it.
	target.SendMessage(&results, (BHandler*)NULL, kPostTimeout);
}


// #pragma mark - SearchResultsView


SearchResultsView::SearchResultsView(const char* name)
	:
	BView(name, 0),
	fZone(NULL),
	fLocale(NULL),
	fSources(NULL),
	fUpdating(false)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	fSummary = new BStringView(kUiMainViewsSearchSummary, "");
	fSummary->SetTruncation(B_TRUNCATE_END);
	fSummary->SetExplicitMinSize(BSize(font_line_height(*be_plain_font) * 4,
		B_SIZE_UNSET));
	fSummary->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	fList = new SearchResultsList(kUiMainViewsSearchList, this);
	fScroll = new BScrollView(kUiMainViewsSearchScroll, fList, 0, false,
		true);

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_SMALL_SPACING)
		.SetInsets(B_USE_SMALL_SPACING)
		.Add(fSummary)
		.Add(fScroll, 1);
}


SearchResultsView::~SearchResultsView()
{
	fUpdating = true;
	for (int32 i = fList->CountItems(); i-- > 0;)
		delete fList->RemoveItem(i);
}


void
SearchResultsView::SetContext(const CalZone* zone, const CalLocale* locale,
	const CalSourceModel* sources)
{
	fZone = zone;
	fLocale = locale;
	fSources = sources;
}


void
SearchResultsView::SetTarget(const BMessenger& target)
{
	fTarget = target;
}


void
SearchResultsView::SetSearching(const char* text)
{
	_SetRows(std::vector<CalSearchRow>());
	BString summary(B_TRANSLATE("Searching for “%text%”…"));
	summary.ReplaceFirst("%text%", text);
	_SetSummary(summary);
}


void
SearchResultsView::SetResult(const char* text,
	const CalSearchOutcome& outcome)
{
	if (outcome.status != B_OK) {
		SetFailed(text, outcome.status);
		return;
	}
	const CalSearchResult& result = outcome.result;
	_SetRows(result.rows);
	BString summary;
	if (result.rows.empty()) {
		summary = B_TRANSLATE("No events found for “%text%”");
		summary.ReplaceFirst("%text%", text);
	} else if (result.truncated) {
		summary = B_TRANSLATE("Showing the first %shown% of %total% events "
			"found");
		BString shown;
		shown << (int32)result.rows.size();
		BString total;
		total << result.totalRows;
		summary.ReplaceFirst("%shown%", shown);
		summary.ReplaceFirst("%total%", total);
	} else {
		BStringFormat format(B_TRANSLATE("{0, plural, one{# event found} "
			"other{# events found}}"));
		format.Format(summary, (int32)result.rows.size());
	}
	_SetSummary(summary);
}


void
SearchResultsView::SetFailed(const char* text, status_t status)
{
	(void)text;
	_SetRows(std::vector<CalSearchRow>());
	BString summary(B_TRANSLATE("The search failed: %error%"));
	summary.ReplaceFirst("%error%", strerror(status));
	_SetSummary(summary);
}


void
SearchResultsView::SetRefused(const char* text)
{
	(void)text;
	_SetRows(std::vector<CalSearchRow>());
	_SetSummary(B_TRANSLATE("Type a word to search for"));
}


void
SearchResultsView::Clear()
{
	_SetRows(std::vector<CalSearchRow>());
	_SetSummary(BString());
}


int32
SearchResultsView::CountRows() const
{
	return (int32)fRows.size();
}


const CalSearchRow*
SearchResultsView::RowAt(int32 index) const
{
	if (index < 0 || index >= (int32)fRows.size())
		return NULL;
	return &fRows[index];
}


int32
SearchResultsView::CurrentRow() const
{
	return fList->CurrentSelection();
}


void
SearchResultsView::SelectRow(int32 index)
{
	if (index < 0 || index >= (int32)fRows.size()) {
		fList->DeselectAll();
		return;
	}
	fList->Select(index);
	fList->ScrollToSelection();
}


BListView*
SearchResultsView::List() const
{
	return fList;
}


BString
SearchResultsView::SummaryText() const
{
	return BString(fSummary->Text());
}


BString
SearchResultsView::DescribeForTest() const
{
	BString out;
	out << "summary " << fSummary->Text() << "\n";
	for (size_t i = 0; i < fRows.size(); i++) {
		const CalEvent& event = fRows[i].event;
		BString start;
		if (event.allDay)
			start = date_text(CalUtcFields(event.start).date);
		else if (fZone != NULL) {
			CalDateTime local = fZone->ToLocal(event.start);
			char time[16];
			snprintf(time, sizeof(time), " %02d:%02d", (int)local.hour,
				(int)local.minute);
			start << date_text(local.date) << time;
		}
		const SearchResultItem* item = dynamic_cast<SearchResultItem*>(
			fList->ItemAt(i));
		out << "row " << event.uid << " " << start << " " << fRows[i].count
			<< " " << (fRows[i].repeats ? 1 : 0) << " "
			<< (item != NULL ? item->ColourIndex() : -1) << " "
			<< (item != NULL ? item->Title() : BString()) << "|"
			<< event.location << "|"
			<< (fLocale != NULL && fZone != NULL
				? WhenText(*fLocale, *fZone, event) : BString()) << "\n";
	}
	return out;
}


/*static*/ BString
SearchResultsView::WhenText(const CalLocale& locale, const CalZone& zone,
	const CalEvent& event)
{
	CalDate first;
	CalDate last;
	CalEventDays(zone, event.start, event.end, event.allDay, &first, &last);
	BString text;
	if (event.allDay) {
		text = locale.FormatDate(first, CAL_DATE_LONG);
		if (last != first)
			text << " – " << locale.FormatDate(last, CAL_DATE_LONG);
		return text;
	}
	CalDateTime from = zone.ToLocal(event.start);
	text = locale.FormatDate(from.date, CAL_DATE_LONG);
	text << " " << locale.FormatTime(from.hour, from.minute);
	if (event.end > event.start) {
		CalDateTime to = zone.ToLocal(event.end);
		text << " – ";
		if (to.date != from.date)
			text << locale.FormatDate(to.date, CAL_DATE_LONG) << " ";
		text << locale.FormatTime(to.hour, to.minute);
	}
	return text;
}


void
SearchResultsView::AttachedToWindow()
{
	BView::AttachedToWindow();
	if (!fTarget.IsValid() && Window() != NULL)
		fTarget = BMessenger(Window());
}


void
SearchResultsView::_SetSummary(const BString& text)
{
	fSummary->SetText(text.String());
}


void
SearchResultsView::_SetRows(const std::vector<CalSearchRow>& rows)
{
	fUpdating = true;
	for (int32 i = fList->CountItems(); i-- > 0;)
		delete fList->RemoveItem(i);
	fRows = rows;
	for (size_t i = 0; i < fRows.size(); i++) {
		const CalEvent& event = fRows[i].event;
		int32 chosen = -1;
		CalSource source;
		if (fSources != NULL
			&& fSources->FindSource(event.sourceKey.String(), &source)) {
			chosen = source.colourIndex;
		}
		BString title = event.summary.IsEmpty()
			? BString(B_TRANSLATE("Untitled")) : event.summary;
		BString details;
		if (fLocale != NULL && fZone != NULL)
			details = WhenText(*fLocale, *fZone, event);
		if (!event.location.IsEmpty()) {
			if (!details.IsEmpty())
				details << " · ";
			details << event.location;
		}
		if (fRows[i].repeats) {
			if (!details.IsEmpty())
				details << " · ";
			details << B_TRANSLATE("Repeats");
		}
		fList->AddItem(new SearchResultItem(title, details,
			CalColourIndex(event.sourceKey.String(), chosen)));
	}
	fList->ScrollTo(0, 0);
	fUpdating = false;
}


void
SearchResultsView::_RowSelected(int32 index)
{
	if (fUpdating || index < 0)
		return;
	_PostRow(kSearchResultsMsgSelected, index);
}


void
SearchResultsView::_RowInvoked(int32 index)
{
	if (fUpdating || index < 0)
		return;
	_PostRow(kSearchResultsMsgOpen, index);
}


void
SearchResultsView::_Dismiss()
{
	BMessage message(kSearchResultsMsgDismiss);
	fTarget.SendMessage(&message);
}


void
SearchResultsView::_PostRow(uint32 what, int32 index)
{
	const CalSearchRow* row = RowAt(index);
	if (row == NULL)
		return;
	const CalEvent& event = row->event;
	BMessage message(what);
	message.AddString(kCalFieldUid, event.uid);
	if (event.hasRecurrenceId)
		message.AddInt64(kCalFieldRecurrenceId, event.recurrenceId);
	message.AddInt64(kCalFieldStart, event.start);
	message.AddInt64(kCalFieldEnd, event.end);
	message.AddBool(kCalFieldAllDay, event.allDay);
	message.AddString(kCalFieldSummary, event.summary);
	message.AddRef("ref", &event.ref);
	fTarget.SendMessage(&message);
}
