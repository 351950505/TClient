#ifndef GAME_CLIENT_ANTIPING_SMOOTHING_H
#define GAME_CLIENT_ANTIPING_SMOOTHING_H

#include <game/mapitems.h>

#include <algorithm>
#include <cstdint>

namespace AntiPingSmoothing
{
	constexpr float TILE_SIZE = 32.0f;

	inline int64_t WindowLength(int PredictionMs, int64_t Frequency)
	{
		const int Ms = std::clamp(PredictionMs, 0, 800);
		const double Pace = 4.0 - 1.5 * Ms / 800.0;
		return std::max<int64_t>(1, static_cast<int64_t>(std::min(250.0, Ms * Pace) * Frequency / 1000.0));
	}

	inline bool IsCharacterTeleportTile(int Tile)
	{
		return Tile == TILE_TELEIN || Tile == TILE_TELEINEVIL || Tile == TILE_TELEOUT ||
		       Tile == TILE_TELECHECKIN || Tile == TILE_TELECHECKINEVIL || Tile == TILE_TELECHECKOUT;
	}

	inline bool HasStableFreezeState(bool HasCurrent, bool HasPrevious, int FreezeEnd, int PreviousFreezeEnd, bool MovementDisabled, bool PreviouslyDisabled)
	{
		return HasCurrent && HasPrevious && FreezeEnd == PreviousFreezeEnd && MovementDisabled == PreviouslyDisabled;
	}

	inline bool HasStableTeleportCheckpoint(bool HasCurrent, bool HasPrevious, int Checkpoint, int PreviousCheckpoint)
	{
		return HasCurrent && HasPrevious && Checkpoint >= 0 && Checkpoint == PreviousCheckpoint;
	}

	inline bool CanSmoothCorrection(bool Active, bool WasActive, bool FreezeStateStable, bool HookStateStable,
		bool TeleportCheckpointStable, int SnapshotTickGap, float CorrectionDistance, float SnapshotStep)
	{
		return Active && WasActive && FreezeStateStable && HookStateStable && TeleportCheckpointStable &&
		       SnapshotTickGap >= 1 && SnapshotTickGap <= 2 &&
		       CorrectionDistance > 0.0f && CorrectionDistance < TILE_SIZE &&
		       SnapshotStep >= 0.0f && SnapshotStep < TILE_SIZE;
	}
}

#endif
