#ifndef GAME_CLIENT_COMPONENTS_TCLIENT_HOOK_TUNING_H
#define GAME_CLIENT_COMPONENTS_TCLIENT_HOOK_TUNING_H

#include <optional>

namespace tclient_hook_tuning
{
	inline std::optional<int> PredictedCoreClientId(int TargetClientId, bool TargetIsPredicted, int LocalClientId, int ClientCount)
	{
		if(ClientCount <= 0)
			return std::nullopt;

		const int ClientId = TargetIsPredicted ? TargetClientId : LocalClientId;
		if(ClientId < 0 || ClientId >= ClientCount)
			return std::nullopt;

		return ClientId;
	}
}

#endif
