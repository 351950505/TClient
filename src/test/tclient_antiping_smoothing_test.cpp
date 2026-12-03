#include <game/client/antiping_smoothing.h>

#include <gtest/gtest.h>

TEST(AntiPingSmoothing, UsesClockTicksForShortCappedWindow)
{
	EXPECT_EQ(AntiPingSmoothing::WindowLength(10, 1000000000), 39812500);
	EXPECT_EQ(AntiPingSmoothing::WindowLength(800, 1000000000), 250000000);
	EXPECT_EQ(AntiPingSmoothing::WindowLength(0, 1000000000), 1);
}

TEST(AntiPingSmoothing, RecognizesCharacterTeleportsButNotHookOrWeaponTiles)
{
	for(int Tile : {TILE_TELEIN, TILE_TELEINEVIL, TILE_TELEOUT, TILE_TELECHECKIN, TILE_TELECHECKINEVIL, TILE_TELECHECKOUT})
		EXPECT_TRUE(AntiPingSmoothing::IsCharacterTeleportTile(Tile));
	for(int Tile : {TILE_AIR, TILE_TELEINHOOK, TILE_TELEINWEAPON, TILE_TELECHECK})
		EXPECT_FALSE(AntiPingSmoothing::IsCharacterTeleportTile(Tile));
}

TEST(AntiPingSmoothing, AllowsSmallContinuousCorrection)
{
	EXPECT_TRUE(AntiPingSmoothing::CanSmoothCorrection(true, true, true, true, true, 1, 12.0f, 8.0f));
}

TEST(AntiPingSmoothing, RejectsCharacterActivationChanges)
{
	EXPECT_FALSE(AntiPingSmoothing::CanSmoothCorrection(false, true, true, true, true, 1, 12.0f, 8.0f));
	EXPECT_FALSE(AntiPingSmoothing::CanSmoothCorrection(true, false, true, true, true, 1, 12.0f, 8.0f));
}

TEST(AntiPingSmoothing, RejectsFreezeHookAndTeleportCheckpointChanges)
{
	EXPECT_FALSE(AntiPingSmoothing::CanSmoothCorrection(true, true, false, true, true, 1, 12.0f, 8.0f));
	EXPECT_FALSE(AntiPingSmoothing::CanSmoothCorrection(true, true, true, false, true, 1, 12.0f, 8.0f));
	EXPECT_FALSE(AntiPingSmoothing::CanSmoothCorrection(true, true, true, true, false, 1, 12.0f, 8.0f));
}

TEST(AntiPingSmoothing, RejectsTileSizedCorrectionsAndSteps)
{
	EXPECT_FALSE(AntiPingSmoothing::CanSmoothCorrection(true, true, true, true, true, 1, 32.0f, 8.0f));
	EXPECT_FALSE(AntiPingSmoothing::CanSmoothCorrection(true, true, true, true, true, 1, 12.0f, 32.0f));
	EXPECT_TRUE(AntiPingSmoothing::CanSmoothCorrection(true, true, true, true, true, 1, 31.0f, 31.0f));
	EXPECT_FALSE(AntiPingSmoothing::CanSmoothCorrection(true, true, true, true, true, 1, 0.0f, 8.0f));
}

TEST(AntiPingSmoothing, RejectsInvalidSnapshotTickGaps)
{
	EXPECT_FALSE(AntiPingSmoothing::CanSmoothCorrection(true, true, true, true, true, 0, 12.0f, 8.0f));
	EXPECT_FALSE(AntiPingSmoothing::CanSmoothCorrection(true, true, true, true, true, 3, 12.0f, 8.0f));
}

TEST(AntiPingSmoothing, RequiresMatchingAuthoritativeFreezeState)
{
	EXPECT_TRUE(AntiPingSmoothing::HasStableFreezeState(true, true, 120, 120, true, true));
	EXPECT_FALSE(AntiPingSmoothing::HasStableFreezeState(false, false, 0, 0, false, false));
	EXPECT_FALSE(AntiPingSmoothing::HasStableFreezeState(true, true, -1, 120, true, true));
	EXPECT_FALSE(AntiPingSmoothing::HasStableFreezeState(true, true, 120, 121, true, true));
	EXPECT_FALSE(AntiPingSmoothing::HasStableFreezeState(true, true, 120, 120, false, true));
}

TEST(AntiPingSmoothing, RequiresMatchingAuthoritativeTeleportCheckpoint)
{
	EXPECT_TRUE(AntiPingSmoothing::HasStableTeleportCheckpoint(true, true, 2, 2));
	EXPECT_FALSE(AntiPingSmoothing::HasStableTeleportCheckpoint(false, false, -1, -1));
	EXPECT_FALSE(AntiPingSmoothing::HasStableTeleportCheckpoint(true, true, -1, -1));
	EXPECT_FALSE(AntiPingSmoothing::HasStableTeleportCheckpoint(true, false, 0, 0));
	EXPECT_FALSE(AntiPingSmoothing::HasStableTeleportCheckpoint(true, true, 2, 3));
}
