/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "AddOnLoader.h"

#include <stddef.h>
#include <string.h>

#include <Directory.h>
#include <Entry.h>
#include <image.h>

#include <HaikuCalendar/Log.h>


namespace {


const char* const kComponent = "sync.addon";


CalSourceHostData*
host_data(const CalSourceHost* host)
{
	return host != NULL ? (CalSourceHostData*)host->cookie : NULL;
}


void
host_log(const CalSourceHost* host, int32 level, const char* message)
{
	CalSourceHostData* data = host_data(host);
	if (data == NULL)
		return;
	if (level < kCalLogDebug)
		level = kCalLogDebug;
	if (level > kCalLogError)
		level = kCalLogError;
	CalLog::Write(level, data->component.String(), B_OK, "%s",
		message != NULL ? message : "");
}


void
host_set_error(const CalSourceHost* host, const char* text)
{
	CalSourceHostData* data = host_data(host);
	if (data != NULL)
		data->error = text != NULL ? text : "";
}


bool
host_cancel_requested(const CalSourceHost* host)
{
	CalSourceHostData* data = host_data(host);
	return data != NULL && data->cancel.load();
}


template<typename Function>
bool
find_symbol(image_id image, const char* name, Function* function)
{
	void* address = NULL;
	if (get_image_symbol(image, name, B_SYMBOL_TYPE_TEXT, &address) != B_OK
		|| address == NULL)
		return false;
	*function = (Function)address;
	return true;
}


}	// namespace


void
cal_source_host_init(CalSourceHost* host, CalSourceHostData* data)
{
	memset(host, 0, sizeof(*host));
	host->size = sizeof(*host);
	host->abi_version = CAL_SOURCE_ABI_VERSION;
	host->subscription_id = data->subscriptionId.IsEmpty()
		? NULL : data->subscriptionId.String();
	host->addon_id = data->addOnId.String();
	host->cookie = data;
	host->log = host_log;
	host->set_error = host_set_error;
	host->cancel_requested = host_cancel_requested;
	data->component = "addon.";
	data->component << data->addOnId;
}


CalAddOnLoader::CalAddOnLoader(const std::vector<BPath>& roots)
	:
	fRoots(roots)
{
}


CalAddOnLoader::~CalAddOnLoader()
{
	// The images stay loaded until the process ends (section 7.2).
	for (std::map<BString, CalSourceAddOn*>::iterator it = fAddOns.begin();
			it != fAddOns.end(); it++)
		delete it->second;
}


void
CalAddOnLoader::Scan()
{
	for (size_t r = fRoots.size(); r-- > 0;) {
		BDirectory directory(fRoots[r].Path());
		if (directory.InitCheck() != B_OK)
			continue;
		BEntry entry;
		while (directory.GetNextEntry(&entry, false) == B_OK) {
			char leaf[B_FILE_NAME_LENGTH];
			BPath path;
			if (!entry.IsFile() || entry.GetName(leaf) != B_OK
				|| entry.GetPath(&path) != B_OK)
				continue;
			if (fAddOns.count(leaf) != 0)
				continue;
			_Load(path.Path(), leaf);
		}
	}
}


const CalSourceAddOn*
CalAddOnLoader::Find(const char* id) const
{
	if (id == NULL)
		return NULL;
	std::map<BString, CalSourceAddOn*>::const_iterator found
		= fAddOns.find(id);
	return found != fAddOns.end() ? found->second : NULL;
}


/*static*/ bool
CalAddOnLoader::IsValidId(const char* id)
{
	if (id == NULL)
		return false;
	size_t length = strnlen(id, 65);
	if (length == 0 || length > 64)
		return false;
	for (size_t i = 0; i < length; i++) {
		char c = id[i];
		bool alnum = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
		if (!alnum && (i == 0 || (c != '.' && c != '_' && c != '-')))
			return false;
	}
	return true;
}


bool
CalAddOnLoader::_Load(const char* path, const char* leaf)
{
	image_id image = load_add_on(path);
	if (image < 0) {
		CalLog::Write(kCalLogWarning, kComponent, image,
			"add-on file '%s' refused: it cannot be loaded", leaf);
		return false;
	}

	const char* reason = NULL;
	CalSourceAddOn* addOn = new CalSourceAddOn;
	try {
		cal_source_abi_version_func abiVersion;
		cal_source_info_func info;
		cal_source_init_func init = NULL;
		const CalSourceInfo* sourceInfo = NULL;
		if (!find_symbol(image, CAL_SOURCE_SYMBOL_ABI_VERSION, &abiVersion)
			|| !find_symbol(image, CAL_SOURCE_SYMBOL_INFO, &info)
			|| !find_symbol(image, CAL_SOURCE_SYMBOL_CREATE, &addOn->create))
			reason = "an entry point is missing";
		else if (CAL_SOURCE_ABI_VERSION_MAJOR(abiVersion())
				!= CAL_SOURCE_ABI_MAJOR)
			reason = "its ABI major version is not the server's";
		else if ((sourceInfo = info()) == NULL
			|| sourceInfo->size < offsetof(CalSourceInfo, min_interval)
				+ sizeof(sourceInfo->min_interval))
			reason = "its information is missing or too small";
		else if (sourceInfo->abi_major != CAL_SOURCE_ABI_MAJOR)
			reason = "its ABI major version is not the server's";
		else if (sourceInfo->abi_minor > CAL_SOURCE_ABI_MINOR
			&& sourceInfo->abi_min_host_minor > CAL_SOURCE_ABI_MINOR)
			reason = "it needs a newer server";
		else if (!IsValidId(sourceInfo->id))
			reason = "its id is not valid";
		else if (strcmp(sourceInfo->id, leaf) != 0)
			reason = "its id is not its file name";
		if (reason == NULL) {
			addOn->image = image;
			addOn->id = sourceInfo->id;
			addOn->version = sourceInfo->version != NULL
				? sourceInfo->version : "";
			addOn->minInterval = sourceInfo->min_interval;
			addOn->globalData.addOnId = addOn->id;
			cal_source_host_init(&addOn->globalHost, &addOn->globalData);
			if (find_symbol(image, CAL_SOURCE_SYMBOL_INIT, &init)
				&& init(&addOn->globalHost) != B_OK)
				reason = "its initialisation failed";
		}
	} catch (...) {
		reason = "it failed unexpectedly";
	}

	if (reason != NULL) {
		CalLog::Write(kCalLogWarning, kComponent, B_OK,
			"add-on file '%s' refused: %s", leaf, reason);
		delete addOn;
		unload_add_on(image);
		return false;
	}
	fAddOns[addOn->id] = addOn;
	CalLog::Write(kCalLogInfo, kComponent, B_OK, "add-on '%s' %s loaded",
		addOn->id.String(), addOn->version.String());
	return true;
}
