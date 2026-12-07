#ifndef GAME_CLIENT_FASTINPUT_H
#define GAME_CLIENT_FASTINPUT_H

#include <base/vmath.h>

#include <game/mapitems.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

// 快速输入的纯数值部分；与预测世界分开，便于对拍原始机器码。
namespace FastInput
{
	inline int64_t ElapsedMicroseconds(int64_t Start, int64_t End, int64_t Frequency)
	{
		return Frequency > 0 && End >= Start ? (End - Start) * 1000000LL / Frequency : 0;
	}

inline int PredictionTicks(float Amount)
{
	return Amount > 0.0f ? static_cast<int>(std::ceil(Amount)) : 0;
}

inline float BestAmount(int Offset, int Smoothing, int Latency)
{
	float Amount = std::clamp(Offset, 0, 1000) / 100.0f;
	if(Smoothing > 0)
		Amount *= 1.0f - std::clamp(Smoothing, 0, 100) / 200.0f;
	if(Latency > 0)
		Amount *= 1.0f + std::clamp(Latency, 0, 50) / 100.0f;
	return Amount;
}

inline float InterpolationIntra(float Intra, float Distance, int Mode)
{
	const float Linear = std::clamp(Intra, 0.0f, 1.0f);
	const float Square = Linear * Linear;
	const float Cubic = 3.0f * Square - 2.0f * Square * Linear;
	switch(std::clamp(Mode, 1, 3))
	{
	case 2:
		return Cubic;
	case 3:
		return Linear + (Cubic - Linear) * std::clamp(Distance / 1000.0f, 0.0f, 1.0f);
	default:
		return Linear;
	}
}

inline float FBlendAlpha(float ExtraTime, float DeltaTime)
{
	const float AlphaReference = 1.0f / (1.0f + std::max(ExtraTime, 0.0f) * 0.5f);
	const float Tau = -(1.0f / 144.0f) / std::log(std::max(1.0f - AlphaReference, 0.0001f));
	const float Dt = std::clamp(DeltaTime, 0.0f, 0.1f);
	return 1.0f - std::exp(-Dt / Tau);
}

inline void OffsetTicks(float Amount, int &Tick, float &Intra)
{
	if(Amount <= 0.0f)
		return;
	const int Whole = static_cast<int>(Amount);
	const float Combined = Intra + (Amount - static_cast<float>(Whole));
	const int Carry = static_cast<int>(Combined);
	Tick += Whole + Carry;
	Intra = Combined - static_cast<float>(Carry);
}

inline void OffsetMillis(int Millis, int &Tick, float &Intra)
{
	float Carry;
	Intra = std::modf(Intra + (Millis % 20) / 20.0f, &Carry);
	Tick += Millis / 20 + static_cast<int>(Carry);
}

inline void OffsetAbsolute(float Amount, int &Tick, float &Intra)
{
	// Keep the absolute tick out of floating-point arithmetic. Large game ticks are
	// not precise enough to retain Intra when converted to float.
	OffsetTicks(Amount, Tick, Intra);
}

struct CAncientState
{
	float m_Smooth = 0.0f;
	int m_LastUpdate = std::numeric_limits<int>::min();
	int m_LastDirection = 0;
	int m_LastReverse = std::numeric_limits<int>::min();
};

inline float AncientAmount(CAncientState &State, float Base, int Direction, float VelocityX, float VelocityY, int Tick)
{
	if(Base <= 0.0f)
		return Base;
	Direction = std::clamp(Direction, -1, 1);
	const int Previous = std::clamp(State.m_LastDirection, -1, 1);
	const bool Reversed = Direction != 0 && Previous != 0 && Direction != Previous;
	if(Reversed)
		State.m_LastReverse = Tick;
	State.m_LastDirection = Direction;

	float Target = Base;
	// 保留原码的有符号32位回绕，避免跨tick边界时产生有符号溢出。
	const int32_t Delta = static_cast<int32_t>(static_cast<uint32_t>(Tick) - static_cast<uint32_t>(State.m_LastReverse));
	const int32_t Distance = Delta < 0 ? static_cast<int32_t>(0u - static_cast<uint32_t>(Delta)) : Delta;
	if(State.m_LastReverse != std::numeric_limits<int>::min() && Distance <= 1 &&
		std::fabs(VelocityY) > std::max(std::fabs(VelocityX) + 0.5f, 1.75f))
		Target *= 0.55f;

	if(State.m_LastUpdate == std::numeric_limits<int>::min())
	{
		State.m_Smooth = Target;
		State.m_LastUpdate = Tick;
		return Target;
	}
	if(State.m_LastUpdate != Tick || Reversed)
	{
		const float Factor = State.m_Smooth > Target ? 0.7f : 0.35f;
		State.m_Smooth += (Target - State.m_Smooth) * Factor;
		State.m_LastUpdate = Tick;
	}
	return std::clamp(State.m_Smooth, 0.0f, Base);
}

inline int AncientTicks(float Millis)
{
	float Whole;
	const float Fraction = std::modf(std::max(Millis, 0.0f) / 20.0f, &Whole);
	return std::max(static_cast<int>(Whole), 0) + static_cast<int>(Fraction > 0.0001f);
}

inline void OffsetAncient(float Millis, int &Tick, float &Intra)
{
	if(Millis <= 0.0f)
		return;
	float Whole;
	const float Fraction = std::modf(std::max(Millis, 0.0f) / 20.0f, &Whole);
	float Carry;
	Intra = std::modf(Intra + Fraction, &Carry);
	Tick += std::max(static_cast<int>(Whole), 0) + static_cast<int>(Carry);
}

inline float SalatikAmount(int Offset, int Smoothing, int Latency)
{
	return BestAmount(Offset, Smoothing, Latency);
}

inline float SalatikIntra(float Intra, float Distance, int Mode)
{
	return InterpolationIntra(Intra, Distance, Mode);
}

inline bool TaterPlusHazardTile(int Tile)
{
	return Tile == TILE_FREEZE || Tile == TILE_DFREEZE || Tile == TILE_LFREEZE || Tile == TILE_DEATH;
}

struct CTaterPlusVisualSample
{
	vec2 m_Pos;
	int m_Tick;
	int m_GameTile;
	int m_FrontTile;
	bool m_PathBlocked = false;
};

class CTaterPlusTileCache
{
public:
	class CEntry
	{
	public:
		int m_Index = -1;
		int m_GameTile = TILE_AIR;
		int m_FrontTile = TILE_AIR;
		bool m_Valid = false;
	};

	static constexpr size_t Capacity = 64;
	std::array<CEntry, Capacity> m_aEntries{};

	bool TryGet(int Index, int &GameTile, int &FrontTile) const
	{
		if(Index < 0)
			return false;
		const size_t Slot = static_cast<uint32_t>(Index) & (Capacity - 1);
		const auto &Entry = m_aEntries[Slot];
		if(!Entry.m_Valid || Entry.m_Index != Index)
			return false;
		GameTile = Entry.m_GameTile;
		FrontTile = Entry.m_FrontTile;
		return true;
	}

	void Store(int Index, int GameTile, int FrontTile)
	{
		if(Index < 0)
			return;
		const size_t Slot = static_cast<uint32_t>(Index) & (Capacity - 1);
		m_aEntries[Slot] = {Index, GameTile, FrontTile, true};
	}
};

class CTaterPlusFrameLogLimiter
{
	int64_t m_aLogNs[4]{};
	int m_NumLogs = 0;
	int m_NextLog = 0;

public:
	bool Allow(int64_t NowNs)
	{
		if(m_NumLogs == 4 && (NowNs < m_aLogNs[m_NextLog] || NowNs - m_aLogNs[m_NextLog] < 1000000000))
			return false;
		m_aLogNs[m_NextLog] = NowNs;
		m_NextLog = (m_NextLog + 1) % 4;
		m_NumLogs = std::min(m_NumLogs + 1, 4);
		return true;
	}
};

struct CTaterPlusSampleDiag
{
	static constexpr int INVALID_SLOTS = 1;
	static constexpr int HAZARD = 2;
	static constexpr int CURVE_SLOTS = 4;
	static constexpr int CURVE_REJECTED = 8;
	static constexpr int NONFINITE = 16;
	static constexpr int CLAMP = 32;
	static constexpr int FREEZE = 64;
	static constexpr int INVALID_PATH = 128;

	float m_AheadTicks = -1.0f;
	int m_FallbackFlags = 0;

	void RecordOffset(int BaseTick, float BaseIntra, int Tick, float Intra)
	{
		// 不把绝对 tick 转成 float，保留长时间连接的小数提前量。
		m_AheadTicks = static_cast<float>(Tick - BaseTick) + (Intra - BaseIntra);
	}
};

class CTaterPlusFrameDiag
{
	bool m_HasPreviousFrame = false;
	int64_t m_PreviousNs = 0;
	bool m_PredFrozen = false;
	bool m_SnapFrozen = false;
	int64_t m_PredictionUs = 0;
	int64_t m_ExtraUs = 0;
	int64_t m_SampleUs = 0;

public:
	class CFrame
	{
	public:
		bool m_ShouldLog = false;
		int64_t m_IntervalUs = 0;
		int64_t m_PredictionUs = 0;
		int64_t m_ExtraUs = 0;
		int64_t m_SampleUs = 0;
		int m_PredFreezeChange = 0;
		int m_SnapFreezeChange = 0;
	};

	void AddPrediction(int64_t ElapsedUs, int64_t ExtraUs)
	{
		m_PredictionUs += ElapsedUs;
		m_ExtraUs += ExtraUs;
	}

	void AddSample(int64_t ElapsedUs)
	{
		m_SampleUs += ElapsedUs;
	}

	void BreakSequence()
	{
		m_HasPreviousFrame = false;
		m_PredictionUs = 0;
		m_ExtraUs = 0;
		m_SampleUs = 0;
	}

	CFrame AddFrame(int64_t NowNs, bool PredFrozen, bool SnapFrozen, CTaterPlusFrameLogLimiter &LogLimiter)
	{
		CFrame Frame;
		if(m_HasPreviousFrame && NowNs >= m_PreviousNs)
		{
			Frame.m_IntervalUs = (NowNs - m_PreviousNs) / 1000;
			Frame.m_PredictionUs = m_PredictionUs;
			Frame.m_ExtraUs = m_ExtraUs;
			Frame.m_SampleUs = m_SampleUs;
			Frame.m_PredFreezeChange = static_cast<int>(PredFrozen) - static_cast<int>(m_PredFrozen);
			Frame.m_SnapFreezeChange = static_cast<int>(SnapFrozen) - static_cast<int>(m_SnapFrozen);
			const bool Event = Frame.m_IntervalUs >= 20000 || Frame.m_PredFreezeChange != 0 || Frame.m_SnapFreezeChange != 0;
			// 两连接共用滚动一秒内的四条额度，断序和每秒汇总不重置限频。
			Frame.m_ShouldLog = Event && LogLimiter.Allow(NowNs);
		}
		BreakSequence();
		m_HasPreviousFrame = true;
		m_PreviousNs = NowNs;
		m_PredFrozen = PredFrozen;
		m_SnapFrozen = SnapFrozen;
		return Frame;
	}
};

class CTaterPlusPerfStats
{
public:
	CTaterPlusFrameDiag m_FrameDiag;
	CTaterPlusSampleDiag m_SampleDiag;
	int m_Mode = -1;
	bool m_CollectSample = false;
	int64_t m_WindowStart = 0;
	int64_t m_PredictionUs = 0;
	int64_t m_MaxPredictionUs = 0;
	int64_t m_ExtraTickUs = 0;
	int64_t m_MaxExtraTickUs = 0;
	int64_t m_SampleUs = 0;
	int64_t m_MaxSampleUs = 0;
	int m_PredictionCalls = 0;
	int m_ExtraTicks = 0;
	int m_SampleCalls = 0;
	int m_HazardChecks = 0;
	int m_TileReads = 0;
	int m_TileCacheHits = 0;
	int m_FallbackHazard = 0;
	int m_FallbackInvalid = 0;
	bool m_HasPreviousRenderPos = false;
	vec2 m_PreviousRenderPos{};
	float m_FrameDelta = 0.0f;
	float m_PredictionDifference = 0.0f;
	float m_MaxFrameDelta = 0.0f;
	float m_MaxPredictionDifference = 0.0f;
	int m_HookState = -1;

	void SetMode(int Mode)
	{
		if(m_Mode != Mode)
		{
			*this = {};
			m_Mode = Mode;
		}
	}

	CTaterPlusSampleDiag *SampleDiag(bool Local)
	{
		return Local && m_CollectSample ? &m_SampleDiag : nullptr;
	}

	// ElapsedUs 已包含 ExtraUs；extra 是总预测耗时的子集，不能再相加。
	void AddPrediction(int64_t Now, int64_t ElapsedUs, int64_t ExtraUs, int ExtraTicks)
	{
		if(m_WindowStart == 0)
			m_WindowStart = Now;
		ElapsedUs = std::max<int64_t>(ElapsedUs, 0);
		ExtraUs = std::max<int64_t>(ExtraUs, 0);
		++m_PredictionCalls;
		m_PredictionUs += ElapsedUs;
		m_MaxPredictionUs = std::max(m_MaxPredictionUs, ElapsedUs);
		m_ExtraTicks += std::max(ExtraTicks, 0);
		m_ExtraTickUs += ExtraUs;
		m_MaxExtraTickUs = std::max(m_MaxExtraTickUs, ExtraUs);
		m_FrameDiag.AddPrediction(ElapsedUs, ExtraUs);
	}

	void AddSample(int64_t Now, int64_t ElapsedUs, int HazardChecks, int TileReads, int TileCacheHits, int Reason)
	{
		if(m_WindowStart == 0)
			m_WindowStart = Now;
		ElapsedUs = std::max<int64_t>(ElapsedUs, 0);
		++m_SampleCalls;
		m_SampleUs += ElapsedUs;
		m_MaxSampleUs = std::max(m_MaxSampleUs, ElapsedUs);
		m_FrameDiag.AddSample(ElapsedUs);
		m_HazardChecks += std::max(HazardChecks, 0);
		m_TileReads += std::max(TileReads, 0);
		m_TileCacheHits += std::max(TileCacheHits, 0);
		if(Reason == 1)
			++m_FallbackHazard;
		else if(Reason == 2)
			++m_FallbackInvalid;
	}

	void AddFrame(int64_t Now, vec2 RenderPos, vec2 RegularPos, int HookState)
	{
		if(m_WindowStart == 0)
			m_WindowStart = Now;
		if(std::isfinite(RenderPos.x) && std::isfinite(RenderPos.y) &&
			std::isfinite(RegularPos.x) && std::isfinite(RegularPos.y))
		{
			m_FrameDelta = m_HasPreviousRenderPos ? distance(m_PreviousRenderPos, RenderPos) : 0.0f;
			m_PredictionDifference = distance(RenderPos, RegularPos);
			m_MaxFrameDelta = std::max(m_MaxFrameDelta, m_FrameDelta);
			m_MaxPredictionDifference = std::max(m_MaxPredictionDifference, m_PredictionDifference);
			m_PreviousRenderPos = RenderPos;
			m_HasPreviousRenderPos = true;
			m_HookState = HookState;
		}
		else
			BreakFrameSequence();
	}

	void BreakFrameSequence()
	{
		m_FrameDiag.BreakSequence();
		m_HasPreviousRenderPos = false;
		m_FrameDelta = 0.0f;
		m_PredictionDifference = 0.0f;
		m_HookState = -1;
		m_CollectSample = false;
		m_SampleDiag = {};
	}

	bool ReadyToLog(int64_t Now, int64_t Frequency) const
	{
		return m_WindowStart != 0 && Frequency > 0 && Now >= m_WindowStart && Now - m_WindowStart >= Frequency;
	}

	void ResetWindow(int64_t Now)
	{
		const bool HasPreviousRenderPos = m_HasPreviousRenderPos;
		const vec2 PreviousRenderPos = m_PreviousRenderPos;
		const auto FrameDiag = m_FrameDiag;
		const int Mode = m_Mode;
		*this = {};
		m_Mode = Mode;
		m_FrameDiag = FrameDiag;
		m_WindowStart = Now;
		m_HasPreviousRenderPos = HasPreviousRenderPos;
		m_PreviousRenderPos = PreviousRenderPos;
	}
};

inline vec2 TaterPlusSafeVisualPos(vec2 Base, const CTaterPlusVisualSample *pSamples, size_t Count, int FirstTick)
{
	vec2 Safe = Base;
	for(size_t SampleIndex = 0; SampleIndex < Count; ++SampleIndex)
	{
		const auto &Sample = pSamples[SampleIndex];
		if(Sample.m_Tick != FirstTick + static_cast<int>(SampleIndex) ||
			!std::isfinite(Sample.m_Pos.x) || !std::isfinite(Sample.m_Pos.y))
			return Base;
		if(Sample.m_PathBlocked || TaterPlusHazardTile(Sample.m_GameTile) || TaterPlusHazardTile(Sample.m_FrontTile))
			return Safe;
		Safe = Sample.m_Pos;
	}
	return Safe;
}

// 与碰撞层的逐像素路径采样一致；限制跳变长度，传送或失效样本不作直线外推。
template<typename F>
inline bool TaterPlusSegmentSafe(vec2 From, vec2 To, F &&IsHazard, vec2 *pLastSafe)
{
	if(pLastSafe)
		*pLastSafe = From;
	const float Distance = distance(From, To);
	if(!std::isfinite(Distance) || Distance > 256.0f)
		return false;
	const int Steps = std::max(1, static_cast<int>(std::ceil(Distance)));
	for(int Step = 0; Step <= Steps; ++Step)
	{
		const vec2 Pos = mix(From, To, static_cast<float>(Step) / Steps);
		if(IsHazard(Pos))
			return false;
		if(pLastSafe)
			*pLastSafe = Pos;
	}
	return true;
}

struct CTaterDiagState
{
	int m_Mode = -1;
	int m_Reason = 0;
	int64_t m_LastLog = 0;

	bool ShouldLog(bool Enabled, int Mode, int Reason, int64_t Now, int64_t Frequency)
	{
		if(!Enabled || (Mode != 0 && Mode != 17))
		{
			*this = {};
			return false;
		}
		const bool Changed = m_Mode != Mode || m_Reason != Reason;
		m_Mode = Mode;
		m_Reason = Reason;
		if(!Changed || Reason == 0 || (m_LastLog && Now - m_LastLog < Frequency))
			return false;
		m_LastLog = Now;
		return true;
	}
};

// ---- 2026-11-19 新增档（对拍依据见 D:\kehuduan\NovaClient-2.2.9.1-分析\modes-15对拍-20261119.md §9）----

// Fast (JuKKi)（mode 15，Nova bc_inputs=13）：量 0.001-tick，ticks = amount/1000
// （Nova 0x14020f42f divss 1000.0；cvar bc_jukki_input_amount def=1000 max=5000）。
inline float JukkiAmount(int Amount)
{
	return Amount / 1000.0f;
}

// NovaPilot（mode 16，Nova 隐藏 mode 16）：量 0.01-tick，ticks = amount/100
// （Nova 0x14020f627；cvar nc_novapilot_input_amount def=100 max=300）。
inline float NovaPilotAmount(int Amount)
{
	return Amount / 100.0f;
}

// NovaPilot 自适应 jitter（Nova 0x14020ef50 逐条复核）：16 槽 int32 延迟样本环的
// population 方差；样本数 <=4 → 0；jitter = clamp(0.05·std, 0, 0.35)；
// var<0/NaN/Inf → 0（0x140c7eb60=0.05、0x140c83a64=0.35 实读）。
constexpr int NovaPilotJitterSampleSlots = 16;
inline float NovaPilotJitterTicks(const int *pSamples, int Count)
{
	if(!pSamples || Count <= 4)
		return 0.0f;
	if(Count > NovaPilotJitterSampleSlots)
		Count = NovaPilotJitterSampleSlots;
	float Sum = 0.0f;
	for(int i = 0; i < Count; i++)
		Sum += static_cast<float>(pSamples[i]);
	const float Mean = Sum / Count;
	float Variance = 0.0f;
	for(int i = 0; i < Count; i++)
	{
		const float Diff = static_cast<float>(pSamples[i]) - Mean;
		Variance += Diff * Diff;
	}
	Variance /= Count;
	if(!std::isfinite(Variance) || Variance <= 0.0f)
		return 0.0f;
	const float Jitter = std::sqrt(Variance) * 0.05f;
	if(!std::isfinite(Jitter))
		return 0.0f;
	return std::clamp(Jitter, 0.0f, 0.35f);
}

inline float NovaPilotTickOffset(int Amount, bool JitterEnabled, const int *pSamples, int Count)
{
	return NovaPilotAmount(Amount) + (JitterEnabled ? NovaPilotJitterTicks(pSamples, Count) : 0.0f);
}

inline bool FinitePos(vec2 Pos)
{
	return std::isfinite(Pos.x) && std::isfinite(Pos.y);
}

inline bool NovaPilotRejectPosition(vec2 Base, vec2 Pos)
{
	const float Distance = distance(Base, Pos);
	return !FinitePos(Pos) || !std::isfinite(Distance) || Distance > 300.0f || Distance <= 1.0f;
}

inline bool NovaPilotFreezeTile(int Tile)
{
	return Tile == TILE_FREEZE || Tile == TILE_DFREEZE || Tile == TILE_LFREEZE;
}

// NovaPilot 渲染 Catmull-Rom（Nova 0x14020fa30 求值；采样门 0x1408126c0：t-2/t-1/t/t+1
// 四槽连续）。标准均匀 Catmull-Rom（切向 0.5·(p2-p0)），p(0)=P1、p(1)=P2。
inline float CatmullRom(float P0, float P1, float P2, float P3, float T)
{
	const float T2 = T * T;
	const float T3 = T2 * T;
	return 0.5f * ((2.0f * P1) + (-P0 + P2) * T +
			       (2.0f * P0 - 5.0f * P1 + 4.0f * P2 - P3) * T2 +
				       (-P0 + 3.0f * P1 - 3.0f * P2 + P3) * T3);
}

inline vec2 NovaPilotCurvedPos(vec2 P0, vec2 P1, vec2 P2, vec2 P3, float T, vec2 Linear, bool *pFallback)
{
	if(pFallback)
		*pFallback = false;
	if(!FinitePos(P0) || !FinitePos(P1) || !FinitePos(P2) || !FinitePos(P3) ||
		!std::isfinite(T) || distance(P0, P1) > 256.0f ||
		distance(P1, P2) > 256.0f || distance(P2, P3) > 256.0f)
	{
		if(pFallback)
			*pFallback = true;
		return Linear;
	}
	const vec2 Curved(CatmullRom(P0.x, P1.x, P2.x, P3.x, T),
		CatmullRom(P0.y, P1.y, P2.y, P3.y, T));
	if(FinitePos(Curved))
		return Curved;
	if(pFallback)
		*pFallback = true;
	return Linear;
}
}

#endif
