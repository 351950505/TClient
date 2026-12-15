#ifndef GAME_CLIENT_COMPONENTS_TCLIENT_BROWSER_FILTER_PRESETS_H
#define GAME_CLIENT_COMPONENTS_TCLIENT_BROWSER_FILTER_PRESETS_H

#include <base/io.h>
#include <base/str.h>

#include <engine/friends.h>
#include <engine/serverbrowser.h>
#include <engine/shared/json.h>
#include <engine/shared/jsonwriter.h>
#include <engine/storage.h>

#include <algorithm>
#include <string>
#include <vector>

namespace TClientBrowserFilters
{
	inline constexpr const char *PRESETS_FILENAME = "tclient_browser_filters.json";
	inline constexpr int MAX_PRESETS = 24;

		// 规范 §5.16 / §7.2（2026-12-09 方案 A 紧凑桌面密度，一屏约 13–14 条服务器）统一尺寸常数
		inline constexpr float SERVER_LIST_HEADER_HEIGHT_CSS = 28.0f;
		inline constexpr float SERVER_LIST_ROW_HEIGHT_CSS = 24.0f;
		inline constexpr float SERVER_LIST_ROW_GAP_CSS = 2.0f;
		inline constexpr float SERVER_LIST_ROW_ROUNDING_CSS = 7.0f;
		inline constexpr float SERVER_LIST_NAME_FONT_CSS = 11.5f;
		inline constexpr float SERVER_LIST_CELL_FONT_CSS = 11.0f;
		inline constexpr float SERVER_LIST_BADGE_FONT_CSS = 10.5f;
		inline constexpr float SERVER_LIST_BADGE_HEIGHT_CSS = 17.0f;
		inline constexpr float SERVER_LIST_ICON_FONT_CSS = 11.5f;
		inline constexpr float SERVER_LIST_COMMUNITY_ICON_CSS = 15.0f;
		inline constexpr float INSPECTOR_PANEL_WIDTH_CSS = 264.0f;
		inline constexpr float INSPECTOR_PANEL_MAX_RATIO = 0.28f;

	enum ESortMode
	{
		SORT_KEEP = 0,
		SORT_PING_ASC = 1,
		SORT_PLAYERS_DESC = 2,
		SORT_FRIENDS_DESC = 3,
		SORT_NAME_ASC = 4,
		NUM_SORT_MODES,
	};

	enum ERegionFilter
	{
		REGION_ALL = 0,
		REGION_CHINA = 1,
		REGION_ASIA = 2,
		REGION_EUROPE = 3,
		REGION_NORTH_AMERICA = 4,
		REGION_SOUTH_AMERICA = 5,
		REGION_AUSTRALIA = 6,
		REGION_AFRICA = 7,
		NUM_REGIONS,
	};

	struct SFilterPreset
	{
		char m_aId[64] = {};
		char m_aName[64] = {};
		char m_aInclude[128] = {};
		char m_aExclude[128] = {};
		char m_aGametype[64] = {};
		bool m_GametypeStrict = false;
		int m_MaxPing = 0; // 0 = 不限
		int m_MinPlayers = 0; // 0 = 不限
		int m_Region = REGION_ALL;
		bool m_HideEmpty = false;
		bool m_NotFull = false;
		bool m_NoPassword = false;
		bool m_NoLogin = false;
		bool m_FriendsOnly = false;
		bool m_UnfinishedOnly = false;
		int m_SortMode = SORT_KEEP;
	};

		namespace Detail
		{
			inline void TrimToken(const char *pSrc, char *pDst, int DstSize)
			{
				if(!pDst || DstSize <= 0)
					return;
				if(!pSrc)
				{
					pDst[0] = '\0';
					return;
				}
				str_copy(pDst, str_utf8_skip_whitespaces(pSrc), DstSize);
				str_utf8_trim_right(pDst);
			}

			inline void JsonReadTrimmedString(const json_value *pObj, const char *pKey, char *pDst, int DstSize)
			{
				if(!pDst || DstSize <= 0)
					return;
				pDst[0] = '\0';
				const json_value *pVal = json_object_get(pObj, pKey);
				if(pVal && pVal->type == json_string)
					TrimToken(json_string_get(pVal), pDst, DstSize);
			}

			inline int JsonReadClampedInt(const json_value *pObj, const char *pKey, int DefaultValue, int MinValue, int MaxValue)
			{
				const json_value *pVal = json_object_get(pObj, pKey);
				if(!pVal || pVal->type != json_integer)
					return DefaultValue;
				return std::clamp(json_int_get(pVal), MinValue, MaxValue);
			}

			inline bool JsonReadBool(const json_value *pObj, const char *pKey, bool DefaultValue)
			{
				const json_value *pVal = json_object_get(pObj, pKey);
				if(!pVal || pVal->type != json_boolean)
					return DefaultValue;
				return json_boolean_get(pVal) != 0;
			}

		inline bool HasNonEmptyToken(const char *pList)
		{
			const char *pCursor = pList;
			char aToken[128];
			while((pCursor = str_next_token(pCursor, ";", aToken, sizeof(aToken))))
			{
				char aTrimmed[128];
				TrimToken(aToken, aTrimmed, sizeof(aTrimmed));
				if(aTrimmed[0] != '\0')
					return true;
			}
			return false;
		}
	}

	inline void ResetConditions(SFilterPreset &Preset, bool KeepIdentity = true)
	{
		char aId[sizeof(Preset.m_aId)] = {};
		char aName[sizeof(Preset.m_aName)] = {};
		if(KeepIdentity)
		{
			str_copy(aId, Preset.m_aId);
			str_copy(aName, Preset.m_aName);
		}
		Preset = SFilterPreset{};
		if(KeepIdentity)
		{
			str_copy(Preset.m_aId, aId);
			str_copy(Preset.m_aName, aName);
		}
	}

	inline bool HasAnyCondition(const SFilterPreset &Preset)
	{
		return Detail::HasNonEmptyToken(Preset.m_aInclude) ||
			Detail::HasNonEmptyToken(Preset.m_aExclude) ||
			Detail::HasNonEmptyToken(Preset.m_aGametype) ||
			Preset.m_MaxPing > 0 ||
			Preset.m_MinPlayers > 0 ||
			Preset.m_Region != REGION_ALL ||
			Preset.m_HideEmpty ||
			Preset.m_NotFull ||
			Preset.m_NoPassword ||
			Preset.m_NoLogin ||
			Preset.m_FriendsOnly ||
			Preset.m_UnfinishedOnly;
	}

	inline bool MatchesRegion(const CServerInfo &Server, int RegionFilter)
	{
		switch(RegionFilter)
		{
		case REGION_ALL:
			return true;
		case REGION_CHINA:
			return Server.m_Location == CServerInfo::LOC_CHINA ||
				str_utf8_find_nocase(Server.m_aCommunityCountry, "CHN") != nullptr ||
				str_comp_nocase(Server.m_aCommunityCountry, "CN") == 0;
		case REGION_ASIA:
			return Server.m_Location == CServerInfo::LOC_ASIA || Server.m_Location == CServerInfo::LOC_CHINA;
		case REGION_EUROPE:
			return Server.m_Location == CServerInfo::LOC_EUROPE;
		case REGION_NORTH_AMERICA:
			return Server.m_Location == CServerInfo::LOC_NORTH_AMERICA;
		case REGION_SOUTH_AMERICA:
			return Server.m_Location == CServerInfo::LOC_SOUTH_AMERICA;
		case REGION_AUSTRALIA:
			return Server.m_Location == CServerInfo::LOC_AUSTRALIA;
		case REGION_AFRICA:
			return Server.m_Location == CServerInfo::LOC_AFRICA;
		default:
			return true;
		}
	}

	inline bool MatchesServer(const CServerInfo &Server, int MaxCapacity, const SFilterPreset &Preset)
	{
		if(Preset.m_HideEmpty && Server.m_NumFilteredPlayers <= 0)
			return false;
		if(Preset.m_NotFull && MaxCapacity > 0 && Server.m_NumFilteredPlayers >= MaxCapacity)
			return false;
		if(Preset.m_NoPassword && (Server.m_Flags & SERVER_FLAG_PASSWORD) != 0)
			return false;
		if(Preset.m_NoLogin && Server.m_RequiresLogin)
			return false;
		if(Preset.m_FriendsOnly && Server.m_FriendState == IFriends::FRIEND_NO)
			return false;
		if(Preset.m_UnfinishedOnly && Server.m_HasRank == CServerInfo::RANK_RANKED)
			return false;
		if(Preset.m_MinPlayers > 0 && Server.m_NumFilteredPlayers < Preset.m_MinPlayers)
			return false;
		if(Preset.m_MaxPing > 0 && (Server.m_Latency < 0 || Server.m_Latency > Preset.m_MaxPing))
			return false;
		if(!MatchesRegion(Server, Preset.m_Region))
			return false;

		if(Detail::HasNonEmptyToken(Preset.m_aGametype))
		{
			bool GametypeMatched = false;
			const char *pCursor = Preset.m_aGametype;
			char aToken[64];
			while((pCursor = str_next_token(pCursor, ";", aToken, sizeof(aToken))))
			{
				char aTrimmed[64];
				Detail::TrimToken(aToken, aTrimmed, sizeof(aTrimmed));
				if(aTrimmed[0] == '\0')
					continue;
				const bool Hit = Preset.m_GametypeStrict ?
					(str_comp_nocase(Server.m_aGameType, aTrimmed) == 0) :
					(str_utf8_find_nocase(Server.m_aGameType, aTrimmed) != nullptr);
				if(Hit)
				{
					GametypeMatched = true;
					break;
				}
			}
			if(!GametypeMatched)
				return false;
		}

		if(Detail::HasNonEmptyToken(Preset.m_aInclude))
		{
			bool IncludeMatched = false;
			const char *pCursor = Preset.m_aInclude;
			char aToken[128];
			while((pCursor = str_next_token(pCursor, ";", aToken, sizeof(aToken))))
			{
				char aTrimmed[128];
				Detail::TrimToken(aToken, aTrimmed, sizeof(aTrimmed));
				if(aTrimmed[0] == '\0')
					continue;
				if(str_utf8_find_nocase(Server.m_aName, aTrimmed) != nullptr ||
					str_utf8_find_nocase(Server.m_aMap, aTrimmed) != nullptr ||
					str_utf8_find_nocase(Server.m_aGameType, aTrimmed) != nullptr ||
					str_utf8_find_nocase(Server.m_aCommunityCountry, aTrimmed) != nullptr)
				{
					IncludeMatched = true;
					break;
				}
				for(const CServerInfo::CClient &Client : Server.m_vClients)
				{
					if(str_utf8_find_nocase(Client.m_aName, aTrimmed) != nullptr)
					{
						IncludeMatched = true;
						break;
					}
				}
				if(IncludeMatched)
					break;
			}
			if(!IncludeMatched)
				return false;
		}

		if(Detail::HasNonEmptyToken(Preset.m_aExclude))
		{
			const char *pCursor = Preset.m_aExclude;
			char aToken[128];
			while((pCursor = str_next_token(pCursor, ";", aToken, sizeof(aToken))))
			{
				char aTrimmed[128];
				Detail::TrimToken(aToken, aTrimmed, sizeof(aTrimmed));
				if(aTrimmed[0] == '\0')
					continue;
				if(str_utf8_find_nocase(Server.m_aName, aTrimmed) != nullptr ||
					str_utf8_find_nocase(Server.m_aMap, aTrimmed) != nullptr ||
					str_utf8_find_nocase(Server.m_aGameType, aTrimmed) != nullptr ||
					str_utf8_find_nocase(Server.m_aCommunityCountry, aTrimmed) != nullptr)
				{
					return false;
				}
			}
		}

		return true;
	}

	inline bool MatchesBrowserFilter(const CServerInfo &Server, int MaxCapacity, const char *pCategory, const SFilterPreset *pPreset, int *pCategoryCount = nullptr)
	{
		if(pCategory[0] != '\0' &&
			!str_utf8_find_nocase(Server.m_aName, pCategory) &&
			!str_utf8_find_nocase(Server.m_aMap, pCategory) &&
			!str_utf8_find_nocase(Server.m_aGameType, pCategory))
			return false;
		if(pCategoryCount)
			++*pCategoryCount;
		return !pPreset || MatchesServer(Server, MaxCapacity, *pPreset);
	}

	inline void ApplyPresetSort(const SFilterPreset &Preset, int &BrSort, int &BrSortOrder)
	{
		switch(Preset.m_SortMode)
		{
		case SORT_PING_ASC:
			BrSort = IServerBrowser::SORT_PING;
			BrSortOrder = 0;
			break;
		case SORT_PLAYERS_DESC:
			BrSort = IServerBrowser::SORT_NUMPLAYERS;
			BrSortOrder = 0;
			break;
		case SORT_FRIENDS_DESC:
			BrSort = IServerBrowser::SORT_NUMFRIENDS;
			BrSortOrder = 0;
			break;
		case SORT_NAME_ASC:
			BrSort = IServerBrowser::SORT_NAME;
			BrSortOrder = 0;
			break;
		case SORT_KEEP:
		default:
			break;
		}
	}

	inline int FindPresetIndexById(const std::vector<SFilterPreset> &vPresets, const char *pId)
	{
		if(!pId || pId[0] == '\0')
			return -1;
		for(size_t i = 0; i < vPresets.size(); ++i)
		{
			if(str_comp(vPresets[i].m_aId, pId) == 0)
				return static_cast<int>(i);
		}
		return -1;
	}

	inline const SFilterPreset *FindPresetById(const std::vector<SFilterPreset> &vPresets, const char *pId)
	{
		const int Index = FindPresetIndexById(vPresets, pId);
		return Index >= 0 ? &vPresets[Index] : nullptr;
	}

	inline void MakeUniqueId(const std::vector<SFilterPreset> &vPresets, char *pOutId, int OutSize)
	{
		for(int Suffix = 1; Suffix <= 9999; ++Suffix)
		{
			char aCandidate[64];
			str_format(aCandidate, sizeof(aCandidate), "preset_%d", Suffix);
			if(FindPresetIndexById(vPresets, aCandidate) < 0)
			{
				str_copy(pOutId, aCandidate, OutSize);
				return;
			}
		}
		str_copy(pOutId, "preset_custom", OutSize);
	}

	inline std::string SerializePresetsJson(const std::vector<SFilterPreset> &vPresets)
	{
		CJsonStringWriter Writer;
		Writer.BeginObject();
		Writer.WriteAttribute("version");
		Writer.WriteIntValue(1);
		Writer.WriteAttribute("presets");
		Writer.BeginArray();
		const int Count = std::min<int>(MAX_PRESETS, static_cast<int>(vPresets.size()));
		for(int i = 0; i < Count; ++i)
		{
			const SFilterPreset &Preset = vPresets[i];
			Writer.BeginObject();
			Writer.WriteAttribute("id");
			Writer.WriteStrValue(Preset.m_aId);
			Writer.WriteAttribute("name");
			Writer.WriteStrValue(Preset.m_aName);
			Writer.WriteAttribute("include");
			Writer.WriteStrValue(Preset.m_aInclude);
			Writer.WriteAttribute("exclude");
			Writer.WriteStrValue(Preset.m_aExclude);
			Writer.WriteAttribute("gametype");
			Writer.WriteStrValue(Preset.m_aGametype);
			Writer.WriteAttribute("gametype_strict");
			Writer.WriteBoolValue(Preset.m_GametypeStrict);
			Writer.WriteAttribute("max_ping");
			Writer.WriteIntValue(std::clamp(Preset.m_MaxPing, 0, 9999));
			Writer.WriteAttribute("min_players");
			Writer.WriteIntValue(std::clamp(Preset.m_MinPlayers, 0, 128));
			Writer.WriteAttribute("region");
			Writer.WriteIntValue(std::clamp(Preset.m_Region, 0, static_cast<int>(NUM_REGIONS) - 1));
			Writer.WriteAttribute("hide_empty");
			Writer.WriteBoolValue(Preset.m_HideEmpty);
			Writer.WriteAttribute("not_full");
			Writer.WriteBoolValue(Preset.m_NotFull);
			Writer.WriteAttribute("no_password");
			Writer.WriteBoolValue(Preset.m_NoPassword);
			Writer.WriteAttribute("no_login");
			Writer.WriteBoolValue(Preset.m_NoLogin);
			Writer.WriteAttribute("friends_only");
			Writer.WriteBoolValue(Preset.m_FriendsOnly);
			Writer.WriteAttribute("unfinished_only");
			Writer.WriteBoolValue(Preset.m_UnfinishedOnly);
			Writer.WriteAttribute("sort_mode");
			Writer.WriteIntValue(std::clamp(Preset.m_SortMode, 0, static_cast<int>(NUM_SORT_MODES) - 1));
			Writer.EndObject();
		}
		Writer.EndArray();
		Writer.EndObject();
		return Writer.GetOutputString();
	}

	inline bool WritePresets(IStorage &Storage, const std::vector<SFilterPreset> &vPresets)
	{
		const std::string Json = SerializePresetsJson(vPresets);
		char aTempFilename[128];
		IStorage::FormatTmpPath(aTempFilename, sizeof(aTempFilename), PRESETS_FILENAME);
		IOHANDLE File = Storage.OpenFile(aTempFilename, IOFLAG_WRITE, IStorage::TYPE_SAVE);
		if(!File)
			return false;

		const bool Written = io_write(File, Json.data(), static_cast<unsigned>(Json.size())) == Json.size() && io_sync(File) == 0;
		const bool Closed = io_close(File) == 0;
		if(Written && Closed && Storage.RenameFile(aTempFilename, PRESETS_FILENAME, IStorage::TYPE_SAVE))
			return true;
		Storage.RemoveFile(aTempFilename, IStorage::TYPE_SAVE);
		return false;
	}

	enum class ESaveResult
	{
		SAVED,
		FULL,
		FAILED,
	};

	// 空 ID 只允许新增。编辑和确认替换必须指向仍然存在的方案。
	inline ESaveResult SavePreset(IStorage &Storage, std::vector<SFilterPreset> &vPresets, SFilterPreset &Draft, const char *pTargetId, const char *pDefaultName)
	{
		const bool Add = pTargetId[0] == '\0';
		if(Add && static_cast<int>(vPresets.size()) >= MAX_PRESETS)
			return ESaveResult::FULL;
		const int Index = Add ? static_cast<int>(vPresets.size()) : FindPresetIndexById(vPresets, pTargetId);
		if(Index < 0)
			return ESaveResult::FAILED;

		auto vNext = vPresets;
		if(Add)
			vNext.emplace_back();
		SFilterPreset &Next = vNext[Index];
		Next = Draft;
		if(Add)
			MakeUniqueId(vPresets, Next.m_aId, sizeof(Next.m_aId));
		else
			str_copy(Next.m_aId, pTargetId);
		Detail::TrimToken(Draft.m_aName, Next.m_aName, sizeof(Next.m_aName));
		if(Next.m_aName[0] == '\0')
			str_format(Next.m_aName, sizeof(Next.m_aName), "%s %d", pDefaultName, Index + 1);

		if(!WritePresets(Storage, vNext))
			return ESaveResult::FAILED;
		vPresets.swap(vNext);
		Draft = vPresets[Index];
		return ESaveResult::SAVED;
	}

	inline bool DeletePreset(IStorage &Storage, std::vector<SFilterPreset> &vPresets, int Index)
	{
		if(Index < 0 || Index >= static_cast<int>(vPresets.size()))
			return false;
		auto vNext = vPresets;
		vNext.erase(vNext.begin() + Index);
		if(!WritePresets(Storage, vNext))
			return false;
		vPresets.swap(vNext);
		return true;
	}

	inline bool ParsePresetsJson(const char *pJsonText, size_t Length, std::vector<SFilterPreset> &vOutPresets)
	{
		vOutPresets.clear();
		if(!pJsonText || Length == 0)
			return false;

		json_value *pRoot = JsonParse(pJsonText, Length);
		if(!pRoot || pRoot->type != json_object)
		{
			if(pRoot)
				json_value_free(pRoot);
			return false;
		}

		const json_value *pPresets = json_object_get(pRoot, "presets");
		if(!pPresets || pPresets->type != json_array)
		{
			json_value_free(pRoot);
			return false;
		}

		const int Num = std::min<int>(MAX_PRESETS, json_array_length(pPresets));
		for(int i = 0; i < Num; ++i)
		{
			const json_value *pItem = json_array_get(pPresets, i);
			if(!pItem || pItem->type != json_object)
				continue;

				SFilterPreset Preset;
				Detail::JsonReadTrimmedString(pItem, "id", Preset.m_aId, sizeof(Preset.m_aId));
				Detail::JsonReadTrimmedString(pItem, "name", Preset.m_aName, sizeof(Preset.m_aName));
				if(Preset.m_aName[0] == '\0')
					continue;
				if(Preset.m_aId[0] == '\0' || FindPresetIndexById(vOutPresets, Preset.m_aId) >= 0)
					MakeUniqueId(vOutPresets, Preset.m_aId, sizeof(Preset.m_aId));

				Detail::JsonReadTrimmedString(pItem, "include", Preset.m_aInclude, sizeof(Preset.m_aInclude));
				Detail::JsonReadTrimmedString(pItem, "exclude", Preset.m_aExclude, sizeof(Preset.m_aExclude));
				Detail::JsonReadTrimmedString(pItem, "gametype", Preset.m_aGametype, sizeof(Preset.m_aGametype));
				Preset.m_GametypeStrict = Detail::JsonReadBool(pItem, "gametype_strict", false);
				Preset.m_MaxPing = Detail::JsonReadClampedInt(pItem, "max_ping", 0, 0, 9999);
				Preset.m_MinPlayers = Detail::JsonReadClampedInt(pItem, "min_players", 0, 0, 128);
				Preset.m_Region = Detail::JsonReadClampedInt(pItem, "region", REGION_ALL, 0, static_cast<int>(NUM_REGIONS) - 1);
				Preset.m_HideEmpty = Detail::JsonReadBool(pItem, "hide_empty", false);
				Preset.m_NotFull = Detail::JsonReadBool(pItem, "not_full", false);
				Preset.m_NoPassword = Detail::JsonReadBool(pItem, "no_password", false);
				Preset.m_NoLogin = Detail::JsonReadBool(pItem, "no_login", false);
				Preset.m_FriendsOnly = Detail::JsonReadBool(pItem, "friends_only", false);
				Preset.m_UnfinishedOnly = Detail::JsonReadBool(pItem, "unfinished_only", false);
				Preset.m_SortMode = Detail::JsonReadClampedInt(pItem, "sort_mode", SORT_KEEP, 0, static_cast<int>(NUM_SORT_MODES) - 1);
				vOutPresets.push_back(Preset);
		}

		json_value_free(pRoot);
		return true;
	}
}

#endif
