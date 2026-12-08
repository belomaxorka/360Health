// check.h: the tests' assertions. A failed check prints where and why and the test goes on; check_done() gives the
// exit code ctest reads. No framework: these few macros are all the tests need.
#ifndef TESTS_CHECK_H
#define TESTS_CHECK_H

#include <stdio.h>
#include <string.h>

extern int check_failures;
extern int check_count;
// What the checks are about, printed with a failure (set with CHECK_CONTEXT).
extern char check_context[768];

#define CHECK_CONTEXT(...) snprintf(check_context, sizeof check_context, __VA_ARGS__)

#define CHECK_REPORT(ok, ...) \
	do { \
		check_count++; \
		if (!(ok)) { \
			check_failures++; \
			fprintf(stderr, "%s:%d: %s%s", __FILE__, __LINE__, check_context, check_context[0] ? ": " : ""); \
			fprintf(stderr, __VA_ARGS__); \
			fputc('\n', stderr); \
		} \
	} while (0)

#define CHECK(condition) CHECK_REPORT((condition), "CHECK(%s) failed", #condition)

#define CHECK_INT(actual, expected) \
	do { \
		const long long check_a_ = (long long)(actual), check_e_ = (long long)(expected); \
		CHECK_REPORT(check_a_ == check_e_, "%s is %lld, expected %lld", #actual, check_a_, check_e_); \
	} while (0)

#define CHECK_STR(actual, expected) \
	do { \
		const char *check_a_ = (actual), *check_e_ = (expected); \
		CHECK_REPORT(strcmp(check_a_, check_e_) == 0, "%s is \"%s\", expected \"%s\"", #actual, check_a_, check_e_); \
	} while (0)

// Prints the totals; returns main's exit code.
int check_done(const char *test);

#endif
