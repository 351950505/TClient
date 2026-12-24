/* Copyright © 2026 BestProject Team */
// TClient input-isolation and local-command seams, adapted from Fast Practice.
#ifndef GAME_CLIENT_COMPONENTS_TCLIENT_FAST_PRACTICE_HELPERS_H
#define GAME_CLIENT_COMPONENTS_TCLIENT_FAST_PRACTICE_HELPERS_H

#include <generated/protocol.h>

#include <string_view>

namespace TClientFastPractice
{
inline int ReleasedButtonState(int State)
{
	State &= INPUT_STATE_MASK;
	return (State + (State & 1)) & INPUT_STATE_MASK;
}

inline void ReleaseInput(CNetObj_PlayerInput &Input)
{
	Input.m_Direction = 0;
	Input.m_Jump = 0;
	Input.m_Hook = 0;
	Input.m_Fire = ReleasedButtonState(Input.m_Fire);
	Input.m_NextWeapon = ReleasedButtonState(Input.m_NextWeapon);
	Input.m_PrevWeapon = ReleasedButtonState(Input.m_PrevWeapon);
	Input.m_WantedWeapon = 0;
	if(Input.m_TargetX == 0 && Input.m_TargetY == 0)
		Input.m_TargetX = 1;
}

// Classify before looking up a practice character or parsing arguments. Only
// these commands belong to practice; unknown commands must reach the server.
inline bool IsLocalCommand(std::string_view Command)
{
	static constexpr std::string_view s_aCommands[] = {
		"practice", "unpractice", "practicecmdlist", "kill", "pause", "spec",
		"r", "rescue", "rescuemode", "back", "lasttp",
		"tp", "teleport", "tc", "telecursor", "tpxy", "totele", "totelecp",
		"solo", "unsolo", "deep", "undeep", "livefreeze", "unlivefreeze", "ninja", "unninja",
		"shotgun", "grenade", "laser", "rifle", "unshotgun", "ungrenade", "unlaser", "unrifle",
		"weapons", "unweapons", "addweapon", "removeweapon",
		"jetpack", "unjetpack", "infjump", "uninfjump", "endless", "unendless", "setjumps",
		"invincible", "invisbl", "invinsbl", "collision", "hookcollision", "hitothers"};
	for(const std::string_view Name : s_aCommands)
		if(Name == Command)
			return true;
	return false;
}
} // namespace TClientFastPractice

#endif
