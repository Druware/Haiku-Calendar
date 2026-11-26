/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "SettingsTestHook.h"


SettingsTestRow::~SettingsTestRow()
{
}


#ifdef CAL_DEV_BUILD


#include <string.h>

#include <Application.h>
#include <Button.h>
#include <CheckBox.h>
#include <Control.h>
#include <ListView.h>
#include <Menu.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <OS.h>
#include <RadioButton.h>
#include <StatusBar.h>
#include <StringItem.h>
#include <StringView.h>
#include <TabView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>

#include "../calendar/UiNames.h"


CAL_DEV_ONLY_TRANSLATION_UNIT(SettingsTestHook);


namespace {


const bigtime_t kDefaultLockTimeout = 5000000;
const bigtime_t kWaitPoll = 20000;
const int32 kDefaultWaitMs = 5000;


enum ControlKind {
	kKindText,
	kKindButton,
	kKindCheck,
	kKindMenu,
	kKindList,
	kKindLabel
};


const char* const kKindNames[] = {
	"text", "button", "check", "menu", "list", "label"
};


// The view's own visibility inside its window: IsHidden() alone also
// reports a hidden window (which the in-process tests use, see the spike).
bool
view_visible(BView* view)
{
	BView* root = view;
	while (root->Parent() != NULL)
		root = root->Parent();
	return !view->IsHidden(root);
}


BString
hidden_text(int32 length)
{
	BString text;
	text << length;
	return text;
}


bool
menu_enabled(BMenuItem* item)
{
	if (!item->IsEnabled())
		return false;
	for (BMenu* menu = item->Menu(); menu != NULL;
			menu = menu->Supermenu()) {
		if (!menu->IsEnabled())
			return false;
	}
	return true;
}


const char*
menu_item_name(BMenuItem* item)
{
	BMessage* message = item->Message();
	if (message == NULL)
		return NULL;
	const char* name = NULL;
	if (message->FindString(kUiNameField, &name) != B_OK)
		return NULL;
	return name;
}


BMenuItem*
find_menu_item(BMenu* menu, const char* name)
{
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		const char* itemName = menu_item_name(item);
		if (itemName != NULL && strcmp(itemName, name) == 0)
			return item;
		if (item->Submenu() != NULL) {
			BMenuItem* found = find_menu_item(item->Submenu(), name);
			if (found != NULL)
				return found;
		}
	}
	return NULL;
}


BMenuItem*
find_menu_item(BView* view, const char* name)
{
	BMenuBar* bar = dynamic_cast<BMenuBar*>(view);
	if (bar != NULL) {
		BMenuItem* found = find_menu_item(bar, name);
		if (found != NULL)
			return found;
	}
	for (int32 i = 0; i < view->CountChildren(); i++) {
		BMenuItem* found = find_menu_item(view->ChildAt(i), name);
		if (found != NULL)
			return found;
	}
	return NULL;
}


BString
row_text(BListItem* item)
{
	SettingsTestRow* row = dynamic_cast<SettingsTestRow*>(item);
	if (row != NULL)
		return row->TestRowText();
	BStringItem* stringItem = dynamic_cast<BStringItem*>(item);
	if (stringItem != NULL && stringItem->Text() != NULL)
		return BString(stringItem->Text());
	return BString();
}


bool
row_on(BListItem* item)
{
	SettingsTestRow* row = dynamic_cast<SettingsTestRow*>(item);
	if (row != NULL)
		return row->TestRowIsOn();
	return item->IsSelected();
}


// One named control: either a view or a menu item. Built and used with the
// window locked.
struct Control {
	BView*			view;
	BMenuItem*		item;

	Control()
		:
		view(NULL),
		item(NULL)
	{
	}

	static bool Find(BWindow* window, const char* name, Control* control)
	{
		control->view = NULL;
		control->item = NULL;
		if (name == NULL || name[0] == '\0')
			return false;
		BView* view = window->FindView(name);
		if (view != NULL) {
			control->view = view;
			return true;
		}
		for (int32 i = 0; i < window->CountChildren(); i++) {
			BMenuItem* item = find_menu_item(window->ChildAt(i), name);
			if (item != NULL) {
				control->item = item;
				return true;
			}
		}
		return false;
	}

	ControlKind Kind() const
	{
		if (item != NULL)
			return kKindMenu;
		if (dynamic_cast<BTextControl*>(view) != NULL)
			return kKindText;
		if (BTextView* text = dynamic_cast<BTextView*>(view))
			return text->IsEditable() ? kKindText : kKindLabel;
		if (dynamic_cast<BCheckBox*>(view) != NULL
				|| dynamic_cast<BRadioButton*>(view) != NULL)
			return kKindCheck;
		if (dynamic_cast<BMenuField*>(view) != NULL
				|| dynamic_cast<BMenuBar*>(view) != NULL)
			return kKindMenu;
		if (dynamic_cast<BListView*>(view) != NULL
				|| dynamic_cast<BTabView*>(view) != NULL)
			return kKindList;
		if (dynamic_cast<BStringView*>(view) != NULL
				|| dynamic_cast<BStatusBar*>(view) != NULL)
			return kKindLabel;
		if (dynamic_cast<BControl*>(view) != NULL)
			return kKindButton;
		return kKindLabel;
	}

	bool Enabled() const
	{
		if (item != NULL)
			return menu_enabled(item);
		if (BControl* control = dynamic_cast<BControl*>(view))
			return control->IsEnabled();
		if (BMenuField* field = dynamic_cast<BMenuField*>(view))
			return field->IsEnabled();
		if (BMenu* menu = dynamic_cast<BMenu*>(view))
			return menu->IsEnabled();
		if (BTextView* text = dynamic_cast<BTextView*>(view))
			return text->IsEditable() || text->IsSelectable();
		return true;
	}

	bool Visible() const
	{
		if (item != NULL) {
			// A menu item is reachable when the menu bar that holds it is.
			BMenu* menu = item->Menu();
			while (menu != NULL && menu->Supermenu() != NULL)
				menu = menu->Supermenu();
			return menu == NULL || menu->Window() == NULL
				|| view_visible(menu);
		}
		return view_visible(view);
	}

	bool On() const
	{
		if (item != NULL)
			return item->IsMarked();
		if (BControl* control = dynamic_cast<BControl*>(view)) {
			if (dynamic_cast<BCheckBox*>(view) != NULL
					|| dynamic_cast<BRadioButton*>(view) != NULL)
				return control->Value() == B_CONTROL_ON;
		}
		return false;
	}

	int32 Index() const
	{
		if (item != NULL)
			return item->Menu() != NULL ? item->Menu()->IndexOf(item) : -1;
		if (BMenuField* field = dynamic_cast<BMenuField*>(view)) {
			BMenuItem* marked = field->Menu() != NULL
				? field->Menu()->FindMarked() : NULL;
			return marked != NULL ? field->Menu()->IndexOf(marked) : -1;
		}
		if (BListView* list = dynamic_cast<BListView*>(view))
			return list->CurrentSelection();
		if (BTabView* tabs = dynamic_cast<BTabView*>(view))
			return tabs->Selection();
		return -1;
	}

	BString Text() const
	{
		if (item != NULL)
			return BString(item->Label());
		if (BTextControl* text = dynamic_cast<BTextControl*>(view)) {
			if (text->TextView()->IsTypingHidden())
				return hidden_text(text->TextView()->TextLength());
			return BString(text->Text());
		}
		if (BTextView* text = dynamic_cast<BTextView*>(view)) {
			if (text->IsTypingHidden())
				return hidden_text(text->TextLength());
			return BString(text->Text());
		}
		if (BMenuField* field = dynamic_cast<BMenuField*>(view)) {
			BMenuItem* marked = field->Menu() != NULL
				? field->Menu()->FindMarked() : NULL;
			if (marked != NULL)
				return BString(marked->Label());
			if (field->Menu() != NULL && field->Menu()->Superitem() != NULL)
				return BString(field->Menu()->Superitem()->Label());
			return BString();
		}
		if (BListView* list = dynamic_cast<BListView*>(view)) {
			BListItem* selected = list->ItemAt(list->CurrentSelection());
			return selected != NULL ? row_text(selected) : BString();
		}
		if (BTabView* tabs = dynamic_cast<BTabView*>(view)) {
			BTab* tab = tabs->TabAt(tabs->Selection());
			return tab != NULL && tab->Label() != NULL
				? BString(tab->Label()) : BString();
		}
		if (BStringView* label = dynamic_cast<BStringView*>(view))
			return BString(label->Text());
		if (BStatusBar* status = dynamic_cast<BStatusBar*>(view))
			return BString(status->Text());
		if (BControl* control = dynamic_cast<BControl*>(view))
			return BString(control->Label());
		return BString();
	}

	void Dump(const char* name, BMessage* into) const
	{
		into->AddString("name", name);
		into->AddString("kind", kKindNames[Kind()]);
		into->AddString("text", Text());
		// The text of a tool tip is only reachable through a private
		// header (BTextToolTip); whether there is one is public.
		into->AddBool("tooltip", view != NULL && view->ToolTip() != NULL);
		into->AddInt32("index", Index());
		into->AddBool("enabled", Enabled());
		into->AddBool("visible", Visible());
		into->AddBool("on", On());
		if (BListView* list = dynamic_cast<BListView*>(view)) {
			for (int32 i = 0; i < list->CountItems(); i++) {
				BMessage row;
				row.AddString("text", row_text(list->ItemAt(i)));
				row.AddBool("on", row_on(list->ItemAt(i)));
				into->AddMessage("row", &row);
			}
		} else if (BTabView* tabs = dynamic_cast<BTabView*>(view)) {
			for (int32 i = 0; i < tabs->CountTabs(); i++) {
				BMessage row;
				BTab* tab = tabs->TabAt(i);
				row.AddString("text", tab->Label() != NULL ? tab->Label()
					: "");
				row.AddBool("on", i == tabs->Selection());
				into->AddMessage("row", &row);
			}
		}
	}
};




void
dump_menu_items(BMenu* menu, BMessage* reply)
{
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		const char* name = menu_item_name(item);
		if (name != NULL) {
			Control control;
			control.item = item;
			BMessage entry;
			control.Dump(name, &entry);
			reply->AddMessage("control", &entry);
		}
		if (item->Submenu() != NULL)
			dump_menu_items(item->Submenu(), reply);
	}
}


void
dump_controls(BView* view, BMessage* reply)
{
	const char* name = view->Name();
	if (name != NULL && strchr(name, '.') != NULL) {
		Control control;
		control.view = view;
		BMessage entry;
		control.Dump(name, &entry);
		reply->AddMessage("control", &entry);
	}
	if (BMenuBar* bar = dynamic_cast<BMenuBar*>(view))
		dump_menu_items(bar, reply);
	for (int32 i = 0; i < view->CountChildren(); i++)
		dump_controls(view->ChildAt(i), reply);
}


}	// namespace


SettingsTestOpener::~SettingsTestOpener()
{
}


SettingsTestHook::SettingsTestHook(SettingsTestOpener* opener)
	:
	fOpener(opener),
	fLockTimeout(kDefaultLockTimeout),
	fRunning(0),
	fQuitting(false)
{
}


SettingsTestHook::~SettingsTestHook()
{
	fQuitting = true;
	bigtime_t deadline = system_time() + 5000000;
	while (atomic_get(&fRunning) > 0 && system_time() < deadline)
		snooze(10000);
}


void
SettingsTestHook::SetLockTimeout(bigtime_t timeout)
{
	fLockTimeout = timeout;
}


status_t
SettingsTestHook::Handle(const BMessage* request, BMessage* reply)
{
	reply->MakeEmpty();
	reply->what = B_REPLY;
	status_t status = B_BAD_VALUE;
	const char* command = NULL;
	if (request->FindString("command", &command) != B_OK)
		command = NULL;

	atomic_add(&fRunning, 1);
	if (command == NULL)
		status = B_BAD_VALUE;
	else if (strcmp(command, "windows") == 0)
		status = _Windows(reply);
	else if (strcmp(command, "open") == 0)
		status = _Open(request);
	else if (strcmp(command, "dump") == 0)
		status = _Dump(request->GetString("window", NULL), reply);
	else if (strcmp(command, "set") == 0)
		status = _Set(request);
	else if (strcmp(command, "click") == 0)
		status = _Click(request);
	else if (strcmp(command, "wait") == 0)
		status = _Wait(request);
	else if (strcmp(command, "quit") == 0)
		status = B_OK;
	atomic_add(&fRunning, -1);

	reply->AddInt32("error", status);
	return status;
}


struct HookJob {
	SettingsTestHook*	hook;
	BMessage*			request;
};


status_t
SettingsTestHook::HandleDetached(BMessage* request)
{
	if (request == NULL)
		return B_BAD_VALUE;
	HookJob* job = new HookJob;
	job->hook = this;
	job->request = request;
	// Counted from here, so the destructor also waits for a thread that
	// has not started yet.
	atomic_add(&fRunning, 1);
	thread_id thread = spawn_thread(&SettingsTestHook::_Thread,
		"em:settings:hook", B_NORMAL_PRIORITY, job);
	status_t status = thread >= 0 ? resume_thread(thread) : thread;
	if (status != B_OK) {
		atomic_add(&fRunning, -1);
		BMessage reply(B_REPLY);
		reply.AddInt32("error", status);
		request->SendReply(&reply);
		delete request;
		delete job;
		return status;
	}
	return B_OK;
}


status_t
SettingsTestHook::_Thread(void* data)
{
	HookJob* job = (HookJob*)data;
	SettingsTestHook* hook = job->hook;
	BMessage reply;
	hook->Handle(job->request, &reply);
	job->request->SendReply(&reply);
	bool quit = strcmp(job->request->GetString("command", ""), "quit") == 0;
	delete job->request;
	delete job;
	atomic_add(&hook->fRunning, -1);
	if (quit)
		be_app->PostMessage(B_QUIT_REQUESTED);
	return B_OK;
}


status_t
SettingsTestHook::_LockWindow(const char* name, BWindow** _window)
{
	if (name == NULL)
		return B_BAD_VALUE;
	if (be_app == NULL)
		return B_NO_INIT;
	for (int32 i = 0;; i++) {
		BWindow* window = be_app->WindowAt(i);
		if (window == NULL)
			break;
		// Only the window with that name is locked, so a busy window
		// elsewhere (one running a modal alert) does not block the lookup.
		// The messenger checks that the window still exists; a window's
		// name is set at construction.
		BMessenger messenger(window);
		if (!messenger.IsValid() || window->Name() == NULL
				|| strcmp(window->Name(), name) != 0)
			continue;
		status_t status = messenger.LockTargetWithTimeout(fLockTimeout);
		if (status == B_BAD_VALUE)
			continue;
		if (status != B_OK)
			return status == B_WOULD_BLOCK ? B_TIMED_OUT : status;
		*_window = window;
		return B_OK;
	}
	return B_ENTRY_NOT_FOUND;
}


status_t
SettingsTestHook::_Windows(BMessage* reply)
{
	if (be_app == NULL)
		return B_NO_INIT;
	for (int32 i = 0;; i++) {
		BWindow* window = be_app->WindowAt(i);
		if (window == NULL)
			break;
		BMessenger messenger(window);
		status_t status = messenger.LockTargetWithTimeout(fLockTimeout);
		if (status == B_BAD_VALUE)
			continue;
		if (status != B_OK)
			return status == B_WOULD_BLOCK ? B_TIMED_OUT : status;
		BMessage entry;
		entry.AddString("name", window->Name() != NULL ? window->Name() : "");
		entry.AddString("title", window->Title() != NULL ? window->Title()
			: "");
		entry.AddBool("visible", !window->IsHidden());
		window->Unlock();
		reply->AddMessage("window", &entry);
	}
	return B_OK;
}


status_t
SettingsTestHook::_Open(const BMessage* request)
{
	const char* target = NULL;
	if (request->FindString("target", &target) != B_OK)
		return B_BAD_VALUE;
	if (strcmp(target, "account") == 0) {
		const char* account = NULL;
		if (request->FindString("account", &account) != B_OK
				|| account[0] == '\0')
			return B_BAD_VALUE;
	} else if (strcmp(target, "wizard") != 0 && strcmp(target, "import") != 0
			&& strcmp(target, "main") != 0)
		return B_BAD_VALUE;
	if (fOpener == NULL)
		return B_NOT_SUPPORTED;
	return fOpener->TestOpen(*request);
}


status_t
SettingsTestHook::_Dump(const char* name, BMessage* reply)
{
	BWindow* window = NULL;
	status_t status = _LockWindow(name, &window);
	if (status != B_OK)
		return status;
	for (int32 i = 0; i < window->CountChildren(); i++)
		dump_controls(window->ChildAt(i), reply);
	window->Unlock();
	return B_OK;
}


static status_t
set_control(const Control& control, const BMessage* request)
{
	bool hasValue = request->HasString("value");
	bool hasIndex = request->HasInt32("index");
	bool hasOn = request->HasBool("on");
	const char* value = request->GetString("value", "");
	int32 index = request->GetInt32("index", -1);
	bool on = request->GetBool("on", false);

	if (control.item != NULL)
		return B_NOT_SUPPORTED;

	BView* view = control.view;
	if (BTextControl* text = dynamic_cast<BTextControl*>(view)) {
		if (!hasValue)
			return B_BAD_VALUE;
		text->SetText(value);
		if (text->ModificationMessage() != NULL)
			text->Invoke(text->ModificationMessage());
		text->Invoke();
		return B_OK;
	}
	if (BTextView* text = dynamic_cast<BTextView*>(view)) {
		if (!hasValue)
			return B_BAD_VALUE;
		if (!text->IsEditable())
			return B_NOT_SUPPORTED;
		text->SetText(value);
		return B_OK;
	}
	if (dynamic_cast<BCheckBox*>(view) != NULL
			|| dynamic_cast<BRadioButton*>(view) != NULL) {
		if (!hasOn)
			return B_BAD_VALUE;
		BControl* check = static_cast<BControl*>(view);
		check->SetValue(on ? B_CONTROL_ON : B_CONTROL_OFF);
		check->Invoke();
		return B_OK;
	}
	if (BMenuField* field = dynamic_cast<BMenuField*>(view)) {
		BMenu* menu = field->Menu();
		if (menu == NULL)
			return B_NOT_SUPPORTED;
		BMenuItem* item = NULL;
		if (hasIndex) {
			item = menu->ItemAt(index);
			if (item == NULL)
				return B_BAD_INDEX;
		} else if (hasValue) {
			item = menu->FindItem(value);
			if (item == NULL)
				return B_NAME_NOT_FOUND;
		} else
			return B_BAD_VALUE;
		if (!item->IsEnabled())
			return B_NOT_ALLOWED;
		item->SetMarked(true);
		// BMenuItem::Invoke is protected; BInvoker's is the same call.
		static_cast<BInvoker*>(item)->Invoke();
		return B_OK;
	}
	if (BListView* list = dynamic_cast<BListView*>(view)) {
		if (!hasIndex)
			return B_BAD_VALUE;
		BListItem* item = list->ItemAt(index);
		if (item == NULL)
			return B_BAD_INDEX;
		if (hasOn) {
			SettingsTestRow* row = dynamic_cast<SettingsTestRow*>(item);
			if (row == NULL)
				return B_NOT_SUPPORTED;
			if (!item->IsEnabled())
				return B_NOT_ALLOWED;
			return row->TestRowSetOn(list, index, on);
		}
		list->Select(index);
		return B_OK;
	}
	if (BTabView* tabs = dynamic_cast<BTabView*>(view)) {
		if (!hasIndex)
			return B_BAD_VALUE;
		if (index < 0 || index >= tabs->CountTabs())
			return B_BAD_INDEX;
		tabs->Select(index);
		return B_OK;
	}
	return B_NOT_SUPPORTED;
}


status_t
SettingsTestHook::_Set(const BMessage* request)
{
	BWindow* window = NULL;
	status_t status = _LockWindow(request->GetString("window", NULL),
		&window);
	if (status != B_OK)
		return status;
	Control control;
	if (!Control::Find(window, request->GetString("control", NULL),
			&control))
		status = B_NAME_NOT_FOUND;
	else if (!control.Enabled() || !control.Visible())
		status = B_NOT_ALLOWED;
	else
		status = set_control(control, request);
	window->Unlock();
	return status;
}


static status_t
click_control(const Control& control, const BMessage* request)
{
	if (control.item != NULL) {
		static_cast<BInvoker*>(control.item)->Invoke();
		return B_OK;
	}
	BView* view = control.view;
	if (BListView* list = dynamic_cast<BListView*>(view)) {
		int32 row = -1;
		if (request->FindInt32("row", &row) != B_OK)
			return B_BAD_VALUE;
		if (list->ItemAt(row) == NULL)
			return B_BAD_INDEX;
		list->Select(row);
		return B_OK;
	}
	if (BTabView* tabs = dynamic_cast<BTabView*>(view)) {
		int32 row = -1;
		if (request->FindInt32("row", &row) != B_OK)
			return B_BAD_VALUE;
		if (row < 0 || row >= tabs->CountTabs())
			return B_BAD_INDEX;
		tabs->Select(row);
		return B_OK;
	}
	if (BCheckBox* check = dynamic_cast<BCheckBox*>(view)) {
		check->SetValue(check->Value() == B_CONTROL_ON ? B_CONTROL_OFF
			: B_CONTROL_ON);
		check->Invoke();
		return B_OK;
	}
	if (BRadioButton* radio = dynamic_cast<BRadioButton*>(view)) {
		radio->SetValue(B_CONTROL_ON);
		radio->Invoke();
		return B_OK;
	}
	if (dynamic_cast<BTextControl*>(view) != NULL)
		return B_NOT_SUPPORTED;
	if (BControl* control = dynamic_cast<BControl*>(view)) {
		control->Invoke();
		return B_OK;
	}
	return B_NOT_SUPPORTED;
}


status_t
SettingsTestHook::_Click(const BMessage* request)
{
	BWindow* window = NULL;
	status_t status = _LockWindow(request->GetString("window", NULL),
		&window);
	if (status != B_OK)
		return status;
	Control control;
	if (!Control::Find(window, request->GetString("control", NULL),
			&control))
		status = B_NAME_NOT_FOUND;
	else if (!control.Enabled() || !control.Visible())
		status = B_NOT_ALLOWED;
	else
		status = click_control(control, request);
	window->Unlock();
	return status;
}


status_t
SettingsTestHook::_Wait(const BMessage* request)
{
	const char* windowName = request->GetString("window", NULL);
	const char* controlName = request->GetString("control", NULL);
	const char* until = request->GetString("until", NULL);
	if (windowName == NULL || controlName == NULL || until == NULL)
		return B_BAD_VALUE;
	static const char kContains[] = "text-contains:";
	enum { kEnabled, kVisible, kContainsText } condition;
	const char* needle = NULL;
	if (strcmp(until, "enabled") == 0)
		condition = kEnabled;
	else if (strcmp(until, "visible") == 0)
		condition = kVisible;
	else if (strncmp(until, kContains, sizeof(kContains) - 1) == 0) {
		condition = kContainsText;
		needle = until + sizeof(kContains) - 1;
	} else
		return B_BAD_VALUE;
	int32 timeoutMs = request->GetInt32("timeout_ms", kDefaultWaitMs);
	if (timeoutMs < 0)
		return B_BAD_VALUE;

	// The window and the control may not exist yet: keep looking until the
	// deadline.
	bigtime_t deadline = system_time() + (bigtime_t)timeoutMs * 1000;
	while (!fQuitting) {
		BWindow* window = NULL;
		status_t status = _LockWindow(windowName, &window);
		if (status == B_OK) {
			Control control;
			bool met = false;
			if (Control::Find(window, controlName, &control)) {
				switch (condition) {
					case kEnabled:
						met = control.Enabled();
						break;
					case kVisible:
						met = control.Visible();
						break;
					case kContainsText:
						met = control.Text().FindFirst(needle) >= 0;
						break;
				}
			}
			window->Unlock();
			if (met)
				return B_OK;
		} else if (status != B_ENTRY_NOT_FOUND)
			return status;
		if (system_time() >= deadline)
			return B_TIMED_OUT;
		snooze(kWaitPoll);
	}
	return B_CANCELED;
}


#endif	// CAL_DEV_BUILD
