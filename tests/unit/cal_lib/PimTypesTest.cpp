/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The calendar indices and the indexed-string cap (the event subset of the
// Enhanced Mail kit's PimTypesTest). Index creation goes through a
// recording creator, so no index is created on any real volume.


#include <HaikuCalendar/PimTypes.h>

#include <string.h>

#include <set>
#include <string>
#include <vector>

#include <TypeConstants.h>
#include <fs_info.h>

#include "UnitTest.h"


namespace {


struct IndexCall {
	dev_t			device;
	std::string		name;
	uint32			type;
};


struct Recorder {
	std::vector<IndexCall>	calls;
	std::string				failName;
	status_t				failStatus = B_OK;
	status_t				defaultStatus = B_OK;
	std::set<dev_t>			unsupported;	// answer B_NOT_SUPPORTED (packagefs)
};


status_t
record_index(dev_t device, const char* name, uint32 type, void* cookie)
{
	Recorder* recorder = (Recorder*)cookie;
	IndexCall call = { device, name, type };
	recorder->calls.push_back(call);
	if (recorder->unsupported.find(device) != recorder->unsupported.end())
		return B_NOT_SUPPORTED;
	if (recorder->failName == name)
		return recorder->failStatus;
	return recorder->defaultStatus;
}


size_t
calls_on(const Recorder& recorder, dev_t device)
{
	size_t count = 0;
	for (size_t i = 0; i < recorder.calls.size(); i++) {
		if (recorder.calls[i].device == device)
			count++;
	}
	return count;
}


std::vector<dev_t>
query_volumes()
{
	std::vector<dev_t> devices;
	int32 cookie = 0;
	dev_t device;
	while ((device = next_dev(&cookie)) >= 0) {
		fs_info info;
		if (fs_stat_dev(device, &info) == 0
			&& (info.flags & B_FS_HAS_QUERY) != 0)
			devices.push_back(device);
	}
	return devices;
}


}	// namespace


TEST(PimIndicesCreatedOnEveryQueryVolume)
{
	static const char* const kNames[] = {
		"CAL:start", "CAL:end", "CAL:uid", "CAL:summary", "CAL:calendar",
		"PIM:dirty"
	};
	static const uint32 kTypes[] = {
		B_INT64_TYPE, B_INT64_TYPE, B_STRING_TYPE, B_STRING_TYPE,
		B_STRING_TYPE, B_INT32_TYPE
	};
	static const size_t kCount = sizeof(kNames) / sizeof(kNames[0]);

	std::vector<dev_t> devices = query_volumes();
	CHECK(!devices.empty());

	Recorder recorder;
	recorder.defaultStatus = B_FILE_EXISTS;
		// already present everywhere: still a success
	CHECK_STATUS(CalCreatePimIndicesWith(record_index, &recorder), B_OK);
	CHECK_EQ(recorder.calls.size(), devices.size() * kCount);
	for (size_t d = 0; d < devices.size(); d++) {
		for (size_t i = 0; i < kCount; i++) {
			const IndexCall& call = recorder.calls[d * kCount + i];
			CHECK_EQ(call.device, devices[d]);
			CHECK_EQ(call.name, std::string(kNames[i]));
			CHECK_EQ(call.type, kTypes[i]);
		}
	}

	// A real failure is reported and the other indices are still created.
	Recorder failing;
	failing.failName = "CAL:uid";
	failing.failStatus = B_NOT_ALLOWED;
	CHECK_STATUS(CalCreatePimIndicesWith(record_index, &failing),
		B_NOT_ALLOWED);
	CHECK_EQ(failing.calls.size(), devices.size() * kCount);

	CHECK_STATUS(CalCreatePimIndicesWith(NULL, NULL), B_BAD_VALUE);
}


// The installed release (2026-11-10): the packagefs volumes
// /boot/system and /boot/home/config are query volumes that cannot have
// indices and answer B_NOT_SUPPORTED, which made every daemon start log
// "PIM indices could not be created" although /boot had them all.
TEST(PimIndicesSkipVolumesWithoutIndexSupport)
{
	static const size_t kCount = 6;
	std::vector<dev_t> devices = query_volumes();
	CHECK(!devices.empty());

	// Every volume but the first cannot have indices: no failure, and each
	// of them is asked once only.
	Recorder recorder;
	for (size_t d = 1; d < devices.size(); d++)
		recorder.unsupported.insert(devices[d]);
	CHECK_STATUS(CalCreatePimIndicesWith(record_index, &recorder), B_OK);
	CHECK_EQ(calls_on(recorder, devices[0]), kCount);
	for (size_t d = 1; d < devices.size(); d++)
		CHECK_EQ(calls_on(recorder, devices[d]), (size_t)1);
	CHECK_EQ(recorder.calls.size(), kCount + devices.size() - 1);

	// None can: still no failure.
	Recorder none;
	for (size_t d = 0; d < devices.size(); d++)
		none.unsupported.insert(devices[d]);
	CHECK_STATUS(CalCreatePimIndicesWith(record_index, &none), B_OK);
	CHECK_EQ(none.calls.size(), devices.size());

	// A real failure on a volume that has indices is still reported, next
	// to volumes that have none.
	Recorder failing;
	for (size_t d = 1; d < devices.size(); d++)
		failing.unsupported.insert(devices[d]);
	failing.failName = "CAL:calendar";
	failing.failStatus = B_PERMISSION_DENIED;
	CHECK_STATUS(CalCreatePimIndicesWith(record_index, &failing),
		B_PERMISSION_DENIED);
	CHECK_EQ(calls_on(failing, devices[0]), kCount);
	Recorder busy;
	busy.defaultStatus = B_DEVICE_FULL;
	CHECK_STATUS(CalCreatePimIndicesWith(record_index, &busy), B_DEVICE_FULL);
	CHECK_EQ(busy.calls.size(), devices.size() * kCount);
}


TEST(PimIndexedStringCap)
{
	CHECK(CalPimIsIndexedString("CAL:uid"));
	CHECK(CalPimIsIndexedString("CAL:summary"));
	CHECK(CalPimIsIndexedString("CAL:calendar"));
	CHECK(CalPimIsIndexedString("CAL:type"));
	// The note and People names of the kit are not the event store's.
	CHECK(!CalPimIsIndexedString("NOTE:title"));
	CHECK(!CalPimIsIndexedString("META:name"));
	CHECK(!CalPimIsIndexedString("CAL:description"));
	CHECK(!CalPimIsIndexedString("CAL:location"));
	CHECK(!CalPimIsIndexedString("PIM:href"));
	CHECK(!CalPimIsIndexedString(NULL));

	// Within the limit: unchanged.
	std::string exact(kCalIndexedStringLimit, 'a');
	CHECK_STR_EQ(CalPimCapIndexedString(exact.c_str()).String(),
		exact.c_str());
	CHECK_STR_EQ(CalPimCapIndexedString(NULL).String(), "");

	// ASCII over the limit: cut at the limit, so with the NUL the key is
	// 255 bytes, the BFS maximum.
	std::string ascii(400, 'b');
	BString cut = CalPimCapIndexedString(ascii.c_str());
	CHECK_EQ(cut.Length(), (int32)kCalIndexedStringLimit);
	CHECK_EQ((size_t)cut.Length() + 1, (size_t)255);

	// A three-byte character across the limit is dropped whole.
	std::string text(kCalIndexedStringLimit - 1, 'c');
	text += "\xe2\x82\xac";	// the euro sign, bytes 253 to 255
	text += "tail";
	cut = CalPimCapIndexedString(text.c_str());
	CHECK_EQ(cut.Length(), (int32)kCalIndexedStringLimit - 1);
	CHECK(cut.FindFirst("\xe2") < 0);
	// Two-byte characters only: the cut lands on a boundary.
	std::string two;
	for (int i = 0; i < 200; i++)
		two += "\xc3\xa9";
	cut = CalPimCapIndexedString(two.c_str());
	CHECK_EQ(cut.Length(), (int32)kCalIndexedStringLimit);
	std::string odd = "x" + two;
	cut = CalPimCapIndexedString(odd.c_str());
	CHECK_EQ(cut.Length(), (int32)kCalIndexedStringLimit - 1);
}
