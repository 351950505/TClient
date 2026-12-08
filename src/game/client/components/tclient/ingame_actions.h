#ifndef GAME_CLIENT_COMPONENTS_TCLIENT_INGAME_ACTIONS_H
#define GAME_CLIENT_COMPONENTS_TCLIENT_INGAME_ACTIONS_H

#include <generated/protocol.h>
#include <game/teamscore.h>

namespace TClientIngameActions
{
enum class ETeamAction
{
	TEAM0_MODE,
	LOCK,
};

enum class ETeamActionState
{
	UNKNOWN,
	OFF,
	ON,
};

class STeamActionState
{
public:
	bool m_Enabled;
	ETeamActionState m_State;
	const char *m_pCommand;
};

inline STeamActionState GetTeamActionState(ETeamAction Action, bool IsDDRace, bool Spectating, bool HasLocalCharacter, bool HasExtendedDisplayInfo, int DDTeam, int CharacterFlags)
{
	if(!IsDDRace || Spectating || !HasLocalCharacter || DDTeam <= 0 || DDTeam >= TEAM_SUPER)
		return {false, ETeamActionState::UNKNOWN, nullptr};

	const int Flag = Action == ETeamAction::TEAM0_MODE ? CHARACTERFLAG_TEAM0_MODE : CHARACTERFLAG_LOCK_MODE;
	const ETeamActionState State = !HasExtendedDisplayInfo ? ETeamActionState::UNKNOWN :
		(CharacterFlags & Flag) != 0 ? ETeamActionState::ON : ETeamActionState::OFF;
	// Unknown is an explicit enable request, never a blind toggle. Only a later
	// server snapshot may change the displayed state.
	const bool Enable = State != ETeamActionState::ON;
	const char *pCommand = Action == ETeamAction::TEAM0_MODE ?
		(Enable ? "say /team0mode 1" : "say /team0mode 0") :
		(Enable ? "say /lock 1" : "say /lock 0");
	return {true, State, pCommand};
}
}

#endif // GAME_CLIENT_COMPONENTS_TCLIENT_INGAME_ACTIONS_H
