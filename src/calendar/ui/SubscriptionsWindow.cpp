/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "SubscriptionsWindow.h"

#include <math.h>
#include <string.h>

#include <Alert.h>
#include <Button.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <LayoutBuilder.h>
#include <ListItem.h>
#include <ListView.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringFormat.h>
#include <TextControl.h>
#include <TextView.h>

#include <HaikuCalendar/Subscriptions.h>

#include "../MainWindow.h"
#include "../UiNames.h"
#include "../../testhook/SettingsTestHook.h"
#include "../model/CalClock.h"
#include "../model/CalSettings.h"
#include "../model/CalSources.h"
#include "../model/CalSubscriptionIo.h"
#include "CalIcons.h"
#include "ColourMenuItem.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SubscriptionsWindow"


const int32 kSubscriptionIntervals[6] = {
	900, 1800, 3600, 6 * 3600, 12 * 3600, 24 * 3600
};


namespace {


enum {
	kMsgSelected		= 'SwSl',
	kMsgAdd				= 'SwAd',
	kMsgEdit			= 'SwEd',
	kMsgRemove			= 'SwRm',
	kMsgRefresh			= 'SwRf',
	kMsgClose			= 'SwCl',
	kMsgPulse			= 'SwPu',
	kMsgSave			= 'SeSv',
	kMsgCancel			= 'SeCn',
	kMsgChoice			= 'SeCh'	// an interval or a colour was chosen
};


const bigtime_t kPostTimeout = 1000000;
const bigtime_t kPulseInterval = 60000000;


float
line_height()
{
	font_height height;
	be_plain_font->GetHeight(&height);
	return ceilf(height.ascent + height.descent + height.leading);
}


// A read-only text that wraps, on the panel colour.
BTextView*
info_text(const char* name, color_which textColour)
{
	BTextView* view = new BTextView(name, B_WILL_DRAW);
	view->MakeEditable(false);
	view->MakeSelectable(false);
	view->SetWordWrap(true);
	view->SetStylable(false);
	view->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	rgb_color colour = ui_color(textColour);
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colour);
	view->SetExplicitMinSize(BSize(60, B_SIZE_UNSET));
	return view;
}


void
set_visible(BView* view, bool visible)
{
	if (visible && view->IsHidden(view))
		view->Show();
	else if (!visible && !view->IsHidden(view))
		view->Hide();
}


// A subscription's row: the name, its interval and its state, the state
// in the failure colour after a failed refresh.
class SubscriptionListItem : public BListItem, public SettingsTestRow {
public:
	SubscriptionListItem(const BString& id, const BString& lead,
		const BString& status, bool failed)
		:
		fId(id),
		fLead(lead),
		fStatus(status),
		fFailed(failed)
	{
	}

	const BString& Id() const { return fId; }
	bool Failed() const { return fFailed; }

	virtual void DrawItem(BView* owner, BRect frame, bool /*complete*/)
	{
		rgb_color background = ui_color(IsSelected()
			? B_LIST_SELECTED_BACKGROUND_COLOR : B_LIST_BACKGROUND_COLOR);
		rgb_color text = ui_color(IsSelected()
			? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_LIST_ITEM_TEXT_COLOR);
		owner->SetLowColor(background);
		owner->FillRect(frame, B_SOLID_LOW);
		font_height height;
		owner->GetFontHeight(&height);
		BPoint pen(frame.left + be_control_look->DefaultLabelSpacing(),
			frame.top + ceilf(height.ascent) + 1);
		owner->SetHighColor(text);
		owner->DrawString(fLead.String(), pen);
		pen.x += owner->StringWidth(fLead.String());
		if (fFailed)
			owner->SetHighColor(ui_color(B_FAILURE_COLOR));
		owner->DrawString(fStatus.String(), pen);
	}

	virtual void Update(BView* owner, const BFont* font)
	{
		BListItem::Update(owner, font);
		font_height height;
		font->GetHeight(&height);
		SetHeight(ceilf(height.ascent + height.descent + height.leading) + 2);
	}

	virtual BString TestRowText() const
	{
		BString text(fLead);
		return text << fStatus;
	}

	virtual bool TestRowIsOn() const { return IsSelected(); }

	virtual status_t TestRowSetOn(BListView* /*list*/, int32 /*index*/,
		bool /*on*/)
	{
		return B_NOT_SUPPORTED;
	}

private:
	BString		fId;
	BString		fLead;
	BString		fStatus;
	bool		fFailed;
};


}	// namespace


SubscriptionsContext::SubscriptionsContext()
	:
	sources(NULL),
	clock(NULL)
{
}


BString
CalIntervalLabel(int32 seconds)
{
	switch (seconds) {
		case 900:
			return B_TRANSLATE("15 minutes");
		case 1800:
			return B_TRANSLATE("30 minutes");
		case 3600:
			return B_TRANSLATE("1 hour");
		case 6 * 3600:
			return B_TRANSLATE("6 hours");
		case 12 * 3600:
			return B_TRANSLATE("12 hours");
		case 24 * 3600:
			return B_TRANSLATE("1 day");
	}
	// A value written by hand: whole minutes.
	BString text;
	BStringFormat format(B_TRANSLATE("{0, plural, one{# minute} "
		"other{# minutes}}"));
	format.Format(text, seconds / 60);
	return text;
}


// #pragma mark - SubscriptionsWindow


SubscriptionsWindow::SubscriptionsWindow(const SubscriptionsContext& context,
	BRect frame)
	:
	BWindow(frame, B_TRANSLATE("Subscriptions"), B_TITLED_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS
			| B_CLOSE_ON_ESCAPE),
	fContext(context),
	fLoaded(false),
	fPulse(NULL)
{
	SetName(kUiWindowSubscriptions);
	_Build();
	_UpdateControls();
	if (fContext.sources != NULL)
		fContext.sources->AddListener(BMessenger(this));
	BMessage pulse(kMsgPulse);
	fPulse = new BMessageRunner(BMessenger(this), &pulse, kPulseInterval);
	_Request(kCalSubIoList);
}


SubscriptionsWindow::~SubscriptionsWindow()
{
	delete fPulse;
	while (fList->CountItems() > 0)
		delete fList->RemoveItem((int32)0);
}


void
SubscriptionsWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSelected:
			_UpdateControls();
			break;
		case kMsgAdd:
			_OpenEditor(NULL);
			break;
		case kMsgEdit:
			if (const BMessage* item = _Selected())
				_OpenEditor(item->GetString(kCalSubFieldId, ""));
			break;
		case kMsgRemove:
			_Remove();
			break;
		case kMsgRefresh:
			if (const BMessage* item = _Selected())
				_Request(kCalSubIoRefresh, item->GetString(kCalSubFieldId, ""));
			break;
		case kMsgClose:
			PostMessage(B_QUIT_REQUESTED);
			break;
		case kMsgPulse:
		case kCalMsgSourcesChanged:
			_UpdateRows();
			break;
		case kCalSubIoReply:
			_Replied(message);
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
SubscriptionsWindow::SetAlertFunction(AlertFunction function)
{
	fAlert = function;
}


int32
SubscriptionsWindow::CountRows() const
{
	return fList->CountItems();
}


BString
SubscriptionsWindow::RowText(int32 index) const
{
	SubscriptionListItem* item = dynamic_cast<SubscriptionListItem*>(
		fList->ItemAt(index));
	return item != NULL ? item->TestRowText() : BString();
}


bool
SubscriptionsWindow::RowFailed(int32 index) const
{
	SubscriptionListItem* item = dynamic_cast<SubscriptionListItem*>(
		fList->ItemAt(index));
	return item != NULL && item->Failed();
}


/*static*/ BString
SubscriptionsWindow::StatusText(const std::vector<CalSource>& sources,
	const char* id, int64 now, bool* failed)
{
	*failed = false;
	const CalSource* source = NULL;
	for (size_t i = 0; i < sources.size() && source == NULL; i++) {
		if (sources[i].subscriptionId == id)
			source = &sources[i];
	}
	// The sync program has not made the mirror yet.
	if (source == NULL)
		return BString(B_TRANSLATE("Not refreshed yet"));
	if (source->busy)
		return BString(B_TRANSLATE("Refreshing…"));
	if (!source->subError.IsEmpty() && source->subFailures > 0) {
		*failed = true;
		return source->subError;
	}
	BString text = MainWindow::SyncStatusText(now, source->lastSync);
	// A warning of a successful refresh (events skipped).
	if (!source->subError.IsEmpty())
		text << " · " << source->subError;
	return text;
}


void
SubscriptionsWindow::_Build()
{
	fList = new BListView(kUiSubscriptionsList, B_SINGLE_SELECTION_LIST);
	fList->SetSelectionMessage(new BMessage(kMsgSelected));
	fList->SetInvocationMessage(new BMessage(kMsgEdit));
	BScrollView* scroll = new BScrollView(NULL, fList, 0, false, true);
	float line = line_height();
	scroll->SetExplicitMinSize(BSize(line * 24, line * 6));

	fHint = info_text(kUiSubscriptionsHint, B_PANEL_TEXT_COLOR);
	fAddButton = new BButton(kUiSubscriptionsAdd, B_TRANSLATE("Add…"),
		new BMessage(kMsgAdd));
	fEditButton = new BButton(kUiSubscriptionsEdit, B_TRANSLATE("Edit…"),
		new BMessage(kMsgEdit));
	fRemoveButton = new BButton(kUiSubscriptionsRemove, B_TRANSLATE("Remove"),
		new BMessage(kMsgRemove));
	fRefreshButton = new BButton(kUiSubscriptionsRefresh,
		B_TRANSLATE("Refresh now"), new BMessage(kMsgRefresh));
	fCloseButton = new BButton(kUiSubscriptionsClose, B_TRANSLATE("Close"),
		new BMessage(kMsgClose));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(scroll, 1.0f)
		.Add(fHint)
		.AddGroup(B_HORIZONTAL)
			.Add(fAddButton)
			.Add(fEditButton)
			.Add(fRemoveButton)
			.Add(fRefreshButton)
			.AddGlue()
			.Add(fCloseButton)
		.End();
	set_visible(fHint, false);
}


void
SubscriptionsWindow::_Request(uint32 what, const char* id)
{
	BMessage request(what);
	if (id != NULL)
		request.AddString(kCalSubFieldId, id);
	status_t status = fContext.io.SendMessage(&request, this, kPostTimeout);
	if (status != B_OK) {
		BString text(B_TRANSLATE("Could not reach the subscriptions: "
			"%error%"));
		text.ReplaceFirst("%error%", strerror(status));
		_SetHint(text);
	}
}


void
SubscriptionsWindow::_Replied(BMessage* reply)
{
	fLoaded = true;
	fItems.clear();
	BMessage item;
	for (int32 i = 0; reply->FindMessage(kCalSubFieldSubscription, i, &item)
			== B_OK; i++)
		fItems.push_back(item);
	BString text = reply->GetString(kCalSubFieldError, "");
	BString hint = reply->GetString(kCalSubFieldHint, "");
	if (!text.IsEmpty() && !hint.IsEmpty())
		text << "\n";
	_SetHint(text << hint);
	_UpdateRows();
}


void
SubscriptionsWindow::_UpdateRows()
{
	const BMessage* selected = _Selected();
	BString selectedId = selected != NULL
		? selected->GetString(kCalSubFieldId, "") : "";
	while (fList->CountItems() > 0)
		delete fList->RemoveItem((int32)0);

	std::vector<CalSource> sources;
	if (fContext.sources != NULL)
		fContext.sources->GetSources(&sources);
	int64 now = fContext.clock != NULL ? fContext.clock->Now() : 0;
	int32 reselect = -1;
	for (size_t i = 0; i < fItems.size(); i++) {
		BString id = fItems[i].GetString(kCalSubFieldId, "");
		BString interval(B_TRANSLATE("every %interval%"));
		interval.ReplaceFirst("%interval%", CalIntervalLabel(
			fItems[i].GetInt32(kCalSubFieldInterval, 0)));
		BString lead(fItems[i].GetString(kCalSubFieldName, ""));
		lead << " · " << interval << " · ";
		bool failed;
		BString status = StatusText(sources, id.String(), now, &failed);
		fList->AddItem(new SubscriptionListItem(id, lead, status, failed));
		if (id == selectedId)
			reselect = (int32)i;
	}
	if (reselect >= 0)
		fList->Select(reselect);
	_UpdateControls();
}


void
SubscriptionsWindow::_UpdateControls()
{
	bool selected = _Selected() != NULL;
	fAddButton->SetEnabled(fLoaded);
	fEditButton->SetEnabled(selected);
	fRemoveButton->SetEnabled(selected);
	fRefreshButton->SetEnabled(selected);
}


const BMessage*
SubscriptionsWindow::_Selected() const
{
	SubscriptionListItem* item = dynamic_cast<SubscriptionListItem*>(
		fList->ItemAt(fList->CurrentSelection()));
	if (item == NULL)
		return NULL;
	for (size_t i = 0; i < fItems.size(); i++) {
		if (item->Id() == fItems[i].GetString(kCalSubFieldId, ""))
			return &fItems[i];
	}
	return NULL;
}


void
SubscriptionsWindow::_OpenEditor(const char* id)
{
	BRect frame = Frame();
	frame.OffsetBy(30, 30);
	SubscriptionEditWindow* window = new SubscriptionEditWindow(fContext,
		frame, id, BMessenger(this));
	window->Show();
}


void
SubscriptionsWindow::_Remove()
{
	const BMessage* item = _Selected();
	if (item == NULL)
		return;
	BString id = item->GetString(kCalSubFieldId, "");
	BString text(B_TRANSLATE("Remove the subscription \"%name%\"? Its events "
		"are removed from the Calendar."));
	text.ReplaceFirst("%name%", item->GetString(kCalSubFieldName, ""));
	int32 answer;
	if (fAlert)
		answer = fAlert(text);
	else {
		BAlert* alert = new BAlert(B_TRANSLATE("Remove subscription"),
			text.String(), B_TRANSLATE("Cancel"), B_TRANSLATE("Remove"),
			NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		answer = alert->Go();
	}
	if (answer == 1)
		_Request(kCalSubIoRemove, id.String());
}


void
SubscriptionsWindow::_SetHint(const BString& text)
{
	fHint->SetText(text.String());
	set_visible(fHint, !text.IsEmpty());
}


// #pragma mark - SubscriptionEditWindow


SubscriptionEditWindow::SubscriptionEditWindow(
	const SubscriptionsContext& context, BRect frame, const char* id,
	const BMessenger& owner)
	:
	BWindow(frame, id != NULL && id[0] != '\0'
			? B_TRANSLATE("Edit subscription") : B_TRANSLATE("New subscription"),
		B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS
			| B_CLOSE_ON_ESCAPE | B_NOT_ZOOMABLE),
	fContext(context),
	fId(id),
	fOwner(owner),
	fState(kSubscriptionEditLoading)
{
	SetName(kUiWindowSubscription);
	_Build();
	_UpdateControls();
	ResizeToPreferred();

	BMessage request(kCalSubIoList);
	status_t status = fContext.io.SendMessage(&request, this, kPostTimeout);
	if (status != B_OK) {
		fState = kSubscriptionEditFailed;
		BString text(B_TRANSLATE("Could not reach the subscriptions: "
			"%error%"));
		text.ReplaceFirst("%error%", strerror(status));
		_SetError(text);
		_UpdateControls();
	}
}


void
SubscriptionEditWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSave:
			_Save();
			break;
		case kMsgCancel:
			PostMessage(B_QUIT_REQUESTED);
			break;
		case kMsgChoice:
			break;
		case kCalSubIoReply:
			if (fState == kSubscriptionEditLoading)
				_Listed(message);
			else if (fState == kSubscriptionEditBusy)
				_Saved(message);
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
SubscriptionEditWindow::_Build()
{
	fName = new BTextControl(kUiSubscriptionName, B_TRANSLATE("Name:"), "",
		NULL);
	// The Interface Kit has no placeholder text: the example is the tip.
	fAddress = new BTextControl(kUiSubscriptionAddress,
		B_TRANSLATE("Address:"), "", NULL);
	fAddress->SetToolTip(B_TRANSLATE("For example "
		"https://example.com/calendar.ics"));
	fAddress->TextView()->SetExplicitMinSize(
		BSize(line_height() * 22, B_SIZE_UNSET));

	fIntervalMenu = new BPopUpMenu(kUiSubscriptionInterval);
	for (size_t i = 0; i < sizeof(kSubscriptionIntervals)
			/ sizeof(kSubscriptionIntervals[0]); i++) {
		BMessage* message = new BMessage(kMsgChoice);
		message->AddInt32(kCalSubFieldInterval, kSubscriptionIntervals[i]);
		fIntervalMenu->AddItem(new BMenuItem(
			CalIntervalLabel(kSubscriptionIntervals[i]).String(), message));
	}
	fIntervalField = new BMenuField(kUiSubscriptionInterval,
		B_TRANSLATE("Refresh every:"), fIntervalMenu);

	fColourMenu = new BPopUpMenu(kUiSubscriptionColour);
	BMessage* automatic = new BMessage(kMsgChoice);
	automatic->AddInt32(kCalSubFieldColour, -1);
	fColourMenu->AddItem(new ColourMenuItem(B_TRANSLATE("Automatic"), -1,
		automatic));
	BStringFormat format(B_TRANSLATE("Colour {0, number}"));
	for (int32 i = 0; i < CalSettings::kColourCount; i++) {
		BMessage* message = new BMessage(kMsgChoice);
		message->AddInt32(kCalSubFieldColour, i);
		BString label;
		format.Format(label, i + 1);
		fColourMenu->AddItem(new ColourMenuItem(label.String(), i, message));
	}
	fColourField = new BMenuField(kUiSubscriptionColour,
		B_TRANSLATE("Colour:"), fColourMenu);

	fError = info_text(kUiSubscriptionError, B_FAILURE_COLOR);
	fCancelButton = new BButton(kUiSubscriptionCancel, B_TRANSLATE("Cancel"),
		new BMessage(kMsgCancel));
	CalSetButtonIcon(fCancelButton, kCalIconCancel, false);
	fSaveButton = new BButton(kUiSubscriptionSave, B_TRANSLATE("Save"),
		new BMessage(kMsgSave));
	CalSetButtonIcon(fSaveButton, kCalIconSave, false);

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.AddTextControl(fName, 0, 0)
			.AddTextControl(fAddress, 0, 1)
			.AddMenuField(fIntervalField, 0, 2)
			.AddMenuField(fColourField, 0, 3)
		.End()
		.Add(fError)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fCancelButton)
			.Add(fSaveButton)
		.End();

	SetDefaultButton(fSaveButton);
	_SelectInterval(CalSubscriptions::kDefaultInterval);
	_SelectColour(-1);
	set_visible(fError, false);
	fName->MakeFocus(true);
}


void
SubscriptionEditWindow::_Listed(BMessage* reply)
{
	status_t status = reply->GetInt32(kCalSubFieldStatus, B_ERROR);
	BMessage item;
	bool found = fId.IsEmpty();
	for (int32 i = 0; reply->FindMessage(kCalSubFieldSubscription, i, &item)
			== B_OK; i++) {
		if (fId != item.GetString(kCalSubFieldId, "")) {
			fOthers.push_back(item);
			continue;
		}
		found = true;
		fName->SetText(item.GetString(kCalSubFieldName, ""));
		fAddress->SetText(item.GetString(kCalSubFieldUrl, ""));
		_SelectInterval(item.GetInt32(kCalSubFieldInterval,
			CalSubscriptions::kDefaultInterval));
		_SelectColour(item.GetInt32(kCalSubFieldColour, -1));
	}
	if (status != B_OK) {
		fState = kSubscriptionEditFailed;
		_SetError(reply->GetString(kCalSubFieldError, ""));
	} else if (!found) {
		fState = kSubscriptionEditFailed;
		_SetError(B_TRANSLATE("This subscription does not exist any more."));
	} else
		fState = kSubscriptionEditReady;
	_UpdateControls();
}


void
SubscriptionEditWindow::_Save()
{
	if (fState != kSubscriptionEditReady)
		return;
	BString error;
	if (CalSubscriptionIo::Check(fName->Text(), fAddress->Text(), &error)
			!= B_OK) {
		_SetError(error);
		return;
	}
	BString directory = CalSubscriptions::DirectoryName(fName->Text());
	for (size_t i = 0; i < fOthers.size(); i++) {
		if (directory.ICompare(CalSubscriptions::DirectoryName(
				fOthers[i].GetString(kCalSubFieldName, ""))) == 0) {
			_SetError(B_TRANSLATE("Another subscription has this name."));
			return;
		}
	}

	BMessage request(fId.IsEmpty() ? kCalSubIoAdd : kCalSubIoUpdate);
	if (!fId.IsEmpty())
		request.AddString(kCalSubFieldId, fId);
	request.AddString(kCalSubFieldName, fName->Text());
	request.AddString(kCalSubFieldUrl, fAddress->Text());
	request.AddInt32(kCalSubFieldInterval, _MarkedInt(fIntervalMenu,
		kCalSubFieldInterval, CalSubscriptions::kDefaultInterval));
	request.AddInt32(kCalSubFieldColour, _MarkedInt(fColourMenu,
		kCalSubFieldColour, -1));
	status_t status = fContext.io.SendMessage(&request, this, kPostTimeout);
	if (status != B_OK) {
		BString text(B_TRANSLATE("Could not reach the subscriptions: "
			"%error%"));
		text.ReplaceFirst("%error%", strerror(status));
		_SetError(text);
		return;
	}
	_SetError(BString());
	fState = kSubscriptionEditBusy;
	_UpdateControls();
}


void
SubscriptionEditWindow::_Saved(BMessage* reply)
{
	if (reply->GetInt32(kCalSubFieldStatus, B_ERROR) != B_OK) {
		fState = kSubscriptionEditReady;
		_SetError(reply->GetString(kCalSubFieldError, ""));
		_UpdateControls();
		return;
	}
	if (fOwner.IsValid())
		fOwner.SendMessage(reply);
	else if (reply->GetString(kCalSubFieldHint, "")[0] != '\0') {
		BMessage hint(kCalMsgStatusHint);
		hint.AddString("text", reply->GetString(kCalSubFieldHint, ""));
		fContext.status.SendMessage(&hint);
	}
	PostMessage(B_QUIT_REQUESTED);
}


void
SubscriptionEditWindow::_SelectInterval(int32 seconds)
{
	for (int32 i = 0; BMenuItem* item = fIntervalMenu->ItemAt(i); i++) {
		if (item->Message()->GetInt32(kCalSubFieldInterval, 0) == seconds) {
			item->SetMarked(true);
			return;
		}
	}
	// A value written by hand stays a choice.
	BMessage* message = new BMessage(kMsgChoice);
	message->AddInt32(kCalSubFieldInterval, seconds);
	BMenuItem* item = new BMenuItem(CalIntervalLabel(seconds).String(),
		message);
	fIntervalMenu->AddItem(item);
	item->SetMarked(true);
}


void
SubscriptionEditWindow::_SelectColour(int32 colour)
{
	for (int32 i = 0; BMenuItem* item = fColourMenu->ItemAt(i); i++) {
		if (item->Message()->GetInt32(kCalSubFieldColour, -2) == colour)
			item->SetMarked(true);
	}
}


int32
SubscriptionEditWindow::_MarkedInt(BPopUpMenu* menu, const char* field,
	int32 fallback) const
{
	BMenuItem* marked = menu->FindMarked();
	return marked != NULL && marked->Message() != NULL
		? marked->Message()->GetInt32(field, fallback) : fallback;
}


void
SubscriptionEditWindow::_SetError(const BString& text)
{
	fError->SetText(text.String());
	set_visible(fError, !text.IsEmpty());
}


void
SubscriptionEditWindow::_UpdateControls()
{
	bool ready = fState == kSubscriptionEditReady;
	fName->SetEnabled(ready);
	fAddress->SetEnabled(ready);
	fIntervalField->SetEnabled(ready);
	fColourField->SetEnabled(ready);
	fSaveButton->SetEnabled(ready);
}
