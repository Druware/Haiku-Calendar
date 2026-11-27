/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include <HaikuCalendar/Paths.h>

#include <errno.h>
#include <sys/stat.h>

#include <Directory.h>
#include <FindDirectory.h>

#include <HaikuCalendar/BuildConfig.h>


namespace {


// The leaf with mode, its parents with 0755; an existing directory is left
// as it is (the kit's em_paths_make_directory).
status_t
make_directory(const char* path, mode_t mode)
{
	struct stat st;
	if (stat(path, &st) == 0)
		return S_ISDIR(st.st_mode) ? B_OK : B_NOT_A_DIRECTORY;
	if (errno != ENOENT)
		return errno;

	BPath leaf(path);
	BPath parent;
	status_t status = leaf.InitCheck();
	if (status == B_OK)
		status = leaf.GetParent(&parent);
	if (status == B_OK)
		status = create_directory(parent.Path(), 0755);
	if (status != B_OK)
		return status;
	if (mkdir(path, mode) != 0 && errno != EEXIST)
		return errno;
	return B_OK;
}


status_t
directory_child(directory_which which, const char* name, BPath* path)
{
	if (path == NULL)
		return B_BAD_VALUE;
	status_t status = find_directory(which, path);
	if (status == B_OK)
		status = path->Append(name);
	return status;
}


}	// namespace


/*static*/ status_t
CalPaths::LocalRoot(BPath* path)
{
	return directory_child(B_USER_DIRECTORY, kCalLocalRootName, path);
}


/*static*/ status_t
CalPaths::SettingsDirectory(BPath* path, bool create)
{
	status_t status = directory_child(B_USER_SETTINGS_DIRECTORY,
		kCalSettingsDirName, path);
	if (status == B_OK && create)
		status = make_directory(path->Path(), 0700);
	return status;
}


/*static*/ void
CalPaths::AddOnSearchPaths(std::vector<BPath>* paths)
{
	const directory_which roots[] = {
		B_SYSTEM_ADDONS_DIRECTORY, B_SYSTEM_NONPACKAGED_ADDONS_DIRECTORY,
		B_USER_ADDONS_DIRECTORY, B_USER_NONPACKAGED_ADDONS_DIRECTORY
	};
	for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
		BPath path;
		if (directory_child(roots[i], "HaikuCalendar/sources", &path) == B_OK)
			paths->push_back(path);
	}
}
