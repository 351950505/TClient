#include <game/client/components/tclient/hook_tuning.h>

#include <gtest/gtest.h>

TEST(ClientHookTuning, UnpredictedTargetHasNoFallbackWhenLocalClientIsMissing)
{
	EXPECT_FALSE(tclient_hook_tuning::PredictedCoreClientId(12, false, -1, 64).has_value());
}

TEST(ClientHookTuning, UsesPredictedTargetWithoutRequiringLocalClient)
{
	EXPECT_EQ(tclient_hook_tuning::PredictedCoreClientId(12, true, -1, 64), 12);
}

TEST(ClientHookTuning, UsesValidLocalClientForUnpredictedTarget)
{
	EXPECT_EQ(tclient_hook_tuning::PredictedCoreClientId(12, false, 4, 64), 4);
}

TEST(ClientHookTuning, RejectsOutOfRangeClientIds)
{
	EXPECT_FALSE(tclient_hook_tuning::PredictedCoreClientId(64, true, 4, 64).has_value());
	EXPECT_FALSE(tclient_hook_tuning::PredictedCoreClientId(12, false, 64, 64).has_value());
}
