/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalSearch::BuildPattern and CalSearch::Build: the escaping table of
// section 7 of docs/design/calendar-app.md (area calendar_search).


#include <stdio.h>
#include <string.h>

#include <Query.h>
#include <String.h>

#include <EnhancedMail/NoteMessage.h>

#include "UnitTest.h"

#include "../../../src/calendar/model/CalSearch.h"


namespace {


struct PatternCase {
	const char*	text;
	const char*	pattern;		// NULL: refused
};


const PatternCase kPatternCases[] = {
	// letters are folded, the text is wrapped in '*'
	{ "lunch", "*[lL][uU][nN][cC][hH]*" },
	{ "LUNCH", "*[lL][uU][nN][cC][hH]*" },
	{ "2026", "*2026*" },
	// white space at the ends is trimmed, inner runs become one '*'
	{ "  Lunch \t", "*[lL][uU][nN][cC][hH]*" },
	{ "a b", "*[aA]*[bB]*" },
	{ "a  \t b", "*[aA]*[bB]*" },
	// wildcards and the set opener are escaped with sets
	{ "a*b", "*[aA][*][bB]*" },
	{ "a?b", "*[aA][?][bB]*" },
	{ "[x]", "*[[][xX]]*" },
	{ "*a", "*[*][aA]*" },
	{ "a?", "*[aA][?]*" },
	// a backslash cannot be matched literally: any one character
	{ "c:\\dir", "*[cC]:?[dD][iI][rR]*" },
	// quotes are left to BQuery's own escaping
	{ "say \"hi\"", "*[sS][aA][yY]*\"[hH][iI]\"*" },
	{ "it's", "*[iI][tT]'[sS]*" },
	// non-ASCII letters fold too; letters without case stay as they are
	{ "Caf\xc3\xa9", "*[cC][aA][fF][\xc3\xa9\xc3\x89]*" },
	{ "\xce\xa3", "*[\xcf\x83\xce\xa3]*" },
	{ "\xe6\x97\xa5\xe6\x9c\xac", "*\xe6\x97\xa5\xe6\x9c\xac*" },
	// a title-case letter (U+01C5) is in its own set with both cases
	{ "\xc7\x85", "*[\xc7\x86\xc7\x84\xc7\x85]*" },
	// refused: nothing, only white space, only wildcards
	{ "", NULL },
	{ "   \t", NULL },
	{ "*", NULL },
	{ "?*?", NULL },
	{ " * ? ", NULL },
	// refused: not UTF-8
	{ "caf\xe9", NULL },
	{ "\xff", NULL },
};


}	// namespace


TEST(CalSearchPatternTable)
{
	for (size_t i = 0; i < sizeof(kPatternCases) / sizeof(kPatternCases[0]);
			i++) {
		const PatternCase& test = kPatternCases[i];
		BString pattern("left over");
		status_t status = CalSearch::BuildPattern(test.text, &pattern);
		if (test.pattern == NULL) {
			if (status != B_BAD_VALUE || !pattern.IsEmpty())
				printf("  case %zu: \"%s\" -> \"%s\"\n", i, test.text,
					pattern.String());
			CHECK_STATUS(status, B_BAD_VALUE);
			CHECK(pattern.IsEmpty());
		} else {
			if (status != B_OK || pattern != test.pattern)
				printf("  case %zu: \"%s\" -> \"%s\"\n", i, test.text,
					pattern.String());
			CHECK_STATUS(status, B_OK);
			CHECK_STR_EQ(pattern.String(), test.pattern);
		}
	}
}


TEST(CalSearchPatternRefusesNull)
{
	BString pattern;
	CHECK_STATUS(CalSearch::BuildPattern(NULL, &pattern), B_BAD_VALUE);
	CHECK_STATUS(CalSearch::BuildPattern("a", NULL), B_BAD_VALUE);
	BQuery query;
	CHECK_STATUS(CalSearch::Build(NULL, &query), B_BAD_VALUE);
	CHECK_STATUS(CalSearch::Build("a", NULL), B_BAD_VALUE);
}


TEST(CalSearchPatternCutAt254Bytes)
{
	// ASCII letters: four bytes each ("[aA]"), 63 of them fit.
	BString text;
	for (int32 i = 0; i < 300; i++)
		text << "a";
	BString pattern;
	CHECK_STATUS(CalSearch::BuildPattern(text.String(), &pattern), B_OK);
	CHECK_EQ(pattern.Length(), (int32)254);
	CHECK(pattern.StartsWith("*[aA]"));
	CHECK(pattern.EndsWith("[aA]*"));

	// Digits: one byte each; the 254 bytes hold 252 of them.
	text = "";
	for (int32 i = 0; i < 300; i++)
		text << "1";
	CHECK_STATUS(CalSearch::BuildPattern(text.String(), &pattern), B_OK);
	CHECK_EQ(pattern.Length(), (int32)254);
	BString expected("*");
	for (int32 i = 0; i < 252; i++)
		expected << "1";
	expected << "*";
	CHECK_STR_EQ(pattern.String(), expected.String());

	// A two-byte letter folds to six bytes ("[éÉ]"): the cut falls on a
	// whole character and the result stays UTF-8.
	text = "";
	for (int32 i = 0; i < 100; i++)
		text << "\xc3\xa9";
	CHECK_STATUS(CalSearch::BuildPattern(text.String(), &pattern), B_OK);
	CHECK(pattern.Length() <= 254);
	CHECK_EQ(pattern.Length(), (int32)(1 + 42 * 6 + 1));
	CHECK(EmIsValidUtf8(pattern.String(), pattern.Length()));
	CHECK(pattern.EndsWith("]*"));

	// A three-byte character without case (日), 3 bytes each: 84 fit.
	text = "";
	for (int32 i = 0; i < 100; i++)
		text << "\xe6\x97\xa5";
	CHECK_STATUS(CalSearch::BuildPattern(text.String(), &pattern), B_OK);
	CHECK_EQ(pattern.Length(), (int32)(1 + 84 * 3 + 1));
	CHECK(EmIsValidUtf8(pattern.String(), pattern.Length()));

	// Short text is never cut.
	CHECK_STATUS(CalSearch::BuildPattern("abc", &pattern), B_OK);
	CHECK_STR_EQ(pattern.String(), "*[aA][bB][cC]*");
}


TEST(CalSearchBuildPredicate)
{
	BQuery query;
	CHECK_STATUS(CalSearch::Build("Lunch", &query), B_OK);
	BString predicate;
	CHECK_STATUS(query.GetPredicate(&predicate), B_OK);
	CHECK_STR_EQ(predicate.String(),
		"((CAL:summary==\"*[lL][uU][nN][cC][hH]*\")"
		"||((CAL:start>=-9223372036854775808)"
		"&&(CAL:location==\"*[lL][uU][nN][cC][hH]*\")))");
}


TEST(CalSearchBuildPredicateEscapesQuotes)
{
	// BQuery escapes '"' and '\'' with a backslash in the predicate; the
	// file system drops the backslash again before matching.
	BQuery query;
	CHECK_STATUS(CalSearch::Build("say \"hi\"", &query), B_OK);
	BString predicate;
	CHECK_STATUS(query.GetPredicate(&predicate), B_OK);
	CHECK(predicate.FindFirst(
		"(CAL:summary==\"*[sS][aA][yY]*\\\"[hH][iI]\\\"*\")") == 1);
}


TEST(CalSearchBuildRefusedPushesNothing)
{
	BQuery query;
	CHECK_STATUS(CalSearch::Build("  * ", &query), B_BAD_VALUE);
	BString predicate;
	// An empty query has no predicate to give.
	CHECK(query.GetPredicate(&predicate) != B_OK || predicate.IsEmpty());
}
