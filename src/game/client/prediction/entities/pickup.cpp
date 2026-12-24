/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "pickup.h"

#include "character.h"

#include <generated/protocol.h>

#include <game/client/pickup_data.h>
#include <game/collision.h>
#include <game/mapitems.h>

static constexpr int PICKUP_PHYSICS_RADIUS = 14;

void CPickup::ApplyToCharacter(CGameWorld *pGameWorld, CCharacter *pChr, vec2 Pos, int Type, int Subtype, int Layer, int Number)
{
	if(!pGameWorld || !pChr)
		return;
	if(pGameWorld->m_WorldConfig.m_IsVanilla && distance(Pos, pChr->m_Pos) >= (ms_PickupPhysicsRadius + ms_CollisionExtraSize) * 2) // pickup distance is shorter on vanilla due to using ClosestEntity
		return;
	if(Layer == LAYER_SWITCH && Number > 0 && Number < (int)pGameWorld->Switchers().size() && !pGameWorld->Switchers()[Number].m_aStatus[pChr->Team()])
		return;

	bool CreateSound = false;
	// player picked us up, is someone was hooking us, let them go
	switch(Type)
	{
	case POWERUP_FREEZE:
		if(!pGameWorld->m_WorldConfig.m_PredictDDRace)
			return;
		if(pChr->Freeze())
			pGameWorld->CreatePredictedSound(Pos, SOUND_PICKUP_HEALTH, pChr->GetCid());
		break;

	case POWERUP_ARMOR:
		if(!pGameWorld->m_WorldConfig.m_IsDDRace || !pGameWorld->m_WorldConfig.m_PredictDDRace)
			return;
		if(pChr->IsSuper())
			return;
		for(int j = WEAPON_SHOTGUN; j < NUM_WEAPONS; j++)
		{
			if(pChr->GetWeaponGot(j))
			{
				pChr->SetWeaponGot(j, false);
				pChr->SetWeaponAmmo(j, 0);
				CreateSound = true;
			}
		}
		pChr->SetNinjaActivationDir(vec2(0, 0));
		pChr->SetNinjaActivationTick(-500);
		pChr->SetNinjaCurrentMoveTime(0);
		if(CreateSound)
		{
			pChr->SetLastWeapon(WEAPON_GUN);
			pGameWorld->CreatePredictedSound(Pos, SOUND_PICKUP_ARMOR, pChr->GetCid());
		}
		if(pChr->GetActiveWeapon() >= WEAPON_SHOTGUN)
			pChr->SetActiveWeapon(WEAPON_HAMMER);
		break;

	case POWERUP_ARMOR_SHOTGUN:
		if(!pGameWorld->m_WorldConfig.m_IsDDRace || !pGameWorld->m_WorldConfig.m_PredictDDRace)
			return;
		if(pChr->Team() == pChr->TeamsCore()->TeamSuper())
			return;
		if(pChr->GetWeaponGot(WEAPON_SHOTGUN))
		{
			pChr->SetWeaponGot(WEAPON_SHOTGUN, false);
			pChr->SetWeaponAmmo(WEAPON_SHOTGUN, 0);
			pChr->SetLastWeapon(WEAPON_GUN);
			pGameWorld->CreatePredictedSound(Pos, SOUND_PICKUP_ARMOR, pChr->GetCid());
		}
		if(pChr->GetActiveWeapon() == WEAPON_SHOTGUN)
			pChr->SetActiveWeapon(WEAPON_HAMMER);
		break;

	case POWERUP_ARMOR_GRENADE:
		if(!pGameWorld->m_WorldConfig.m_IsDDRace || !pGameWorld->m_WorldConfig.m_PredictDDRace)
			return;
		if(pChr->Team() == pChr->TeamsCore()->TeamSuper())
			return;
		if(pChr->GetWeaponGot(WEAPON_GRENADE))
		{
			pChr->SetWeaponGot(WEAPON_GRENADE, false);
			pChr->SetWeaponAmmo(WEAPON_GRENADE, 0);
			pChr->SetLastWeapon(WEAPON_GUN);
			pGameWorld->CreatePredictedSound(Pos, SOUND_PICKUP_ARMOR, pChr->GetCid());
		}
		if(pChr->GetActiveWeapon() == WEAPON_GRENADE)
			pChr->SetActiveWeapon(WEAPON_HAMMER);
		break;

	case POWERUP_ARMOR_NINJA:
		if(!pGameWorld->m_WorldConfig.m_IsDDRace || !pGameWorld->m_WorldConfig.m_PredictDDRace)
			return;
		if(pChr->Team() == pChr->TeamsCore()->TeamSuper())
			return;
		pChr->SetNinjaActivationDir(vec2(0, 0));
		pChr->SetNinjaActivationTick(-500);
		pChr->SetNinjaCurrentMoveTime(0);
		break;

	case POWERUP_ARMOR_LASER:
		if(!pGameWorld->m_WorldConfig.m_IsDDRace || !pGameWorld->m_WorldConfig.m_PredictDDRace)
			return;
		if(pChr->Team() == pChr->TeamsCore()->TeamSuper())
			return;
		if(pChr->GetWeaponGot(WEAPON_LASER))
		{
			pChr->SetWeaponGot(WEAPON_LASER, false);
			pChr->SetWeaponAmmo(WEAPON_LASER, 0);
			pChr->SetLastWeapon(WEAPON_GUN);
			pGameWorld->CreatePredictedSound(Pos, SOUND_PICKUP_ARMOR, pChr->GetCid());
		}
		if(pChr->GetActiveWeapon() == WEAPON_LASER)
			pChr->SetActiveWeapon(WEAPON_HAMMER);
		break;

	case POWERUP_WEAPON:
		if(Subtype >= 0 && Subtype < NUM_WEAPONS && (!pChr->GetWeaponGot(Subtype) || pChr->GetWeaponAmmo(Subtype) != -1))
		{
			pChr->GiveWeapon(Subtype);

			if(pGameWorld->m_WorldConfig.m_IsDDRace && pGameWorld->m_WorldConfig.m_PredictDDRace)
			{
				if(Subtype == WEAPON_GRENADE)
					pGameWorld->CreatePredictedSound(Pos, SOUND_PICKUP_GRENADE, pChr->GetCid());
				else if(Subtype == WEAPON_SHOTGUN)
					pGameWorld->CreatePredictedSound(Pos, SOUND_PICKUP_SHOTGUN, pChr->GetCid());
				else if(Subtype == WEAPON_LASER)
					pGameWorld->CreatePredictedSound(Pos, SOUND_PICKUP_SHOTGUN, pChr->GetCid());
			}
		}
		break;

	case POWERUP_NINJA:
	{
		// activate ninja on target player
		pChr->GiveNinja();
		break;
	}

	default:
		break;
	};
}

void CPickup::Tick()
{
	Move();
	// Check if a player intersected us
	CEntity *apEnts[MAX_CLIENTS];
	int Num = GameWorld()->FindEntities(m_Pos, GetProximityRadius() + ms_CollisionExtraSize, apEnts, MAX_CLIENTS, CGameWorld::ENTTYPE_CHARACTER);
	for(int i = 0; i < Num; ++i)
	{
		auto *pChr = static_cast<CCharacter *>(apEnts[i]);
		if(pChr)
			ApplyToCharacter(GameWorld(), pChr, m_Pos, m_Type, m_Subtype, m_Layer, m_Number);
	}
}

void CPickup::Move()
{
	if(GameWorld()->GameTick() % (int)(GameWorld()->GameTickSpeed() * 0.15f) == 0)
	{
		if(Collision()->MoverSpeed(m_Pos.x, m_Pos.y, &m_Core))
		{
			m_IsCoreActive = true;
		}
		m_Pos += m_Core;
	}
}

CPickup::CPickup(CGameWorld *pGameWorld, int Id, const CPickupData *pPickup) :
	CEntity(pGameWorld, CGameWorld::ENTTYPE_PICKUP, vec2(0, 0), PICKUP_PHYSICS_RADIUS)
{
	m_Pos = pPickup->m_Pos;
	m_Type = pPickup->m_Type;
	m_Subtype = pPickup->m_Subtype;
	m_Core = vec2(0.f, 0.f);
	m_IsCoreActive = false;
	m_Id = Id;
	m_Number = pPickup->m_SwitchNumber;
	m_Layer = m_Number > 0 ? LAYER_SWITCH : LAYER_GAME;
	m_Flags = pPickup->m_Flags;
}

void CPickup::FillInfo(CNetObj_Pickup *pPickup)
{
	pPickup->m_X = (int)m_Pos.x;
	pPickup->m_Y = (int)m_Pos.y;
	pPickup->m_Type = m_Type;
	pPickup->m_Subtype = m_Subtype;
}

bool CPickup::Match(CPickup *pPickup)
{
	if(pPickup->m_Type != m_Type || pPickup->m_Subtype != m_Subtype)
		return false;
	if(distance(pPickup->m_Pos, m_Pos) > 2.0f)
		return false;
	return true;
}
