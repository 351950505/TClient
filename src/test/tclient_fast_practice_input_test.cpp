#include <game/client/components/tclient/fast_practice_helpers.h>

#include <generated/protocol.h>

#include <gtest/gtest.h>

TEST(TClientFastPracticeInput, ReleaseCountersPreserveProtocolSequence)
{
	for(int State = 0; State <= INPUT_STATE_MASK; ++State)
	{
		const int Released = TClientFastPractice::ReleasedButtonState(State);
		EXPECT_EQ(Released, (State + (State & 1)) & INPUT_STATE_MASK);
		EXPECT_EQ(Released & 1, 0);
		EXPECT_EQ(TClientFastPractice::ReleasedButtonState(Released), Released);
	}
}

TEST(TClientFastPracticeInput, NeutralInputReleasesAllActionsButKeepsAimAndFlags)
{
	CNetObj_PlayerInput Input{};
	Input.m_Direction = -1;
	Input.m_TargetX = 123;
	Input.m_TargetY = -456;
	Input.m_Jump = 1;
	Input.m_Hook = 1;
	Input.m_Fire = 5;
	Input.m_NextWeapon = INPUT_STATE_MASK;
	Input.m_PrevWeapon = 7;
	Input.m_WantedWeapon = 4;
	Input.m_PlayerFlags = PLAYERFLAG_PLAYING | PLAYERFLAG_CHATTING;
	TClientFastPractice::ReleaseInput(Input);
	EXPECT_EQ(Input.m_Direction, 0);
	EXPECT_EQ(Input.m_Jump, 0);
	EXPECT_EQ(Input.m_Hook, 0);
	EXPECT_EQ(Input.m_Fire, 6);
	EXPECT_EQ(Input.m_NextWeapon, 0);
	EXPECT_EQ(Input.m_PrevWeapon, 8);
	EXPECT_EQ(Input.m_WantedWeapon, 0);
	EXPECT_EQ(Input.m_TargetX, 123);
	EXPECT_EQ(Input.m_TargetY, -456);
	EXPECT_EQ(Input.m_PlayerFlags, PLAYERFLAG_PLAYING | PLAYERFLAG_CHATTING);
	TClientFastPractice::ReleaseInput(Input);
	EXPECT_EQ(Input.m_Fire, 6);
	EXPECT_EQ(Input.m_PrevWeapon, 8);
}

TEST(TClientFastPracticeInput, PracticeCommandsUseAnExactAllowlist)
{
	for(const char *pCommand : {"kill", "pause", "spec", "solo", "unsolo", "practice", "unpractice", "practicecmdlist", "r", "rescue", "back", "rescuemode", "tp", "teleport", "tpxy", "lasttp", "tc", "telecursor", "totele", "totelecp", "deep", "undeep", "livefreeze", "unlivefreeze", "shotgun", "grenade", "laser", "rifle", "unshotgun", "ungrenade", "unlaser", "unrifle", "weapons", "unweapons", "addweapon", "removeweapon", "jetpack", "unjetpack", "infjump", "uninfjump", "endless", "unendless", "setjumps", "invincible", "invisbl", "invinsbl", "collision", "hookcollision", "hitothers"})
		EXPECT_TRUE(TClientFastPractice::IsLocalCommand(pCommand)) << pCommand;
}

TEST(TClientFastPracticeInput, ServerCommandsAndSimilarNamesRemainServerCommands)
{
	for(const char *pCommand : {"", "lock", "team0mode", "team", "timeout", "solo_extra", "xsolo", "killall", "/solo", "solo 1", "practicecmdlistx", "say", "paused", "spectate"})
		EXPECT_FALSE(TClientFastPractice::IsLocalCommand(pCommand)) << pCommand;
}
