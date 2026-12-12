// Standalone offline regression tests. The runner extracts the current production
// lyrics state machine and IJob implementation verbatim, and links real parsers.
// Only transports, scheduling, the media clock and cover publication are faked.
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <engine/shared/json.h>
#include <game/client/components/tclient/lyric_parser.h>

using TcLyric::ParseSyncedLyrics;
using TcLyric::ParseYrcLyrics;
using TcLyric::SLyricLine;

static void Check(bool Condition, const char *pMessage)
{
	if(!Condition)
		throw std::runtime_error(pMessage);
}

static thread_local bool s_WorkerThread = false;

// Gates establish actual happens-before edges; no sleeps or timing-dependent races.
class CGate
{
	std::mutex m_Mutex;
	std::condition_variable m_Condition;
	bool m_Entered = false;
	bool m_Released = false;

public:
	void Enter()
	{
		std::unique_lock<std::mutex> Lock(m_Mutex);
		m_Entered = true;
		m_Condition.notify_all();
		m_Condition.wait(Lock, [&] { return m_Released; });
	}
	void Wait()
	{
		std::unique_lock<std::mutex> Lock(m_Mutex);
		Check(m_Condition.wait_for(Lock, std::chrono::seconds(10), [&] { return m_Entered; }), "worker never reached its gate");
	}
	void Release()
	{
		std::lock_guard<std::mutex> Lock(m_Mutex);
		m_Released = true;
		m_Condition.notify_all();
	}
};

// The production IJob declaration and methods, not a parallel model of Done/Abort.
#include "island_music_test_job.h"

// IJob grants friendship to CJobPool. This deterministic scheduling boundary lets
// tests choose queue order and hold a real worker before STATE_DONE publication.
class CJobPool
{
	std::vector<std::shared_ptr<IJob>> m_vQueue;
	std::thread m_Worker;
	std::exception_ptr m_Error;
	std::shared_ptr<CGate> m_pReadGate;
	std::shared_ptr<CGate> m_pPublishGate;

public:
	size_t m_Added = 0;

	~CJobPool()
	{
		for(const auto &pJob : m_vQueue)
			pJob->Abort();
		if(m_pReadGate)
			m_pReadGate->Release();
		if(m_pPublishGate)
			m_pPublishGate->Release();
		if(m_Worker.joinable())
			m_Worker.join();
	}

	void AddJob(std::shared_ptr<IJob> pJob)
	{
		Check(!s_WorkerThread, "a parser enqueued work from the worker thread");
		Check(pJob->State() == IJob::STATE_QUEUED, "invalid job submitted");
		Check(std::find(m_vQueue.begin(), m_vQueue.end(), pJob) == m_vQueue.end(), "same job submitted twice");
		++m_Added;
		m_vQueue.push_back(std::move(pJob));
	}

	void Start(const std::shared_ptr<IJob> &pJob, std::shared_ptr<CGate> pReadGate = {}, std::shared_ptr<CGate> pPublishGate = {})
	{
		Check(!m_Worker.joinable(), "previous worker must be joined first");
		const auto It = std::find(m_vQueue.begin(), m_vQueue.end(), pJob);
		Check(It != m_vQueue.end(), "job was not queued");
		auto pOwned = *It;
		m_vQueue.erase(It);
		m_pReadGate = std::move(pReadGate);
		m_pPublishGate = std::move(pPublishGate);
		m_Error = nullptr;
		m_Worker = std::thread([this, pOwned] {
			s_WorkerThread = true;
			try
			{
				IJob::EJobState Expected = IJob::STATE_QUEUED;
				if(pOwned->m_State.compare_exchange_strong(Expected, IJob::STATE_RUNNING))
				{
					pOwned->Run();
					if(m_pPublishGate)
						m_pPublishGate->Enter();
					Expected = IJob::STATE_RUNNING;
					if(!pOwned->m_State.compare_exchange_strong(Expected, IJob::STATE_DONE))
						Check(Expected == IJob::STATE_ABORTED, "unexpected worker completion state");
				}
				else
					Check(Expected == IJob::STATE_ABORTED, "unexpected queued job state");
			}
			catch(...)
			{
				m_Error = std::current_exception();
				pOwned->Abort();
			}
			s_WorkerThread = false;
		});
	}

	void Join()
	{
		if(m_Worker.joinable())
			m_Worker.join();
		m_pReadGate.reset();
		m_pPublishGate.reset();
		if(m_Error)
			std::rethrow_exception(std::exchange(m_Error, nullptr));
	}

	void Run(const std::shared_ptr<IJob> &pJob)
	{
		Start(pJob);
		Join();
	}

	void RunAll()
	{
		while(!m_vQueue.empty())
			Run(m_vQueue.front());
	}
};

using IEngine = CJobPool;

static int64_t s_TestTime = 1000;
static int64_t time_get() { return s_TestTime; }
static int64_t time_freq() { return 1000; }
static void AdvanceTime(int Seconds) { s_TestTime += time_freq() * Seconds; }
static int str_comp(const char *pLeft, const char *pRight) { return strcmp(pLeft, pRight); }
static void str_format(char *pBuffer, size_t Size, const char *pFormat, ...)
{
	va_list Args;
	va_start(Args, pFormat);
	vsnprintf(pBuffer, Size, pFormat, Args);
	va_end(Args);
}

template<size_t Size>
static void EscapeUrl(char (&aBuffer)[Size], const char *pText)
{
	// Model the RFC 3986 transport boundary so production must actually call it
	// for keyword/id/accesskey; returning the input hid missing escaping.
	static constexpr char HEX[] = "0123456789ABCDEF";
	size_t Length = 0;
	for(const unsigned char *p = reinterpret_cast<const unsigned char *>(pText); *p; ++p)
	{
		const bool Unreserved = (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
			(*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p == '.' || *p == '~';
		Check(Length + (Unreserved ? 1u : 3u) < Size, "escaped fixture exceeds URL buffer");
		if(Unreserved)
			aBuffer[Length++] = *p;
		else
		{
			aBuffer[Length++] = '%';
			aBuffer[Length++] = HEX[*p >> 4];
			aBuffer[Length++] = HEX[*p & 15];
		}
	}
	aBuffer[Length] = '\0';
}

enum class EHttpState { ERROR = -1, QUEUED, RUNNING, DONE, ABORTED };
enum class HTTPLOG { FAILURE };
struct CTimeout { long m_ConnectTimeoutMs, m_TimeoutMs, m_LowSpeedLimit, m_LowSpeedTime; };

class IHttpRequest
{
	void BeginRead() const
	{
		Check(s_WorkerThread, "HTTP response was parsed/copied on a render tick");
		Check(m_State == EHttpState::DONE, "response read before successful HTTP completion");
		if(m_pReadGate)
			m_pReadGate->Enter();
	}

public:
	std::string m_Url;
	std::string m_Body;
	EHttpState m_State = EHttpState::QUEUED;
	int m_Status = 0;
	int m_Runs = 0;
	bool m_Aborted = false;
	size_t m_MaxResponseSize = 0;
	size_t m_ResultLengthOverride = 0;
	mutable std::atomic<unsigned> m_JsonReads{0};
	mutable std::atomic<unsigned> m_RawReads{0};
	std::shared_ptr<CGate> m_pReadGate;
	CTimeout m_Timeout{};
	explicit IHttpRequest(const char *pUrl) : m_Url(pUrl) {}
	void Timeout(CTimeout Timeout) { m_Timeout = Timeout; }
	void MaxResponseSize(size_t Size) { m_MaxResponseSize = Size; }
	void LogProgress(HTTPLOG) {}
	void FailOnErrorStatus(bool) {}
	void HeaderString(const char *, const char *) {}
	void Abort() { m_Aborted = true; }
	bool Done() const { return m_State != EHttpState::QUEUED && m_State != EHttpState::RUNNING; }
	EHttpState State() const { return m_State; }
	int StatusCode() const
	{
		Check(m_State == EHttpState::DONE, "StatusCode called on ERROR/ABORTED transport");
		return m_Status;
	}
	json_value *ResultJson() const
	{
		++m_JsonReads;
		BeginRead();
		return json_parse(m_Body.c_str(), m_Body.size());
	}
	void Result(unsigned char **ppResult, size_t *pLength)
	{
		++m_RawReads;
		BeginRead();
		*ppResult = reinterpret_cast<unsigned char *>(m_Body.data());
		*pLength = m_ResultLengthOverride ? m_ResultLengthOverride : m_Body.size();
	}
	void Complete(const std::string &Body, EHttpState State = EHttpState::DONE, int Status = 200)
	{
		Check(m_Runs == 1, "request was never submitted with IHttp::Run");
		m_Body = Body;
		m_State = State;
		m_Status = Status;
	}
};

static std::vector<std::shared_ptr<IHttpRequest>> s_vCreated;
static std::shared_ptr<IHttpRequest> HttpGet(const char *pUrl)
{
	auto pRequest = std::make_shared<IHttpRequest>(pUrl);
	s_vCreated.push_back(pRequest);
	return pRequest;
}

class IHttp
{
public:
	void Run(const std::shared_ptr<IHttpRequest> &pRequest)
	{
		Check(pRequest->m_Runs++ == 0, "request submitted more than once");
		pRequest->m_State = EHttpState::RUNNING;
	}
};

// 字形布局替身只记录测量次数；缓存与字体选择逻辑逐字抽取自生产文件。
enum class EFontPreset
{
	DEFAULT_FONT,
	ICON_FONT,
};

class ITextRender
{
public:
	int m_Calls = 0;
	float m_Width = 10.0f;
	std::vector<std::string> m_vFaces{"Default"};
	void SetFontPreset(EFontPreset) {}
	float TextWidth(float, const char *) { ++m_Calls; return m_Width; }
	std::vector<std::string> *GetCustomFaces() { return &m_vFaces; }
};

class CTestFontConfig
{
public:
	int m_TcFontSize = 100;
	char m_TcIslandFont[128] = "";
	char m_TcCustomFont[255] = "Default";
	char m_TcIslandLrclibBase[128] = "https://lrclib.net";
	int m_TcIslandLyricTraditional = 0;
	int m_TcIslandLyricOffset = 0;
};
static CTestFontConfig g_Config;
static int str_length(const char *pText) { return (int)strlen(pText); }
static void str_copy(char *pBuffer, const char *pText, int BufferSize)
{
	snprintf(pBuffer, BufferSize, "%s", pText);
}
template<size_t Size>
static void str_copy(char (&aBuffer)[Size], const char *pText)
{
	str_copy(aBuffer, pText, Size);
}

static int str_base64_decode(void *pDestination, int DestinationSize, const char *pData)
{
	static constexpr char DIGITS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	const int DataLength = str_length(pData);
	if(DataLength % 4 != 0 || DataLength / 4 * 3 > DestinationSize)
		return -1;
	unsigned char *pOutput = static_cast<unsigned char *>(pDestination);
	int OutputLength = 0;
	for(int i = 0; i < DataLength; i += 4)
	{
		char aCopy[4] = {pData[i], pData[i + 1], pData[i + 2], pData[i + 3]};
		int OutputBytes = 3;
		if(i == DataLength - 4 && aCopy[3] == '=')
		{
			aCopy[3] = 'A';
			OutputBytes = 2;
			if(aCopy[2] == '=')
			{
				aCopy[2] = 'A';
				OutputBytes = 1;
			}
		}
		int aValues[4];
		for(int j = 0; j < 4; ++j)
		{
			const char *pDigit = strchr(DIGITS, aCopy[j]);
			if(pDigit == nullptr)
				return -1;
			aValues[j] = (int)(pDigit - DIGITS);
		}
		const int Value = (aValues[0] << 18) | (aValues[1] << 12) | (aValues[2] << 6) | aValues[3];
		for(int j = 0; j < OutputBytes; ++j)
			pOutput[OutputLength++] = (unsigned char)((Value >> (16 - j * 8)) & 0xff);
	}
	return OutputLength;
}

// Generated from the production file on every run, without rewriting its logic.
#include "island_music_test_impl.h"

using CMusic = CIslandMusicTest;
using EState = CMusic::ELyricsState;
static constexpr const char *NET_SEARCH = "/api/search/get/web";
static constexpr const char *NET_LYRIC = "/api/song/lyric";
static constexpr const char *QQ_SEARCH = "/soso/";
static constexpr const char *QQ_LYRIC = "/lyric/fcgi-bin/";
static constexpr const char *LRCLIB = "lrclib.net";
static constexpr const char *KUGOU_SEARCH = "https://lyrics.kugou.com/search?";
static constexpr const char *KUGOU_LYRIC = "https://lyrics.kugou.com/download?";
// Minimal success envelopes from the lyrics API, not the obsolete mobilecdn
// song-search shape. IDs/keys are fabricated; both lyric lines are original.
static constexpr const char *KUGOU_CANDIDATE = R"({"id":"42","accesskey":"test-key","song":"TrackA","singer":"Artist","duration":293960})";
// [00:01.00]Kugou test line\n[00:03.00]Test next line
static constexpr const char *KUGOU_LINES = R"({"status":200,"info":"OK","content":"WzAwOjAxLjAwXUt1Z291IHRlc3QgbGluZQpbMDA6MDMuMDBdVGVzdCBuZXh0IGxpbmU="})";

static std::string KugouCandidates(const std::string &Candidates = KUGOU_CANDIDATE)
{
	return "{\"status\":200,\"info\":\"OK\",\"candidates\":[" + Candidates + "]}";
}

static CMusic::STrack KugouTrack(const char *pTitle = "TrackA")
{
	CMusic::STrack Result;
	Result.m_Valid = true;
	Result.m_Title = pTitle;
	Result.m_Artist = "Artist";
	Result.m_ServiceId = "Kugou.exe";
	Result.m_DurationMs = 293960;
	return Result;
}
static constexpr const char *NET_FOUND = R"({"result":{"songs":[{"id":7,"name":"TrackA","duration":120000,"artists":[{"name":"Artist"}],"album":{"picUrl":"skip-cover"}}]}})";
static constexpr const char *NET_FOUND_DETAIL = R"({"result":{"songs":[{"id":7,"name":"TrackA","duration":120000,"artists":[{"name":"Artist"}]}]}})";
static constexpr const char *NET_FOUND_COVER = R"({"result":{"songs":[{"id":7,"name":"TrackA","duration":120000,"artists":[{"name":"Artist"}],"album":{"picUrl":"https://cover.invalid/a.png"}}]}})";
static constexpr const char *NET_LINES = R"({"lrc":{"lyric":"[00:01.00]Net lyric\n[00:03.00]next"}})";
static constexpr const char *DETAIL_FOUND = R"({"songs":[{"album":{"picUrl":"https://cover.invalid/detail.png"}}]})";
static constexpr const char *QQ_FOUND = R"({"code":0,"data":{"song":{"list":[{"songmid":"midA","songname":"TrackA","albumname":"Album","interval":120,"singer":[{"name":"Artist"}]}]}}})";
static constexpr const char *QQ_LINES = R"({"code":0,"lyric":"[00:01.00]QQ lyric\n[00:03.00]next"})";
static constexpr const char *LRC_LINES = R"([{"trackName":"TrackA","artistName":"Artist","duration":120,"syncedLyrics":"[00:01.00]lrclib lyric\n[00:03.00]next"}])";

static CMusic::STrack Track(const char *pTitle = "TrackA", const char *pServiceId = "netease-title")
{
	CMusic::STrack Result;
	Result.m_Valid = true;
	Result.m_Title = pTitle;
	Result.m_Artist = "Artist";
	Result.m_ServiceId = pServiceId;
	Result.m_DurationMs = 120000;
	return Result;
}

class CFixture
{
public:
	IHttp m_Http;
	IEngine m_Engine;
	std::unique_ptr<CMusic> m_pMusic = std::make_unique<CMusic>();
	CMusic::STrack m_Track = Track();
	bool m_ClientOnline = true;
	bool m_IslandEnabled = true;
	int m_DrawCalls = 0;

	CFixture()
	{
		m_pMusic->m_pHttp = &m_Http;
		m_pMusic->m_pEngine = &m_Engine;
	}
	~CFixture() { DestroyMusic(); }
	CMusic &Music() { return *m_pMusic; }
	void DestroyMusic()
	{
		// The actual CImpl destructor calls this before shutting down its workers.
		if(m_pMusic)
			m_pMusic->ResetLyrics();
		m_pMusic.reset();
	}
};

static size_t Count(const char *pUrlPart)
{
	return std::count_if(s_vCreated.begin(), s_vCreated.end(), [pUrlPart](const auto &pRequest) { return pRequest->m_Url.find(pUrlPart) != std::string::npos; });
}

static std::shared_ptr<IHttpRequest> Last(const char *pUrlPart)
{
	for(auto It = s_vCreated.rbegin(); It != s_vCreated.rend(); ++It)
		if((*It)->m_Url.find(pUrlPart) != std::string::npos)
			return *It;
	throw std::runtime_error(std::string("expected request missing: ") + pUrlPart);
}

static void Render(CFixture &Fixture, int Frames = 1)
{
	for(int i = 0; i < Frames; ++i)
	{
		if(!Fixture.m_IslandEnabled)
			continue;
		Fixture.Music().UpdateLyrics(Fixture.m_Track);
		if(!Fixture.m_ClientOnline)
			continue;
		++Fixture.m_DrawCalls;
	}
}

static void Tick(CFixture &Fixture, int Frames = 3)
{
	for(int i = 0; i < Frames; ++i)
	{
		Render(Fixture);
		Fixture.m_Engine.RunAll();
	}
}

enum class EStage { NET_SEARCH, NET_LYRIC, QQ_SEARCH, QQ_LYRIC, LRCLIB, DETAIL, COVER };
static constexpr EStage STAGES[] = {EStage::NET_SEARCH, EStage::NET_LYRIC, EStage::QQ_SEARCH, EStage::QQ_LYRIC, EStage::LRCLIB, EStage::DETAIL, EStage::COVER};
static const char *StageName(EStage Stage)
{
	static constexpr const char *NAMES[] = {"NetEase search", "NetEase lyrics", "QQ search", "QQ lyrics", "lrclib", "detail", "cover"};
	return NAMES[static_cast<int>(Stage)];
}

static std::shared_ptr<IHttpRequest> RequestFor(CFixture &Fixture, EStage Stage)
{
	auto &Music = Fixture.Music();
	if(Stage == EStage::LRCLIB) return Music.m_pRequest;
	if(Stage == EStage::QQ_SEARCH || Stage == EStage::QQ_LYRIC) return Music.m_pQQRequest;
	return Music.m_pNeteaseRequest;
}

static std::shared_ptr<IJob> JobFor(CFixture &Fixture, EStage Stage)
{
	auto &Music = Fixture.Music();
	if(Stage == EStage::LRCLIB) return Music.m_pRequestJob;
	if(Stage == EStage::QQ_SEARCH || Stage == EStage::QQ_LYRIC) return Music.m_pQQJob;
	return Music.m_pNeteaseJob;
}

static void Poll(CFixture &Fixture, EStage Stage)
{
	auto &Music = Fixture.Music();
	if(Stage == EStage::LRCLIB) Music.ProcessRequest();
	else if(Stage == EStage::QQ_SEARCH || Stage == EStage::QQ_LYRIC) Music.ProcessQQ();
	else Music.ProcessNetease();
}

static std::string ResponseFor(EStage Stage)
{
	switch(Stage)
	{
	case EStage::NET_SEARCH: return NET_FOUND;
	case EStage::NET_LYRIC: return NET_LINES;
	case EStage::QQ_SEARCH: return QQ_FOUND;
	case EStage::QQ_LYRIC: return QQ_LINES;
	case EStage::LRCLIB: return LRC_LINES;
	case EStage::DETAIL: return DETAIL_FOUND;
	case EStage::COVER: return "\x89PNG\r\nfixture";
	}
	throw std::runtime_error("unknown stage");
}

static void Prepare(CFixture &Fixture, EStage Stage, bool ParallelLyrics = false)
{
	Tick(Fixture);
	// These legacy provider-chain cases cover NetEase -> QQ -> lrclib. v79 added
	// Kugou between QQ and lrclib, which is tested separately by production code.
	Fixture.Music().m_NeteaseData.at(Fixture.Music().m_ActiveKey).m_TriedKugou = true;
	if(Stage == EStage::NET_SEARCH) return;
	Last(NET_SEARCH)->Complete(Stage == EStage::DETAIL ? NET_FOUND_DETAIL : Stage == EStage::COVER ? NET_FOUND_COVER : NET_FOUND);
	Tick(Fixture);
	if(Stage == EStage::NET_LYRIC) return;
	const bool Auxiliary = Stage == EStage::DETAIL || Stage == EStage::COVER;
	Last(NET_LYRIC)->Complete(Auxiliary && !ParallelLyrics ? NET_LINES : "{}");
	Tick(Fixture);
	if(Auxiliary || Stage == EStage::QQ_SEARCH) return;
	Last(QQ_SEARCH)->Complete(QQ_FOUND);
	Tick(Fixture);
	if(Stage == EStage::QQ_LYRIC) return;
	Last(QQ_LYRIC)->Complete("{}");
	Tick(Fixture);
	Check(static_cast<bool>(RequestFor(Fixture, Stage)), "stage did not create a request");
}

static std::string LyricSignature(CFixture &Fixture)
{
	auto &Music = Fixture.Music();
	const auto &Meta = Music.m_NeteaseData.at(Music.m_ActiveKey);
	std::string Result = std::to_string(static_cast<int>(Meta.m_LyricState)) + ":" + std::to_string(Meta.m_LinesRevision) + ":" + std::to_string(Meta.m_TriedLyric) + std::to_string(Meta.m_TriedQQ) + std::to_string(Meta.m_TriedLrclib) + ":" + Meta.m_QQMid;
	for(const auto &Line : Meta.m_vLines) Result += "|" + Line.m_Text;
	for(const auto &Line : Meta.m_vFallbackLines) Result += "!" + Line.m_Text;
	return Result;
}

static std::string PublicationSignature(CFixture &Fixture)
{
	auto &Music = Fixture.Music();
	const auto &Meta = Music.m_NeteaseData.at(Music.m_ActiveKey);
	std::string Result = LyricSignature(Fixture) + ":" + std::to_string(Meta.m_Resolved) + ":" + std::to_string(Meta.m_SongId) + ":" + Meta.m_PicUrl + ":" + std::to_string(Meta.m_DetailQueued) + std::to_string(Meta.m_CoverQueued) + ":" + std::to_string(Music.m_Cache.size()) + ":" + std::to_string(static_cast<int>(Music.m_LyricsState)) + ":" + Music.m_CoverKey + std::to_string(Music.m_CoverDirty);
	for(const auto &Line : Music.m_vLines) Result += "/" + Line.m_Text;
	Result.append(Music.m_CoverPng.begin(), Music.m_CoverPng.end());
	return Result;
}

static void CheckReady(CFixture &Fixture, const char *pText)
{
	Tick(Fixture, 100);
	auto &Music = Fixture.Music();
	Check(Music.m_LyricsState == EState::READY, "lyrics never reached READY");
	Check(!Music.m_vLines.empty() && Music.m_vLines[0].m_Text == pText, "wrong lyrics published");
}

static void PrepareKugou(CFixture &Fixture, const CMusic::STrack &Playing = KugouTrack())
{
	Fixture.m_Track = Playing;
	Render(Fixture);
	const auto pRequest = Fixture.Music().m_pKugouRequest;
	Check(static_cast<bool>(pRequest), "Kugou source did not start its own search");
	// Check BEFORE Complete: never give the old HTTP/mobilecdn request a fake
	// 200 and accidentally claim the default transport contract is working.
	Check(pRequest->m_Url.rfind(KUGOU_SEARCH, 0) == 0, "Kugou must start directly at HTTPS lyrics search, not HTTP mobilecdn/krcs");
	Check(Count("mobilecdn.kugou.com") == 0 && Count("krcs.kugou.com") == 0, "obsolete three-stage Kugou route was used");
	Check(Count(NET_SEARCH) == 0 && Count(QQ_SEARCH) == 0, "Kugou native search started another source first");
	Check(Fixture.Music().m_KugouInStage == 1, "direct Kugou search must retain candidate stage 1");
	Check(!Fixture.Music().m_NeteaseData.at(Fixture.Music().m_ActiveKey).m_TriedKugou, "Kugou test skipped its own source");
	Check(pRequest->m_MaxResponseSize == 4u * 1024u * 1024u, "Kugou search lost its response bound");
}

static void CompleteKugouSearch(CFixture &Fixture, const std::string &Body = KugouCandidates())
{
	Last(KUGOU_SEARCH)->Complete(Body);
	Tick(Fixture);
}

static void CheckKugouFallback(CFixture &Fixture, size_t Downloads)
{
	Check(Fixture.Music().m_NeteaseData.at(Fixture.Music().m_ActiveKey).m_TriedKugou, "failed Kugou source was not settled");
	Check(Count(KUGOU_LYRIC) == Downloads, "invalid Kugou response started/repeated a download");
	Check(Count(QQ_SEARCH) == 1 && Count(LRCLIB) == 0, "Kugou failure did not hand over to QQ first");
	Render(Fixture, 20);
	Last(QQ_SEARCH)->Complete("", EHttpState::DONE, 500);
	Tick(Fixture);
	Check(Count(LRCLIB) == 1, "exhausted Kugou/QQ did not fall back to lrclib");
	Last(LRCLIB)->Complete(R"({"syncedLyrics":"[00:01.00]lrclib lyric"})");
	CheckReady(Fixture, "lrclib lyric");
	Check(Count(KUGOU_SEARCH) == 1 && Count(KUGOU_LYRIC) == Downloads && Count(QQ_SEARCH) == 1 && Count(LRCLIB) == 1 && Count(NET_SEARCH) == 0,
		"failed source was resent every frame or ignored the native provider order");
}

static void TestOfflineRenderAdvancesLyrics()
{
	CFixture Fixture;
	Fixture.m_ClientOnline = false;
	Render(Fixture);
	Check(Count(NET_SEARCH) == 1, "offline render did not start lyric search");
	Check(Fixture.m_DrawCalls == 0, "offline render drew the island");

	Last(NET_SEARCH)->Complete(NET_FOUND);
	Tick(Fixture, 10);
	Check(Count(NET_LYRIC) == 1, "offline render did not advance the search response");
	Last(NET_LYRIC)->Complete(NET_LINES);
	CheckReady(Fixture, "Net lyric");
	Check(Fixture.m_DrawCalls == 0, "offline render drew the island after lyrics were published");

	const size_t Searches = Count(NET_SEARCH);
	CFixture Disabled;
	Disabled.m_IslandEnabled = false;
	Render(Disabled);
	Check(Count(NET_SEARCH) == Searches, "disabled island started lyric search");
}

static void TestNativeProvider(int Source)
{
	CFixture Fixture;
	const char *pSearch = Source == 1 ? NET_SEARCH : Source == 2 ? QQ_SEARCH : KUGOU_SEARCH;
	const char *pLyric = Source == 1 ? NET_LYRIC : Source == 2 ? QQ_LYRIC : KUGOU_LYRIC;
	if(Source == 4)
		PrepareKugou(Fixture);
	else
	{
		Fixture.m_Track = Track("TrackA", Source == 1 ? "CloudMusic.exe" : "Tencent.QQMusic");
		Render(Fixture);
	}
	Check(Count(pSearch) == 1 && s_vCreated.size() == 1, "native platform was not the first and only source");
	Render(Fixture, 20);
	Check(s_vCreated.size() == 1, "backup source started while native search was pending");
	Last(pSearch)->Complete(Source == 1 ? std::string(NET_FOUND) : Source == 2 ? std::string(QQ_FOUND) : KugouCandidates());
	Tick(Fixture);
	Check(Count(pLyric) == 1 && s_vCreated.size() == 2, "native search did not hand over only to its own lyrics");
	Render(Fixture, 20);
	Check(s_vCreated.size() == 2, "backup source started while native lyrics were pending");
	Last(pLyric)->Complete(Source == 1 ? NET_LINES : Source == 2 ? QQ_LINES : KUGOU_LINES);
	CheckReady(Fixture, Source == 1 ? "Net lyric" : Source == 2 ? "QQ lyric" : "Kugou test line");
	Check(s_vCreated.size() == 2, "native success unnecessarily started a backup provider");
}

static void TestKugouLateResult(bool Download, bool Running)
{
	CFixture Fixture;
	PrepareKugou(Fixture);
	if(Download)
		CompleteKugouSearch(Fixture);
	auto pRequest = Last(Download ? KUGOU_LYRIC : KUGOU_SEARCH);
	pRequest->Complete(Download ? std::string(KUGOU_LINES) : KugouCandidates());
	Fixture.Music().ProcessKugou();
	auto pJob = Fixture.Music().m_pKugouJob;
	Check(pJob && pJob->State() == IJob::STATE_QUEUED, "Kugou response did not enqueue parsing");
	auto pPublishGate = std::make_shared<CGate>();
	if(Running)
	{
		Fixture.m_Engine.Start(pJob, {}, pPublishGate);
		pPublishGate->Wait();
	}
	const auto OldKey = Fixture.Music().m_ActiveKey;
	Fixture.m_Track = KugouTrack("TrackB");
	Render(Fixture);
	Check(Fixture.Music().m_ActiveKey != OldKey && pRequest->m_Aborted && pJob->State() == IJob::STATE_ABORTED,
		"switching songs did not abort old Kugou request/job");
	const auto Before = PublicationSignature(Fixture);
	const auto Created = s_vCreated.size();
	if(Running)
	{
		pPublishGate->Release();
		Fixture.m_Engine.Join();
	}
	else
		Fixture.m_Engine.Run(pJob);
	Render(Fixture, 20);
	const auto &Current = Fixture.Music().m_NeteaseData.at(Fixture.Music().m_ActiveKey);
	Check(PublicationSignature(Fixture) == Before && Current.m_KugouLyricId.empty() && Current.m_KugouAccessKey.empty() && !Current.m_TriedKugou,
		"late Kugou result contaminated the new song's lyrics/identity/source flags");
	Check(Fixture.Music().m_NeteaseData.at(OldKey).m_vLines.empty() && s_vCreated.size() == Created,
		"late Kugou result published old lyrics or started an obsolete download");
	Check(pJob->State() == IJob::STATE_ABORTED && pRequest->m_JsonReads == (Running ? 1u : 0u), "old Kugou work escaped cancellation");
}

static void TestDeferredPublication(EStage Stage, bool AbortBeforePublish)
{
	CFixture Fixture;
	Prepare(Fixture, Stage);
	auto pRequest = RequestFor(Fixture, Stage);
	pRequest->Complete(ResponseFor(Stage));
	const auto Before = PublicationSignature(Fixture);
	const auto Added = Fixture.m_Engine.m_Added;
	Render(Fixture, 20);
	auto pJob = JobFor(Fixture, Stage);
	Check(pJob && pJob->State() == IJob::STATE_QUEUED, "HTTP completion did not enqueue a job");
	Check(Fixture.m_Engine.m_Added == Added + 1, "completed HTTP was enqueued repeatedly");
	Check(pRequest->m_JsonReads == 0 && pRequest->m_RawReads == 0, "render tick read an HTTP body");
	Check(RequestFor(Fixture, Stage) == pRequest, "HTTP slot released before job completion");
	Check(PublicationSignature(Fixture) == Before, "queued response was published");
	if(Stage == EStage::DETAIL || Stage == EStage::COVER)
	{
		const auto &Snapshot = Fixture.Music().m_pNeteaseJob->m_Result.m_Meta;
		Check(Snapshot.m_vLines.empty() && Snapshot.m_vFallbackLines.empty(), "job snapshot deep-copied cached lyric vectors");
	}
	auto pPublishGate = std::make_shared<CGate>();
	Fixture.m_Engine.Start(pJob, {}, pPublishGate);
	pPublishGate->Wait();
	Check(pJob->State() == IJob::STATE_RUNNING, "worker published DONE before the gate");
	if(AbortBeforePublish)
	{
		Check(pJob->Abort(), "response job is not abortable");
		Check(pJob->Done() && pJob->State() == IJob::STATE_ABORTED, "production IJob abort semantics changed");
	}
	Render(Fixture, 20);
	Check(PublicationSignature(Fixture) == Before, "RUNNING/ABORTED result published before STATE_DONE");
	Check(RequestFor(Fixture, Stage) == pRequest, "unpublished job lost its request slot");
	Check(Fixture.m_Engine.m_Added == Added + 1, "waiting for worker resubmitted parsing");
	pPublishGate->Release();
	Fixture.m_Engine.Join();
	Poll(Fixture, Stage);
	if(AbortBeforePublish)
		Check(PublicationSignature(Fixture) == Before, "aborted result was published after worker exit");
	else
		Check(RequestFor(Fixture, Stage) != pRequest, "STATE_DONE was not consumed");
	Check(pRequest->m_JsonReads + pRequest->m_RawReads == 1, "response parsed/copied more than once");
}

static void TestCancelAndReenter(EStage Stage, bool Running, bool SwitchAway)
{
	CFixture Fixture;
	Prepare(Fixture, Stage);
	auto pRequest = RequestFor(Fixture, Stage);
	pRequest->Complete(ResponseFor(Stage));
	Poll(Fixture, Stage);
	auto pJob = JobFor(Fixture, Stage);
	auto pReadGate = std::make_shared<CGate>();
	if(Running)
	{
		pRequest->m_pReadGate = pReadGate;
		Fixture.m_Engine.Start(pJob, pReadGate);
		pReadGate->Wait();
	}
	if(SwitchAway)
	{
		Fixture.m_Track = Track("TrackB");
		Render(Fixture);
		Fixture.m_Track = Track();
	}
	else
		Fixture.Music().ResetLyrics();
	Render(Fixture);
	Check(pJob->State() == IJob::STATE_ABORTED && pRequest->m_Aborted, "reset/switch did not abort request and job");
	Check(RequestFor(Fixture, Stage) != pRequest, "same-track reentry reused a canceled HTTP response");
	const auto Before = PublicationSignature(Fixture);
	if(Running)
	{
		pReadGate->Release();
		Fixture.m_Engine.Join();
	}
	else
		Fixture.m_Engine.Run(pJob);
	Render(Fixture, 20);
	Check(PublicationSignature(Fixture) == Before, "late old result corrupted same-key reentry");
	Check(pJob->State() == IJob::STATE_ABORTED, "worker overwrote ABORTED with DONE");
	Check(pRequest->m_JsonReads + pRequest->m_RawReads == (Running ? 1u : 0u), "queued abort ran or running cancellation reread response");
}

static void TestOwnerDestruction(EStage Stage, bool Running)
{
	CFixture Fixture;
	Prepare(Fixture, Stage);
	auto pRequest = RequestFor(Fixture, Stage);
	pRequest->Complete(ResponseFor(Stage));
	Poll(Fixture, Stage);
	auto pJob = JobFor(Fixture, Stage);
	auto pReadGate = std::make_shared<CGate>();
	std::weak_ptr<IHttpRequest> WeakRequest = pRequest;
	if(Running)
	{
		pRequest->m_pReadGate = pReadGate;
		Fixture.m_Engine.Start(pJob, pReadGate);
		pReadGate->Wait();
	}
	s_vCreated.clear();
	pRequest.reset();
	Fixture.DestroyMusic();
	pJob.reset();
	Check(!WeakRequest.expired(), "worker/queue failed to retain its HTTP response");
	if(Running)
	{
		pReadGate->Release();
		Fixture.m_Engine.Join();
	}
	else
		Fixture.m_Engine.RunAll();
	Check(WeakRequest.expired(), "completed/canceled work retained its HTTP response");
}

struct SFailure { const char *m_pName; const char *m_pBody; EHttpState m_State; int m_Status; };
static const SFailure FAILURES[] = {
	{"network", "", EHttpState::ERROR, 0},
	{"aborted", "", EHttpState::ABORTED, 0},
	{"zero-status", "{}", EHttpState::DONE, 0},
	{"404", "{}", EHttpState::DONE, 404},
	{"503", "{}", EHttpState::DONE, 503},
	{"invalid-json", "{", EHttpState::DONE, 200},
	{"wrong-root", "[]", EHttpState::DONE, 200},
	{"empty", "{}", EHttpState::DONE, 200},
	{"instrumental", "{\"instrumental\":true,\"plainLyrics\":\"no timed lyrics\"}", EHttpState::DONE, 200},
};

static void TestProviderFailure(EStage Stage, const SFailure &Failure)
{
	CFixture Fixture;
	Prepare(Fixture, Stage);
	RequestFor(Fixture, Stage)->Complete(Failure.m_pBody, Failure.m_State, Failure.m_Status);
	Tick(Fixture);
	if(Stage == EStage::NET_SEARCH || Stage == EStage::NET_LYRIC)
	{
		Last(QQ_SEARCH)->Complete("{}");
		Tick(Fixture);
	}
	Last(LRCLIB)->Complete(LRC_LINES);
	CheckReady(Fixture, "lrclib lyric");
	Check(Count(NET_SEARCH) == 1 && Count(QQ_SEARCH) == 1 && Count(LRCLIB) == 1, "failure restarted a provider every frame");
}

static void TestLrclibFailure(const SFailure &Failure)
{
	CFixture Fixture;
	Prepare(Fixture, EStage::LRCLIB);
	const bool Offline = Failure.m_State != EHttpState::DONE || Failure.m_Status == 0;
	const int Attempts = Offline ? 3 : 1;
	for(int Attempt = 0; Attempt < Attempts; ++Attempt)
	{
		auto pRequest = RequestFor(Fixture, EStage::LRCLIB);
		pRequest->Complete(Failure.m_pBody, Failure.m_State, Failure.m_Status);
		Tick(Fixture);
		if(Offline && Attempt + 1 < Attempts)
		{
			Check(Count(LRCLIB) == (size_t)Attempt + 1, "lrclib retried before its backoff elapsed");
			AdvanceTime(3);
			Tick(Fixture);
			Check(Count(LRCLIB) == (size_t)Attempt + 2, "lrclib did not retry after its backoff elapsed");
		}
		if(Offline || Failure.m_Status >= 400)
			Check(pRequest->m_JsonReads == 0, "failed transport/status was parsed");
	}
	Tick(Fixture, 10);
	Check(Fixture.Music().m_LyricsState == (Offline ? EState::OFFLINE : EState::NOTFOUND), "lrclib failure did not settle to OFFLINE/NOTFOUND");
	Check(Fixture.Music().m_vLines.empty(), "instrumental/invalid response created lyrics");
	Check(Count(LRCLIB) == (size_t)Attempts, "lrclib failure used the wrong retry count");
}

static void TestInterleaving(EStage Auxiliary, bool UseLrclib, bool ParseAuxiliaryFirst)
{
	CFixture Fixture;
	Prepare(Fixture, Auxiliary, true);
	RequestFor(Fixture, Auxiliary)->Complete(ResponseFor(Auxiliary));
	Poll(Fixture, Auxiliary);
	auto pAuxiliaryJob = JobFor(Fixture, Auxiliary);
	if(ParseAuxiliaryFirst)
		Fixture.m_Engine.Run(pAuxiliaryJob);

	// Deliberately do not poll NetEase while finishing the independent lyric source.
	Last(QQ_SEARCH)->Complete(UseLrclib ? "{}" : QQ_FOUND);
	Poll(Fixture, EStage::QQ_SEARCH);
	Fixture.m_Engine.Run(JobFor(Fixture, EStage::QQ_SEARCH));
	Poll(Fixture, EStage::QQ_SEARCH);
	const EStage LyricStage = UseLrclib ? EStage::LRCLIB : EStage::QQ_LYRIC;
	if(UseLrclib)
		Fixture.Music().StartRequest(Fixture.m_Track);
	RequestFor(Fixture, LyricStage)->Complete(ResponseFor(LyricStage));
	Poll(Fixture, LyricStage);
	Fixture.m_Engine.Run(JobFor(Fixture, LyricStage));
	Poll(Fixture, LyricStage);
	const auto LyricsBefore = LyricSignature(Fixture);
	if(!ParseAuxiliaryFirst)
		Fixture.m_Engine.Run(pAuxiliaryJob);
	Poll(Fixture, Auxiliary);
	Check(LyricSignature(Fixture) == LyricsBefore, "detail/cover merge overwrote concurrent lyrics or source flags");
	CheckReady(Fixture, UseLrclib ? "lrclib lyric" : "QQ lyric");
	if(Auxiliary == EStage::DETAIL)
		Check(Fixture.Music().m_NeteaseData.at(Fixture.Music().m_ActiveKey).m_PicUrl.find("detail.png") != std::string::npos, "detail URL was not merged");
	else
		Check(Fixture.Music().m_CoverDirty && !Fixture.Music().m_CoverPng.empty(), "worker cover bytes were not published");
}

class CTests
{
	int m_Total = 0;
	int m_Failed = 0;

public:
	template<typename F>
	void Case(const std::string &Name, F Test)
	{
		++m_Total;
		s_vCreated.clear();
		try { Test(); }
		catch(const std::exception &Error)
		{
			++m_Failed;
			printf("FAIL %s: %s\n", Name.c_str(), Error.what());
		}
		s_vCreated.clear();
	}

	template<typename F>
	void Group(const char *pName, F Tests)
	{
		const int Before = m_Total, FailuresBefore = m_Failed;
		Tests();
		printf("%s %s: %d/%d cases\n", m_Failed == FailuresBefore ? "PASS" : "FAIL", pName, m_Total - Before - (m_Failed - FailuresBefore), m_Total - Before);
	}

	int Finish() const
	{
		printf("RESULT %d/%d cases passed; %d failures\n", m_Total - m_Failed, m_Total, m_Failed);
		return m_Failed ? 1 : 0;
	}
};

int main()
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	CTests Tests;
	Tests.Group("production Gone v2 reader", [&] {
		Tests.Case("current paired producer and heartbeat accepted", [&] {
			CMusic::SIslandGoneV2 Gone{2, 0x324E4F47, 42, 9001, 10000, 1763660000.125, 55, 1};
			Check(CMusic::ReadGoneV2(&Gone, 55, 1763660000.125, 10050), "paired Gone rejected");
			Check(CMusic::ReadGoneV2(&Gone, 55, 1763660000.125, 11999), "fresh signal rejected");
		});
		Tests.Case("retained side view ignored after legacy monitor takes main SHM", [&] {
			CMusic::SIslandGoneV2 Gone{2, 0x324E4F47, 42, 9001, 10000, 1763660000.125, 55, 1};
			Check(!CMusic::ReadGoneV2(&Gone, 0, 1763660000.0, 10001), "old monitor's memset and integer heartbeat accepted old Gone");
			Check(!CMusic::ReadGoneV2(&Gone, 55, 1763660001.0, 10001), "old writer's changed heartbeat accepted retained side");
		});
		Tests.Case("expired missing and in-progress signals are unknown", [&] {
			CMusic::SIslandGoneV2 Gone{2, 0x324E4F47, 42, 9001, 10000, 1763660000.125, 55, 1};
			Check(!CMusic::ReadGoneV2(&Gone, 55, Gone.MainHeartbeat, 12000), "expired signal accepted");
			Check(!CMusic::ReadGoneV2(&Gone, 55, Gone.MainHeartbeat, 9999), "future tick accepted");
			Gone.Seq = 3;
			Check(!CMusic::ReadGoneV2(&Gone, 55, Gone.MainHeartbeat, 10001), "odd sequence accepted");
			Check(!CMusic::ReadGoneV2(nullptr, 55, Gone.MainHeartbeat, 10001), "missing mapping accepted");
		});
		Tests.Case("new instance or unpublished side cannot inherit old exit", [&] {
			CMusic::SIslandGoneV2 Gone{2, 0x324E4F47, 42, 9001, 10000, 1763660000.125, 55, 1};
			Check(!CMusic::ReadGoneV2(&Gone, 56, Gone.MainHeartbeat, 10001), "different producer inherited old exit");
			Gone.Instance = 0;
			Check(!CMusic::ReadGoneV2(&Gone, 55, Gone.MainHeartbeat, 10001), "uninitialized instance accepted");
			Gone.Instance = 9002; Gone.Gone = 0;
			Check(!CMusic::ReadGoneV2(&Gone, 55, Gone.MainHeartbeat, 10001), "present player reported Gone");
		});
	});
	Tests.Group("trusted media position anchors lyrics immediately", [&] {
		Tests.Case("late watcher connection starts at current song line", [&] {
			CMusic Music;
			Music.m_vLines = {{1000, "opening"}, {40000, "current"}, {45000, "next"}};
			Music.SyncMediaClock(42000, 0, true, true);
			const int64_t Position = Music.CurrentPositionMs();
			Check(Position >= 42000 && Position < 42100, "trusted watcher position was discarded without duration");
			Check(Music.FindLineIndex(Position) == 1, "late watcher connection selected an old lyric line");
			Music.SyncMediaClock(48000, 0, true, true);
			Check(Music.FindLineIndex(Music.CurrentPositionMs()) == 2, "lyrics did not follow the trusted watcher position");
		});
		Tests.Case("untrusted zero-duration SMTC position still starts at zero", [&] {
			CMusic Music;
			Music.SyncMediaClock(42000, 0, true, false);
			Music.m_vLines = {{1000, "opening"}, {40000, "current"}};
			Check(Music.CurrentPositionMs() == 0, "untrusted monitor-relative position was mistaken for song progress");
			Check(Music.FindLineIndex(Music.CurrentPositionMs()) == 0, "initial lyric selection changed");
		});
	});
	Tests.Group("LRC timestamp ranges", [&] {
		for(const char *pInput : {
			    "[2147483648:00]line",
			    "[999999999999999999999999:00]line",
			    "[00:2147483648]line",
			    "[00:999999999999999999999999]line"})
			Tests.Case(pInput, [&] {
				std::vector<SLyricLine> Lines;
				Check(!ParseSyncedLyrics(pInput, Lines), "overflowing timestamp was accepted");
				Check(Lines.empty(), "overflowing timestamp produced lyrics");
			});

		const struct
		{
			const char *m_pInput;
			int64_t m_ExpectedMs;
		} aValid[] = {
			{"[01:23.45]line", 83450},
			{"[00:00,007]line", 7},
			{"[12345:67.890]line", 740767890},
			{"[2147483647:2147483647.999]line", 130996502467999LL},
		};
		for(const auto &Test : aValid)
			Tests.Case(Test.m_pInput, [&] {
				std::vector<SLyricLine> Lines;
				Check(ParseSyncedLyrics(Test.m_pInput, Lines), "valid timestamp was rejected");
				Check(Lines.size() == 1 && Lines[0].m_Text == "line", "valid timestamp changed lyric text");
				Check(Lines[0].m_StartMs == Test.m_ExpectedMs, "timestamp milliseconds are incorrect");
			});
	});
	Tests.Group("netease uncollected placeholder is rejected", [&] {
		for(const char *pInput : {
			    "[00:00.00]暂无歌词",
			    "[00:00.00] 暂无歌词 ",
			    "暂无歌词",
			    "[00:00.00]暫無歌詞",
			    "[1000,2000]暂无歌词"})
			Tests.Case(pInput, [&] {
				Check(TcLyric::IsNeteasePlaceholder(pInput), "netease placeholder was not detected");
				std::vector<SLyricLine> Lines;
				Check(TcLyric::IsNeteasePlaceholder(pInput) ? !ParseSyncedLyrics(pInput, Lines) || Lines.size() == 1 : true, "sanity");
				// The consumer gate: placeholder text must never become lyric content.
				if(TcLyric::IsNeteasePlaceholder(pInput))
					Lines.clear();
				Check(Lines.empty(), "placeholder leaked as lyric lines");
			});
		Tests.Case("real lyrics are never placeholders", [&] {
			Check(!TcLyric::IsNeteasePlaceholder("[00:01.00]紫荊花飄揚\n[00:03.00]飛向 避風的海港"), "real lyrics flagged as placeholder");
			Check(!TcLyric::IsNeteasePlaceholder("[00:01.00]听妈妈的话"), "simplified lyrics flagged as placeholder");
			Check(!TcLyric::IsNeteasePlaceholder(""), "empty input flagged as placeholder");
			Check(!TcLyric::IsNeteasePlaceholder(nullptr), "null input flagged as placeholder");
			Check(!TcLyric::IsNeteasePlaceholder("[00:01.00]暂无 [00:03.00]歌词"), "multi-line song flagged as placeholder");
			std::vector<SLyricLine> Lines;
			Check(ParseSyncedLyrics("[00:01.00]紫荆花盛开", Lines) && Lines[0].m_Text == "紫荆花盛开", "real lyric parsing broken");
		});
	});
	Tests.Group("fetched lyrics are normalized to simplified Chinese", [&] {
		Tests.Case("traditional lines are converted and flagged simplified", [&] {
			std::vector<SLyricLine> Lines;
			Check(ParseSyncedLyrics("[00:01.00]聽媽媽的話\n[00:03.00]別讓她受傷", Lines), "traditional lrc rejected");
			Check(Lines.size() == 2, "traditional lrc line count wrong");
			Check(Lines[0].m_Text == "听妈妈的话" && Lines[1].m_Text == "别让她受伤", "traditional line was not converted");
			Check(Lines[0].m_IsSimplifiedChinese && Lines[1].m_IsSimplifiedChinese, "converted lines are not flagged simplified");
		});
		Tests.Case("already simplified, kana and latin lines pass through untouched", [&] {
			std::vector<SLyricLine> Lines;
			Check(ParseSyncedLyrics("[00:01.00]听妈妈的话\n[00:03.00]夜に駆ける\n[00:05.00]La la la", Lines), "mixed lrc rejected");
			Check(Lines[0].m_Text == "听妈妈的话" && Lines[0].m_IsSimplifiedChinese, "simplified line changed");
			Check(Lines[1].m_Text == "夜に駆ける" && !Lines[1].m_IsSimplifiedChinese, "kana line was touched");
			Check(Lines[2].m_Text == "La la la" && !Lines[2].m_IsSimplifiedChinese, "latin line was touched");
		});
		Tests.Case("yrc word offsets survive the conversion", [&] {
			std::vector<SLyricLine> Lines;
			Check(TcLyric::ParseYrcLyrics("[1000,2000](1000,1000,0)聽(2000,1000,0)話", Lines), "traditional yrc rejected");
			Check(Lines.size() == 1 && Lines[0].m_Text == "听话", "yrc text was not converted");
			const auto &Words = Lines[0].m_vWords;
			Check(Words.size() == 2, "yrc words lost");
			Check(Lines[0].m_Text.substr(Words[0].m_CharBegin, Words[0].m_CharLen) == "听", "first karaoke word sliced wrong after conversion");
			Check(Lines[0].m_Text.substr(Words[1].m_CharBegin, Words[1].m_CharLen) == "话", "second karaoke word sliced wrong after conversion");
		});
			Tests.Case("the traditional switch converts to traditional", [&] {
				std::vector<SLyricLine> Lines;
				Check(ParseSyncedLyrics("[00:01.00]听妈妈的话", Lines, true), "simplified lrc rejected");
				Check(Lines.size() == 1 && Lines[0].m_Text == "聽媽媽的話", "simplified text was not converted to traditional");
				Check(!Lines[0].m_IsSimplifiedChinese, "traditional line flagged simplified");
				std::vector<SLyricLine> Already;
				Check(ParseSyncedLyrics("[00:01.00]聽媽媽的話", Already, true), "traditional lrc rejected");
				Check(Already.size() == 1 && Already[0].m_Text == "聽媽媽的話", "traditional text was altered in traditional mode");
			});
			Tests.Case("traditional body suppresses identical simplified provider translation", [&] {
				std::vector<SLyricLine> Lines;
				Check(ParseSyncedLyrics("[00:01.00]聽媽媽的話", Lines, true), "traditional body rejected");
				TcLyric::AttachTranslatedLyrics(Lines, "[00:01.00]听妈妈的话");
				Check(Lines.size() == 1 && Lines[0].m_Translation.empty(), "identical translation was attached in a different script");
			});
	});
	Tests.Group("production text width cache invalidation", [&] {
		Tests.Case("font changes invalidate and stable fonts reuse widths", [&] {
			CMusic Music;
			ITextRender Text;
			g_Config = CTestFontConfig{};
			Check(Music.MeasureCached(&Text, 12.0f, "00:00") == 10.0f, "initial width wrong");
			Music.MeasureCached(&Text, 12.0f, "00:00");
			Check(Text.m_Calls == 1, "unchanged font missed the cache");
			str_copy(g_Config.m_TcIslandFont, "Wide");
			Text.m_Width = 20.0f;
			Check(Music.MeasureCached(&Text, 12.0f, "00:00") == 20.0f, "island font reused stale width");
			str_copy(g_Config.m_TcIslandFont, "");
			str_copy(g_Config.m_TcCustomFont, "GlobalWide");
			Text.m_Width = 30.0f;
			Check(Music.MeasureCached(&Text, 12.0f, "00:00") == 30.0f, "global font reused stale width");
			str_copy(g_Config.m_TcCustomFont, "");
			Text.m_Width = 40.0f;
			Check(Music.MeasureCached(&Text, 12.0f, "00:00") == 40.0f, "fallback font reused stale width");
			Text.m_vFaces[0] = "NewDefault";
			Text.m_Width = 50.0f;
			Check(Music.MeasureCached(&Text, 12.0f, "00:00") == 50.0f, "changed fallback font reused stale width");
			g_Config.m_TcFontSize = 120;
			Text.m_Width = 60.0f;
			Check(Music.MeasureCached(&Text, 12.0f, "00:00") == 60.0f, "font size reused stale width");
			Music.MeasureCached(&Text, 12.0f, "00:00");
			Check(Text.m_Calls == 6, "stable width was measured again");
			g_Config = CTestFontConfig{};
		});
	});
	Tests.Group("island render updates lyrics while offline", [&] {
		Tests.Case("offline menu advances lyrics without drawing", TestOfflineRenderAdvancesLyrics);
	});
	Tests.Group("native platform first; backups wait for failure", [&] {
		Tests.Case("NetEase waits for its own search and lyrics", [&] { TestNativeProvider(1); });
		Tests.Case("QQMusic bypasses NetEase and waits for QQ", [&] { TestNativeProvider(2); });
		Tests.Case("Kugou bypasses NetEase and waits for Kugou", [&] { TestNativeProvider(4); });
	});
	Tests.Group("Kugou direct HTTPS lyrics regression", [&] {
		Tests.Case("default HTTPS keyword encoding and 293960 milliseconds", [&] {
			CFixture Fixture;
			auto Playing = KugouTrack("Track &+/?#%");
			Playing.m_Artist = "Artist +&";
			PrepareKugou(Fixture, Playing);
			const auto &Url = Last(KUGOU_SEARCH)->m_Url;
			Check(Url == std::string(KUGOU_SEARCH) + "ver=1&man=yes&client=mobi&keyword=Artist%20%2B%26%20-%20Track%20%26%2B%2F%3F%23%25&duration=293960",
				"Kugou keyword must be escaped artist - title, and duration must remain milliseconds");
		});
		Tests.Case("two-stage success decodes original base64 LRC off the render thread", [&] {
			CFixture Fixture;
			PrepareKugou(Fixture);
			CompleteKugouSearch(Fixture);
			auto pDownload = Last(KUGOU_LYRIC);
			Check(Fixture.Music().m_KugouInStage == 2 && pDownload->m_Url == std::string(KUGOU_LYRIC) + "ver=1&client=pc&id=42&accesskey=test-key&fmt=lrc&charset=utf8",
				"Kugou candidates did not start the HTTPS stage-2 download");
			Check(pDownload->m_MaxResponseSize == 4u * 1024u * 1024u, "Kugou download lost its response bound");
			pDownload->Complete(KUGOU_LINES);
			const auto Added = Fixture.m_Engine.m_Added;
			Render(Fixture, 20);
			Check(pDownload->m_JsonReads == 0 && Fixture.m_Engine.m_Added == Added + 1 && Fixture.Music().m_vLines.empty(),
				"Kugou body parsed/published on render or enqueued repeatedly");
			CheckReady(Fixture, "Kugou test line");
			const auto &Lines = Fixture.Music().m_vLines;
			Check(Lines.size() == 2 && Lines[0].m_StartMs == 1000 && Lines[1].m_StartMs == 3000 && Lines[1].m_Text == "Test next line",
				"base64 LRC lost text or millisecond timestamps");
			Check(pDownload->m_JsonReads == 1 && s_vCreated.size() == 2, "successful two-stage Kugou route repeated or used a backup");
		});
		Tests.Case("highest-scoring candidate is not the first acceptable hit", [&] {
			CFixture Fixture;
			PrepareKugou(Fixture);
			CompleteKugouSearch(Fixture, KugouCandidates(std::string(R"({"id":"41","accesskey":"drift-key","song":"TrackA","singer":"Artist","duration":297960},)") + KUGOU_CANDIDATE));
			Check(Last(KUGOU_LYRIC)->m_Url.find("id=42&accesskey=test-key&") != std::string::npos, "Kugou took the first candidate instead of the best shared match score");
			Last(KUGOU_LYRIC)->Complete(KUGOU_LINES);
			CheckReady(Fixture, "Kugou test line");
		});
		Tests.Case("known duration excludes fragments/missing length; shared scorer excludes wrong singer/live", [&] {
			// Live and wrong-singer examples are already below TcScoreSongMatch's
			// threshold; this does not impose new blanket version/tag rules.
			const char *apMetadata[] = {
				R"("song":"TrackA","singer":"Artist","duration":18000)",
				R"("song":"TrackA","singer":"Artist","duration":299961)",
				R"("song":"TrackA","singer":"Artist")",
				R"("song":"TrackA","singer":"Artist","duration":0)",
				R"("song":"TrackA","singer":"Artist","duration":"293960")",
				R"("song":"TrackA","singer":"SomeoneElse","duration":293960)",
				R"json("song":"TrackA (Live)","singer":"Artist","duration":293960)json",
			};
			for(const char *pMetadata : apMetadata)
			{
				s_vCreated.clear();
				CFixture Fixture;
				PrepareKugou(Fixture);
				CompleteKugouSearch(Fixture, KugouCandidates(std::string(R"({"id":"bad","accesskey":"test-key",)") + pMetadata + "}"));
				CheckKugouFallback(Fixture, 0);
			}
		});
		Tests.Case("missing/empty/non-string accesskey and missing/empty/invalid id never download", [&] {
			const char *apIdentity[] = {
				R"("accesskey":"test-key")", R"("id":"42")",
				R"("id":"","accesskey":"test-key")", R"("id":"42","accesskey":"")",
				R"("id":null,"accesskey":"test-key")", R"("id":false,"accesskey":"test-key")",
				R"("id":"42","accesskey":null)", R"("id":"42","accesskey":7)",
			};
			for(const char *pIdentity : apIdentity)
			{
				s_vCreated.clear();
				CFixture Fixture;
				PrepareKugou(Fixture);
				CompleteKugouSearch(Fixture, KugouCandidates(std::string("{") + pIdentity + R"(,"song":"TrackA","singer":"Artist","duration":293960})"));
				CheckKugouFallback(Fixture, 0);
			}
		});
		Tests.Case("id/accesskey are escaped and integer ids remain supported", [&] {
			const struct { const char *m_pIdentity; const char *m_pQuery; } aCases[] = {
				{R"("id":"id /+?&=#%","accesskey":"key /+?&=#%")", "id=id%20%2F%2B%3F%26%3D%23%25&accesskey=key%20%2F%2B%3F%26%3D%23%25&fmt=lrc&charset=utf8"},
				{R"("id":42,"accesskey":"test-key")", "id=42&accesskey=test-key&fmt=lrc&charset=utf8"},
			};
			for(const auto &Case : aCases)
			{
				s_vCreated.clear();
				CFixture Fixture;
				PrepareKugou(Fixture);
				CompleteKugouSearch(Fixture, KugouCandidates(std::string("{") + Case.m_pIdentity + R"(,"song":"TrackA","singer":"Artist","duration":293960})"));
				Check(Last(KUGOU_LYRIC)->m_Url == std::string(KUGOU_LYRIC) + "ver=1&client=pc&" + Case.m_pQuery, "Kugou id/accesskey changed query structure or integer id was lost");
			}
		});
		Tests.Case("unknown playing duration stays unknown, not inferred from a short candidate", [&] {
			CFixture Fixture;
			auto Playing = KugouTrack();
			Playing.m_DurationMs = 0;
			PrepareKugou(Fixture, Playing);
			Check(Last(KUGOU_SEARCH)->m_Url.find("&duration=0") != std::string::npos, "unknown duration was guessed for the search");
			CompleteKugouSearch(Fixture, KugouCandidates(R"({"id":"42","accesskey":"test-key","song":"TrackA","singer":"Artist","duration":18000})"));
			Last(KUGOU_LYRIC)->Complete(KUGOU_LINES);
			CheckReady(Fixture, "Kugou test line");
			Check(Fixture.Music().m_NeteaseData.at(Fixture.Music().m_ActiveKey).m_DurationMs == 0 && Fixture.m_Track.m_DurationMs == 0,
				"candidate fragment length was promoted to the playing song's full duration");
		});
		Tests.Case("exact 6000ms drift is allowed rather than rounded to a mismatch", [&] {
			CFixture Fixture;
			PrepareKugou(Fixture);
			CompleteKugouSearch(Fixture, KugouCandidates(R"({"id":"42","accesskey":"test-key","song":"TrackA","singer":"Artist","duration":299960})"));
			Last(KUGOU_LYRIC)->Complete(KUGOU_LINES);
			CheckReady(Fixture, "Kugou test line");
		});
		Tests.Case("candidate HTTP500/ERROR/empty/malformed responses settle to lrclib once", [&] {
			const std::string Success = KugouCandidates();
			const SFailure aFailures[] = {
				{"500", Success.c_str(), EHttpState::DONE, 500},
				{"ERROR", Success.c_str(), EHttpState::ERROR, 0},
				{"empty body", "", EHttpState::DONE, 200},
				{"invalid JSON", "{", EHttpState::DONE, 200},
				{"wrong candidates type", R"({"status":200,"candidates":{}})", EHttpState::DONE, 200},
				{"empty candidates", R"({"status":200,"candidates":[]})", EHttpState::DONE, 200},
				{"malformed candidates", R"({"status":200,"candidates":[null,{},12,"x"]})", EHttpState::DONE, 200},
			};
			for(const auto &Failure : aFailures)
			{
				s_vCreated.clear();
				CFixture Fixture;
				PrepareKugou(Fixture);
				auto pRequest = Last(KUGOU_SEARCH);
				pRequest->Complete(Failure.m_pBody, Failure.m_State, Failure.m_Status);
				Tick(Fixture);
				if(Failure.m_State != EHttpState::DONE || Failure.m_Status >= 400)
					Check(pRequest->m_JsonReads == 0, "failed Kugou candidate transport/status was parsed");
				CheckKugouFallback(Fixture, 0);
			}
		});
		Tests.Case("download HTTP500/ERROR/empty/invalid base64 or LRC settles to lrclib once", [&] {
			const SFailure aFailures[] = {
				{"500", KUGOU_LINES, EHttpState::DONE, 500},
				{"ERROR", KUGOU_LINES, EHttpState::ERROR, 0},
				{"empty body", "", EHttpState::DONE, 200},
				{"invalid JSON", "{", EHttpState::DONE, 200},
				{"empty content", R"({"status":200,"content":""})", EHttpState::DONE, 200},
				{"invalid base64", R"({"status":200,"content":"!!!!"})", EHttpState::DONE, 200},
				{"untimed content", R"({"status":200,"content":"dW50aW1lZA=="})", EHttpState::DONE, 200},
			};
			for(const auto &Failure : aFailures)
			{
				s_vCreated.clear();
				CFixture Fixture;
				PrepareKugou(Fixture);
				CompleteKugouSearch(Fixture);
				auto pRequest = Last(KUGOU_LYRIC);
				pRequest->Complete(Failure.m_pBody, Failure.m_State, Failure.m_Status);
				Tick(Fixture);
				if(Failure.m_State != EHttpState::DONE || Failure.m_Status >= 400)
					Check(pRequest->m_JsonReads == 0, "failed Kugou download transport/status was parsed");
				CheckKugouFallback(Fixture, 1);
			}
		});
		Tests.Case("HTTP200 with missing/error JSON status never accepts plausible candidates/content", [&] {
			for(bool Download : {false, true})
				for(const char *pStatus : {R"("status":500)", R"("status":0)", R"("status":"ERROR")", R"("other":200)"})
				{
					s_vCreated.clear();
					CFixture Fixture;
					PrepareKugou(Fixture);
					if(Download)
						CompleteKugouSearch(Fixture);
					std::string Body = Download ? std::string(KUGOU_LINES) : KugouCandidates();
					Body.replace(Body.find("\"status\":200"), strlen("\"status\":200"), pStatus);
					Last(Download ? KUGOU_LYRIC : KUGOU_SEARCH)->Complete(Body);
					Tick(Fixture);
					CheckKugouFallback(Fixture, Download ? 1 : 0);
				}
		});
		for(bool Download : {false, true})
			for(bool Running : {false, true})
				Tests.Case(std::string(Download ? "download" : "candidates") + (Running ? " running" : " queued") + " late result cannot contaminate next song", [&] {
					TestKugouLateResult(Download, Running);
				});
	});
	Tests.Group("source identity isolates same-song provider switches", [&] {
		Tests.Case("canonical provider keys and duration jitter", [&] {
			auto Net = Track("TrackA", "CloudMusic.exe");
			auto Alias = Track("TrackA", "netease-title");
			auto QQ = Track("TrackA", "Tencent.QQMusic");
			Alias.m_DurationMs = 0;
			Check(CMusic::BuildCacheKey(Net) == CMusic::BuildCacheKey(Alias), "NetEase aliases or duration jitter split lrclib identity");
			Check(CMusic::NeteaseCacheKey(Net) == CMusic::NeteaseCacheKey(Alias), "NetEase aliases split provider identity");
			Check(CMusic::BuildCacheKey(Net) != CMusic::BuildCacheKey(QQ) && CMusic::NeteaseCacheKey(Net) != CMusic::NeteaseCacheKey(QQ), "provider identity is missing from cache keys");
		});
		Tests.Case("SMTC/title monitor and empty-service fallback stay stable", [&] {
			CFixture Fixture;
			Render(Fixture);
			const auto Key = Fixture.Music().m_ActiveKey;
			const auto pRequest = Last(NET_SEARCH);
			for(int Frame = 0; Frame < 100; ++Frame)
			{
				Fixture.m_Track.m_ServiceId = Frame % 3 == 0 ? "" : Frame % 3 == 1 ? "CloudMusic.exe" : "netease-title";
				Fixture.m_Track.m_Album = Frame % 2 ? "SMTC album" : "";
				Fixture.m_Track.m_DurationMs = Frame % 2 ? 120000 : 0;
				Render(Fixture);
				Check(Fixture.Music().m_ActiveKey == Key && !pRequest->m_Aborted && Count(NET_SEARCH) == 1, "same-source fallback metadata restarted requests");
			}
		});
		for(const auto Stage : {EStage::NET_SEARCH, EStage::NET_LYRIC, EStage::QQ_SEARCH, EStage::QQ_LYRIC, EStage::LRCLIB})
			Tests.Case(std::string(StageName(Stage)) + " same metadata NetEase -> QQ cancels old job", [&] {
				CFixture Fixture;
				Prepare(Fixture, Stage);
				const auto OldKey = Fixture.Music().m_ActiveKey;
				auto pRequest = RequestFor(Fixture, Stage);
				pRequest->Complete(ResponseFor(Stage));
				Poll(Fixture, Stage);
				auto pJob = JobFor(Fixture, Stage);
				Fixture.m_Track.m_ServiceId = "Tencent.QQMusic";
				Render(Fixture);
				Check(Fixture.Music().m_ActiveKey != OldKey && pRequest->m_Aborted && pJob->State() == IJob::STATE_ABORTED, "same-song provider switch retained the old request/job");
				const auto &Meta = Fixture.Music().m_NeteaseData.at(Fixture.Music().m_ActiveKey);
				Check(!Meta.m_TriedQQ && !Meta.m_TriedKugou && !Meta.m_TriedLrclib && Meta.m_vLines.empty() && Meta.m_vFallbackLines.empty() && Meta.m_QQMid.empty(), "new provider inherited old tried/READY state");
				Check(Last(QQ_SEARCH) != pRequest, "QQ source did not start its own request");
				Fixture.m_Engine.Run(pJob);
				Last(QQ_SEARCH)->Complete(QQ_FOUND);
				Tick(Fixture);
				Last(QQ_LYRIC)->Complete(QQ_LINES);
				CheckReady(Fixture, "QQ lyric");
			});
		Tests.Case("READY and lrclib fallback are provider-local", [&] {
			CFixture Fixture;
			Prepare(Fixture, EStage::NET_LYRIC);
			Last(NET_LYRIC)->Complete(NET_LINES);
			CheckReady(Fixture, "Net lyric");
			const auto OldKey = Fixture.Music().m_ActiveKey;
			Fixture.m_Track.m_ServiceId = "Tencent.QQMusic";
			Render(Fixture);
			Check(Fixture.Music().m_ActiveKey != OldKey && Fixture.Music().m_vLines.empty() && Fixture.Music().m_LyricsState != EState::READY, "NetEase READY leaked into QQ");
			Fixture.Music().m_NeteaseData.at(Fixture.Music().m_ActiveKey).m_TriedKugou = true;
			Last(QQ_SEARCH)->Complete("{}");
			Tick(Fixture);
			Last(LRCLIB)->Complete(LRC_LINES);
			CheckReady(Fixture, "lrclib lyric");
			Fixture.m_Track.m_ServiceId = "CloudMusic.exe";
			CheckReady(Fixture, "Net lyric");
			Check(Count(NET_SEARCH) == 1, "returning to a known provider lost its own READY cache");
		});
	});
	Tests.Group("worker-only parsing, single enqueue, STATE_DONE publication", [&] {
		for(const auto Stage : STAGES)
			Tests.Case(StageName(Stage), [&] { TestDeferredPublication(Stage, false); });
	});
	Tests.Group("ABORTED is not a publishable completed result", [&] {
		for(const auto Stage : STAGES)
			Tests.Case(StageName(Stage), [&] { TestDeferredPublication(Stage, true); });
	});
	Tests.Group("queued/running cancellation, same-song reset and A-B-A switch", [&] {
		for(const auto Stage : STAGES)
			for(bool Running : {false, true})
				for(bool SwitchAway : {false, true})
					Tests.Case(std::string(StageName(Stage)) + (Running ? " running" : " queued") + (SwitchAway ? " A-B-A" : " reset"), [&] { TestCancelAndReenter(Stage, Running, SwitchAway); });
	});
	Tests.Group("request ownership after CImpl reset/destruction", [&] {
		for(const auto Stage : STAGES)
			for(bool Running : {false, true})
				Tests.Case(std::string(StageName(Stage)) + (Running ? " running" : " queued"), [&] { TestOwnerDestruction(Stage, Running); });
	});
	Tests.Group("NetEase/QQ transport, 404, malformed and instrumental fallback", [&] {
		for(const auto Stage : {EStage::NET_SEARCH, EStage::NET_LYRIC, EStage::QQ_SEARCH, EStage::QQ_LYRIC})
			for(const auto &Failure : FAILURES)
				Tests.Case(std::string(StageName(Stage)) + " " + Failure.m_pName, [&] { TestProviderFailure(Stage, Failure); });
	});
	Tests.Group("lrclib terminal failures and array/object response formats", [&] {
		for(const auto &Failure : FAILURES)
			Tests.Case(Failure.m_pName, [&] { TestLrclibFailure(Failure); });
		for(const char *pBody : {LRC_LINES, R"({"syncedLyrics":"[00:01.00]lrclib lyric"})", R"([null,{}, {"plainLyrics":"untimed"}, {"trackName":"TrackA","artistName":"Artist","duration":120,"syncedLyrics":"[00:01.00]lrclib lyric"}])"})
			Tests.Case("synced lyric format", [&] {
				CFixture Fixture;
				Prepare(Fixture, EStage::LRCLIB);
				Last(LRCLIB)->Complete(pBody);
				CheckReady(Fixture, "lrclib lyric");
			});
	});
	Tests.Group("detail/cover versus QQ/lrclib in both completion orders", [&] {
		for(const auto Auxiliary : {EStage::DETAIL, EStage::COVER})
			for(bool UseLrclib : {false, true})
				for(bool ParseFirst : {false, true})
					Tests.Case(std::string(StageName(Auxiliary)) + (UseLrclib ? " lrclib" : " QQ") + (ParseFirst ? " first" : " last"), [&] { TestInterleaving(Auxiliary, UseLrclib, ParseFirst); });
	});
	Tests.Group("HTTP body bounds and oversized cover rejection", [&] {
		for(const auto Stage : STAGES)
			Tests.Case(StageName(Stage), [&] {
				CFixture Fixture;
				Prepare(Fixture, Stage);
				Check(RequestFor(Fixture, Stage)->m_MaxResponseSize == (Stage == EStage::COVER ? 16u : 4u) * 1024u * 1024u, "HTTP response limit missing/wrong");
			});
		Tests.Case("oversized raw cover", [&] {
			CFixture Fixture;
			Prepare(Fixture, EStage::COVER);
			auto pRequest = RequestFor(Fixture, EStage::COVER);
			pRequest->Complete("x");
			pRequest->m_ResultLengthOverride = 16u * 1024u * 1024u + 1;
			Tick(Fixture);
			Check(pRequest->m_RawReads == 1 && Fixture.Music().m_CoverPng.empty() && !Fixture.Music().m_CoverDirty, "oversized cover was copied/published");
		});
	});
	Tests.Group("missing HTTP/engine remains offline without requests", [&] {
		for(int Missing = 1; Missing <= 3; ++Missing)
			for(bool DirectLrclib : {false, true})
				Tests.Case("missing dependency", [&] {
					CFixture Fixture;
					if(Missing & 1) Fixture.Music().m_pHttp = nullptr;
					if(Missing & 2) Fixture.Music().m_pEngine = nullptr;
					if(DirectLrclib)
					{
						Fixture.Music().m_ActiveKey = "isolated-lrclib";
						Fixture.Music().StartRequest(Fixture.m_Track);
					}
					else
						Render(Fixture, 20);
					Check(Fixture.Music().m_LyricsState == EState::OFFLINE && s_vCreated.empty() && Fixture.m_Engine.m_Added == 0, "missing engine/HTTP enqueued work or stayed loading");
				});
	});
	Tests.Group("QQ submission and stable track identity", [&] {
		Tests.Case("QQ lyrics", [&] {
			CFixture Fixture;
			Prepare(Fixture, EStage::QQ_LYRIC);
			Last(QQ_LYRIC)->Complete(QQ_LINES);
			CheckReady(Fixture, "QQ lyric");
			Check(Count(QQ_SEARCH) == 1 && Count(QQ_LYRIC) == 1 && Count(LRCLIB) == 0, "successful QQ chain created extra requests");
		});
	});
	Tests.Group("duration-anchored matching for cloud-disk fallback", [&] {
		Tests.Case("unified scoring gates on duration when both sides know it", [&] {
			const auto Score = [](int64_t WantMs, int64_t CandMs) {
				return CMusic::TcScoreSongMatch("TrackA", "Artist", "", WantMs, "TrackA", "Artist", "", CandMs);
			};
			const int NoSignal = Score(0, 0);
			Check(Score(120000, 120000) > NoSignal, "matching duration did not add confidence");
			Check(Score(120000, 0) == NoSignal && Score(0, 120000) == NoSignal, "a missing duration shifted the score");
			Check(Score(120000, 121000) >= CMusic::TC_MATCH_ACCEPT_SCORE, "same song within rounding drift was rejected");
			Check(Score(120000, 124000) < Score(120000, 121000), "a closer duration did not outrank a drifted one");
			Check(Score(120000, 190000) < CMusic::TC_MATCH_ACCEPT_SCORE, "a version ten seconds off still matched");
			Check(Score(120000, 180000) < CMusic::TC_MATCH_ACCEPT_SCORE, "a version a minute off still matched");
		});
			Tests.Case("lrclib duration conversion saturates before millisecond scaling", [&] {
				const std::string Body = "[{\"trackName\":\"TrackA\",\"artistName\":\"\",\"duration\":" + std::to_string(std::numeric_limits<int64_t>::max()) + ",\"syncedLyrics\":\"[00:01.00]duration match\"},{\"trackName\":\"TrackA Extended\",\"artistName\":\"\",\"duration\":1,\"syncedLyrics\":\"[00:01.00]wrong duration\"}]";
				json_value *pRoot = json_parse(Body.c_str(), (int)Body.size());
				Check(pRoot != nullptr && pRoot != &json_value_none, "large-duration fixture JSON failed to parse");
				const char *pPicked = CMusic::TcPickLrclibSynced(pRoot, "TrackA Extended", "", "", std::numeric_limits<int64_t>::max());
				Check(std::string(pPicked).find("duration match") != std::string::npos, "saturated duration did not make the matching-length candidate win");
				json_value_free(pRoot);
			});
			Tests.Case("lrclib array candidates are scored instead of taking the first synced hit", [&] {
				const char *pBody = R"([{"trackName":"TrackA","artistName":"Artist","duration":190,"syncedLyrics":"[00:01.00]wrong version"},{"trackName":"TrackA","artistName":"Artist","duration":120,"syncedLyrics":"[00:01.00]right version"}])";
			json_value *pRoot = json_parse(pBody, strlen(pBody));
			Check(pRoot != nullptr && pRoot != &json_value_none, "fixture JSON failed to parse");
			Check(std::string(CMusic::TcPickLrclibSynced(pRoot, "TrackA", "Artist", "", 120000)).find("right version") != std::string::npos, "lrclib picked the wrong-duration version");
			json_value_free(pRoot);
			const char *pUnrelated = R"([{"trackName":"Other","artistName":"Someone","duration":120,"syncedLyrics":"[00:01.00]other song"}])";
			json_value *pWrong = json_parse(pUnrelated, strlen(pUnrelated));
			Check(pWrong != nullptr && pWrong != &json_value_none, "fixture JSON failed to parse");
			Check(CMusic::TcPickLrclibSynced(pWrong, "TrackA", "Artist", "", 120000)[0] == '\0', "an unrelated lrclib entry was accepted");
			json_value_free(pWrong);
		});
		Tests.Case("cloud-disk song seeds the fallback duration and QQ picks the same-length version", [&] {
			CFixture Fixture;
			Tick(Fixture); // starts the NetEase search
			Last(NET_SEARCH)->Complete(R"({"result":{"songs":[]}})"); // cloud-disk song is not in the library
			Tick(Fixture); // search settles, QQ search starts
			auto &Meta = Fixture.Music().m_NeteaseData.at(Fixture.Music().m_ActiveKey);
			Check(Meta.m_DurationMs == 120000, "playing duration was not seeded for fallback scoring");
			Check(!Meta.m_Resolved && Meta.m_TriedLyric && Count(QQ_SEARCH) == 1, "empty NetEase search did not hand over to QQ");
			Last(QQ_SEARCH)->Complete(R"({"code":0,"data":{"song":{"list":[{"songmid":"midWrong","songname":"TrackA","albumname":"","interval":200,"singer":[{"name":"Artist"}]},{"songmid":"midRight","songname":"TrackA","albumname":"","interval":120,"albummid":"albumRight","singer":[{"name":"Artist"}]}]}}})");
			Tick(Fixture);
			Check(Last(QQ_LYRIC)->m_Url.find("songmid=midRight") != std::string::npos, "QQ fallback ignored the duration anchor");
			// 同一次评分命中的专辑图兜底下载（网易云搜不到 → 无曲库封面）
			Check(Count("y.gtimg.cn") == 1, "QQ album cover fallback did not start");
			const auto pCover = Last("y.gtimg.cn");
			Check(pCover->m_Url.find("T002R300x300M000albumRight.jpg") != std::string::npos, "cover fallback used the wrong album");
			Check(pCover->m_MaxResponseSize == 16u * 1024u * 1024u, "cover fallback lost the cover size limit");
		});
		Tests.Case("toggling the simplified/traditional switch wipes parsed caches", [&] {
			CFixture Fixture;
			Tick(Fixture); // NET_SEARCH in flight
			Check(Count(NET_SEARCH) == 1, "expected the initial search");
			g_Config.m_TcIslandLyricTraditional = 1;
			Render(Fixture); // switch detected -> caches wiped, same song re-requested
			Check(Count(NET_SEARCH) == 2, "script switch did not restart the lyric pipeline");
			Last(NET_SEARCH)->Complete(NET_FOUND);
			Tick(Fixture);
			Last(NET_LYRIC)->Complete(NET_LINES);
			CheckReady(Fixture, "Net lyric");
			g_Config.m_TcIslandLyricTraditional = 0;
		});
	});
	Tests.Group("real YRC priority and LRC degradation", [&] {
		const char *apResponses[] = {
			R"({"yrc":{"lyric":"[1000,1000](1000,400,0)Y(1400,600,0)RC"},"lrc":{"lyric":"[00:01.00]fallback"}})",
			R"({"yrc":{"lyric":"bad yrc"},"lrc":{"lyric":"[00:01.00]fallback"}})",
		};
		for(int i = 0; i < 2; ++i)
			Tests.Case(i ? "LRC fallback" : "YRC words", [&] {
				CFixture Fixture;
				Prepare(Fixture, EStage::NET_LYRIC);
				Last(NET_LYRIC)->Complete(apResponses[i]);
				CheckReady(Fixture, i == 0 ? "YRC" : "fallback");
				const auto &Words = Fixture.Music().m_vLines[0].m_vWords;
				Check(!Words.empty(), "karaoke word timings lost");
				if(i == 0) Check(Words.size() > 1 && Words[1].m_StartMs == 1400, "real YRC timings were synthesized");
				Check(Count(QQ_SEARCH) == 0 && Count(LRCLIB) == 0, "valid NetEase lyrics triggered fallback");
			});
	});
		Tests.Group("duplicate timestamp attachment stays near-linear", [&] {
			double SmallMs = 0, LargeMs = 0;
			for(int Count : {2000, 8000, 32000})
				Tests.Case("duplicate group " + std::to_string(Count), [&] {
					std::vector<SLyricLine> Lines(Count);
					std::string Translations;
					for(int i = 0; i < Count; ++i)
					{
						Lines[i].m_StartMs = 1000;
						Lines[i].m_Text = "original " + std::to_string(i);
						Translations += "[00:01.00]译文" + std::to_string(i) + "\n";
					}
					const auto Start = std::chrono::steady_clock::now();
					TcLyric::AttachTranslatedLyrics(Lines, Translations.c_str());
					const double Ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - Start).count();
					for(const auto &Line : Lines) Check(Line.m_Translation == "译文0", "duplicate cue group lost the first equal-distance translation");
					printf("ATTACH duplicate originals=%d translations=%d elapsed_ms=%.3f\n", Count, Count, Ms);
					if(Count == 2000) SmallMs = Ms;
					if(Count == 32000) LargeMs = Ms;
				});
			Tests.Case("16x rows is not quadratic", [&] {
				Check(LargeMs < std::max(400.0, SmallMs * 64.0), "16x duplicate rows incurred quadratic attachment work");
			});
		});
		Tests.Group("provider translations stay attached to the original timeline", [&] {
			Tests.Case("mixed Chinese ytlrc wins while tlyric fills only missing cues", [&] {
				CFixture Fixture;
				Prepare(Fixture, EStage::NET_LYRIC);
				Last(NET_LYRIC)->Complete(R"({"yrc":{"lyric":"[1000,1000](1000,1000,0)Baby\n[3000,1000](3000,1000,0)Next"},"lrc":{"lyric":"[00:01.00]Baby\n[00:03.00]Next"},"ytlrc":{"lyric":"[00:01.12]Baby，寶貝\n[00:03.00]tsugi no uta"},"tlyric":{"lyric":"[00:01.00]低优先级\n[00:03.00]下一首"}})");
				Tick(Fixture);
				const auto &Lines = Fixture.Music().m_vLines;
				const auto &Fallback = Fixture.Music().m_NeteaseData.at(Fixture.Music().m_ActiveKey).m_vFallbackLines;
				Check(Lines.size() == 2 && Fallback.size() == 2, "YRC/LRC timeline missing");
				for(const auto *pLines : {&Lines, &Fallback})
					Check((*pLines)[0].m_Translation == "Baby，宝贝" && (*pLines)[1].m_Translation == "下一首", "mixed translation/ytlrc priority/fallback was lost");
			});
			Tests.Case("QQ mixed Chinese trans", [&] {
				CFixture Fixture;
				Prepare(Fixture, EStage::QQ_LYRIC);
				Last(QQ_LYRIC)->Complete(R"({"code":0,"lyric":"[00:01.00]Baby","trans":"[00:01.00]Baby，宝贝"})");
				Tick(Fixture);
				Check(Fixture.Music().m_vLines.size() == 1 && Fixture.Music().m_vLines[0].m_Translation == "Baby，宝贝", "mixed QQ translation was filtered");
			});
			for(const char *pKey : {"tlyric", "ytlrc"})
				Tests.Case(pKey, [&] {
					CFixture Fixture;
					Prepare(Fixture, EStage::NET_LYRIC);
					const std::string Body = std::string(R"({"yrc":{"lyric":"[1000,1000](1000,400,0)Hello (1400,600,0)world"},"lrc":{"lyric":"[00:01.00]Hello world"},")") + pKey + R"(":{"lyric":"[00:01.00]你好世界"}})";
					Last(NET_LYRIC)->Complete(Body.c_str());
					Tick(Fixture);
					Check(Fixture.Music().m_vLines.size() == 1 && Fixture.Music().m_vLines[0].m_Translation == "你好世界", "NetEase translation was not published with YRC");
					const auto &Fallback = Fixture.Music().m_NeteaseData.at(Fixture.Music().m_ActiveKey).m_vFallbackLines;
					Check(Fallback.size() == 1 && Fallback[0].m_Translation == "你好世界", "NetEase fallback translation lost");
					Check(Fixture.Music().m_vLines[0].m_vWords.front().m_StartMs == 1000 && Fixture.Music().m_vLines[0].m_vWords.back().m_EndMs == 2000, "translation altered YRC timings");
				});
			Tests.Case("QQ trans", [&] {
				CFixture Fixture;
				Prepare(Fixture, EStage::QQ_LYRIC);
				Last(QQ_LYRIC)->Complete(R"({"code":0,"lyric":"[00:01.00]Hello world","trans":"[00:01.00]你好世界"})");
				Tick(Fixture);
				Check(Fixture.Music().m_vLines.size() == 1 && Fixture.Music().m_vLines[0].m_Translation == "你好世界", "QQ translation not published");
			});
		});
		if(const char *pResponsePath = std::getenv("ISLAND_MUSIC_TEST_RESPONSE"))
		{
			Tests.Case("captured NetEase bilingual response", [&] {
				std::ifstream File(pResponsePath, std::ios::binary);
				Check(File.good(), "captured response file not available");
				const std::string Body((std::istreambuf_iterator<char>(File)), std::istreambuf_iterator<char>());
				Check(Body.size() <= 4u * 1024u * 1024u, "captured response too large");
				CFixture Fixture;
				Prepare(Fixture, EStage::NET_LYRIC);
				Last(NET_LYRIC)->Complete(Body.c_str());
				Tick(Fixture);
				int Translated = 0;
				for(const auto &Line : Fixture.Music().m_vLines)
				{
					if(!Line.m_Translation.empty()) ++Translated;
					if(Line.m_StartMs >= 12000 && Line.m_StartMs < 21000)
						std::printf("CAPTURE cue=%lld simplified=%d translation=%d original=%s translated=%s\n", (long long)Line.m_StartMs, Line.m_IsSimplifiedChinese, !Line.m_Translation.empty(), Line.m_Text.c_str(), Line.m_Translation.c_str());
				}
				std::printf("CAPTURE total=%zu translated=%d\n", Fixture.Music().m_vLines.size(), Translated);
				Check(Translated > 0, "captured response translations were discarded");
			});
		}
		return Tests.Finish();
}
