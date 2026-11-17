/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef UNIT_TEST_H
#define UNIT_TEST_H


// A minimal self-contained unit-test harness.
//
// TEST(Name) { ... } defines and registers a test. INTEGRATION_TEST(Name)
// does the same for a test that is skipped unless the environment variable
// EM_IT_HOST is set. CHECK* macros record a failure and return from the
// test function on the first failed check; SKIP("reason") ends the test as
// skipped. Every macro returns, so tests are void functions.
//
// Watchdog: a test that runs longer than its limit is reported as
// "[ FAIL ] <name>: timed out after <n> s", the summary line follows and the
// runner exits with status 1 at once (a test thread cannot be stopped
// safely, so the remaining tests do not run). The limit is 120 s, or the
// number of seconds in the environment variable EM_TEST_TIMEOUT (0 turns
// the watchdog off). TEST_WITH_TIMEOUT(Name, seconds) and
// INTEGRATION_TEST_WITH_TIMEOUT(Name, seconds) give a test that
// legitimately needs longer its own limit, which applies when it is longer
// than the default.
//
// EM_TEST_APP("application/x-vnd.Druware-EmTest-<area>"), once at file
// scope, makes the runner create a BApplication with that signature and run
// the tests on a separate thread while the application looper runs.
//
// Runner command line: each argument is a test name or an fnmatch(3)
// pattern ("Paths*"); with arguments only matching tests run. The runner
// prints one line per test and a summary line, and exits nonzero if a test
// failed or no test was selected. Skipped tests do not change the exit code.


#include <stdint.h>

#include <string>
#include <type_traits>

#include <String.h>
#include <SupportDefs.h>


typedef void (*test_function)();


class TestRegistrar {
public:
								TestRegistrar(const char* name,
									test_function function,
									bool integration = false,
									int timeoutSeconds = 0);
};


class TestAppRegistrar {
public:
								TestAppRegistrar(const char* signature);
};


void test_fail(const char* file, int line, const char* message);
void test_skip(const char* file, int line, const char* reason);
bool test_strings_equal(const char* actual, const char* expected);
void test_report_values(const char* actual, const char* expected);
bool test_status_equal(status_t actual, status_t expected);


std::string test_value_text_signed(int64_t value);
std::string test_value_text_unsigned(uint64_t value);
std::string test_value_text_double(double value);
std::string test_value_text_string(const char* value);
std::string test_value_text_pointer(const void* value);


template<typename T>
std::string
test_value_text(const T& value)
{
	typedef typename std::decay<T>::type Type;
	if constexpr (std::is_same<Type, bool>::value)
		return value ? "true" : "false";
	else if constexpr (std::is_enum<Type>::value)
		return test_value_text_signed((int64_t)value);
	else if constexpr (std::is_integral<Type>::value
			&& std::is_signed<Type>::value)
		return test_value_text_signed((int64_t)value);
	else if constexpr (std::is_integral<Type>::value)
		return test_value_text_unsigned((uint64_t)value);
	else if constexpr (std::is_floating_point<Type>::value)
		return test_value_text_double((double)value);
	else if constexpr (std::is_same<Type, const char*>::value
			|| std::is_same<Type, char*>::value)
		return test_value_text_string(value);
	else if constexpr (std::is_same<Type, BString>::value)
		return test_value_text_string(value.String());
	else if constexpr (std::is_same<Type, std::string>::value)
		return test_value_text_string(value.c_str());
	else if constexpr (std::is_pointer<Type>::value)
		return test_value_text_pointer((const void*)value);
	else
		return "(value not printable)";
}


#define TEST(name) \
	static void name(); \
	static TestRegistrar name##Registrar(#name, name); \
	static void name()

#define INTEGRATION_TEST(name) \
	static void name(); \
	static TestRegistrar name##Registrar(#name, name, true); \
	static void name()

#define TEST_WITH_TIMEOUT(name, seconds) \
	static void name(); \
	static TestRegistrar name##Registrar(#name, name, false, (seconds)); \
	static void name()

#define INTEGRATION_TEST_WITH_TIMEOUT(name, seconds) \
	static void name(); \
	static TestRegistrar name##Registrar(#name, name, true, (seconds)); \
	static void name()

#define EM_TEST_APP(signature) \
	static TestAppRegistrar sEmTestAppRegistrar(signature)

#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			test_fail(__FILE__, __LINE__, "CHECK(" #condition ")"); \
			return; \
		} \
	} while (false)

#define CHECK_STR_EQ(actual, expected) \
	do { \
		if (!test_strings_equal((actual), (expected))) { \
			test_fail(__FILE__, __LINE__, \
				"CHECK_STR_EQ(" #actual ", " #expected ")"); \
			return; \
		} \
	} while (false)

// Compares with ==; for C strings use CHECK_STR_EQ.
#define CHECK_EQ(actual, expected) \
	do { \
		const auto& testActual_ = (actual); \
		const auto& testExpected_ = (expected); \
		if (!(testActual_ == testExpected_)) { \
			test_report_values(test_value_text(testActual_).c_str(), \
				test_value_text(testExpected_).c_str()); \
			test_fail(__FILE__, __LINE__, \
				"CHECK_EQ(" #actual ", " #expected ")"); \
			return; \
		} \
	} while (false)

#define CHECK_STATUS(actual, expected) \
	do { \
		if (!test_status_equal((actual), (expected))) { \
			test_fail(__FILE__, __LINE__, \
				"CHECK_STATUS(" #actual ", " #expected ")"); \
			return; \
		} \
	} while (false)

#define SKIP(reason) \
	do { \
		test_skip(__FILE__, __LINE__, (reason)); \
		return; \
	} while (false)


#endif	// UNIT_TEST_H
