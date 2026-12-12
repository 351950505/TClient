#ifndef GAME_CLIENT_COMPONENTS_TCLIENT_PLAYER_DISPLAY_PRIVACY_H
#define GAME_CLIENT_COMPONENTS_TCLIENT_PLAYER_DISPLAY_PRIVACY_H

#include <engine/shared/protocol.h>

namespace TcPlayerDisplayPrivacy
{
	struct SSettings
	{
		bool m_HideNonFriendNames = false;
		bool m_HideNonFriendSkins = false;
		bool m_BlockEnemies = false;
	};

	struct SPlayer
	{
		int m_ClientId = -1;
		bool m_Local = false;
		bool m_Friend = false;
		bool m_Enemy = false;
	};

	struct SDecisions
	{
		bool m_HideIdentity = false;
		bool m_HideSkin = false;
		bool m_BlockChat = false;
	};

	inline SDecisions Resolve(const SSettings &Settings, const SPlayer &Player)
	{
		if(Player.m_ClientId < 0 || Player.m_ClientId >= MAX_CLIENTS || Player.m_Local)
			return {};

		// 敌对屏蔽优先于好友豁免；隐私设置仅隐藏非好友。
		const bool EnemyBlocked = Settings.m_BlockEnemies && Player.m_Enemy;
		const bool FriendVisible = Player.m_Friend && !EnemyBlocked;
		return {
			EnemyBlocked || (Settings.m_HideNonFriendNames && !FriendVisible),
			EnemyBlocked || (Settings.m_HideNonFriendSkins && !FriendVisible),
			EnemyBlocked};
	}
}

#endif
