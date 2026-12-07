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

inline int CountPageMatches(int Page, const char *pQuery, FTranslate pTranslate, int *pBestSubTab = nullptr, bool Sixup = false, const SEntry **ppBestEntry = nullptr)
{
	if(ppBestEntry)
		*ppBestEntry = nullptr;
	int Count = 0;
	int BestSubTab = -1;
	int BestRank = 0;
	const EProtocol Protocol = Sixup ? EProtocol::SIXUP : EProtocol::LEGACY;
	for(const SEntry &Entry : ENTRIES)
	{
		if(Entry.m_Page != Page || (Entry.m_Protocol != EProtocol::ANY && Entry.m_Protocol != Protocol))
			continue;
		const char *pLabel = pTranslate(Entry.m_pKey, Entry.m_pContext);
		if(TextMatches(pQuery, pLabel) || TextMatches(pQuery, Entry.m_pKey))
		{
			++Count;
			const int Rank = str_utf8_comp_nocase(pLabel, pQuery) == 0 || str_utf8_comp_nocase(Entry.m_pKey, pQuery) == 0 ? 2 : 1;
			if(Rank > BestRank || (Rank == BestRank && BestSubTab == -1 && Entry.m_SubTab >= 0))
			{
				BestSubTab = Entry.m_SubTab;
				BestRank = Rank;
				if(ppBestEntry)
					*ppBestEntry = &Entry;
			}
		}
	}
	if(pBestSubTab)
		*pBestSubTab = BestSubTab;
	return Count;
}

struct SReveal
{
	const SEntry *m_pEntry = nullptr;
	float m_Started = 0.0f;
	float m_HighlightStarted = -1.0f;
	bool m_ScrollRequested = false;

	void Cancel() { *this = SReveal{}; }
	void Start(const SEntry *pEntry, float Now)
	{
		Cancel();
		m_pEntry = pEntry;
		m_Started = Now;
	}
	bool Active(float Now)
	{
		if(m_pEntry && Now >= (m_HighlightStarted < 0.0f ? m_Started + 1.0f : m_HighlightStarted + 1.06f))
			Cancel();
		return m_pEntry != nullptr;
	}
	bool Matches(const char *pText, FTranslate pTranslate) const
	{
		if(!m_pEntry)
			return false;
		const char *pLabel = pTranslate(m_pEntry->m_pKey, m_pEntry->m_pContext);
		const int Length = str_length(pLabel);
		// Also accept labels formatted as "Name:" or "V-Sync (warning)".
		return Length > 0 && str_comp_num(pText, pLabel, Length) == 0 &&
		       (pText[Length] == '\0' || pText[Length] == ':' || pText[Length] == ' ' || pText[Length] == '(');
	}
	bool Observe(bool Visible, bool CanScroll, float Now)
	{
		if(!Active(Now) || m_HighlightStarted >= 0.0f)
			return false;
		if(Visible)
			m_HighlightStarted = Now;
		else if(CanScroll && !m_ScrollRequested)
		{
			m_ScrollRequested = true;
			return true;
		}
		return false;
	}
};
}

#endif
