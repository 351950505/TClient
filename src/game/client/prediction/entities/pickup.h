/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#ifndef GAME_CLIENT_PREDICTION_ENTITIES_PICKUP_H
#define GAME_CLIENT_PREDICTION_ENTITIES_PICKUP_H

#include <game/client/prediction/entity.h>

class CPickupData;

class CPickup : public CEntity
{
public:
	static const int ms_CollisionExtraSize = 6;
	static constexpr int ms_PickupPhysicsRadius = 14;

	static void ApplyToCharacter(CGameWorld *pGameWorld, CCharacter *pChr, vec2 Pos, int Type, int Subtype, int Layer, int Number);

	void Tick() override;

	CPickup(CGameWorld *pGameWorld, int Id, const CPickupData *pPickup);
	void FillInfo(CNetObj_Pickup *pPickup);
	bool Match(CPickup *pPickup);
	bool InDDNetTile() const { return m_IsCoreActive; }

	int Type() const { return m_Type; }
	int Subtype() const { return m_Subtype; }
	int Flags() const { return m_Flags; }

private:
	int m_Type;
	int m_Subtype;
	int m_Flags;

	// DDRace

	void Move();
	vec2 m_Core;
	bool m_IsCoreActive;
};

#endif
