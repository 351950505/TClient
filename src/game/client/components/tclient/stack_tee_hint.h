#ifndef GAME_CLIENT_COMPONENTS_TCLIENT_STACK_TEE_HINT_H
#define GAME_CLIENT_COMPONENTS_TCLIENT_STACK_TEE_HINT_H

#include "me_binds.h"

#include <base/vmath.h>

#include <game/mapitems.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <vector>

namespace tclient_stack_tee
{
	inline constexpr const char *BIND_COMMAND = tclient_me_binds::STACK_TEE_HINT;
	inline constexpr float TILE_SIZE = 32.0f;
	inline constexpr float NEARBY_MAX_X_TILES = 1.0f;
	inline constexpr float NEARBY_MAX_X_WORLD = NEARBY_MAX_X_TILES * TILE_SIZE;
	inline constexpr int MAX_DISPLAY_TARGETS = 2;

	struct SStackTeeTarget
	{
		int m_ClientId = -1;
		int m_WorldX = 0;
		int m_DeltaWorldX = 0;
		float m_PosX = 0.0f;
		float m_PosY = 0.0f;
		float m_TileX = 0.0f;
		float m_DeltaXWorld = 0.0f;
		float m_DeltaXTiles = 0.0f;
		bool m_Aligned = false;
	};

	class CStackTeeCollisionState
	{
	public:
		CStackTeeCollisionState(bool Super, bool Solo, bool CollisionDisabled) :
			m_Super(Super),
			m_Solo(Solo),
			m_CollisionDisabled(CollisionDisabled)
		{
		}

		bool m_Super;
		bool m_Solo;
		bool m_CollisionDisabled;
	};

	class CStackTeeHintCharacter
	{
	public:
		CStackTeeHintCharacter(bool Active, bool Frozen, int ClientId, int X, float Y) :
			m_Active(Active),
			m_Frozen(Frozen),
			m_ClientId(ClientId),
			m_X(X),
			m_Y(Y)
		{
		}

		bool m_Active;
		bool m_Frozen;
		int m_ClientId;
		int m_X;
		float m_Y;
	};

	inline bool CanPlayersCollide(bool TeamCanCollide, bool PlayerCollisionEnabled, const CStackTeeCollisionState &Local, const CStackTeeCollisionState &Other)
	{
		if(!TeamCanCollide)
			return false;

		const bool Super = Local.m_Super || Other.m_Super;
		if(!Super && (Local.m_Solo || Other.m_Solo))
			return false;

		return Super || (PlayerCollisionEnabled && !Local.m_CollisionDisabled && !Other.m_CollisionDisabled);
	}

	inline bool TileStopsDrop(int Tile)
	{
		return Tile == TILE_DEATH;
	}

	template<typename FIsSpeedup>
	bool HasSpeedupAtIndex(int MapIndex, FIsSpeedup IsSpeedup)
	{
		return MapIndex >= 0 && IsSpeedup(MapIndex);
	}

	inline bool DropPathClearOfTee(vec2 Start, vec2 End, vec2 Other, float CollisionRadius)
	{
		if(!std::isfinite(Start.x) || !std::isfinite(Start.y) || !std::isfinite(End.x) || !std::isfinite(End.y) ||
			!std::isfinite(Other.x) || !std::isfinite(Other.y) || CollisionRadius < 0.0f)
			return false;
		if(End.y <= Start.y)
			return true;

		const float ClosestY = std::clamp(Other.y, Start.y, End.y);
		const float DeltaX = Other.x - Start.x;
		const float DeltaY = Other.y - ClosestY;
		return DeltaX * DeltaX + DeltaY * DeltaY >= CollisionRadius * CollisionRadius;
	}

	template<typename FCanMoveDown>
	bool ClearDropPath(vec2 Start, vec2 End, FCanMoveDown CanMoveDown)
	{
		if(!std::isfinite(Start.x) || !std::isfinite(Start.y) || !std::isfinite(End.x) || !std::isfinite(End.y))
			return false;
		if(End.y <= Start.y)
			return true;

		constexpr float SampleStep = 8.0f;
		const int Steps = std::max(1, (int)std::ceil((End.y - Start.y) / SampleStep));
		for(int Step = 0; Step <= Steps; ++Step)
		{
			const float Fraction = (float)Step / Steps;
			const vec2 Point(Start.x, Start.y + (End.y - Start.y) * Fraction);
			if(!CanMoveDown(Point))
				return false;
		}
		return true;
	}

	inline bool IsWithinNearbyXRange(float LocalPosX, float TargetPosX, float MaxDistanceTiles = NEARBY_MAX_X_TILES)
	{
		if(!std::isfinite(LocalPosX) || !std::isfinite(TargetPosX) || !std::isfinite(MaxDistanceTiles) || MaxDistanceTiles < 0.0f)
			return false;
		return std::fabs(TargetPosX - LocalPosX) <= MaxDistanceTiles * TILE_SIZE + 1e-4f;
	}

	inline float WorldXToHudTileX(float WorldX)
	{
		if(!std::isfinite(WorldX))
			return 0.0f;
		return std::round((WorldX / TILE_SIZE) * 100.0f) / 100.0f;
	}

	inline float WorldDeltaXToHudTileOffset(int LocalWorldX, int TargetWorldX)
	{
		const int DeltaWorldX = TargetWorldX - LocalWorldX;
		if(DeltaWorldX == 0)
			return 0.0f;
		const float RawTiles = (float)DeltaWorldX / TILE_SIZE;
		const float Rounded = std::round(std::fabs(RawTiles) * 100.0f) / 100.0f;
		const float NonZeroMag = std::max(0.01f, Rounded);
		return DeltaWorldX < 0 ? -NonZeroMag : NonZeroMag;
	}

	template<typename FClearDropPath>
	bool ShouldShow(bool Enabled, const CStackTeeHintCharacter &Local, const CStackTeeHintCharacter &Target, FClearDropPath ClearDropPath)
	{
		if(!Enabled || !Local.m_Active || Local.m_Frozen || !Target.m_Active || !Target.m_Frozen ||
			Local.m_ClientId < 0 || Local.m_ClientId == Target.m_ClientId ||
			Local.m_X != Target.m_X || Local.m_Y >= Target.m_Y)
			return false;

		return ClearDropPath();
	}

	template<typename FClearDropPath>
	bool IsCandidateStackable(bool Enabled, const CStackTeeHintCharacter &Local, const CStackTeeHintCharacter &Target, float LocalPosX, float TargetPosX, FClearDropPath ClearDropPath, float MaxDistanceTiles = NEARBY_MAX_X_TILES)
	{
		if(!Enabled || !Local.m_Active || Local.m_Frozen || !Target.m_Active || !Target.m_Frozen ||
			Local.m_ClientId < 0 || Local.m_ClientId == Target.m_ClientId ||
			Local.m_Y >= Target.m_Y || !IsWithinNearbyXRange(LocalPosX, TargetPosX, MaxDistanceTiles))
			return false;

		return ClearDropPath();
	}

	inline bool TargetSortBefore(const SStackTeeTarget &A, const SStackTeeTarget &B)
	{
		if(A.m_Aligned != B.m_Aligned)
			return A.m_Aligned;
		const float DistA = std::fabs(A.m_DeltaXWorld);
		const float DistB = std::fabs(B.m_DeltaXWorld);
		if(std::fabs(DistA - DistB) > 1e-3f)
			return DistA < DistB;
		if(std::fabs(A.m_PosY - B.m_PosY) > 1e-3f)
			return A.m_PosY < B.m_PosY;
		return A.m_ClientId < B.m_ClientId;
	}

	inline void SortTargets(std::vector<SStackTeeTarget> &vTargets)
	{
		std::sort(vTargets.begin(), vTargets.end(), TargetSortBefore);
	}
}

#endif
