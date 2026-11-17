/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "MailStoreTestUtil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <Directory.h>
#include <Node.h>
#include <Path.h>
#include <fs_attr.h>


static const std::string kScratchRoot = std::string(EM_TEST_FIXTURE_DIR)
	+ "/scratch";


std::string
reset_scratch(const char* name)
{
	remove_scratch(name);
	std::string path = kScratchRoot + "/" + name;
	if (create_directory(path.c_str(), 0755) != B_OK)
		printf("    cannot create %s\n", path.c_str());
	return path;
}


void
remove_scratch(const char* name)
{
	std::string path = kScratchRoot + "/" + name;
	std::string command = "rm -rf '" + path + "'";
	if (system(command.c_str()) != 0)
		printf("    cannot remove %s\n", path.c_str());
}


std::string
mail_data_path(const char* name)
{
	return std::string(EM_TOP_DIR) + "/tests/data/mail/" + name;
}


bool
read_text_file(const std::string& path, std::string* text)
{
	FILE* file = fopen(path.c_str(), "rb");
	if (file == NULL)
		return false;

	text->clear();
	char buffer[4096];
	size_t count;
	while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0)
		text->append(buffer, count);
	fclose(file);
	return true;
}


std::string
to_crlf(const std::string& text)
{
	std::string result;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '\n' && (i == 0 || text[i - 1] != '\r'))
			result += '\r';
		result += text[i];
	}
	return result;
}


bool
write_file(const std::string& path, const std::string& data)
{
	BFile file(path.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	if (file.InitCheck() != B_OK)
		return false;
	return file.Write(data.data(), data.size()) == (ssize_t)data.size();
}


bool
write_ref(const entry_ref& ref, const std::string& data)
{
	BFile file(&ref, B_WRITE_ONLY | B_ERASE_FILE);
	if (file.InitCheck() != B_OK)
		return false;
	return file.Write(data.data(), data.size()) == (ssize_t)data.size();
}


std::string
path_of(const entry_ref& ref)
{
	BPath path(&ref);
	return path.InitCheck() == B_OK ? path.Path() : "(invalid ref)";
}


bool
path_exists(const std::string& path)
{
	struct stat st;
	return lstat(path.c_str(), &st) == 0;
}


mode_t
mode_of(const std::string& path)
{
	struct stat st;
	if (stat(path.c_str(), &st) != 0)
		return (mode_t)-1;
	return st.st_mode & 07777;
}


bool
read_attributes(const std::string& path,
	std::map<std::string, AttrValue>* attributes)
{
	BNode node(path.c_str());
	if (node.InitCheck() != B_OK)
		return false;

	attributes->clear();
	char name[B_ATTR_NAME_LENGTH];
	node.RewindAttrs();
	while (node.GetNextAttrName(name) == B_OK) {
		attr_info info;
		if (node.GetAttrInfo(name, &info) != B_OK)
			return false;
		std::string data(info.size, '\0');
		ssize_t read = node.ReadAttr(name, info.type, 0, &data[0], info.size);
		if (read != info.size)
			return false;
		AttrValue value = { info.type, data };
		(*attributes)[name] = value;
	}
	return true;
}


bool
has_attribute(BNode& node, const char* name)
{
	attr_info info;
	return node.GetAttrInfo(name, &info) == B_OK;
}


bool
read_string_attr(const std::string& path, const char* name,
	std::string* value)
{
	BNode node(path.c_str());
	BString string;
	if (node.InitCheck() != B_OK || node.ReadAttrString(name, &string) != B_OK)
		return false;
	*value = string.String();
	return true;
}


bool
read_int32_attr(const std::string& path, const char* name, int32* value)
{
	BNode node(path.c_str());
	attr_info info;
	if (node.InitCheck() != B_OK || node.GetAttrInfo(name, &info) != B_OK
		|| info.type != B_INT32_TYPE || info.size != sizeof(int32))
		return false;
	return node.ReadAttr(name, B_INT32_TYPE, 0, value, sizeof(int32))
		== (ssize_t)sizeof(int32);
}


std::string
local_date_string(time_t when)
{
	struct tm fields;
	localtime_r(&when, &fields);
	char buffer[40];
	snprintf(buffer, sizeof(buffer), "%04d%02d%02d%02d%02d%02d",
		fields.tm_year + 1900, fields.tm_mon + 1, fields.tm_mday,
		fields.tm_hour, fields.tm_min, fields.tm_sec);
	return buffer;
}


// #pragma mark - LogCapture


void
LogCapture::Consume(EmLogEntry& entry)
{
	std::lock_guard<std::mutex> locker(fLock);
	fEntries.push_back(entry);
}


int32
LogCapture::Count(int32 level, const char* addOn, const char* substring)
{
	std::lock_guard<std::mutex> locker(fLock);
	int32 count = 0;
	for (size_t i = 0; i < fEntries.size(); i++) {
		const EmLogEntry& entry = fEntries[i];
		if (entry.level != level)
			continue;
		if (addOn != NULL && entry.addOn != addOn)
			continue;
		if (substring != NULL && entry.message.FindFirst(substring) < 0)
			continue;
		count++;
	}
	return count;
}


void
LogCapture::Print()
{
	std::lock_guard<std::mutex> locker(fLock);
	for (size_t i = 0; i < fEntries.size(); i++) {
		printf("    log %s [%s] %s\n", EmLogLevelName(fEntries[i].level),
			fEntries[i].addOn.String(), fEntries[i].message.String());
	}
}


LogCapture::Guard::Guard(LogCapture* capture)
{
	EmLogger::SetSink(capture);
}


LogCapture::Guard::~Guard()
{
	EmLogger::SetSink(NULL);
}


// #pragma mark - fake filter


static void
journal_add(EmFilter* filter, const char* hook)
{
	if (filter->journal == NULL)
		return;
	std::string line = filter->name + ":" + hook;
	if (filter->journalLock != NULL) {
		std::lock_guard<std::mutex> locker(*filter->journalLock);
		filter->journal->push_back(line);
	} else
		filter->journal->push_back(line);
}


static status_t
fake_header_fetched(EmFilter* filter, entry_ref* ref, BFile* file,
	BMessage* attributes, int32* action)
{
	journal_add(filter, "header");
	if (filter->onHeader)
		return filter->onHeader(ref, file, attributes, action);
	return B_OK;
}


static void
fake_body_fetched(EmFilter* filter, const entry_ref* ref, BFile* file,
	BMessage* attributes)
{
	journal_add(filter, "body");
	if (filter->onBody)
		filter->onBody(ref, file, attributes);
}


static void
fake_mailbox_synchronized(EmFilter* filter, status_t status)
{
	char hook[64];
	snprintf(hook, sizeof(hook), "sync(%d)", (int)status);
	journal_add(filter, hook);
	if (filter->onSynchronized)
		filter->onSynchronized(status);
}


static void
fake_message_ready_to_send(EmFilter* filter, const entry_ref* ref, BFile* file)
{
	journal_add(filter, "ready");
	if (filter->onReadyToSend)
		filter->onReadyToSend(ref, file);
}


static void
fake_message_sent(EmFilter* filter, const entry_ref* ref, BFile* file)
{
	journal_add(filter, "sent");
	if (filter->onSent)
		filter->onSent(ref, file);
}


static void
fake_destroy(EmFilter*)
{
	// The tests own the fake filters.
}


const EmFilterOps kFakeFilterOps = {
	sizeof(EmFilterOps),
	fake_header_fetched,
	fake_body_fetched,
	fake_mailbox_synchronized,
	fake_message_ready_to_send,
	fake_message_sent,
	fake_destroy,
	NULL
};


void
init_fake_filter(EmFilter* filter, const char* name,
	std::vector<std::string>* journal)
{
	filter->name = name;
	filter->journal = journal;
}
