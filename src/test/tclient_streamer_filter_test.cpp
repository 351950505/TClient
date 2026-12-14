#include <game/client/components/tclient/streamer_word_filter.h>

#include <gtest/gtest.h>

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace
{
	void SetOnlyAdditional(std::vector<std::string> vWords)
	{
		TcStreamerWordFilter::SetBuiltInWords({});
		TcStreamerWordFilter::SetAdditionalWords(vWords);
	}
}

TEST(TcStreamerWordFilter, DefaultFilterStateIsSafe)
{
	std::string Text = "ordinary text";
	EXPECT_FALSE(TcStreamerWordFilter::Filter(Text, true));
	EXPECT_EQ(Text, "ordinary text");
}

TEST(TcStreamerWordFilter, EmptyWordListsLeaveTextUnchanged)
{
	TcStreamerWordFilter::SetBuiltInWords({});
	TcStreamerWordFilter::SetAdditionalWords({});
	std::string Text = "ordinary text";
	EXPECT_FALSE(TcStreamerWordFilter::Filter(Text, true));
	EXPECT_EQ(Text, "ordinary text");
}

TEST(TcStreamerWordFilter, ReplacesAsciiWithoutGrowingCallerBuffer)
{
	SetOnlyAdditional({"cat"});
	std::array<char, 5> aText{'c', 'a', 't', '\0', 'X'};
	EXPECT_TRUE(TcStreamerWordFilter::Filter(aText.data(), true));
	EXPECT_STREQ(aText.data(), "***");
	EXPECT_EQ(aText[4], 'X');
}

TEST(TcStreamerWordFilter, ReplacesMultibyteWordWithAtMostThreeStars)
{
	SetOnlyAdditional({"冻结"});
	std::string Text = "冻结!";
	EXPECT_TRUE(TcStreamerWordFilter::Filter(Text, true));
	EXPECT_EQ(Text, "***!");
}

TEST(TcStreamerWordFilter, EnforcesWordBoundariesAndIgnoresAsciiCase)
{
	SetOnlyAdditional({"cat"});
	std::string Text = "concatenate cat, CAT!";
	EXPECT_TRUE(TcStreamerWordFilter::Filter(Text, true));
	EXPECT_EQ(Text, "concatenate ***, ***!");
}

TEST(TcStreamerWordFilter, TraditionalChineseNormalizesToSimplified)
{
	SetOnlyAdditional({"習近平"});
	std::string Text = "习近平";
	EXPECT_TRUE(TcStreamerWordFilter::Filter(Text, true));
	EXPECT_EQ(Text, "***");
}

TEST(TcStreamerWordFilter, SeparatorsInsideWordsDoNotBypassFiltering)
{
	SetOnlyAdditional({"cat"});
	const std::array<std::pair<std::string, std::string>, 3> aSeparatedTexts{{
		{"c.a.t", "***.."},
		{"c a t", "***  "},
		{"c\u060ca\u060ct", "***\u060c\u060c"},
	}};
	for(const auto &[Text, Expected] : aSeparatedTexts)
	{
		std::string Filtered = Text;
		EXPECT_TRUE(TcStreamerWordFilter::Filter(Filtered, true)) << Text;
		EXPECT_EQ(Filtered, Expected);
	}

	SetOnlyAdditional({"c.a.t"});
	std::string PunctuatedWord = "cat";
	EXPECT_TRUE(TcStreamerWordFilter::Filter(PunctuatedWord, true));
	EXPECT_EQ(PunctuatedWord, "***");
}

TEST(TcStreamerWordFilter, UnicodeLettersAndNumbersAreWordBoundaries)
{
	SetOnlyAdditional({"cat"});
	const std::array<std::string, 5> aWordAdjacentTexts{{
		"cat\u0634", // Arabic letter.
		"\u05d0cat", // Hebrew letter.
		"cat\u0915", // Devanagari letter.
		"cat\u0661", // Arabic-Indic digit.
		"cat\xf0\x90\x90\x80", // Supplementary-plane Deseret letter.
	}};
	for(const std::string &Text : aWordAdjacentTexts)
	{
		std::string Filtered = Text;
		EXPECT_FALSE(TcStreamerWordFilter::Filter(Filtered, true)) << Text;
		EXPECT_EQ(Filtered, Text);
	}

	const std::array<std::string, 2> aPunctuationTexts{{"cat\u060c", "\u060ccat"}};
	for(const std::string &Text : aPunctuationTexts)
	{
		std::string Filtered = Text;
		EXPECT_TRUE(TcStreamerWordFilter::Filter(Filtered, true)) << Text;
		EXPECT_NE(Filtered, Text);
	}
}

TEST(TcStreamerWordFilter, InvalidUtf8DoesNotJoinMatchParts)
{
	SetOnlyAdditional({"ab"});
	std::string Text{"a\xFF" "b", 3};
	const std::string Original = Text;
	EXPECT_FALSE(TcStreamerWordFilter::Filter(Text, true));
	EXPECT_EQ(Text, Original);

	SetOnlyAdditional({"cat"});
	std::string TextWithInvalidSeparator{"c.\xFF" "a.t", 6};
	const std::string OriginalWithInvalidSeparator = TextWithInvalidSeparator;
	EXPECT_FALSE(TcStreamerWordFilter::Filter(TextWithInvalidSeparator, true));
	EXPECT_EQ(TextWithInvalidSeparator, OriginalWithInvalidSeparator);
}

TEST(TcStreamerWordFilter, ColorMarkupIsPreservedAndDoesNotBreakAMatch)
{
	SetOnlyAdditional({"abcd"});
	std::string Text = "ab[[color]]cd";
	EXPECT_TRUE(TcStreamerWordFilter::Filter(Text, true));
	EXPECT_EQ(Text, "***[[color]]");

	Text = "a[[first]]b[[second]]cd";
	EXPECT_TRUE(TcStreamerWordFilter::Filter(Text, true));
	EXPECT_EQ(Text, "***[[first]][[second]]");

	SetOnlyAdditional({"cat"});
	Text = "c.[[color]]a t";
	EXPECT_TRUE(TcStreamerWordFilter::Filter(Text, true));
	EXPECT_EQ(Text, "***.[[color]] ");
}

TEST(TcStreamerWordFilter, FullWidthAsciiMatchesAsciiEntries)
{
	SetOnlyAdditional({"ABC"});
	std::string Text = "\xEF\xBC\xA1\xEF\xBC\xA2\xEF\xBC\xA3";
	EXPECT_TRUE(TcStreamerWordFilter::Filter(Text, true));
	EXPECT_EQ(Text, "***");
}

TEST(TcStreamerWordFilter, DisabledAndEmptyInputsRemainUnchanged)
{
	SetOnlyAdditional({"cat"});
	char aText[] = "cat";
	EXPECT_FALSE(TcStreamerWordFilter::Filter(aText, false));
	EXPECT_STREQ(aText, "cat");
	std::string Empty;
	EXPECT_FALSE(TcStreamerWordFilter::Filter(Empty, true));
	EXPECT_TRUE(Empty.empty());
}

TEST(TcStreamerWordFilter, BuiltInAndAdditionalWordsShareRevisionedIndex)
{
	TcStreamerWordFilter::SetAdditionalWords({});
	TcStreamerWordFilter::SetBuiltInWords({"built"});
	std::string BuiltIn = "built";
	EXPECT_TRUE(TcStreamerWordFilter::Filter(BuiltIn, true));

	const uint64_t BeforeAdditional = TcStreamerWordFilter::Revision();
	TcStreamerWordFilter::SetAdditionalWords({"extra"});
	EXPECT_GT(TcStreamerWordFilter::Revision(), BeforeAdditional);
	std::string Additional = "extra";
	EXPECT_TRUE(TcStreamerWordFilter::Filter(Additional, true));

	const uint64_t BeforeNoop = TcStreamerWordFilter::Revision();
	TcStreamerWordFilter::SetAdditionalWords({"extra"});
	EXPECT_EQ(TcStreamerWordFilter::Revision(), BeforeNoop);

	const uint64_t BeforeBuiltIn = TcStreamerWordFilter::Revision();
	TcStreamerWordFilter::SetBuiltInWords({"changed"});
	EXPECT_GT(TcStreamerWordFilter::Revision(), BeforeBuiltIn);
	std::string Changed = "changed";
	EXPECT_TRUE(TcStreamerWordFilter::Filter(Changed, true));
}
