#include <game/client/prediction/world_copy.h>

#include <gtest/gtest.h>

TEST(TClientPredictionWorldCopy, CopiesOnlyForActiveConsumers)
{
	const int aFastInputTicks[] = {0, 1, 2, 5};
	const bool aAntiPingImproved[] = {false, true};
	for(int FastInputTicks : aFastInputTicks)
	{
		for(bool AntiPingImproved : aAntiPingImproved)
		{
			const bool Expected = FastInputTicks > 0 || AntiPingImproved;
			EXPECT_EQ(TClientPrediction::ShouldCopyRegularPredictedWorld(FastInputTicks, AntiPingImproved), Expected);
		}
	}
}
