#ifndef GAME_CLIENT_COMPONENTS_TCLIENT_SETTINGS_SEARCH_H
#define GAME_CLIENT_COMPONENTS_TCLIENT_SETTINGS_SEARCH_H

#include <base/str.h>

#include <game/client/components/tclient/settings_search_index.h>

namespace TClientSettingsSearch
{
using FTranslate = const char *(*)(const char *pKey, const char *pContext);

inline bool TextMatches(const char *pQuery, const char *pText)
{
	return pQuery[0] != '\0' && str_utf8_find_nocase(pText, pQuery) != nullptr;
}

inline int CountPageMatches(int Page, const char *pQuery, FTranslate pTranslate, int *pBestSubTab = nullptr, bool Sixup = false)
{
	int Count = 0;
	int BestSubTab = -1;
	int BestRank = 0;
	const EProtocol Protocol = Sixup ? EProtocol::SIXUP : EProtocol::LEGACY;
	for(const SEntry &Entry : ENTRIES)
	{
		if(Entry.m_Page != Page || (Entry.m_Protocol != EProtocol::ANY && Entry.m_Protocol != Protocol))
			continue;
		const char *pLabel = pTranslate(Entry.m_pKey, Entry.m_pContext);
		if(TextMatches(pQuery, pLabel))
		{
			++Count;
			const int Rank = str_utf8_comp_nocase(pLabel, pQuery) == 0 ? 2 : 1;
			if(Rank > BestRank || (Rank == BestRank && BestSubTab == -1 && Entry.m_SubTab >= 0))
			{
				BestSubTab = Entry.m_SubTab;
				BestRank = Rank;
			}
		}
	}
	if(pBestSubTab)
		*pBestSubTab = BestSubTab;
	return Count;
}
}

#endif
