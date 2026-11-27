/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "ScratchUtil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <Directory.h>
#include <Node.h>
#include <Path.h>
#include <String.h>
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
copy_holidays(const std::string& root)
{
	// Haiku's cp copies the attributes.
	std::string from = std::string(EM_TEST_FIXTURE_DIR)
		+ "/holidays/Subscriptions";
	std::string command = "mkdir -p '" + root + "' && cp -R '" + from
		+ "' '" + root + "/'";
	if (system(command.c_str()) != 0) {
		printf("    cannot copy %s into %s\n", from.c_str(), root.c_str());
		return "";
	}
	return root + "/Subscriptions/Holidays";
}


std::string
copy_series(const std::string& root)
{
	std::string from = std::string(EM_TEST_FIXTURE_DIR)
		+ "/series/Subscriptions/Series";
	std::string command = "mkdir -p '" + root + "/Subscriptions' && cp -R '"
		+ from + "' '" + root + "/Subscriptions/'";
	if (system(command.c_str()) != 0) {
		printf("    cannot copy %s into %s\n", from.c_str(), root.c_str());
		return "";
	}
	return root + "/Subscriptions/Series";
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
