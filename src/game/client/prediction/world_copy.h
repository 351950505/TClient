/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#ifndef GAME_CLIENT_PREDICTION_WORLD_COPY_H
#define GAME_CLIENT_PREDICTION_WORLD_COPY_H

namespace TClientPrediction
{
inline bool ShouldCopyRegularPredictedWorld(int FastInputTicks, bool AntiPingImproved)
{
	return FastInputTicks > 0 || AntiPingImproved;
}
}

#endif
