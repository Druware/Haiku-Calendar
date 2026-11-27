/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "SidebarView.h"

#include <math.h>
#include <string.h>

#include <algorithm>

#include <Catalog.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <OutlineListView.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringFormat.h>
#include <StringItem.h>
#include <Window.h>

#include "../UiNames.h"
#include "../model/CalSettings.h"
#include "CalendarListItem.h"
#include "ColourMenuItem.h"
#include "MiniMonthView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SidebarView"


namespace {


// The context menu's own messages (string "key", int32 "colour").
enum {
	kMsgMenuShowOnly	= 'SbmO',
	kMsgMenuColour		= 'SbmC',
	kMsgMenuRefresh		= 'SbmR',
	kMsgMenuEdit		= 'SbmE',
	kMsgMenuRemove		= 'SbmD'
};


// A context menu item carrying its name (kUiNameField) and the row's key.
BMenuItem*
named_item(const char* label, uint32 what, const char* name, const char* key)
{
	BMessage* message = new BMessage(what);
	message->AddString(kUiNameField, name);
	message->AddString(kSidebarFieldKey, key);
	return new BMenuItem(label, message);
}


// An account row: a super item that is only its name.
class AccountListItem : public BStringItem {
public:
	AccountListItem(const char* name)
		:
		BStringItem(name, 0, true)
	{
	}
};


// The calendar list: a click on a row's check box turns it on or off
// without selecting the row; the secondary button opens the context menu.
class CalendarOutlineView : public BOutlineListView {
public:
	CalendarOutlineView(const char* name, SidebarView* sidebar)
		:
		BOutlineListView(name, B_SINGLE_SELECTION_LIST),
		fSidebar(sidebar)
	{
	}

	virtual void MouseDown(BPoint where)
	{
		int32 index = IndexOf(where);
		CalendarListItem* item = dynamic_cast<CalendarListItem*>(
			ItemAt(index));
		if (item != NULL) {
			int32 buttons = 0;
			if (Window() != NULL && Window()->CurrentMessage() != NULL)
				buttons = Window()->CurrentMessage()->GetInt32("buttons", 0);
			if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
				Select(index);
				fSidebar->ShowContextMenu(item->Key().String(),
					ConvertToScreen(where));
				return;
			}
			BRect frame = item->LastFrame().IsValid() ? item->LastFrame()
				: ItemFrame(index);
			BRect box = item->CheckBoxFrame(frame);
			box.InsetBy(-2, -2);
			if (box.Contains(where)) {
				fSidebar->SetCalendarOn(item->Key().String(), !item->IsOn());
				return;
			}
		}
		BOutlineListView::MouseDown(where);
	}

	virtual void KeyDown(const char* bytes, int32 numBytes)
	{
		if (numBytes == 1 && bytes[0] == B_SPACE) {
			CalendarListItem* item = dynamic_cast<CalendarListItem*>(
				ItemAt(CurrentSelection()));
			if (item != NULL) {
				fSidebar->SetCalendarOn(item->Key().String(), !item->IsOn());
				return;
			}
		}
		BOutlineListView::KeyDown(bytes, numBytes);
	}

	// A subscription's last error (standalone-calendar.md 9).
	virtual bool GetToolTipAt(BPoint where, BToolTip** _tip)
	{
		CalendarListItem* item = dynamic_cast<CalendarListItem*>(
			ItemAt(IndexOf(where)));
		BString text = item != NULL
			? fSidebar->ToolTipText(item->Key().String()) : BString();
		if (text.IsEmpty())
			return false;
		SetToolTip(text.String());
		return BOutlineListView::GetToolTipAt(where, _tip);
	}

private:
	SidebarView*	fSidebar;
};


}	// namespace


SidebarView::SidebarView(const char* name)
	:
	BView(name, 0),
	fList(NULL),
	fMiniMonth(NULL)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fList = new CalendarOutlineView(kUiMainSidebarCalendars, this);
	BScrollView* scroll = new BScrollView("sidebar scroll", fList, 0,
		false, true);
	fMiniMonth = new MiniMonthView(kUiMainSidebarMiniMonth);

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_SMALL_SPACING)
		.SetInsets(B_USE_SMALL_SPACING, 0, B_USE_SMALL_SPACING,
			B_USE_SMALL_SPACING)
		.Add(scroll, 1)
		.Add(fMiniMonth, 0);
}


SidebarView::~SidebarView()
{
	for (int32 i = fList->FullListCountItems() - 1; i >= 0; i--)
		delete fList->FullListItemAt(i);
}


void
SidebarView::SetTarget(const BMessenger& target)
{
	fTarget = target;
	fMiniMonth->SetTarget(target);
}


void
SidebarView::SetSources(const std::vector<CalSource>& sources)
{
	BString selected;
	CalendarListItem* current = dynamic_cast<CalendarListItem*>(
		fList->ItemAt(fList->CurrentSelection()));
	if (current != NULL)
		selected = current->Key();
	for (int32 i = 0; i < fList->FullListCountItems(); i++) {
		AccountListItem* account = dynamic_cast<AccountListItem*>(
			fList->FullListItemAt(i));
		if (account == NULL)
			continue;
		if (account->IsExpanded())
			fCollapsed.erase(account->Text());
		else
			fCollapsed.insert(account->Text());
	}

	std::vector<BListItem*> old;
	for (int32 i = 0; i < fList->FullListCountItems(); i++)
		old.push_back(fList->FullListItemAt(i));
	fList->MakeEmpty();
	for (size_t i = 0; i < old.size(); i++)
		delete old[i];

	AccountListItem* account = NULL;
	CalendarListItem* reselect = NULL;
	for (size_t i = 0; i < sources.size(); i++) {
		const CalSource& source = sources[i];
		if (account == NULL || source.accountName != account->Text()) {
			account = new AccountListItem(source.accountName.String());
			fList->AddItem(account);
		}
		CalendarListItem* item = new CalendarListItem(source);
		fList->AddUnder(item, account);
		if (source.key == selected)
			reselect = item;
	}
	for (int32 i = 0; i < fList->FullListCountItems(); i++) {
		AccountListItem* item = dynamic_cast<AccountListItem*>(
			fList->FullListItemAt(i));
		if (item != NULL && fCollapsed.count(item->Text()) != 0)
			fList->Collapse(item);
	}
	if (reselect != NULL) {
		int32 index = fList->IndexOf(reselect);
		if (index >= 0)
			fList->Select(index);
	}
	fList->Invalidate();
}


status_t
SidebarView::SetCalendarOn(const char* key, bool on)
{
	CalendarListItem* item = FindItem(key);
	if (item == NULL)
		return B_NAME_NOT_FOUND;
	if (item->IsOn() == on)
		return B_OK;
	item->SetOn(on);
	fList->InvalidateItem(fList->IndexOf(item));
	BMessage message(kSidebarMsgToggled);
	message.AddString(kSidebarFieldKey, key);
	message.AddBool(kSidebarFieldEnabled, on);
	_Post(&message);
	return B_OK;
}


status_t
SidebarView::ShowOnly(const char* key)
{
	if (FindItem(key) == NULL)
		return B_NAME_NOT_FOUND;
	for (int32 i = 0; i < fList->FullListCountItems(); i++) {
		CalendarListItem* item = dynamic_cast<CalendarListItem*>(
			fList->FullListItemAt(i));
		if (item != NULL)
			item->SetOn(item->Key() == key);
	}
	fList->Invalidate();
	BMessage message(kSidebarMsgShowOnly);
	message.AddString(kSidebarFieldKey, key);
	_Post(&message);
	return B_OK;
}


status_t
SidebarView::SetColour(const char* key, int32 colourIndex)
{
	if (colourIndex < -1 || colourIndex >= CalSettings::kColourCount)
		return B_BAD_VALUE;
	CalendarListItem* item = FindItem(key);
	if (item == NULL)
		return B_NAME_NOT_FOUND;
	CalSource source = item->Source();
	source.colourIndex = colourIndex;
	item->SetSource(source);
	fList->InvalidateItem(fList->IndexOf(item));
	BMessage message(kSidebarMsgColour);
	message.AddString(kSidebarFieldKey, key);
	message.AddInt32(kSidebarFieldColour, colourIndex);
	_Post(&message);
	return B_OK;
}


CalendarListItem*
SidebarView::FindItem(const char* key) const
{
	if (key == NULL)
		return NULL;
	for (int32 i = 0; i < fList->FullListCountItems(); i++) {
		CalendarListItem* item = dynamic_cast<CalendarListItem*>(
			fList->FullListItemAt(i));
		if (item != NULL && item->Key() == key)
			return item;
	}
	return NULL;
}


BString
SidebarView::ToolTipText(const char* key) const
{
	CalendarListItem* item = FindItem(key);
	return item != NULL ? item->Source().subError : BString();
}


status_t
SidebarView::RefreshNow(const char* key)
{
	return _PostSubscription(kSidebarMsgRefresh, key);
}


status_t
SidebarView::EditSubscription(const char* key)
{
	return _PostSubscription(kSidebarMsgEdit, key);
}


status_t
SidebarView::RemoveSubscription(const char* key)
{
	return _PostSubscription(kSidebarMsgRemove, key);
}


void
SidebarView::ShowContextMenu(const char* key, BPoint screenWhere)
{
	BPopUpMenu* menu = BuildContextMenu(key);
	if (menu == NULL)
		return;
	menu->SetAsyncAutoDestruct(true);
	menu->Go(screenWhere, true, false, true);
}


BPopUpMenu*
SidebarView::BuildContextMenu(const char* key)
{
	CalendarListItem* item = FindItem(key);
	if (item == NULL)
		return NULL;
	BPopUpMenu* menu = new BPopUpMenu("sidebar menu", false, false);

	// A subscription's mirror: what the user can do with the subscription.
	if (!item->Source().subscriptionId.IsEmpty()) {
		menu->AddItem(named_item(B_TRANSLATE("Refresh now"), kMsgMenuRefresh,
			kUiMainSidebarRefresh, key));
		menu->AddItem(named_item(B_TRANSLATE("Edit subscription…"),
			kMsgMenuEdit, kUiMainSidebarEdit, key));
		menu->AddItem(named_item(B_TRANSLATE("Remove subscription…"),
			kMsgMenuRemove, kUiMainSidebarRemove, key));
		menu->AddSeparatorItem();
	}

	BMessage* showOnly = new BMessage(kMsgMenuShowOnly);
	showOnly->AddString(kSidebarFieldKey, key);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Show only this calendar"),
		showOnly));

	BMenu* colours = new BMenu(B_TRANSLATE("Colour"));
	int32 current = item->Source().colourIndex;
	BMessage* automatic = new BMessage(kMsgMenuColour);
	automatic->AddString(kSidebarFieldKey, key);
	automatic->AddInt32(kSidebarFieldColour, -1);
	BMenuItem* automaticItem = new ColourMenuItem(B_TRANSLATE("Automatic"),
		-1, automatic);
	automaticItem->SetMarked(current < 0);
	colours->AddItem(automaticItem);
	colours->AddSeparatorItem();
	BStringFormat format(B_TRANSLATE("Colour {0, number}"));
	for (int32 i = 0; i < CalSettings::kColourCount; i++) {
		BMessage* message = new BMessage(kMsgMenuColour);
		message->AddString(kSidebarFieldKey, key);
		message->AddInt32(kSidebarFieldColour, i);
		BString label;
		format.Format(label, i + 1);
		BMenuItem* colourItem = new ColourMenuItem(label.String(), i,
			message);
		colourItem->SetMarked(current == i);
		colours->AddItem(colourItem);
	}
	colours->SetTargetForItems(this);
	menu->AddItem(colours);
	menu->SetTargetForItems(this);
	return menu;
}


void
SidebarView::AttachedToWindow()
{
	BView::AttachedToWindow();
	if (!fTarget.IsValid())
		SetTarget(BMessenger(Window()));
}


void
SidebarView::MessageReceived(BMessage* message)
{
	const char* key = message->GetString(kSidebarFieldKey, NULL);
	switch (message->what) {
		case kMsgMenuShowOnly:
			ShowOnly(key);
			break;
		case kMsgMenuColour:
			SetColour(key, message->GetInt32(kSidebarFieldColour, -1));
			break;
		case kMsgMenuRefresh:
			RefreshNow(key);
			break;
		case kMsgMenuEdit:
			EditSubscription(key);
			break;
		case kMsgMenuRemove:
			RemoveSubscription(key);
			break;
		default:
			BView::MessageReceived(message);
			break;
	}
}


void
SidebarView::_Post(BMessage* message)
{
	fTarget.SendMessage(message);
}


status_t
SidebarView::_PostSubscription(uint32 what, const char* key)
{
	CalendarListItem* item = FindItem(key);
	if (item == NULL || item->Source().subscriptionId.IsEmpty())
		return B_NAME_NOT_FOUND;
	BMessage message(what);
	message.AddString(kSidebarFieldKey, key);
	_Post(&message);
	return B_OK;
}
