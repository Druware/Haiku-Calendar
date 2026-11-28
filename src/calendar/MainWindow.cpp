/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "MainWindow.h"

#include <math.h>
#include <string.h>

#include <algorithm>
#include <set>
#include <vector>

#include <Application.h>
#include <Bitmap.h>
#include <Locker.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <Menu.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <SplitView.h>
#include <StringFormat.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>

#include "UiNames.h"
#include "model/CalEventStore.h"
#include "model/CalLocale.h"
#include "model/CalClock.h"
#include "model/CalSearch.h"
#include "model/CalSettings.h"
#include "model/CalSources.h"
#include "model/CalSubscriptionIo.h"
#include "ui/CalIcons.h"
#include "ui/MiniMonthView.h"
#include "ui/SearchResultsView.h"
#include "ui/SegmentedControl.h"
#include "ui/SidebarView.h"
#include "ui/TimeGridView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MainWindow"


namespace {


enum {
	kMsgView			= 'MwVw',	// int32 "view"
	kMsgSegment			= 'MwSg',	// the segmented control
	kMsgToday			= 'MwTd',
	kMsgPrevious		= 'MwPv',
	kMsgNext			= 'MwNx',
	kMsgNewEvent		= 'MwNe',
	kMsgToggleSidebar	= 'MwSb',
	kMsgFind			= 'MwFd',
	kMsgSearch			= 'MwSr',
	kMsgQuit			= 'MwQt',
	kMsgPulse			= 'MwPu'
};


const bigtime_t kPulseInterval = 60000000;


const char* const kViewNames[4] = {
	kUiMainViewsDay, kUiMainViewsWeek, kUiMainViewsMonth, kUiMainViewsYear
};
const char* const kViewItemNames[4] = {
	kUiMainViewDay, kUiMainViewWeek, kUiMainViewMonth, kUiMainViewYear
};


// Holds the settings lock of the context, if there is one.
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


float
plain_font_height()
{
	font_height height;
	be_plain_font->GetHeight(&height);
	return ceilf(height.ascent + height.descent + height.leading);
}


// A button showing a single symbol: as wide as it is tall, not the Interface
// Kit's minimum width for a labelled button.
void
make_square(BButton* button)
{
	float side = button->PreferredSize().height;
	button->SetExplicitSize(BSize(side, B_SIZE_UNSET));
}


}	// namespace


CalViewFactory::~CalViewFactory()
{
}


MainWindowContext::MainWindowContext()
	:
	calendar(NULL),
	settings(NULL),
	settingsLock(NULL),
	views(NULL)
{
}


MainWindow::MainWindow(const MainWindowContext& context)
	:
	// 1100 wide: the toolbar holds a week title across two years in full.
	BWindow(BRect(100, 100, 1199, 699), B_TRANSLATE("Calendar"),
		B_TITLED_WINDOW, B_ASYNCHRONOUS_CONTROLS
			| B_AUTO_UPDATE_SIZE_LIMITS),
	fContext(context),
	fKind(CAL_VIEW_WEEK),
	fHasSelection(false),
	fSidebarVisible(true),
	fSidebarItem(NULL),
	fRefreshItem(NULL),
	fPulse(NULL),
	fResults(NULL),
	fSearchWorker(NULL),
	fSearchGeneration(0),
	fSearchTruncated(false)
{
	SetName(kUiWindowMain);
	if (!fContext.application.IsValid())
		fContext.application = be_app_messenger;
	for (int32 i = 0; i < 4; i++) {
		fViews[i] = NULL;
		fViewItems[i] = NULL;
	}

	BView* menuBar = NULL;
	_BuildMenus(&menuBar);

	fSidebarButton = new BButton(kUiMainToolbarSidebar,
		B_TRANSLATE("Calendars"), new BMessage(kMsgToggleSidebar));
	fSidebarButton->SetToolTip(B_TRANSLATE("Show or hide the calendars"));
	fPreviousButton = new BButton(kUiMainToolbarPrevious, B_TRANSLATE("<"),
		new BMessage(kMsgPrevious));
	fNextButton = new BButton(kUiMainToolbarNext, B_TRANSLATE(">"),
		new BMessage(kMsgNext));
	fTodayButton = new BButton(kUiMainToolbarToday, B_TRANSLATE("Today"),
		new BMessage(kMsgToday));
	fTodayButton->SetToolTip(B_TRANSLATE("Today"));
	fTitle = new BStringView(kUiMainToolbarTitle, "");
	BFont titleFont(be_plain_font);
	titleFont.SetSize(be_plain_font->Size() * 1.6f);
	fTitle->SetFont(&titleFont);
	fTitle->SetTruncation(B_TRUNCATE_MIDDLE);
	// Room for the longest month title and a week within one month; longer
	// titles elide in the middle so that the window fits small screens (the
	// tool tip carries the whole title).
	const CalLocale& locale = *fContext.calendar->locale;
	float titleWidth = std::max(
		fTitle->StringWidth(CalPeriodTitle(locale, CAL_PERIOD_MONTH,
			CalDate(2026, 9, 1)).String()),
		fTitle->StringWidth(CalPeriodTitle(locale, CAL_PERIOD_WEEK,
			CalDate(2026, 11, 25)).String()));
	fTitle->SetExplicitMinSize(BSize(ceilf(titleWidth) + 2, B_SIZE_UNSET));
	fTitle->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fSegments = new SegmentedControl(kUiMainToolbarViews,
		new BMessage(kMsgSegment));
	// The segments show icons, their labels are their tool tips.
	const char* const segmentLabels[] = { B_TRANSLATE("Day"),
		B_TRANSLATE("Week"), B_TRANSLATE("Month"), B_TRANSLATE("Year") };
	const char* const segmentIcons[] = { kCalIconDay, kCalIconWeek,
		kCalIconMonth, kCalIconYear };
	bool segmentsHaveIcons = true;
	for (int32 i = 0; i < 4; i++) {
		BBitmap* icon = CalLoadIcon(segmentIcons[i], CalIconSize());
		segmentsHaveIcons = segmentsHaveIcons && icon != NULL;
		fSegments->AddSegment(segmentLabels[i], icon);
	}
	fNewButton = new BButton(kUiMainToolbarNew, B_TRANSLATE("+"),
		new BMessage(kMsgNewEvent));
	fNewButton->SetToolTip(B_TRANSLATE("New event"));
	// Icons only (docs/design/calendar-app.md section 2.1); the tooltips
	// name the buttons (Previous and Next get theirs in _UpdateToolbar). A
	// button whose icon is missing keeps its label and its width.
	BButton* const iconButtons[] = { fSidebarButton, fPreviousButton,
		fNextButton, fTodayButton, fNewButton };
	const char* const buttonIcons[] = { kCalIconSidebar, kCalIconPrevious,
		kCalIconNext, kCalIconToday, kCalIconNewEvent };
	for (int32 i = 0; i < 5; i++) {
		// Square once the icon sets the preferred height.
		if (CalSetButtonIcon(iconButtons[i], buttonIcons[i], true))
			make_square(iconButtons[i]);
	}
	// Square segments as tall as the buttons, so the toolbar lines up.
	if (segmentsHaveIcons) {
		float side = fTodayButton->PreferredSize().height;
		fSegments->SetExplicitSize(BSize(4 * side, side));
	}
	// The Interface Kit has no placeholder text: the field is labelled.
	fSearch = new BTextControl(kUiMainToolbarSearch, B_TRANSLATE("Search:"),
		"", new BMessage(kMsgSearch));
	fSearch->SetToolTip(B_TRANSLATE("Find events by title or location"));
	// A fixed width: the layout shares spare width by weight, not up to the
	// preferred widths, so all of it goes to the title until it is whole.
	fSearch->SetExplicitSize(BSize(plain_font_height() * 8, B_SIZE_UNSET));

	fSidebar = new SidebarView(kUiMainSidebar);
	fSidebar->MiniMonth()->SetLocale(fContext.calendar->locale);

	fViewArea = new BView(kUiMainViews, 0);
	fViewArea->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fViewCards = new BCardLayout();
	fViewArea->SetLayout(fViewCards);
	_BuildViews();
	// The search results: the last card, shown only while a search is.
	fResults = new SearchResultsView(kUiMainViewsSearch);
	fResults->SetContext(fContext.calendar->zone, fContext.calendar->locale,
		fContext.calendar->sources);
	fResults->SetTarget(BMessenger(this));
	fViewCards->AddView(fResults);
	if (fViewCards->VisibleItem() == fViewCards->ItemAt(
			fViewCards->IndexOfView(fResults)))
		fViewCards->SetVisibleItem((int32)-1);

	fSplit = new BSplitView(B_HORIZONTAL, 0);
	fSplit->SetName(kUiMainSplit);
	fSplit->AddChild(fSidebar, 1);
	fSplit->AddChild(fViewArea, 4);
	fSplit->SetCollapsible(0, true);
	fSplit->SetCollapsible(1, false);

	fStatus = new BStringView(kUiMainStatus, "");
	fStatus->SetTruncation(B_TRUNCATE_END);
	fStatus->SetExplicitMinSize(BSize(plain_font_height(), B_SIZE_UNSET));
	fStatus->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(menuBar)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.SetInsets(B_USE_SMALL_SPACING)
			.Add(fSidebarButton)
			.Add(fPreviousButton)
			.Add(fNextButton)
			.Add(fTodayButton)
			.Add(fTitle, 1)
			.Add(fSegments)
			.Add(fNewButton)
			.Add(fSearch, 0.5f)
		.End()
		.Add(fSplit, 1)
		.AddGroup(B_HORIZONTAL)
			.SetInsets(B_USE_SMALL_SPACING, 0, B_USE_SMALL_SPACING,
				B_USE_SMALL_SPACING)
			.Add(fStatus, 1)
		.End();

	fSidebar->SetTarget(BMessenger(this));
	// Before the first range request, so that its answer is not missed.
	if (fContext.calendar->store != NULL)
		fContext.calendar->store->AddListener(BMessenger(this));

	fCursor = Today();
	_RestoreSettings();
	_ReloadSources();
	SetViewKind(fKind);

	BMessage pulse(kMsgPulse);
	fPulse = new BMessageRunner(BMessenger(this), &pulse, kPulseInterval);
}


MainWindow::~MainWindow()
{
	delete fPulse;
	if (fSearchWorker != NULL) {
		// Stops an unfinished search at its next file, then waits for it.
		fSearchWorker->Cancel();
		if (fSearchWorker->Lock())
			fSearchWorker->Quit();
	}
	if (fContext.calendar->store != NULL)
		fContext.calendar->store->RemoveListener(BMessenger(this));
}


bool
MainWindow::QuitRequested()
{
	_SaveSettings();
	BMessage closed(kCalMsgMainWindowClosed);
	fContext.application.SendMessage(&closed);
	return true;
}


void
MainWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgView:
			SetViewKind((CalViewKind)message->GetInt32("view", fKind));
			break;
		case kMsgSegment:
			SetViewKind((CalViewKind)fSegments->Value());
			break;
		case kMsgToday:
			GoToday();
			break;
		case kMsgPrevious:
			StepPeriod(-1);
			break;
		case kMsgNext:
			StepPeriod(1);
			break;
		case kMsgNewEvent:
			_NewEvent();
			break;
		case kMsgToggleSidebar:
			SetSidebarVisible(!IsSidebarVisible());
			break;
		case kMsgFind:
			fSearch->MakeFocus(true);
			break;
		case kMsgSearch:
			_SearchRequested();
			break;
		case kCalMsgSearchResults:
			_SearchResults(message);
			break;
		case kSearchResultsMsgSelected:
			_SearchSelected(message);
			break;
		case kSearchResultsMsgOpen:
			_SearchOpen(message);
			break;
		case kSearchResultsMsgDismiss:
			_ClearSearch();
			break;
		case kMsgQuit:
			fContext.application.SendMessage(B_QUIT_REQUESTED);
			break;
		case kMsgPulse:
			_UpdateMiniMonth();
			_UpdateStatus();
			break;

		case kCalMsgShowDate:
		{
			CalDate date(message->GetInt32(kCalFieldYear, fCursor.year),
				message->GetInt32(kCalFieldMonth, fCursor.month),
				message->GetInt32(kCalFieldDay, fCursor.day));
			if (!date.IsValid())
				break;
			int32 view;
			if (message->FindInt32(kCalFieldView, &view) == B_OK
					&& view >= CAL_VIEW_DAY && view <= CAL_VIEW_YEAR) {
				fCursor = date;
				SetViewKind((CalViewKind)view);
			} else
				SetCursor(date);
			break;
		}
		case kCalMsgSelection:
			_Selected(message);
			break;
		case kCalMsgOpenEvent:
			_OpenEvent(message);
			break;
		case kCalMsgNewEvent:
			_ForwardToApplication(message);
			break;
		case kCalMsgMoveEvent:
			_MoveEvent(message);
			break;
		case kCalMsgDeleteEvent:
		{
			BMessage request(*message);
			_AddRef(&request);
			_ForwardToApplication(&request);
			break;
		}
		case kCalMsgStatusNote:
			_SetHint(message->GetString(kCalFieldNote, ""));
			break;

		case kCalMsgEventsChanged:
			_UpdateMiniMonthDays();
			_UpdateStatus();
			if (ActiveView() != NULL)
				ActiveView()->Invalidate();
			break;
		case kCalMsgSourcesChanged:
			_ReloadSources();
			break;
		case kMiniMonthMsgMonthChanged:
			_UpdateMiniMonthDays();
			break;

		case kSidebarMsgToggled:
			_Toggled(message->GetString(kSidebarFieldKey, ""),
				message->GetBool(kSidebarFieldEnabled, true));
			break;
		case kSidebarMsgShowOnly:
			_ShowOnly(message->GetString(kSidebarFieldKey, ""));
			break;
		case kSidebarMsgColour:
			_Colour(message->GetString(kSidebarFieldKey, ""),
				message->GetInt32(kSidebarFieldColour, -1));
			break;
		case kSidebarMsgRefresh:
			_SubscriptionRequest(kCalMsgRefreshSubscriptions,
				message->GetString(kSidebarFieldKey, ""));
			break;
		case kSidebarMsgEdit:
			_SubscriptionRequest(kCalMsgEditSubscription,
				message->GetString(kSidebarFieldKey, ""));
			break;
		case kSidebarMsgRemove:
			_SubscriptionRequest(kCalMsgRemoveSubscription,
				message->GetString(kSidebarFieldKey, ""));
			break;
		case kCalMsgSubscriptionsChanged:
			fRefreshItem->SetEnabled(
				message->GetInt32(kCalSubFieldCount, 0) > 0);
			// A colour the dialog set, also for a renamed subscription.
			_ReloadSources();
			_ReloadColours();
			break;

		case kCalMsgStatusHint:
			_SetHint(message->GetString("text", ""));
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
MainWindow::DispatchMessage(BMessage* message, BHandler* handler)
{
	// In the search field: Escape clears the search, Down moves to the
	// results (section 2.6).
	if (message->what == B_KEY_DOWN && CurrentFocus() == fSearch->TextView()
			&& (message->GetInt32("modifiers", 0)
				& (B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY)) == 0) {
		const char* bytes = NULL;
		int32 key = message->FindString("bytes", &bytes) == B_OK
			&& bytes != NULL ? (uint8)bytes[0] : 0;
		if (key == B_ESCAPE && (IsSearchShown()
				|| fSearch->TextView()->TextLength() > 0)) {
			_ClearSearch();
			return;
		}
		if (key == B_DOWN_ARROW && IsSearchShown()
				&& fResults->CountRows() > 0) {
			fResults->List()->MakeFocus(true);
			if (fResults->CurrentRow() < 0)
				fResults->SelectRow(0);
			return;
		}
	}
	// Home, Page Up and Page Down (section 2.6), unless a text field has
	// the focus.
	if (message->what == B_KEY_DOWN
			&& dynamic_cast<BTextView*>(CurrentFocus()) == NULL) {
		int32 key = 0;
		const char* bytes = NULL;
		if (message->FindString("bytes", &bytes) == B_OK && bytes != NULL)
			key = (uint8)bytes[0];
		int32 modifiers = message->GetInt32("modifiers", 0);
		if ((modifiers & (B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY))
				== 0) {
			switch (key) {
				case B_HOME:
					GoToday();
					return;
				case B_PAGE_UP:
					StepPeriod(-1);
					return;
				case B_PAGE_DOWN:
					StepPeriod(1);
					return;
			}
		}
	}
	BWindow::DispatchMessage(message, handler);
}


CalView*
MainWindow::ActiveView() const
{
	return fViews[fKind];
}


CalView*
MainWindow::ViewFor(CalViewKind kind) const
{
	if (kind < CAL_VIEW_DAY || kind > CAL_VIEW_YEAR)
		return NULL;
	return fViews[kind];
}


bool
MainWindow::IsSearchShown() const
{
	return fResults != NULL && fViewCards->VisibleIndex() >= 0
		&& fViewCards->VisibleIndex() == fViewCards->IndexOfView(fResults);
}


bool
MainWindow::IsSidebarVisible() const
{
	// Kept here: BSplitView::IsItemCollapsed reads the item's visibility,
	// which also counts a window that is not shown.
	return fSidebarVisible;
}


void
MainWindow::SetCursor(const CalDate& date)
{
	if (!date.IsValid())
		return;
	fCursor = date;
	_CursorChanged();
}


void
MainWindow::SetViewKind(CalViewKind kind)
{
	if (kind < CAL_VIEW_DAY || kind > CAL_VIEW_YEAR)
		return;
	fKind = kind;
	if (fViews[kind] != NULL) {
		fViewCards->SetVisibleItem(fViewCards->IndexOfView(fViews[kind]));
		fViews[kind]->MakeFocus(true);
	}
	for (int32 i = 0; i < 4; i++)
		fViewItems[i]->SetMarked(i == kind);
	fSegments->SetValue(kind);
	_CursorChanged();
}


void
MainWindow::StepPeriod(int32 steps)
{
	SetCursor(CalStepPeriod((CalPeriod)fKind, fCursor, steps));
}


void
MainWindow::GoToday()
{
	SetCursor(Today());
	// The day and week views also scroll to the current hour.
	if (TimeGridView* grid = dynamic_cast<TimeGridView*>(ActiveView()))
		grid->ScrollToNow();
}


void
MainWindow::SetSidebarVisible(bool visible)
{
	if (visible == fSidebarVisible)
		return;
	fSidebarVisible = visible;
	fSplit->SetItemCollapsed(0, !visible);
	fSidebarItem->SetMarked(visible);
}


CalDate
MainWindow::Today() const
{
	const CalContext* calendar = fContext.calendar;
	return calendar->zone->ToLocal(calendar->clock->Now()).date;
}


void
MainWindow::NewEventRange(int64* start, int64* end, bool* allDay) const
{
	const CalZone& zone = *fContext.calendar->zone;
	if (fKind == CAL_VIEW_MONTH || fKind == CAL_VIEW_YEAR) {
		*allDay = true;
		*start = CalUtcSeconds(CalDateTime(fCursor));
		*end = CalUtcSeconds(CalDateTime(fCursor.AddDays(1)));
		return;
	}
	*allDay = false;
	if (fCursor == Today()) {
		CalDateTime now = zone.ToLocal(fContext.calendar->clock->Now());
		*start = zone.ToUtc(CalDateTime(now.date, now.hour)) + 3600;
	} else
		*start = zone.ToUtc(CalDateTime(fCursor, 9));
	*end = *start + 3600;
}


/*static*/ BString
MainWindow::SyncStatusText(int64 now, int64 lastSync)
{
	if (lastSync <= 0)
		return BString(B_TRANSLATE("Not synced yet"));
	int64 seconds = std::max((int64)0, now - lastSync);
	BString text;
	if (seconds < 60)
		text = B_TRANSLATE("Synced just now");
	else if (seconds < 3600) {
		BStringFormat format(B_TRANSLATE("{0, plural, one{Synced # minute "
			"ago} other{Synced # minutes ago}}"));
		format.Format(text, seconds / 60);
	} else if (seconds < 86400) {
		BStringFormat format(B_TRANSLATE("{0, plural, one{Synced # hour "
			"ago} other{Synced # hours ago}}"));
		format.Format(text, seconds / 3600);
	} else {
		BStringFormat format(B_TRANSLATE("{0, plural, one{Synced # day "
			"ago} other{Synced # days ago}}"));
		format.Format(text, seconds / 86400);
	}
	return text;
}


void
MainWindow::_BuildMenus(BView** _menuBar)
{
	BMenuBar* menuBar = new BMenuBar(kUiMainMenuBar);

	BMenu* calendar = new BMenu(B_TRANSLATE("Calendar"));
	_AddItem(calendar, B_TRANSLATE("New event"), kMsgNewEvent,
		kUiMainCalendarNew, 'N');
	_AddItem(calendar, B_TRANSLATE("Subscriptions…"), kCalMsgSubscriptions,
		kUiMainCalendarSubscriptions)->SetTarget(fContext.application);
	fRefreshItem = _AddItem(calendar, B_TRANSLATE("Refresh subscriptions"),
		kCalMsgRefreshSubscriptions, kUiMainCalendarRefresh, 'R');
	fRefreshItem->SetTarget(fContext.application);
	fRefreshItem->SetEnabled(false);
	_AddItem(calendar, B_TRANSLATE("Use Calendar for calendar files"),
		kCalMsgCalendarFiles, kUiMainCalendarFiles)->SetTarget(
			fContext.application);
	calendar->AddSeparatorItem();
	_AddItem(calendar, B_TRANSLATE("Quit"), kMsgQuit, kUiMainCalendarQuit,
		'Q');
	menuBar->AddItem(calendar);

	BMenu* view = new BMenu(B_TRANSLATE("View"));
	const char* labels[4] = {
		B_TRANSLATE("Day"), B_TRANSLATE("Week"), B_TRANSLATE("Month"),
		B_TRANSLATE("Year")
	};
	for (int32 i = 0; i < 4; i++) {
		fViewItems[i] = _AddItem(view, labels[i], kMsgView,
			kViewItemNames[i], '1' + i);
		fViewItems[i]->Message()->AddInt32("view", i);
	}
	view->AddSeparatorItem();
	_AddItem(view, B_TRANSLATE("Today"), kMsgToday, kUiMainViewToday, 'T');
	_AddItem(view, B_TRANSLATE("Previous"), kMsgPrevious,
		kUiMainViewPrevious, B_LEFT_ARROW);
	_AddItem(view, B_TRANSLATE("Next"), kMsgNext, kUiMainViewNext,
		B_RIGHT_ARROW);
	view->AddSeparatorItem();
	fSidebarItem = _AddItem(view, B_TRANSLATE("Show calendars"),
		kMsgToggleSidebar, kUiMainViewSidebar);
	fSidebarItem->SetMarked(true);
	_AddItem(view, B_TRANSLATE("Find"), kMsgFind, kUiMainViewFind, 'F');
	menuBar->AddItem(view);

	*_menuBar = menuBar;
}


BMenuItem*
MainWindow::_AddItem(BMenu* menu, const char* label, uint32 what,
	const char* name, char shortcut, uint32 modifiers)
{
	BMessage* message = new BMessage(what);
	message->AddString(kUiNameField, name);
	BMenuItem* item = new BMenuItem(label, message, shortcut, modifiers);
	menu->AddItem(item);
	return item;
}


void
MainWindow::_BuildViews()
{
	if (fContext.views == NULL)
		return;
	for (int32 i = 0; i < 4; i++) {
		CalView* view = fContext.views->CreateView((CalViewKind)i,
			kViewNames[i]);
		if (view == NULL)
			continue;
		view->SetContext(fContext.calendar);
		fViewCards->AddView(view);
		fViews[i] = view;
	}
}


void
MainWindow::_RestoreSettings()
{
	SettingsLocker locker(fContext.settingsLock);
	const CalSettings& settings = *fContext.settings;
	if (settings.HasFrame()) {
		BRect frame = settings.Frame();
		if (frame.IsValid() && frame.Width() >= 100 && frame.Height() >= 100) {
			MoveTo(frame.LeftTop());
			ResizeTo(frame.Width(), frame.Height());
		}
	}
	int32 view = settings.View();
	if (view >= CAL_VIEW_DAY && view <= CAL_VIEW_YEAR)
		fKind = (CalViewKind)view;
	float width = settings.SidebarWidth();
	if (width > 0) {
		float total = Bounds().Width() + 1;
		fSplit->SetItemWeight(0, width, false);
		fSplit->SetItemWeight(1, std::max(total - width, width), true);
	}
	if (!settings.SidebarVisible()) {
		fSidebarVisible = false;
		fSplit->SetItemCollapsed(0, true);
		fSidebarItem->SetMarked(false);
	}
}


void
MainWindow::_SaveSettings()
{
	SettingsLocker locker(fContext.settingsLock);
	CalSettings& settings = *fContext.settings;
	settings.SetFrame(Frame());
	settings.SetView(fKind);
	bool visible = IsSidebarVisible();
	settings.SetSidebarVisible(visible);
	// The width the sidebar has now, also when nothing was drawn since it
	// was shown again.
	Layout(false);
	if (visible && fSidebar->Frame().IsValid())
		settings.SetSidebarWidth(fSidebar->Frame().Width() + 1);

	std::vector<CalSource> sources;
	fContext.calendar->sources->GetSources(&sources);
	// An unreadable root lists nothing; forgetting then would drop every
	// tick and colour.
	if (!sources.empty()) {
		BStringList present;
		for (size_t i = 0; i < sources.size(); i++)
			present.Add(sources[i].key);
		settings.ForgetOtherSources(present);
	}
	if (!fContext.settingsDirectory.IsEmpty())
		settings.Save(fContext.settingsDirectory.String());
}


void
MainWindow::_CursorChanged()
{
	if (ActiveView() != NULL)
		ActiveView()->SetCursor(fCursor);
	_UpdateRange();
	_UpdateToolbar();
	_UpdateMiniMonth();
	_UpdateStatus();
}


void
MainWindow::_UpdateRange()
{
	CalEventStore* store = fContext.calendar->store;
	if (store == NULL)
		return;
	int64 from;
	int64 to;
	if (ActiveView() != NULL)
		ActiveView()->GetVisibleRange(&from, &to);
	else {
		CalDate first;
		CalDate end;
		CalPeriodDays((CalPeriod)fKind, fCursor,
			fContext.calendar->locale->FirstWeekday(), &first, &end);
		CalLocalRange(*fContext.calendar->zone, first, end, &from, &to);
	}
	if (to > from)
		store->SetVisibleRange(from, to);
}


void
MainWindow::_UpdateToolbar()
{
	fTitle->SetText(CalPeriodTitle(*fContext.calendar->locale,
		(CalPeriod)fKind, fCursor).String());
	fTitle->SetToolTip(fTitle->Text());
	const char* previous = NULL;
	const char* next = NULL;
	switch (fKind) {
		case CAL_VIEW_DAY:
			previous = B_TRANSLATE("Previous day");
			next = B_TRANSLATE("Next day");
			break;
		case CAL_VIEW_WEEK:
			previous = B_TRANSLATE("Previous week");
			next = B_TRANSLATE("Next week");
			break;
		case CAL_VIEW_MONTH:
			previous = B_TRANSLATE("Previous month");
			next = B_TRANSLATE("Next month");
			break;
		case CAL_VIEW_YEAR:
			previous = B_TRANSLATE("Previous year");
			next = B_TRANSLATE("Next year");
			break;
	}
	fPreviousButton->SetToolTip(previous);
	fNextButton->SetToolTip(next);
}


void
MainWindow::_UpdateMiniMonth()
{
	MiniMonthView* mini = fSidebar->MiniMonth();
	mini->SetToday(Today());
	mini->SetMonth(fCursor.year, fCursor.month);
	if (fKind == CAL_VIEW_DAY || fKind == CAL_VIEW_WEEK) {
		CalDate first;
		CalDate end;
		CalPeriodDays((CalPeriod)fKind, fCursor,
			fContext.calendar->locale->FirstWeekday(), &first, &end);
		mini->SetShaded(first, end);
	} else
		mini->SetShaded(CalDate(), CalDate());
	_UpdateMiniMonthDays();
}


void
MainWindow::_UpdateMiniMonthDays()
{
	CalEventStore* store = fContext.calendar->store;
	MiniMonthView* mini = fSidebar->MiniMonth();
	CalDaySet days;
	if (store != NULL) {
		CalDate first;
		CalDate end;
		mini->GetShownDays(&first, &end);
		std::vector<int32> counts;
		store->CountsByDay(first, end, &counts);
		for (size_t i = 0; i < counts.size(); i++) {
			if (counts[i] > 0)
				days.insert(first.AddDays(i).DayNumber());
		}
	}
	mini->SetEventDays(days);
}


void
MainWindow::_UpdateStatus()
{
	std::vector<BString> parts;
	if (!fHint.IsEmpty())
		parts.push_back(fHint);

	std::vector<CalSource> sources;
	fContext.calendar->sources->GetSources(&sources);
	bool anySynced = false;
	int64 lastSync = 0;
	for (size_t i = 0; i < sources.size(); i++) {
		if (!sources[i].enabled || sources[i].IsLocal())
			continue;
		anySynced = true;
		lastSync = std::max(lastSync, sources[i].lastSync);
	}
	int64 now = fContext.calendar->clock->Now();
	if (anySynced)
		parts.push_back(SyncStatusText(now, lastSync));
	for (size_t i = 0; i < sources.size(); i++) {
		if (!sources[i].subError.IsEmpty() && sources[i].subFailures > 0) {
			parts.push_back(B_TRANSLATE("A subscription could not be "
				"refreshed"));
			break;
		}
	}

	CalEventStore* store = fContext.calendar->store;
	if (store != NULL) {
		CalStoreStatus status;
		store->GetStatus(&status);
		if (status.indicesMissing) {
			parts.push_back(B_TRANSLATE("Searching may be slow: the "
				"calendar index is not set up"));
		}
		if (status.truncated) {
			BString text(B_TRANSLATE("Showing the first %count% events"));
			BString count;
			count << CalEventStore::kMaxEvents;
			text.ReplaceFirst("%count%", count);
			parts.push_back(text);
		}
	}

	if (fSearchTruncated && IsSearchShown()) {
		BString text(B_TRANSLATE("Showing the first %count% search "
			"results"));
		BString count;
		count << kCalSearchMaxRows;
		text.ReplaceFirst("%count%", count);
		parts.push_back(text);
	}

	BString text;
	for (size_t i = 0; i < parts.size(); i++) {
		if (i > 0)
			text << " · ";
		text << parts[i];
	}
	fStatus->SetText(text.String());
}


void
MainWindow::_SetHint(const BString& hint)
{
	fHint = hint;
	_UpdateStatus();
}


void
MainWindow::_ReloadSources()
{
	CalSourceModel* model = fContext.calendar->sources;
	std::vector<CalSource> sources;
	model->GetSources(&sources);
	{
		SettingsLocker locker(fContext.settingsLock);
		const CalSettings& settings = *fContext.settings;
		for (size_t i = 0; i < sources.size(); i++) {
			const char* key = sources[i].key.String();
			model->SetEnabled(key, settings.IsEnabled(key));
			model->SetColourIndex(key, settings.HasColourOverride(key)
				? settings.ColourIndex(key) : -1);
		}
	}
	model->GetSources(&sources);
	fSidebar->SetSources(sources);
	_UpdateHidden();
	_UpdateStatus();
}


void
MainWindow::_UpdateHidden()
{
	// The search shown covers the enabled calendars.
	if (IsSearchShown() && !fSearchText.IsEmpty()) {
		std::set<BString> calendars;
		_SearchCalendars(&calendars);
		if (calendars != fSearchCalendars)
			_RunSearch(BString(fSearchText));
	}

	CalEventStore* store = fContext.calendar->store;
	if (store == NULL)
		return;
	std::vector<CalSource> sources;
	fContext.calendar->sources->GetSources(&sources);
	std::set<BString> hidden;
	for (size_t i = 0; i < sources.size(); i++) {
		if (!sources[i].enabled)
			hidden.insert(sources[i].key);
	}
	store->SetHiddenSources(hidden);
}


void
MainWindow::_Toggled(const char* key, bool enabled)
{
	if (fContext.calendar->sources->SetEnabled(key, enabled) != B_OK)
		return;
	{
		SettingsLocker locker(fContext.settingsLock);
		fContext.settings->SetEnabled(key, enabled);
	}
	_UpdateHidden();
	_UpdateStatus();
	// The replicants read the file (docs/design/replicants.md D6).
	_SaveSettings();
}


void
MainWindow::_ShowOnly(const char* key)
{
	std::vector<CalSource> sources;
	fContext.calendar->sources->GetSources(&sources);
	{
		SettingsLocker locker(fContext.settingsLock);
		for (size_t i = 0; i < sources.size(); i++) {
			bool enabled = sources[i].key == key;
			fContext.calendar->sources->SetEnabled(sources[i].key.String(),
				enabled);
			fContext.settings->SetEnabled(sources[i].key.String(), enabled);
		}
	}
	_UpdateHidden();
	_UpdateStatus();
	_SaveSettings();
}


void
MainWindow::_Colour(const char* key, int32 colourIndex)
{
	if (fContext.calendar->sources->SetColourIndex(key, colourIndex) != B_OK)
		return;
	{
		SettingsLocker locker(fContext.settingsLock);
		if (colourIndex < 0)
			fContext.settings->ClearColourIndex(key);
		else
			fContext.settings->SetColourIndex(key, colourIndex);
	}
	_ReloadColours();
	_SaveSettings();
}


void
MainWindow::_ReloadColours()
{
	// The day and week views keep the colours they read; the others look
	// them up when they draw.
	for (int32 i = 0; i < 4; i++) {
		if (TimeGridView* grid = dynamic_cast<TimeGridView*>(fViews[i]))
			grid->Reload();
	}
	if (ActiveView() != NULL)
		ActiveView()->Invalidate();
}


// A sidebar item of a subscription's row, to the application with its id.
void
MainWindow::_SubscriptionRequest(uint32 what, const char* key)
{
	CalSource source;
	if (!fContext.calendar->sources->FindSource(key, &source)
		|| source.subscriptionId.IsEmpty())
		return;
	BMessage request(what);
	request.AddString(kCalFieldSubscriptionId, source.subscriptionId);
	request.AddString(kCalFieldSubscriptionName, source.calendarName);
	fContext.application.SendMessage(&request);
}


void
MainWindow::_OpenEvent(BMessage* message)
{
	BMessage request(*message);
	_AddRef(&request);
	_ForwardToApplication(&request);
}


void
MainWindow::_AddRef(BMessage* message)
{
	CalEventStore* store = fContext.calendar->store;
	const char* uid = NULL;
	if (store == NULL || message->HasRef("ref")
		|| message->FindString(kCalFieldUid, &uid) != B_OK)
		return;
	int64 recurrenceId;
	CalKey key = message->FindInt64(kCalFieldRecurrenceId, &recurrenceId)
		== B_OK ? CalKey(uid, recurrenceId) : CalKey(uid);
	CalEvent event;
	if (store->FindEvent(key, &event))
		message->AddRef("ref", &event.ref);
}


void
MainWindow::_NewEvent()
{
	int64 start;
	int64 end;
	bool allDay;
	NewEventRange(&start, &end, &allDay);
	BMessage request(kCalMsgNewEvent);
	request.AddInt64(kCalFieldStart, start);
	request.AddInt64(kCalFieldEnd, end);
	request.AddBool(kCalFieldAllDay, allDay);
	_ForwardToApplication(&request);
}


void
MainWindow::_MoveEvent(BMessage* message)
{
	if (message->GetBool(kCalFieldCommit, false)) {
		_SetHint(BString());
		_ForwardToApplication(message);
		return;
	}
	if (message->GetBool(kCalFieldCancelled, false)) {
		_SetHint(BString());
		return;
	}
	// The live ghost: the target time range in the status line.
	const CalContext* calendar = fContext.calendar;
	int64 start = message->GetInt64(kCalFieldStart, 0);
	int64 end = message->GetInt64(kCalFieldEnd, start);
	BString hint;
	if (message->GetBool(kCalFieldAllDay, false)) {
		CalDate first;
		CalDate last;
		CalEventDays(*calendar->zone, start, end, true, &first, &last);
		hint = calendar->locale->FormatDate(first, CAL_DATE_SHORT);
		if (last != first) {
			hint << " – " << calendar->locale->FormatDate(last,
				CAL_DATE_SHORT);
		}
	} else {
		CalDateTime from = calendar->zone->ToLocal(start);
		CalDateTime to = calendar->zone->ToLocal(end);
		hint = calendar->locale->FormatDate(from.date, CAL_DATE_SHORT);
		hint << " " << calendar->locale->FormatTime(from.hour, from.minute)
			<< " – ";
		if (to.date != from.date) {
			hint << calendar->locale->FormatDate(to.date, CAL_DATE_SHORT)
				<< " ";
		}
		hint << calendar->locale->FormatTime(to.hour, to.minute);
	}
	_SetHint(hint);
}


void
MainWindow::_Selected(BMessage* message)
{
	const char* uid = NULL;
	if (message->FindString(kCalFieldUid, &uid) != B_OK) {
		fHasSelection = false;
		fSelection = CalKey();
		_SetHint(BString());
		return;
	}
	int64 recurrenceId;
	fSelection = message->FindInt64(kCalFieldRecurrenceId, &recurrenceId)
		== B_OK ? CalKey(uid, recurrenceId) : CalKey(uid);
	fHasSelection = true;
	BString hint;
	CalEvent event;
	CalEventStore* store = fContext.calendar->store;
	if (store != NULL && store->FindEvent(fSelection, &event))
		hint = event.summary.IsEmpty() ? BString(B_TRANSLATE("Untitled"))
			: event.summary;
	_SetHint(hint);
}


void
MainWindow::_ForwardToApplication(BMessage* message)
{
	fContext.application.SendMessage(message);
}


void
MainWindow::_SearchRequested()
{
	BString text(fSearch->Text());
	text.Trim();
	if (text.IsEmpty()) {
		if (IsSearchShown() || fSearchGeneration != 0)
			_ClearSearch();
		return;
	}
	// The field also reports when it loses the focus.
	if (IsSearchShown() && text == fSearchText)
		return;
	_RunSearch(text);
}


void
MainWindow::_RunSearch(const BString& text)
{
	fSearchText = text;
	fSearchTruncated = false;
	_SearchCalendars(&fSearchCalendars);
	fViewCards->SetVisibleItem(fViewCards->IndexOfView(fResults));

	BString pattern;
	if (CalSearch::BuildPattern(text.String(), &pattern) != B_OK) {
		// Only spaces and wildcards: nothing is queried.
		if (fSearchWorker != NULL)
			fSearchWorker->Cancel();
		fSearchGeneration = 0;
		fResults->SetRefused(text.String());
		_UpdateStatus();
		return;
	}
	if (fSearchWorker == NULL) {
		const char* root = fContext.calendar->sources->Root();
		fSearchWorker = new CalSearchWorker(new CalBQuerySearchFinder(root),
			root, fContext.calendar->zone);
		fSearchWorker->Run();
	}
	fSearchGeneration = fSearchWorker->Search(text.String(),
		fSearchCalendars, fContext.calendar->clock->Now(), BMessenger(this));
	fResults->SetSearching(text.String());
	_UpdateStatus();
}


void
MainWindow::_SearchResults(BMessage* message)
{
	int32 generation = message->GetInt32(kCalFieldGeneration, 0);
	// An answer to a search a newer one replaced, or one cleared.
	if (fSearchWorker == NULL || generation == 0
		|| generation != fSearchGeneration)
		return;
	CalSearchOutcome outcome;
	if (!fSearchWorker->GetResult(generation, &outcome))
		return;
	fSearchGeneration = 0;
	fResults->SetResult(fSearchText.String(), outcome);
	fSearchTruncated = outcome.status == B_OK && outcome.result.truncated;
	_UpdateStatus();
}


void
MainWindow::_SearchSelected(BMessage* message)
{
	const char* uid = NULL;
	int64 start;
	int64 end;
	if (message->FindString(kCalFieldUid, &uid) != B_OK
		|| message->FindInt64(kCalFieldStart, &start) != B_OK
		|| message->FindInt64(kCalFieldEnd, &end) != B_OK)
		return;
	int64 recurrenceId;
	CalKey key = message->FindInt64(kCalFieldRecurrenceId, &recurrenceId)
		== B_OK ? CalKey(uid, recurrenceId) : CalKey(uid);
	CalDate first;
	CalDate last;
	CalEventDays(*fContext.calendar->zone, start, end,
		message->GetBool(kCalFieldAllDay, false), &first, &last);
	SetCursor(first);
	fSelection = key;
	fHasSelection = true;
	if (ActiveView() != NULL)
		ActiveView()->SelectEvent(&key);
	const char* summary = message->GetString(kCalFieldSummary, "");
	_SetHint(summary[0] != '\0' ? BString(summary)
		: BString(B_TRANSLATE("Untitled")));
}


void
MainWindow::_SearchOpen(BMessage* message)
{
	const char* uid = NULL;
	entry_ref ref;
	if (message->FindString(kCalFieldUid, &uid) != B_OK
		|| message->FindRef("ref", &ref) != B_OK)
		return;
	BMessage request(kCalMsgOpenEvent);
	request.AddString(kCalFieldUid, uid);
	int64 recurrenceId;
	if (message->FindInt64(kCalFieldRecurrenceId, &recurrenceId) == B_OK)
		request.AddInt64(kCalFieldRecurrenceId, recurrenceId);
	request.AddRef("ref", &ref);
	_OpenEvent(&request);
}


void
MainWindow::_ClearSearch()
{
	if (fSearchWorker != NULL)
		fSearchWorker->Cancel();
	fSearchGeneration = 0;
	fSearchText = "";
	fSearchCalendars.clear();
	fSearchTruncated = false;
	fSearch->SetText("");
	fResults->Clear();
	_ShowViewCard();
	_UpdateStatus();
}


void
MainWindow::_ShowViewCard()
{
	CalView* view = ActiveView();
	if (view == NULL) {
		fViewCards->SetVisibleItem((int32)-1);
		return;
	}
	fViewCards->SetVisibleItem(fViewCards->IndexOfView(view));
	view->MakeFocus(true);
}


void
MainWindow::_SearchCalendars(std::set<BString>* calendars) const
{
	calendars->clear();
	std::vector<CalSource> sources;
	fContext.calendar->sources->GetSources(&sources);
	for (size_t i = 0; i < sources.size(); i++) {
		if (sources[i].enabled)
			calendars->insert(sources[i].key);
	}
}
