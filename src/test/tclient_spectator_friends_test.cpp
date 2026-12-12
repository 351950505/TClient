#include <game/client/components/tclient/spectator_friends.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <memory>
#include <vector>

class CHeightOracle
{
	static float SimulateSection(int PlayerCount, int PlayersPerColumn, float RowHeight, float TitleHeight, bool HasTitle)
	{
		float MaxHeight = 0.0f;
		float CurrentColumnHeight = 0.0f;
		bool FirstColumn = true;
		for(int PlayerIndex = 0; PlayerIndex < PlayerCount; ++PlayerIndex)
		{
			CurrentColumnHeight += RowHeight;
			const bool ColumnEnd = PlayerIndex + 1 == PlayerCount || (PlayerIndex + 1) % PlayersPerColumn == 0;
			if(ColumnEnd)
			{
				const float CurrentTitleHeight = FirstColumn && HasTitle ? TitleHeight : 0.0f;
				MaxHeight = std::max(MaxHeight, CurrentTitleHeight + CurrentColumnHeight);
				CurrentColumnHeight = 0.0f;
				FirstColumn = false;
			}
		}
		return MaxHeight;
	}

public:
	static float Simulate(int PlayerCount, int FriendCount, int PlayersPerColumn, float RowHeight, float TitleHeight)
	{
		if(PlayerCount <= 0 || PlayersPerColumn <= 0)
			return 0.0f;

		int ClampedFriendCount = FriendCount;
		if(ClampedFriendCount < 0)
			ClampedFriendCount = 0;
		else if(ClampedFriendCount > PlayerCount)
			ClampedFriendCount = PlayerCount;
		const int OtherCount = PlayerCount - ClampedFriendCount;
		const bool HasTitle = ClampedFriendCount > 0;
		const float FriendsHeight = SimulateSection(ClampedFriendCount, PlayersPerColumn, RowHeight, TitleHeight, HasTitle);
		const float OthersHeight = SimulateSection(OtherCount, PlayersPerColumn, RowHeight, TitleHeight, HasTitle);
		return std::max(FriendsHeight, OthersHeight);
	}
};

TEST(TClientSpectatorFriends, StablePartitionPreservesBothGroups)
{
	class CCase
	{
	public:
		std::vector<bool> m_vFriends;
		std::vector<int> m_vExpected;
		int m_FriendCount;
	};
	const std::array<CCase, 8> aCases{{
		{{}, {}, 0},
		{{false}, {0}, 0},
		{{true}, {0}, 1},
		{{true, true}, {0, 1}, 2},
		{{false, false}, {0, 1}, 0},
		{{true, false, true, false}, {0, 2, 1, 3}, 2},
		{{false, true, false, true, false}, {1, 3, 0, 2, 4}, 2},
		{{false, false, true, false, true, false, false, false}, {2, 4, 0, 1, 3, 5, 6, 7}, 2},
	}};

	for(const auto &Case : aCases)
	{
		std::vector<int> vOrder(Case.m_vFriends.size(), -1);
		auto pFriendFlags = std::make_unique<bool[]>(Case.m_vFriends.size());
		for(size_t Index = 0; Index < Case.m_vFriends.size(); ++Index)
			pFriendFlags[Index] = Case.m_vFriends[Index];
		const int Friends = tclient_spectator_friends::BuildFriendFirstOrder(pFriendFlags.get(), Case.m_vFriends.size(), vOrder.data());
		EXPECT_EQ(Friends, Case.m_FriendCount);
		EXPECT_EQ(vOrder, Case.m_vExpected);
		EXPECT_EQ(vOrder.size(), Case.m_vFriends.size());
	}
}

TEST(TClientSpectatorFriends, StablePartitionPropertiesAcrossPlayerCounts)
{
	for(int Count = 0; Count <= 64; ++Count)
	{
		std::vector<bool> vExpectedFriends;
		std::vector<int> vExpectedOrder;
		for(int Index = 0; Index < Count; ++Index)
		{
			const bool IsFriend = ((Index * 17 + Count * 13) % 7) < 3;
			vExpectedFriends.push_back(IsFriend);
			if(IsFriend)
				vExpectedOrder.push_back(Index);
		}
		const int FriendCount = static_cast<int>(vExpectedOrder.size());
		for(int Index = 0; Index < Count; ++Index)
		{
			if(!vExpectedFriends[Index])
				vExpectedOrder.push_back(Index);
		}

		std::vector<int> vOrder(Count, -1);
		auto pFriendFlags = std::make_unique<bool[]>(Count);
		for(int Index = 0; Index < Count; ++Index)
			pFriendFlags[Index] = vExpectedFriends[Index];
		EXPECT_EQ(tclient_spectator_friends::BuildFriendFirstOrder(pFriendFlags.get(), Count, vOrder.data()), FriendCount);
		EXPECT_EQ(vOrder, vExpectedOrder);
		EXPECT_EQ(std::vector<int>(vOrder.begin(), vOrder.begin() + FriendCount), std::vector<int>(vExpectedOrder.begin(), vExpectedOrder.begin() + FriendCount));
		EXPECT_EQ(std::vector<int>(vOrder.begin() + FriendCount, vOrder.end()), std::vector<int>(vExpectedOrder.begin() + FriendCount, vExpectedOrder.end()));
	}
}

TEST(TClientSpectatorFriends, DisabledOrderingPreservesOriginalOrder)
{
	const bool aFriends[] = {false, true, false};
	int aOrder[] = {-1, -1, -1};
	EXPECT_EQ(tclient_spectator_friends::BuildFriendFirstOrder(aFriends, 3, aOrder, false), 0);
	EXPECT_EQ(aOrder[0], 0);
	EXPECT_EQ(aOrder[1], 1);
	EXPECT_EQ(aOrder[2], 2);
}

TEST(TClientSpectatorFriends, MissingFriendFlagsPreserveOriginalOrder)
{
	int aOrder[] = {-1, -1, -1};
	EXPECT_EQ(tclient_spectator_friends::BuildFriendFirstOrder(nullptr, 3, aOrder), 0);
	EXPECT_EQ(aOrder[0], 0);
	EXPECT_EQ(aOrder[1], 1);
	EXPECT_EQ(aOrder[2], 2);
}

TEST(TClientSpectatorFriends, MissingOutputAndNonPositiveCountsDoNothing)
{
	const bool aFriends[] = {true, false};
	EXPECT_EQ(tclient_spectator_friends::BuildFriendFirstOrder(aFriends, 2, nullptr), 0);
	int aOrder[] = {17, 23};
	EXPECT_EQ(tclient_spectator_friends::BuildFriendFirstOrder(nullptr, 0, aOrder), 0);
	EXPECT_EQ(tclient_spectator_friends::BuildFriendFirstOrder(nullptr, -1, aOrder), 0);
	EXPECT_EQ(aOrder[0], 17);
	EXPECT_EQ(aOrder[1], 23);
}

TEST(TClientSpectatorFriends, TwoColumnHeightCoversBothGroups)
{
	EXPECT_FLOAT_EQ(tclient_spectator_friends::SplitColumnHeight(0, 0, 4, 10.0f, 5.0f), 0.0f);
	EXPECT_FLOAT_EQ(tclient_spectator_friends::SplitColumnHeight(8, 4, 4, 10.0f, 5.0f), 45.0f);
	EXPECT_FLOAT_EQ(tclient_spectator_friends::SplitColumnHeight(9, 5, 4, 10.0f, 5.0f), 45.0f);
	EXPECT_FLOAT_EQ(tclient_spectator_friends::SplitColumnHeight(7, 0, 4, 10.0f, 5.0f), 40.0f);
	EXPECT_FLOAT_EQ(tclient_spectator_friends::SplitColumnHeight(7, 7, 4, 10.0f, 5.0f), 45.0f);
}

TEST(TClientSpectatorFriends, SplitColumnHeightMatchesIndependentRowSimulation)
{
	for(int PlayerCount = -1; PlayerCount <= 12; ++PlayerCount)
	{
		for(int FriendCount = -2; FriendCount <= 14; ++FriendCount)
		{
			for(int PlayersPerColumn = 0; PlayersPerColumn <= 5; ++PlayersPerColumn)
			{
				const float Expected = CHeightOracle::Simulate(PlayerCount, FriendCount, PlayersPerColumn, 10.0f, 5.0f);
				EXPECT_FLOAT_EQ(tclient_spectator_friends::SplitColumnHeight(PlayerCount, FriendCount, PlayersPerColumn, 10.0f, 5.0f), Expected);
			}
		}
	}
}

TEST(TClientSpectatorFriends, BaseHeightMatchesLegacyColumnHeight)
{
	EXPECT_FLOAT_EQ(tclient_spectator_friends::BaseMaxColumnHeight(9, 4, 10.0f), 40.0f);
	EXPECT_FLOAT_EQ(tclient_spectator_friends::BaseMaxColumnHeight(3, 4, 10.0f), 30.0f);
}

TEST(TClientSpectatorFriends, InvalidBaseHeightInputsHaveZeroHeight)
{
	EXPECT_FLOAT_EQ(tclient_spectator_friends::BaseMaxColumnHeight(0, 4, 10.0f), 0.0f);
	EXPECT_FLOAT_EQ(tclient_spectator_friends::BaseMaxColumnHeight(4, 0, 10.0f), 0.0f);
	EXPECT_FLOAT_EQ(tclient_spectator_friends::BaseMaxColumnHeight(4, 4, 0.0f), 0.0f);
	EXPECT_FLOAT_EQ(tclient_spectator_friends::BaseMaxColumnHeight(4, 4, -1.0f), 0.0f);
}
