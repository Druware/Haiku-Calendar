/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "UnitTest.h"

#include <ctype.h>
#include <errno.h>
#include <fnmatch.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include <Application.h>
#include <OS.h>


namespace {


struct TestEntry {
	const char*		name;
	test_function	function;
	bool			integration;
	int				timeoutSeconds;		// 0: the default limit
};


const int kDefaultTimeoutSeconds = 120;
// Upper bound of EM_TEST_TIMEOUT: one week.
const long kMaxTimeoutSeconds = 7L * 24 * 3600;


struct TestCounts {
	int	selected;
	int	passed;
	int	failed;
	int	skipped;
};


// The per-test watchdog: run_tests arms it before each test body and
// disarms it after. If the body is still running at the deadline, the
// watchdog reports the test as timed out, prints the summary and ends the
// process with status 1: a thread blocked in a test (a modal alert, a
// socket) cannot be stopped safely, and the other tests must not wait
// behind it.
class Watchdog {
public:
	Watchdog()
		:
		fStop(false),
		fArmed(false),
		fName(NULL),
		fLimit(0)
	{
		fThread = std::thread(&Watchdog::_Run, this);
	}

	~Watchdog()
	{
		{
			std::lock_guard<std::mutex> guard(fLock);
			fStop = true;
		}
		fChanged.notify_one();
		fThread.join();
	}

	// counts are the totals including this test as selected; they make the
	// summary line if the test times out.
	void Arm(const char* name, int limitSeconds, const TestCounts& counts)
	{
		{
			std::lock_guard<std::mutex> guard(fLock);
			fArmed = true;
			fName = name;
			fLimit = limitSeconds;
			fCounts = counts;
			fDeadline = std::chrono::steady_clock::now()
				+ std::chrono::seconds(limitSeconds);
		}
		fChanged.notify_one();
	}

	void Disarm()
	{
		{
			std::lock_guard<std::mutex> guard(fLock);
			fArmed = false;
		}
		fChanged.notify_one();
	}

private:
	void _Run()
	{
		std::unique_lock<std::mutex> guard(fLock);
		while (!fStop) {
			if (!fArmed) {
				fChanged.wait(guard);
				continue;
			}
			fChanged.wait_until(guard, fDeadline);
			if (!fStop && fArmed
				&& std::chrono::steady_clock::now() >= fDeadline)
				_TimedOut();
		}
	}

	// Called with fLock held; does not return.
	void _TimedOut()
	{
		printf("[ FAIL ] %s: timed out after %d s\n", fName, fLimit);
		printf("%d test(s), %d passed, %d failed, %d skipped\n",
			fCounts.selected, fCounts.passed, fCounts.failed + 1,
			fCounts.skipped);
		printf("runner stopped: %s timed out, the remaining tests did not "
			"run\n", fName);
		fflush(stdout);
		fflush(stderr);
		_exit(1);
	}

	std::mutex				fLock;
	std::condition_variable	fChanged;
	std::thread				fThread;
	bool					fStop;
	bool					fArmed;
	const char*				fName;
	int						fLimit;
	TestCounts				fCounts;
	std::chrono::steady_clock::time_point fDeadline;
};


enum TestOutcome {
	kOutcomePassed,
	kOutcomeFailed,
	kOutcomeSkipped
};


// Function-local statics: registrars run during static initialisation in
// any order.
std::vector<TestEntry>&
registered_tests()
{
	static std::vector<TestEntry> sTests;
	return sTests;
}


const char*&
app_signature()
{
	static const char* sSignature = NULL;
	return sSignature;
}


int&
app_signature_count()
{
	static int sCount = 0;
	return sCount;
}


TestOutcome sCurrentOutcome = kOutcomePassed;
std::string sCurrentSkipReason;

int sArgumentCount = 0;
char** sArguments = NULL;
int sExitCode = 1;


bool
is_selected(const char* name)
{
	if (sArgumentCount <= 1)
		return true;
	for (int i = 1; i < sArgumentCount; i++) {
		if (fnmatch(sArguments[i], name, 0) == 0)
			return true;
	}
	return false;
}


// The default limit of a test in seconds: EM_TEST_TIMEOUT or 120; 0 turns
// the watchdog off. False (and a message) for a value that is not a
// number of seconds.
bool
default_timeout(int* seconds)
{
	*seconds = kDefaultTimeoutSeconds;
	const char* text = getenv("EM_TEST_TIMEOUT");
	if (text == NULL || text[0] == '\0')
		return true;

	char* end = NULL;
	errno = 0;
	long value = strtol(text, &end, 10);
	if (!isdigit((unsigned char)text[0]) || *end != '\0' || errno != 0
		|| value > kMaxTimeoutSeconds) {
		printf("EM_TEST_TIMEOUT must be a number of seconds (0 to %ld), "
			"not \"%s\"\n", kMaxTimeoutSeconds, text);
		return false;
	}
	*seconds = (int)value;
	return true;
}


int
run_tests()
{
	std::vector<TestEntry>& tests = registered_tests();
	bool integrationEnabled = getenv("EM_IT_HOST") != NULL
		&& getenv("EM_IT_HOST")[0] != '\0';

	int defaultLimit;
	if (!default_timeout(&defaultLimit)) {
		fflush(stdout);
		return 1;
	}
	Watchdog* watchdog = defaultLimit > 0 ? new Watchdog : NULL;

	int selected = 0;
	int passed = 0;
	int failed = 0;
	int skipped = 0;

	for (size_t i = 0; i < tests.size(); i++) {
		if (!is_selected(tests[i].name))
			continue;
		selected++;

		printf("[ RUN  ] %s\n", tests[i].name);
		fflush(stdout);

		sCurrentOutcome = kOutcomePassed;
		sCurrentSkipReason.clear();
		if (tests[i].integration && !integrationEnabled) {
			sCurrentOutcome = kOutcomeSkipped;
			sCurrentSkipReason = "integration test, EM_IT_HOST not set";
		} else {
			if (watchdog != NULL) {
				int limit = tests[i].timeoutSeconds > defaultLimit
					? tests[i].timeoutSeconds : defaultLimit;
				TestCounts counts = { selected, passed, failed, skipped };
				watchdog->Arm(tests[i].name, limit, counts);
			}
			tests[i].function();
			if (watchdog != NULL)
				watchdog->Disarm();
		}

		switch (sCurrentOutcome) {
			case kOutcomePassed:
				printf("[  OK  ] %s\n", tests[i].name);
				passed++;
				break;
			case kOutcomeFailed:
				printf("[ FAIL ] %s\n", tests[i].name);
				failed++;
				break;
			case kOutcomeSkipped:
				printf("[ SKIP ] %s: %s\n", tests[i].name,
					sCurrentSkipReason.c_str());
				skipped++;
				break;
		}
		fflush(stdout);
	}

	delete watchdog;

	printf("%d test(s), %d passed, %d failed, %d skipped\n", selected,
		passed, failed, skipped);
	if (selected == 0)
		printf("no test selected\n");
	fflush(stdout);

	return failed == 0 && selected > 0 ? 0 : 1;
}


class TestApplication : public BApplication {
public:
	TestApplication(const char* signature, status_t* error)
		:
		BApplication(signature, error),
		fThread(-1)
	{
	}

	virtual void ReadyToRun()
	{
		fThread = spawn_thread(&_RunTestsThread, "unit tests",
			B_NORMAL_PRIORITY, NULL);
		if (fThread < 0 || resume_thread(fThread) != B_OK) {
			printf("cannot start the test thread\n");
			sExitCode = 1;
			PostMessage(B_QUIT_REQUESTED);
		}
	}

	thread_id Thread() const
	{
		return fThread;
	}

private:
	static status_t _RunTestsThread(void*)
	{
		sExitCode = run_tests();
		be_app->PostMessage(B_QUIT_REQUESTED);
		return B_OK;
	}

	thread_id fThread;
};


}	// namespace


TestRegistrar::TestRegistrar(const char* name, test_function function,
	bool integration, int timeoutSeconds)
{
	TestEntry entry = { name, function, integration, timeoutSeconds };
	registered_tests().push_back(entry);
}


TestAppRegistrar::TestAppRegistrar(const char* signature)
{
	app_signature() = signature;
	app_signature_count()++;
}


void
test_fail(const char* file, int line, const char* message)
{
	printf("    %s:%d: %s failed\n", file, line, message);
	sCurrentOutcome = kOutcomeFailed;
}


void
test_skip(const char* file, int line, const char* reason)
{
	(void)file;
	(void)line;
	// A failure recorded before the skip stays a failure.
	if (sCurrentOutcome != kOutcomeFailed)
		sCurrentOutcome = kOutcomeSkipped;
	sCurrentSkipReason = reason != NULL ? reason : "";
}


bool
test_strings_equal(const char* actual, const char* expected)
{
	if (actual != NULL && expected != NULL && strcmp(actual, expected) == 0)
		return true;

	printf("    actual:   \"%s\"\n", actual != NULL ? actual : "(null)");
	printf("    expected: \"%s\"\n", expected != NULL ? expected : "(null)");
	return false;
}


void
test_report_values(const char* actual, const char* expected)
{
	printf("    actual:   %s\n", actual);
	printf("    expected: %s\n", expected);
}


bool
test_status_equal(status_t actual, status_t expected)
{
	if (actual == expected)
		return true;

	printf("    actual:   %" B_PRId32 " (0x%" B_PRIx32 ", %s)\n", actual,
		(uint32)actual, strerror(actual));
	printf("    expected: %" B_PRId32 " (0x%" B_PRIx32 ", %s)\n", expected,
		(uint32)expected, strerror(expected));
	return false;
}


std::string
test_value_text_signed(int64_t value)
{
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%" PRId64, value);
	return buffer;
}


std::string
test_value_text_unsigned(uint64_t value)
{
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%" PRIu64, value);
	return buffer;
}


std::string
test_value_text_double(double value)
{
	char buffer[64];
	snprintf(buffer, sizeof(buffer), "%.17g", value);
	return buffer;
}


std::string
test_value_text_string(const char* value)
{
	if (value == NULL)
		return "(null)";
	return std::string("\"") + value + "\"";
}


std::string
test_value_text_pointer(const void* value)
{
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%p", value);
	return buffer;
}


int
main(int argc, char** argv)
{
	sArgumentCount = argc;
	sArguments = argv;

	if (app_signature_count() > 1) {
		printf("EM_TEST_APP is declared more than once in this runner\n");
		return 1;
	}
	if (app_signature() == NULL)
		return run_tests();

	status_t error = B_OK;
	TestApplication* application = new TestApplication(app_signature(),
		&error);
	if (error != B_OK) {
		printf("cannot create the test application %s: %s\n",
			app_signature(), strerror(error));
		delete application;
		return 1;
	}

	application->Run();
	thread_id thread = application->Thread();
	if (thread >= 0) {
		status_t result;
		wait_for_thread(thread, &result);
	}
	delete application;
	return sExitCode;
}
