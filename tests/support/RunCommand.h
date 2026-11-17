/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef RUN_COMMAND_H
#define RUN_COMMAND_H


// Helpers shared by the harness-area tests: run a shell command and capture
// its output and exit status; write small files.


#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

#include <string>

#include <Directory.h>
#include <Path.h>


struct CommandResult {
	int				exitCode;		// -1 if the command did not exit normally
	std::string		output;			// stdout and stderr

	bool Contains(const char* text) const
	{
		return output.find(text) != std::string::npos;
	}

	bool Contains(const std::string& text) const
	{
		return output.find(text) != std::string::npos;
	}
};


static inline CommandResult
run_command(const std::string& command)
{
	CommandResult result = { -1, std::string() };
	std::string full = command + " 2>&1";
	FILE* pipe = popen(full.c_str(), "r");
	if (pipe == NULL)
		return result;

	char buffer[4096];
	size_t length;
	while ((length = fread(buffer, 1, sizeof(buffer), pipe)) > 0)
		result.output.append(buffer, length);

	int status = pclose(pipe);
	if (status != -1 && WIFEXITED(status))
		result.exitCode = WEXITSTATUS(status);
	return result;
}


static inline std::string
shell_quote(const std::string& text)
{
	std::string quoted = "'";
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '\'')
			quoted += "'\\''";
		else
			quoted += text[i];
	}
	return quoted + "'";
}


// Writes content to path, creating missing parent directories.
static inline bool
write_text_file(const std::string& path, const std::string& content)
{
	BPath parent;
	if (BPath(path.c_str()).GetParent(&parent) != B_OK
		|| create_directory(parent.Path(), 0755) != B_OK)
		return false;

	FILE* file = fopen(path.c_str(), "w");
	if (file == NULL)
		return false;
	bool ok = fwrite(content.data(), 1, content.size(), file)
		== content.size();
	return fclose(file) == 0 && ok;
}


static inline bool
remove_tree(const std::string& path)
{
	return run_command("rm -rf " + shell_quote(path)).exitCode == 0;
}


#endif	// RUN_COMMAND_H
