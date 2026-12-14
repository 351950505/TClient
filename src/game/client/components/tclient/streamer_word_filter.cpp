#include "streamer_word_filter.h"
#include "streamer_word_filter_unicode.h"

#include <base/mem.h>
#include <base/str.h>

#include <algorithm>
#include <cstddef>
#include <queue>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
	int NormalizeCodepoint(int Codepoint)
	{
		if(Codepoint == 0x3000)
			Codepoint = ' ';
		else if(Codepoint >= 0xff01 && Codepoint <= 0xff5e)
			Codepoint -= 0xfee0;
		Codepoint = str_utf8_tolower_codepoint(Codepoint);
		switch(Codepoint)
		{
		case U'習': return U'习';
		case U'澤': return U'泽';
		case U'東': return U'东';
		case U'鄧': return U'邓';
		case U'錦': return U'锦';
		case U'濤': return U'涛';
		case U'強': return U'强';
		case U'溫': return U'温';
		case U'寶': return U'宝';
		case U'鎔': return U'镕';
		case U'趙': return U'赵';
		case U'陽': return U'阳';
		case U'國': return U'国';
		case U'華': return U'华';
		case U'劉': return U'刘';
		case U'來': return U'来';
		case U'寧': return U'宁';
		case U'戰': return U'战';
		case U'書': return U'书';
		case U'麗': return U'丽';
		case U'曉': return U'晓';
		case U'爾': return U'尔';
		case U'開': return U'开';
		case U'陳': return U'陈';
		case U'誠': return U'诚';
		case U'貴': return U'贵';
		case U'賴': return U'赖';
		case U'輝': return U'辉';
		case U'達': return U'达';
		case U'學': return U'学';
		case U'運': return U'运';
		case U'動': return U'动';
		case U'門': return U'门';
		case U'殺': return U'杀';
		case U'親': return U'亲';
		case U'紙': return U'纸';
		case U'鐵': return U'铁';
		case U'鏈': return U'链';
		case U'豐': return U'丰';
		case U'縣': return U'县';
		case U'烏': return U'乌';
		case U'魯': return U'鲁';
		case U'齊': return U'齐';
		case U'營': return U'营';
		case U'傘': return U'伞';
		case U'佔': return U'占';
		case U'領': return U'领';
		case U'環': return U'环';
		case U'臺': return U'台';
		case U'灣': return U'湾';
		case U'獨': return U'独';
		case U'輪': return U'轮';
		case U'紀': return U'纪';
		case U'評': return U'评';
		case U'黨': return U'党';
		case U'產': return U'产';
		case U'躍': return U'跃';
		case U'進': return U'进';
		case U'憲': return U'宪';
		case U'慶': return U'庆';
		case U'總': return U'总';
		case U'師': return U'师';
		case U'維': return U'维';
		case U'à':
		case U'á':
		case U'â':
		case U'ä':
		case U'ā':
		case U'ǎ': return 'a';
		case U'è':
		case U'é':
		case U'ê':
		case U'ë':
		case U'ē':
		case U'ě': return 'e';
		case U'ì':
		case U'í':
		case U'î':
		case U'ï':
		case U'ī':
		case U'ǐ': return 'i';
		case U'ò':
		case U'ó':
		case U'ô':
		case U'ö':
		case U'ō':
		case U'ǒ': return 'o';
		case U'ù':
		case U'ú':
		case U'û':
		case U'ü':
		case U'ū':
		case U'ǔ': return 'u';
		case U'а': return 'a';
		case U'е': return 'e';
		case U'і':
		case U'ι': return 'i';
		case U'ј': return 'j';
		case U'о':
		case U'ο': return 'o';
		case U'р':
		case U'ρ': return 'p';
		case U'с': return 'c';
		case U'х':
		case U'χ': return 'x';
		case U'у': return 'y';
		case U'ѕ': return 's';
		default: return Codepoint;
		}
	}

	bool IsFormatting(int Codepoint)
	{
		return Codepoint == 0x00ad || Codepoint == 0x034f || Codepoint == 0x061c || Codepoint == 0xfeff ||
			(Codepoint >= 0x0300 && Codepoint <= 0x036f) || (Codepoint >= 0x180b && Codepoint <= 0x180f) ||
			(Codepoint >= 0x200b && Codepoint <= 0x200f) || (Codepoint >= 0x202a && Codepoint <= 0x202e) ||
			(Codepoint >= 0x2060 && Codepoint <= 0x206f) || (Codepoint >= 0xfe00 && Codepoint <= 0xfe0f) ||
			(Codepoint >= 0xe0100 && Codepoint <= 0xe01ef);
	}

	bool IsWordCharacter(int Codepoint)
	{
		size_t First = 0;
		size_t Last = sizeof(s_aUnicodeWordCharacterRanges) / sizeof(s_aUnicodeWordCharacterRanges[0]);
		while(First < Last)
		{
			const size_t Middle = First + (Last - First) / 2;
			if(s_aUnicodeWordCharacterRanges[Middle].m_Last < static_cast<uint32_t>(Codepoint))
				First = Middle + 1;
			else
				Last = Middle;
		}
		return First < sizeof(s_aUnicodeWordCharacterRanges) / sizeof(s_aUnicodeWordCharacterRanges[0]) &&
			s_aUnicodeWordCharacterRanges[First].m_First <= static_cast<uint32_t>(Codepoint);
	}

	bool IsSeparator(int Codepoint)
	{
		Codepoint = NormalizeCodepoint(Codepoint);
		return IsFormatting(Codepoint) || str_utf8_isspace(Codepoint) || !IsWordCharacter(Codepoint);
	}

	class CVisibleCharacter
	{
	public:
		int m_Codepoint;
		size_t m_Begin;
		size_t m_End;
		bool m_BreakBefore;
		bool m_WordBoundaryBefore;
	};

	bool ReadColorMarker(const char *pText, size_t Length, size_t Begin, size_t &End)
	{
		if(Begin + 1 >= Length || pText[Begin] != '[' || pText[Begin + 1] != '[')
			return false;
		for(size_t Index = Begin + 2; Index + 1 < Length; ++Index)
		{
			if(pText[Index] == ']' && pText[Index + 1] == ']')
			{
				End = Index + 2;
				return true;
			}
		}
		return false;
	}

	std::vector<int> NormalizeWord(const std::string &Word, bool &Valid)
	{
		std::vector<int> vResult;
		const char *pCursor = Word.c_str();
		while(*pCursor)
		{
			const char *pNext = pCursor;
			const int Codepoint = str_utf8_decode(&pNext);
			if(Codepoint < 0 || pNext <= pCursor)
			{
				Valid = false;
				return {};
			}
			if(Codepoint == 0)
				break;
			if(!IsSeparator(Codepoint))
				vResult.push_back(NormalizeCodepoint(Codepoint));
			pCursor = pNext;
		}
		Valid = !vResult.empty();
		return vResult;
	}

	class CWordIndex
	{
		class CState
		{
		public:
			std::unordered_map<int, int> m_Transitions;
			std::vector<int> m_vOutputLengths;
			int m_Failure = 0;
		};

		std::vector<CState> m_vStates{CState{}};

		int AddState()
		{
			m_vStates.emplace_back();
			return static_cast<int>(m_vStates.size() - 1);
		}

	public:
		void Build(const std::vector<std::string> &vWords)
		{
			m_vStates.clear();
			AddState();
			for(const std::string &Word : vWords)
			{
				bool Valid = false;
				const std::vector<int> vCodepoints = NormalizeWord(Word, Valid);
				if(!Valid)
					continue;
				int State = 0;
				for(const int Codepoint : vCodepoints)
				{
					auto It = m_vStates[State].m_Transitions.find(Codepoint);
					if(It == m_vStates[State].m_Transitions.end())
					{
						const int Next = AddState();
						m_vStates[State].m_Transitions.emplace(Codepoint, Next);
						State = Next;
					}
					else
						State = It->second;
				}
				m_vStates[State].m_vOutputLengths.push_back(static_cast<int>(vCodepoints.size()));
			}

			std::queue<int> Pending;
			for(const auto &Transition : m_vStates[0].m_Transitions)
				Pending.push(Transition.second);
			while(!Pending.empty())
			{
				const int State = Pending.front();
				Pending.pop();
				for(const auto &Transition : m_vStates[State].m_Transitions)
				{
					int Fallback = m_vStates[State].m_Failure;
					while(Fallback != 0 && m_vStates[Fallback].m_Transitions.find(Transition.first) == m_vStates[Fallback].m_Transitions.end())
						Fallback = m_vStates[Fallback].m_Failure;
					const auto It = m_vStates[Fallback].m_Transitions.find(Transition.first);
					if(It != m_vStates[Fallback].m_Transitions.end() && It->second != Transition.second)
						Fallback = It->second;
					m_vStates[Transition.second].m_Failure = Fallback;
					const auto &vSuffixLengths = m_vStates[Fallback].m_vOutputLengths;
					m_vStates[Transition.second].m_vOutputLengths.insert(m_vStates[Transition.second].m_vOutputLengths.end(), vSuffixLengths.begin(), vSuffixLengths.end());
					Pending.push(Transition.second);
				}
			}
		}

		void FindMatches(const std::vector<CVisibleCharacter> &vCharacters, std::vector<int> &vMatches) const
		{
			int State = 0;
			for(size_t Index = 0; Index < vCharacters.size(); ++Index)
			{
				if(vCharacters[Index].m_BreakBefore)
					State = 0;
				const int Codepoint = vCharacters[Index].m_Codepoint;
				while(State != 0 && m_vStates[State].m_Transitions.find(Codepoint) == m_vStates[State].m_Transitions.end())
					State = m_vStates[State].m_Failure;
				const auto It = m_vStates[State].m_Transitions.find(Codepoint);
				State = It == m_vStates[State].m_Transitions.end() ? 0 : It->second;
				for(const int MatchLength : m_vStates[State].m_vOutputLengths)
				{
					const size_t Begin = Index + 1 - MatchLength;
					if(Begin > 0 && !vCharacters[Begin].m_WordBoundaryBefore && IsWordCharacter(vCharacters[Begin - 1].m_Codepoint))
						continue;
					const size_t After = Index + 1;
					if(After < vCharacters.size() && !vCharacters[After].m_WordBoundaryBefore && IsWordCharacter(vCharacters[After].m_Codepoint))
						continue;
					vMatches[Begin] = std::max(vMatches[Begin], MatchLength);
				}
			}
		}
	};

	class CSharedFilter
	{
	public:
		std::vector<std::string> m_vBuiltInWords;
		std::vector<std::string> m_vAdditionalWords;
		CWordIndex m_Index;
		uint64_t m_Revision = 1;
		// Main-thread filtering reuses these buffers across messages.
		std::vector<CVisibleCharacter> m_vCharacters;
		std::vector<int> m_vMatches;
		std::vector<char> m_vMarkup;
	};

	CSharedFilter &SharedFilter()
	{
		static CSharedFilter s_Filter;
		return s_Filter;
	}

	void PublishWords(CSharedFilter &Filter, const std::vector<std::string> *pBuiltIn, const std::vector<std::string> *pAdditional)
	{
		if(pBuiltIn && Filter.m_vBuiltInWords == *pBuiltIn)
			return;
		if(pAdditional && Filter.m_vAdditionalWords == *pAdditional)
			return;
		std::vector<std::string> vBuiltIn = pBuiltIn ? *pBuiltIn : Filter.m_vBuiltInWords;
		std::vector<std::string> vAdditional = pAdditional ? *pAdditional : Filter.m_vAdditionalWords;
		std::vector<std::string> vCombined;
		vCombined.reserve(vBuiltIn.size() + vAdditional.size());
		vCombined.insert(vCombined.end(), vBuiltIn.begin(), vBuiltIn.end());
		vCombined.insert(vCombined.end(), vAdditional.begin(), vAdditional.end());
		CWordIndex Index;
		Index.Build(vCombined);
		Filter.m_vBuiltInWords = std::move(vBuiltIn);
		Filter.m_vAdditionalWords = std::move(vAdditional);
		Filter.m_Index = std::move(Index);
		++Filter.m_Revision;
	}

	void ReadVisibleCharacters(const char *pText, size_t Length, std::vector<CVisibleCharacter> &vResult)
	{
		vResult.clear();
		bool BreakBefore = false;
		bool WordBoundaryBefore = false;
		for(size_t Offset = 0; Offset < Length;)
		{
			size_t MarkerEnd = 0;
			if(ReadColorMarker(pText, Length, Offset, MarkerEnd))
			{
				Offset = MarkerEnd;
				continue;
			}
			const char *pStart = pText + Offset;
			const char *pNext = pStart;
			const int Codepoint = str_utf8_decode(&pNext);
			if(Codepoint < 0 || pNext <= pStart)
			{
				BreakBefore = true;
				WordBoundaryBefore = true;
				Offset += 1;
				continue;
			}
			if(Codepoint == 0)
				break;
			const size_t NextOffset = static_cast<size_t>(pNext - pText);
			if(IsSeparator(Codepoint))
			{
				// Keep separators in the byte gaps so replacement preserves them,
				// while allowing them between characters of a filtered word.
				WordBoundaryBefore = true;
				Offset = NextOffset;
				continue;
			}
			vResult.push_back({NormalizeCodepoint(Codepoint), Offset, NextOffset, BreakBefore, WordBoundaryBefore});
			BreakBefore = false;
			WordBoundaryBefore = false;
			Offset = NextOffset;
		}
	}
}

void TcStreamerWordFilter::SetBuiltInWords(const std::vector<std::string> &vWords)
{
	PublishWords(SharedFilter(), &vWords, nullptr);
}

void TcStreamerWordFilter::SetAdditionalWords(const std::vector<std::string> &vWords)
{
	PublishWords(SharedFilter(), nullptr, &vWords);
}

uint64_t TcStreamerWordFilter::Revision()
{
	return SharedFilter().m_Revision;
}

bool TcStreamerWordFilter::Filter(char *pText, bool Enabled)
{
	if(!Enabled || !pText || *pText == '\0')
		return false;

	const size_t Length = static_cast<size_t>(str_length(pText));
	CSharedFilter &Shared = SharedFilter();
	std::vector<CVisibleCharacter> &vCharacters = Shared.m_vCharacters;
	ReadVisibleCharacters(pText, Length, vCharacters);
	std::vector<int> &vMatches = Shared.m_vMatches;
	vMatches.assign(vCharacters.size(), 0);
	Shared.m_Index.FindMatches(vCharacters, vMatches);

	bool Changed = false;
	char *pWrite = pText;
	size_t ByteCursor = 0;
	for(size_t Index = 0; Index < vCharacters.size();)
	{
		const size_t CharacterBegin = vCharacters[Index].m_Begin;
		const size_t GapLength = CharacterBegin - ByteCursor;
		mem_move(pWrite, pText + ByteCursor, GapLength);
		pWrite += GapLength;
		ByteCursor = CharacterBegin;

		const int MatchLength = vMatches[Index];
		if(MatchLength <= 0)
		{
			const size_t CharacterLength = vCharacters[Index].m_End - CharacterBegin;
			mem_move(pWrite, pText + CharacterBegin, CharacterLength);
			pWrite += CharacterLength;
			ByteCursor = vCharacters[Index].m_End;
			++Index;
			continue;
		}

			const size_t LastCharacter = Index + static_cast<size_t>(MatchLength) - 1;
			size_t VisibleBytes = 0;
			for(size_t Matched = Index; Matched <= LastCharacter; ++Matched)
				VisibleBytes += vCharacters[Matched].m_End - vCharacters[Matched].m_Begin;
			std::vector<char> &vMarkup = Shared.m_vMarkup;
			vMarkup.clear();
			for(size_t Matched = Index + 1; Matched <= LastCharacter; ++Matched)
			{
				const size_t GapBegin = vCharacters[Matched - 1].m_End;
				const size_t GapEnd = vCharacters[Matched].m_Begin;
				vMarkup.insert(vMarkup.end(), pText + GapBegin, pText + GapEnd);
			}
			const size_t ReplacementLength = std::min<size_t>(3, VisibleBytes);
			std::fill_n(pWrite, ReplacementLength, '*');
			pWrite += ReplacementLength;
			if(!vMarkup.empty())
			{
				mem_move(pWrite, vMarkup.data(), vMarkup.size());
				pWrite += vMarkup.size();
			}
			const size_t MatchEnd = vCharacters[LastCharacter].m_End;

		ByteCursor = MatchEnd;
		Index = LastCharacter + 1;
		Changed = true;
	}

	mem_move(pWrite, pText + ByteCursor, Length - ByteCursor);
	pWrite += Length - ByteCursor;
	*pWrite = '\0';
	return Changed;
}

bool TcStreamerWordFilter::Filter(std::string &Text, bool Enabled)
{
	if(!Filter(Text.data(), Enabled))
		return false;
	Text.resize(static_cast<size_t>(str_length(Text.c_str())));
	return true;
}
