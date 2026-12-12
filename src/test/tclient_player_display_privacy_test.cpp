#include <game/client/components/tclient/player_display_privacy.h>

#include <gtest/gtest.h>

TEST(TcPlayerDisplayPrivacy, LocalAndInvalidPlayersRemainVisible)
{
	const TcPlayerDisplayPrivacy::SSettings Settings{true, true, true};
	const TcPlayerDisplayPrivacy::SPlayer aPlayers[] = {
		{-1, false, false, true},
		{MAX_CLIENTS, false, false, true},
		{1, true, false, true},
	};
	for(const auto &Player : aPlayers)
	{
		const auto Decision = TcPlayerDisplayPrivacy::Resolve(Settings, Player);
		EXPECT_FALSE(Decision.m_HideIdentity);
		EXPECT_FALSE(Decision.m_HideSkin);
		EXPECT_FALSE(Decision.m_BlockChat);
	}
}

TEST(TcPlayerDisplayPrivacy, HidesOnlyConfiguredNonFriends)
{
	const TcPlayerDisplayPrivacy::SPlayer Player{3, false, false, false};
	const auto Names = TcPlayerDisplayPrivacy::Resolve({true, false, false}, Player);
	EXPECT_TRUE(Names.m_HideIdentity);
	EXPECT_FALSE(Names.m_HideSkin);
	EXPECT_FALSE(Names.m_BlockChat);

	const auto Skins = TcPlayerDisplayPrivacy::Resolve({false, true, false}, Player);
	EXPECT_FALSE(Skins.m_HideIdentity);
	EXPECT_TRUE(Skins.m_HideSkin);
	EXPECT_FALSE(Skins.m_BlockChat);
}

TEST(TcPlayerDisplayPrivacy, FriendsAreExemptUnlessEnemyBlockingIsEnabled)
{
	const TcPlayerDisplayPrivacy::SPlayer FriendEnemy{4, false, true, true};
	const auto FriendDecision = TcPlayerDisplayPrivacy::Resolve({true, true, false}, FriendEnemy);
	EXPECT_FALSE(FriendDecision.m_HideIdentity);
	EXPECT_FALSE(FriendDecision.m_HideSkin);
	EXPECT_FALSE(FriendDecision.m_BlockChat);

	const auto EnemyDecision = TcPlayerDisplayPrivacy::Resolve({true, true, true}, FriendEnemy);
	EXPECT_TRUE(EnemyDecision.m_HideIdentity);
	EXPECT_TRUE(EnemyDecision.m_HideSkin);
	EXPECT_TRUE(EnemyDecision.m_BlockChat);
}
