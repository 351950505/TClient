#include <game/client/components/tclient/ingame_actions.h>

#include <generated/protocol.h>

#include <gtest/gtest.h>

namespace
{
	using TClientIngameActions::ETeamAction;
	using TClientIngameActions::ETeamActionState;

	TClientIngameActions::STeamActionState TeamAction(ETeamAction Action, int Flags, bool HasExtendedInfo = true, int Team = 1)
	{
		return TClientIngameActions::GetTeamActionState(Action, true, false, true, HasExtendedInfo, Team, Flags);
	}
}

TEST(TClientIngameActions, Team0ModeUsesOnlyItsOwnServerFlag)
{
	const auto Off = TeamAction(ETeamAction::TEAM0_MODE, CHARACTERFLAG_LOCK_MODE);
	EXPECT_TRUE(Off.m_Enabled);
	EXPECT_EQ(Off.m_State, ETeamActionState::OFF);
	ASSERT_NE(Off.m_pCommand, nullptr);
	EXPECT_STREQ(Off.m_pCommand, "say /team0mode 1");

	const auto On = TeamAction(ETeamAction::TEAM0_MODE, CHARACTERFLAG_TEAM0_MODE);
	EXPECT_TRUE(On.m_Enabled);
	EXPECT_EQ(On.m_State, ETeamActionState::ON);
	EXPECT_STREQ(On.m_pCommand, "say /team0mode 0");
}

TEST(TClientIngameActions, TeamLockUsesOnlyItsOwnServerFlag)
{
	const auto Off = TeamAction(ETeamAction::LOCK, CHARACTERFLAG_TEAM0_MODE);
	EXPECT_EQ(Off.m_State, ETeamActionState::OFF);
	EXPECT_STREQ(Off.m_pCommand, "say /lock 1");

	const auto On = TeamAction(ETeamAction::LOCK, CHARACTERFLAG_LOCK_MODE);
	EXPECT_EQ(On.m_State, ETeamActionState::ON);
	EXPECT_STREQ(On.m_pCommand, "say /lock 0");
}

TEST(TClientIngameActions, IndependentFlagsCanBothBeEnabled)
{
	const int Flags = CHARACTERFLAG_LOCK_MODE | CHARACTERFLAG_TEAM0_MODE | CHARACTERFLAG_PRACTICE_MODE;
	EXPECT_EQ(TeamAction(ETeamAction::TEAM0_MODE, Flags).m_State, ETeamActionState::ON);
	EXPECT_EQ(TeamAction(ETeamAction::LOCK, Flags).m_State, ETeamActionState::ON);
}

TEST(TClientIngameActions, LegacySnapshotsAreUnknownNotDisabled)
{
	const int StaleFlags = CHARACTERFLAG_LOCK_MODE | CHARACTERFLAG_TEAM0_MODE;
	for(const auto Action : {ETeamAction::TEAM0_MODE, ETeamAction::LOCK})
	{
		const auto Unknown = TeamAction(Action, StaleFlags, false);
		EXPECT_TRUE(Unknown.m_Enabled);
		EXPECT_EQ(Unknown.m_State, ETeamActionState::UNKNOWN);
		EXPECT_STREQ(Unknown.m_pCommand, Action == ETeamAction::TEAM0_MODE ? "say /team0mode 1" : "say /lock 1");
	}
}

TEST(TClientIngameActions, DoesNotInventAcknowledgementAfterCommandSelection)
{
	const auto Before = TeamAction(ETeamAction::LOCK, 0);
	EXPECT_STREQ(Before.m_pCommand, "say /lock 1");
	const auto StillUnconfirmed = TeamAction(ETeamAction::LOCK, 0);
	EXPECT_EQ(StillUnconfirmed.m_State, ETeamActionState::OFF);
	EXPECT_STREQ(StillUnconfirmed.m_pCommand, "say /lock 1");
	EXPECT_EQ(TeamAction(ETeamAction::LOCK, CHARACTERFLAG_LOCK_MODE).m_State, ETeamActionState::ON);
}

TEST(TClientIngameActions, TeamSwitchReplacesThePreviousServerState)
{
	EXPECT_EQ(TeamAction(ETeamAction::LOCK, CHARACTERFLAG_LOCK_MODE, true, 2).m_State, ETeamActionState::ON);
	EXPECT_EQ(TeamAction(ETeamAction::LOCK, 0, true, 3).m_State, ETeamActionState::OFF);
	EXPECT_EQ(TeamAction(ETeamAction::LOCK, CHARACTERFLAG_LOCK_MODE, false, 3).m_State, ETeamActionState::UNKNOWN);
}

TEST(TClientIngameActions, LobbyAndInvalidTeamsNeverSendCommands)
{
	for(const int Team : {-1, 0, (int)MAX_CLIENTS, MAX_CLIENTS + 1})
	{
		for(const auto Action : {ETeamAction::TEAM0_MODE, ETeamAction::LOCK})
		{
			const auto Result = TeamAction(Action, CHARACTERFLAG_LOCK_MODE | CHARACTERFLAG_TEAM0_MODE, true, Team);
			EXPECT_FALSE(Result.m_Enabled);
			EXPECT_EQ(Result.m_State, ETeamActionState::UNKNOWN);
			EXPECT_EQ(Result.m_pCommand, nullptr);
		}
	}
	EXPECT_TRUE(TeamAction(ETeamAction::LOCK, 0, true, MAX_CLIENTS - 1).m_Enabled);
}

TEST(TClientIngameActions, SpectatorsMissingCharactersAndNonRaceServersAreDisabled)
{
	const bool aConditions[][3] = {{false, false, true}, {true, true, true}, {true, false, false}};
	for(const auto &Conditions : aConditions)
	{
		for(const auto Action : {ETeamAction::TEAM0_MODE, ETeamAction::LOCK})
		{
			const auto Result = TClientIngameActions::GetTeamActionState(Action, Conditions[0], Conditions[1], Conditions[2], true, 1, CHARACTERFLAG_LOCK_MODE | CHARACTERFLAG_TEAM0_MODE);
			EXPECT_FALSE(Result.m_Enabled);
			EXPECT_EQ(Result.m_State, ETeamActionState::UNKNOWN);
			EXPECT_EQ(Result.m_pCommand, nullptr);
		}
	}
}
