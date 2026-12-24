/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */

#include "gameclient.h"

#include "antiping_smoothing.h"

// Light、Azure、BestClient-Light Ancient 的适配基于 BestProject Team（2026）的 MIT 源码。
// 来源提交：787896f08e34532ad243372f8f8443800be5e58f；许可见 data/tclient/licenses/BestClient-Light-MIT.txt。

#include "components/background.h"
#include "components/binds.h"
#include "components/broadcast.h"
#include "components/camera.h"
#include "components/chat.h"
#include "components/console.h"
#include "components/controls.h"
#include "components/countryflags.h"
#include "components/damageind.h"
#include "components/debughud.h"
#include "components/effects.h"
#include "components/emoticon.h"
#include "components/freezebars.h"
#include "components/ghost.h"
#include "components/hud.h"
#include "components/infomessages.h"
#include "components/items.h"
#include "components/mapimages.h"
#include "components/maplayers.h"
#include "components/mapsounds.h"
#include "components/menu_background.h"
#include "components/menus.h"
#include "components/motd.h"
#include "components/nameplates.h"
#include "components/particles.h"
#include "components/players.h"
#include "components/race_demo.h"
#include "components/scoreboard.h"
#include "components/skins.h"
#include "components/skins7.h"
#include "components/sounds.h"
#include "components/spectator.h"
#include "components/statboard.h"
#include "components/tclient/hook_tile_highlight.h"
#include "components/tclient/liquid_glass.h"
#include "components/voting.h"
#include "lineinput.h"
#include "prediction/entities/character.h"
#include "prediction/entities/projectile.h"
#include "prediction/world_copy.h"
#include "race.h"
#include "render.h"

#include <base/dbg.h>
#include <base/io.h>
#include <base/log.h>
#include <base/math.h>
#include <base/mem.h>
#include <base/str.h>
#include <base/time.h>
#include <base/vmath.h>

#include <engine/client/checksum.h>
#include <engine/client/enums.h>
#include <engine/demo.h>
#include <engine/discord.h>
#include <engine/editor.h>
#include <engine/engine.h>
#include <engine/favorites.h>
#include <engine/friends.h>
#include <engine/graphics.h>
#include <engine/map.h>
#include <engine/serverbrowser.h>
#include <engine/shared/config.h>
#include <engine/shared/csv.h>
#include <engine/shared/map_settings.h>
#include <engine/sound.h>
#include <engine/storage.h>
#include <engine/textrender.h>
#include <engine/updater.h>

#include <generated/client_data.h>
#include <generated/client_data7.h>
#include <generated/protocol.h>
#include <generated/protocol7.h>
#include <generated/protocolglue.h>

#include <game/client/projectile_data.h>
#include <game/localization.h>

#include <game/mapitems.h>
#include <game/teamscore.h>
#include <game/version.h>

#include <chrono>
#include <cmath>
#include <limits>

using namespace std::chrono_literals;

const char *CGameClient::Version() const { return GAME_VERSION; }
const char *CGameClient::NetVersion() const { return GAME_NETVERSION; }
const char *CGameClient::NetVersion7() const { return GAME_NETVERSION7; }
int CGameClient::DDNetVersion() const { return DDNET_VERSION_NUMBER; }
const char *CGameClient::DDNetVersionStr() const { return m_aDDNetVersionStr; }
int CGameClient::ClientVersion7() const { return CLIENT_VERSION7; }
const char *CGameClient::GetItemName(int Type) const { return m_NetObjHandler.GetObjName(Type); }

void CGameClient::OnConsoleInit()
{
	m_pEngine = Kernel()->RequestInterface<IEngine>();
	m_pClient = Kernel()->RequestInterface<IClient>();
	m_pTextRender = Kernel()->RequestInterface<ITextRender>();
	m_pSound = Kernel()->RequestInterface<ISound>();
	m_pConfigManager = Kernel()->RequestInterface<IConfigManager>();
	m_pConfig = m_pConfigManager->Values();
	m_pInput = Kernel()->RequestInterface<IInput>();
	m_pConsole = Kernel()->RequestInterface<IConsole>();
	m_pStorage = Kernel()->RequestInterface<IStorage>();
	m_pDemoPlayer = Kernel()->RequestInterface<IDemoPlayer>();
	m_pServerBrowser = Kernel()->RequestInterface<IServerBrowser>();
	m_pEditor = Kernel()->RequestInterface<IEditor>();
	m_pFavorites = Kernel()->RequestInterface<IFavorites>();
	m_pFriends = Kernel()->RequestInterface<IFriends>();
	m_pFoes = Client()->Foes();
	m_pDiscord = Kernel()->RequestInterface<IDiscord>();
#if defined(CONF_AUTOUPDATE)
	m_pUpdater = Kernel()->RequestInterface<IUpdater>();
#endif
	m_pHttp = Kernel()->RequestInterface<IHttp>();
	m_pMap = CreateMap();

	// make a list of all the systems, make sure to add them in the correct render order
	m_vpAll.insert(m_vpAll.end(), {&m_Skins,
					      &m_Skins7,
					      &m_CountryFlags,
					      &m_MapImages,
					      &m_Effects, // doesn't render anything, just updates effects
					      &m_SkinProfiles, // TClient
					      &m_Binds,
					      &m_Binds.m_SpecialBinds,
					      &m_Controls,
					      &m_Camera,
					      &m_Sounds,
					      &m_Voting,
					      &m_Particles, // doesn't render anything, just updates all the particles
					      &m_RaceDemo,
					      &m_Rainbow, // TClient
					      &m_MapSounds,
					      &m_Censor,
					      &m_Background, // render instead of m_MapLayersBackground when g_Config.m_ClOverlayEntities == 100
					      &m_MapLayersBackground, // first to render
					      &m_BgDraw, // TClient
					      &m_Particles.m_RenderTrail,
					      &m_Particles.m_RenderTrailExtra,
					      &m_Items,
					      &m_Trails, // TClient
					      &m_Translate, // TClient
					      &m_Ghost,
					      &m_TClient, // TClient (Must be before chat and players)
					      &m_ClientBadge, // TClient: 记分板企鹅徽标（必须注册才能拿到接口）
					      &m_Gradient, // TClient: animated text and skin gradients
						      &m_WaterHammerIndicator, // TClient
						      &m_Players,
					      &m_MovingTilesBackground, // TClient
					      &m_FastPractice, // TClient
					      &m_MapLayersForeground,
					      &m_MovingTilesForeground, // TClient
					      &m_Outlines, // TClient
					      &m_Mumble, // TClient
					      &m_Pet, // TClient
					      &m_Particles.m_RenderExplosions,
					      &m_NamePlates,
					      &m_Particles.m_RenderExtra,
					      &m_Particles.m_RenderGeneral,
					      &m_FreezeBars,
					      &m_DamageInd,
					      &m_PlayerIndicator, // TClient
		      &m_Mod, // TClient
		      &m_CustomCommunities, // TClient
		      &m_Optimizer, // TClient: 渲染削减开关（雾已于 1.7.8.63 移除，只余粒子总开关）
		      &m_Hud,
					      &m_Spectator,
					      &m_Emoticon,
					      &m_BindChat, // TClient
						      &m_BindWheel, // TClient
						      &m_PingWheel, // TClient
				      &m_RelayClient, // TClient
				      &m_PlayerStatus, // TClient (after relay: broadcasts go through its socket)
						      &m_WarList, // TClient
					      &m_IslandMusic, // TClient
					      &m_StatusBar, // TClient
					      &m_InfoMessages,
					      &m_Chat,
					      &m_Broadcast,
					      &m_ImportantAlert,
					      &m_DebugHud,
					      &m_TouchControls,
					      &m_Scoreboard,
					      &m_Statboard,
					      &m_Motd,
					      &m_Menus,
					      &m_Tooltips,
					      &m_Scripting, // TClient
					      &m_KeyBinder,
					      &m_GameConsole,
					      &m_MenuBackground});

	// build the input stack
	m_vpInput.insert(m_vpInput.end(), {&m_KeyBinder, // this will take over all input when we want to bind a key
						  &m_Binds.m_SpecialBinds,
						  &m_GameConsole,
						  &m_Chat, // chat has higher prio, due to that you can quit it by pressing esc
						  &m_Scoreboard,
						  &m_Motd, // for pressing esc to remove it
						  &m_Spectator,
						  &m_BindWheel, // TClient
						  &m_PingWheel, // TClient
						  &m_Emoticon,
						  &m_ImportantAlert,
						  &m_Menus,
						  &m_Controls,
						  &m_TouchControls,
						  &m_Binds});

	// initialize client data
	for(int ClientId = 0; ClientId < MAX_CLIENTS; ClientId++)
	{
		CClientData &Client = m_aClients[ClientId];
		Client.m_pGameClient = this;
		Client.m_ClientId = ClientId;
	}

	// add basic console commands
	Console()->Register("team", "i[team-id]", CFGFLAG_CLIENT, ConTeam, this, "Switch team");
	Console()->Register("kill", "", CFGFLAG_CLIENT, ConKill, this, "Kill yourself to restart");
	Console()->Register("ready_change", "", CFGFLAG_CLIENT, ConReadyChange7, this, "Change ready state (0.7 only)");

	// register game commands to allow the client prediction to load settings from the map
	Console()->Register("tune", "s[tuning] ?f[value]", CFGFLAG_GAME, ConTuneParam, this, "Tune variable to value");
	Console()->Register("tune_zone", "i[zone] s[tuning] f[value]", CFGFLAG_GAME, ConTuneZone, this, "Tune in zone a variable to value");
	Console()->Register("mapbug", "s[mapbug]", CFGFLAG_GAME, ConMapbug, this, "Enable map compatibility mode using the specified bug (example: grenade-doubleexplosion@ddnet.tw)");

	for(auto &pComponent : m_vpAll)
		pComponent->OnInterfacesInit(this);

	m_LocalServer.OnInterfacesInit(this);

	// let all the other components register their console commands
	for(auto &pComponent : m_vpAll)
		pComponent->OnConsoleInit();

	Console()->Chain("cl_languagefile", ConchainLanguageUpdate, this);

	Console()->Chain("player_name", ConchainSpecialInfoupdate, this);
	Console()->Chain("player_clan", ConchainSpecialInfoupdate, this);
	Console()->Chain("player_country", ConchainSpecialInfoupdate, this);
	Console()->Chain("player_use_custom_color", ConchainSpecialInfoupdate, this);
	Console()->Chain("player_color_body", ConchainSpecialInfoupdate, this);
	Console()->Chain("player_color_feet", ConchainSpecialInfoupdate, this);
	Console()->Chain("player_skin", ConchainSpecialInfoupdate, this);

	Console()->Chain("player7_skin", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_skin_body", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_skin_marking", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_skin_decoration", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_skin_hands", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_skin_feet", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_skin_eyes", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_color_body", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_color_marking", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_color_decoration", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_color_hands", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_color_feet", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_color_eyes", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_use_custom_color_body", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_use_custom_color_marking", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_use_custom_color_decoration", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_use_custom_color_hands", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_use_custom_color_feet", ConchainSpecialInfoupdate, this);
	Console()->Chain("player7_use_custom_color_eyes", ConchainSpecialInfoupdate, this);

	Console()->Chain("dummy_name", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy_clan", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy_country", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy_use_custom_color", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy_color_body", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy_color_feet", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy_skin", ConchainSpecialDummyInfoupdate, this);

	Console()->Chain("dummy7_skin", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_skin_body", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_skin_marking", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_skin_decoration", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_skin_hands", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_skin_feet", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_skin_eyes", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_color_body", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_color_marking", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_color_decoration", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_color_hands", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_color_feet", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_color_eyes", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_use_custom_color_body", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_use_custom_color_marking", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_use_custom_color_decoration", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_use_custom_color_hands", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_use_custom_color_feet", ConchainSpecialDummyInfoupdate, this);
	Console()->Chain("dummy7_use_custom_color_eyes", ConchainSpecialDummyInfoupdate, this);

	Console()->Chain("cl_skin_download_url", ConchainRefreshSkins, this);
	Console()->Chain("cl_skin_community_download_url", ConchainRefreshSkins, this);
	Console()->Chain("cl_skin_prefix", ConchainRefreshSkins, this);
	Console()->Chain("cl_download_skins", ConchainRefreshSkins, this);
	Console()->Chain("cl_download_community_skins", ConchainRefreshSkins, this);
	Console()->Chain("cl_vanilla_skins_only", ConchainRefreshSkins, this);
	Console()->Chain("events", ConchainRefreshEventSkins, this);

	Console()->Chain("cl_dummy", ConchainSpecialDummy, this);

	Console()->Chain("cl_menu_map", ConchainMenuMap, this);

	// Meow 快速输入：原生 float `meow_input`（对齐 alpha）优先；旧整数 `tc_meow_input`（百分之一 tick）仅在没有显式指定原生值时迁移。
	// 命令行参数在 config 文件之后解析，仍可覆盖；游戏内执行（CLIENT_ID_GAME）不改变“显式指定”标记，以免预测重放误触发迁移。
	Console()->Chain("meow_input", ConchainMeowInput, this);
	Console()->Register("tc_meow_input", "?i[value]", CFGFLAG_CLIENT, ConMeowInputLegacy, this, "Meow fast input amount in hundredths of a tick (legacy, migrated to meow_input)");
	ConfigManager()->RegisterCallback(MeowConfigSaveCallback, this, ConfigDomain::TCLIENT);
}

void CGameClient::MeowConfigSaveCallback(IConfigManager *pConfig, void *pUserData)
{
	(void)pUserData;
	// 兼容旧客户端：除了原生 meow_input（float），还回写一份整数阴影 tc_meow_input（百分之一 tick，四舍五入）。
	// 旧客户端不认识 meow_input 会将其保留为未知命令并存到 DDNET；这里在 TCLIENT 域补一份能被旧版直接读取的整数。
	const int Legacy = std::clamp(static_cast<int>(std::lround(g_Config.m_TcMeowInput * 100.0f)), 0, 500);
	char aBuf[64];
	str_format(aBuf, sizeof(aBuf), "tc_meow_input %d", Legacy);
	pConfig->WriteLine(aBuf, ConfigDomain::TCLIENT);
}

void CGameClient::InitializeLanguage()
{
	// set the language
	g_Localization.LoadIndexfile(Storage(), Console());
	if(g_Config.m_ClShowWelcome)
		g_Localization.SelectDefaultLanguage(Console(), g_Config.m_ClLanguagefile, sizeof(g_Config.m_ClLanguagefile));
	g_Localization.Load(g_Config.m_ClLanguagefile, Storage(), Console());

	// TClient
	char aBuf[512];
	str_format(aBuf, sizeof(aBuf), "tclient/%s", g_Config.m_ClLanguagefile);
	g_Localization.Load(aBuf, Storage(), Console(), false);
}

void CGameClient::ForceUpdateConsoleRemoteCompletionSuggestions()
{
	m_GameConsole.ForceUpdateRemoteCompletionSuggestions();
}

void CGameClient::OnInit()
{
	const int64_t OnInitStart = time_get();

	Client()->SetLoadingCallback([this](IClient::ELoadingCallbackDetail Detail) {
		const char *pTitle;
		if(Detail == IClient::LOADING_CALLBACK_DETAIL_DEMO || DemoPlayer()->IsPlaying())
		{
			pTitle = Localize("Preparing demo playback");
		}
		else
		{
			pTitle = Localize("Connected");
		}

		const char *pMessage;
		switch(Detail)
		{
		case IClient::LOADING_CALLBACK_DETAIL_MAP:
			pMessage = Localize("Loading map file from storage");
			break;
		case IClient::LOADING_CALLBACK_DETAIL_DEMO:
			pMessage = Localize("Loading demo file from storage");
			break;
		default:
			dbg_assert_failed("Invalid callback loading detail");
		}
		m_Menus.RenderLoading(pTitle, pMessage, 0);
	});

	m_pGraphics = Kernel()->RequestInterface<IGraphics>();

	// propagate pointers
	m_UI.Init(Kernel());
	m_UI.SetOnBackButtonPressedCallback([this]() {
		m_BackButtonHandledKeyBind = m_KeyBinder.HasPendingKeyReader();
		if(m_BackButtonHandledKeyBind)
			m_KeyBinder.AbortPendingKey();
	});
	m_UI.SetDispatchInputCallback([this](const IInput::CEvent &Event) {
		if(m_BackButtonHandledKeyBind)
		{
			if(Event.m_Flags & IInput::FLAG_RELEASE)
				m_BackButtonHandledKeyBind = false;
			return;
		}
		OnInput(Event);
	});
	m_RenderTools.Init(Graphics(), TextRender(), this); // TClient
	// m_RenderTools.Init(Graphics(), TextRender());
	m_RenderMap.Init(Graphics(), TextRender());

	if(GIT_SHORTREV_HASH)
	{
		str_format(m_aDDNetVersionStr, sizeof(m_aDDNetVersionStr), "%s %s (%s)", CLIENT_NAME, CLIENT_RELEASE_VERSION, GIT_SHORTREV_HASH);
	}
	else
	{
		str_format(m_aDDNetVersionStr, sizeof(m_aDDNetVersionStr), "%s %s", CLIENT_NAME, CLIENT_RELEASE_VERSION);
	}

	// TODO: this should be different
	// setup item sizes
	for(int i = 0; i < NUM_NETOBJTYPES; i++)
		Client()->SnapSetStaticsize(i, m_NetObjHandler.GetObjSize(i));
	// HACK: only set static size for items, which were available in the first 0.7 release
	// so new items don't break the snapshot delta
	static const int OLD_NUM_NETOBJTYPES = 23;
	for(int i = 0; i < OLD_NUM_NETOBJTYPES; i++)
		Client()->SnapSetStaticsize7(i, m_NetObjHandler7.GetObjSize(i));

	if(!TextRender()->LoadFonts())
	{
		Client()->AddWarning(SWarning(Localize("Some fonts could not be loaded. Check the local console for details.")));
	}
	TextRender()->SetFontLanguageVariant(g_Config.m_ClLanguagefile);

	// update and swap after font loading, they are quite huge
	Client()->UpdateAndSwap();

	const char *pLoadingDDNetCaption = Localize("Loading DDNet Client");
	const char *pLoadingMessageComponents = Localize("Initializing components");
	const char *pLoadingMessageComponentsSpecial = Localize("Why are you slowmo replaying to read this?");
	char aLoadingMessage[256];

	// init all components
	int SkippedComps = 1;
	int CompCounter = 1;
	const int NumComponents = ComponentCount();
	for(int i = NumComponents - 1; i >= 0; --i)
	{
		m_vpAll[i]->OnInit();
		// try to render a frame after each component, also flushes GPU uploads
		if(m_Menus.IsInit())
		{
			str_format(aLoadingMessage, std::size(aLoadingMessage), "%s [%d/%d]", CompCounter == NumComponents ? pLoadingMessageComponentsSpecial : pLoadingMessageComponents, CompCounter, NumComponents);
			m_Menus.RenderLoading(pLoadingDDNetCaption, aLoadingMessage, SkippedComps);
			SkippedComps = 1;
		}
		else
		{
			++SkippedComps;
		}
		++CompCounter;
	}

	m_GameSkinLoaded = false;
	m_ParticlesSkinLoaded = false;
	m_EmoticonsSkinLoaded = false;
	m_HudSkinLoaded = false;

	// setup load amount, load textures
	const char *pLoadingMessageAssets = Localize("Initializing assets");
	for(int i = 0; i < g_pData->m_NumImages; i++)
	{
		if(i == IMAGE_GAME)
			LoadGameSkin(g_Config.m_ClAssetGame);
		else if(i == IMAGE_EMOTICONS)
			LoadEmoticonsSkin(g_Config.m_ClAssetEmoticons);
		else if(i == IMAGE_PARTICLES)
			LoadParticlesSkin(g_Config.m_ClAssetParticles);
		else if(i == IMAGE_HUD)
			LoadHudSkin(g_Config.m_ClAssetHud);
		else if(i == IMAGE_EXTRAS)
			LoadExtrasSkin(g_Config.m_ClAssetExtras);
		else if(g_pData->m_aImages[i].m_pFilename[0] == '\0') // handle special null image without filename
			g_pData->m_aImages[i].m_Id = IGraphics::CTextureHandle();
		else
			g_pData->m_aImages[i].m_Id = Graphics()->LoadTexture(g_pData->m_aImages[i].m_pFilename, IStorage::TYPE_ALL);
		m_Menus.RenderLoading(pLoadingDDNetCaption, pLoadingMessageAssets, 1);
	}

	// 素材编辑器不是 CComponent（不需要每帧钩子），只把 GameClient 交过去，
	// 让它在需要时能取 Storage()/Graphics()。
	m_AssetsEditor.SetGameClient(this);

	m_GameWorld.Init(Collision(), m_aTuningList, &m_MapBugs);
	OnReset();

	// Set free binds to DDRace binds if it's active
	m_Binds.SetDDRaceBinds(true);

	// Aggressively try to grab window again since some Windows users report
	// window not being focused after starting client.
	Graphics()->SetWindowGrab(true);

	CChecksumData *pChecksum = Client()->ChecksumData();
	pChecksum->m_SizeofGameClient = sizeof(*this);
	pChecksum->m_NumComponents = m_vpAll.size();
	for(size_t i = 0; i < m_vpAll.size(); i++)
	{
		if(i >= std::size(pChecksum->m_aComponentsChecksum))
		{
			break;
		}
		int Size = m_vpAll[i]->Sizeof();
		pChecksum->m_aComponentsChecksum[i] = Size;
	}

	m_Menus.FinishLoading();
	log_trace("gameclient", "initialization finished after %.2fms", (time_get() - OnInitStart) * 1000.0f / (float)time_freq());
}

void CGameClient::OnUpdate()
{
	// 后台可能跳过渲染，在更新阶段先断开诊断帧序列。
	TcTaterPlusUpdateDiagState();
	// 自动余量默认关闭，仅在线且本地信息有效时评估。
	TcAutoMarginUpdate();

	HandleLanguageChanged();

	CUIElementBase::Init(Ui()); // update static pointer because game and editor use separate UI

	// handle mouse movement
	float x = 0.0f, y = 0.0f;
	IInput::ECursorType CursorType = Input()->CursorRelative(&x, &y);
	if(CursorType != IInput::CURSOR_NONE)
	{
		for(auto &pComponent : m_vpInput)
		{
			if(pComponent->OnCursorMove(x, y, CursorType))
				break;
		}
	}

	// handle touch events
	std::vector<IInput::CTouchFingerState> vTouchFingerStates = Input()->TouchFingerStates();
	for(auto &pComponent : m_vpInput)
	{
		if(pComponent->OnTouchState(vTouchFingerStates))
		{
			Input()->ClearTouchDeltas();
		}
	}

	// handle key presses
	Input()->ConsumeEvents([&](const IInput::CEvent &Event) {
		OnInput(Event);
	});

	if(g_Config.m_ClSubTickAiming && m_Binds.m_MouseOnAction)
	{
		m_Controls.m_aMousePosOnAction[g_Config.m_ClDummy] = m_Controls.m_aMousePos[g_Config.m_ClDummy];
		m_Binds.m_MouseOnAction = false;
	}

	for(auto &pComponent : m_vpAll)
	{
		pComponent->OnUpdate();
	}
}

void CGameClient::OnInput(const IInput::CEvent &Event)
{
	for(auto &pComponent : m_vpInput)
	{
		// Events with flag `FLAG_RELEASE` must always be forwarded to all components so keys being
		// released can be handled in all components also after some components have been disabled.
		if(pComponent->OnInput(Event) && (Event.m_Flags & ~IInput::FLAG_RELEASE) != 0)
			break;
	}
}

void CGameClient::OnDummySwap()
{
	for(auto &Stats : m_aTaterPlusPerfStats)
		Stats.BreakFrameSequence();
	if(g_Config.m_ClDummyResetOnSwitch)
	{
		int PlayerOrDummy = (g_Config.m_ClDummyResetOnSwitch == 2) ? g_Config.m_ClDummy : (!g_Config.m_ClDummy);
		m_Controls.ResetInput(PlayerOrDummy);
		m_Controls.m_aInputData[PlayerOrDummy].m_Hook = 0;
	}
	const int PrevDummyFire = m_DummyInput.m_Fire;
	m_DummyInput = m_Controls.m_aInputData[!g_Config.m_ClDummy];
	m_Controls.m_aInputData[g_Config.m_ClDummy].m_Fire = PrevDummyFire;
	m_IsDummySwapping = 1;
	m_WaterHammerIndicator.OnDummySwap();
}

int CGameClient::OnSnapInput(int *pData, bool Dummy, bool Force)
{
	if(!Dummy)
	{
		return m_Controls.SnapInput(pData);
	}
	if(m_aLocalIds[!g_Config.m_ClDummy] < 0)
	{
		return 0;
	}

	if(!g_Config.m_ClDummyHammer)
	{
		if(m_DummyFire != 0)
		{
			m_DummyInput.m_Fire = (m_HammerInput.m_Fire + 1) & ~1;
			m_DummyFire = 0;
		}

		if(!Force && (!m_DummyInput.m_Direction && !m_DummyInput.m_Jump && !m_DummyInput.m_Hook))
		{
			return 0;
		}

		m_WaterHammerIndicator.OnLocalInput(false);
		mem_copy(pData, &m_DummyInput, sizeof(m_DummyInput));
		return sizeof(m_DummyInput);
	}
	else
	{
		if(m_DummyFire % 25 != 0)
		{
			m_DummyFire++;
			return 0;
		}
		m_DummyFire++;

		m_HammerInput.m_Fire = (m_HammerInput.m_Fire + 1) | 1;
		m_HammerInput.m_WantedWeapon = WEAPON_HAMMER + 1;
		if(!g_Config.m_ClDummyRestoreWeapon)
		{
			m_DummyInput.m_WantedWeapon = WEAPON_HAMMER + 1;
		}

		// const vec2 Dir = m_LocalCharacterPos - m_aClients[m_aLocalIds[!g_Config.m_ClDummy]].m_Predicted.m_Pos;
		// TClient
		const vec2 Dir = m_LocalCharacterPos - m_aClients[m_aLocalIds[!g_Config.m_ClDummy]].m_RegularPredicted.m_Pos;

		m_HammerInput.m_TargetX = (int)Dir.x;
		m_HammerInput.m_TargetY = (int)Dir.y;

		m_WaterHammerIndicator.OnLocalInput(true);
		mem_copy(pData, &m_HammerInput, sizeof(m_HammerInput));
		return sizeof(m_HammerInput);
	}
}

void CGameClient::PrepareInputForSend(int *pData, int Size, bool Dummy)
{
	m_FastPractice.PrepareInputForSend(pData, Size, Dummy);
}

void CGameClient::OnConnected()
{
	m_FastPractice.InvalidateBufferedInputState();
	const char *pConnectCaption = DemoPlayer()->IsPlaying() ? Localize("Preparing demo playback") : Localize("Connected");
	const char *pLoadMapContent = Localize("Initializing map logic");
	// render loading before skip is calculated
	m_Menus.RenderLoading(pConnectCaption, pLoadMapContent, 0);
	m_Layers.Init(Map(), false, true);
	m_Collision.Init(Layers());
	m_GameWorld.m_Core.InitSwitchers(m_Collision.m_HighestSwitchNumber);
	m_GameWorld.m_PredictedEvents.clear();
	m_RaceHelper.Init(this);

	// render loading before going through all components
	m_Menus.RenderLoading(pConnectCaption, pLoadMapContent, 0);
	for(auto &pComponent : m_vpAll)
	{
		pComponent->OnMapLoad();
		pComponent->OnReset();
	}

	ConfigManager()->ResetGameSettings();
	LoadMapSettings();

	if(Client()->State() != IClient::STATE_DEMOPLAYBACK)
	{
		Client()->SetLoadingStateDetail(IClient::LOADING_STATE_DETAIL_GETTING_READY);
		m_Menus.RenderLoading(pConnectCaption, Localize("Sending initial client info"), 0);

		// send the initial info
		SendInfo(true);
		// we should keep this in for now, because otherwise you can't spectate
		// people at start as the other info 64 packet is only sent after the first
		// snap
		Client()->Rcon("crashmeplx");

		m_LocalServer.RconAuthIfPossible();
	}
}

void CGameClient::OnReset()
{
	InvalidateSnapshot();

	m_EditorMovementDelay = 5;

	m_PredictedTick = -1;
	std::fill(std::begin(m_aLastNewPredictedTick), std::end(m_aLastNewPredictedTick), -1);

	m_LastRoundStartTick = -1;
	m_LastRaceTick = -1;
	m_LastFlagCarrierRed = -4;
	m_LastFlagCarrierBlue = -4;

	std::fill(std::begin(m_aCheckInfo), std::end(m_aCheckInfo), -1);

	// m_aDDNetVersionStr is initialized once in OnInit

	std::fill(std::begin(m_aLastPos), std::end(m_aLastPos), vec2(0.0f, 0.0f));
	std::fill(std::begin(m_aLastActive), std::end(m_aLastActive), false);

	m_GameOver = false;
	m_GamePaused = false;

	m_SuppressEvents = false;
	m_NewTick = false;
	m_NewPredictedTick = false;

	m_aFlagDropTick[TEAM_RED] = 0;
	m_aFlagDropTick[TEAM_BLUE] = 0;

	m_ServerMode = SERVERMODE_PURE;
	mem_zero(&m_GameInfo, sizeof(m_GameInfo));

	m_DemoSpecId = SPEC_FOLLOW;
	m_LocalCharacterPos = vec2(0.0f, 0.0f);

	m_PredictedPrevChar.Reset();
	m_PredictedChar.Reset();

	// m_Snap was cleared in InvalidateSnapshot

	std::fill(std::begin(m_aLocalTuneZone), std::end(m_aLocalTuneZone), -1);
	std::fill(std::begin(m_aReceivedTuning), std::end(m_aReceivedTuning), false);
	std::fill(std::begin(m_aReceivedPreInput), std::end(m_aReceivedPreInput), false);
	std::fill(std::begin(m_aExpectingTuningForZone), std::end(m_aExpectingTuningForZone), -1);
	std::fill(std::begin(m_aExpectingTuningSince), std::end(m_aExpectingTuningSince), 0);
	std::fill(std::begin(m_aTuning), std::end(m_aTuning), CTuningParams());

	m_ActiveRecordings.reset();

	for(auto &Client : m_aClients)
		Client.Reset();
	// 重置前恢复用户余量，避免断线或换图后把自动值当作原值。
	m_TcNovaPilotLatencySampleCount = 0;
	for(auto &State : m_aTaterDiagState)
		State = {};
	for(auto &Stats : m_aTaterPlusPerfStats)
		Stats = {};
	m_TcAutoMarginState.Restore(g_Config.m_ClPredictionMargin);

	for(auto &State : m_aAncientInputState)
		State = {};
	for(auto &State : m_aLightAncientInputState)
		State = {};

	for(auto &Stats : m_aStats)
		Stats.Reset();

	std::fill(std::begin(m_aNextChangeInfo), std::end(m_aNextChangeInfo), -1);
	std::fill(std::begin(m_aLocalIds), std::end(m_aLocalIds), -1);
	m_DummyInput = {};
	m_HammerInput = {};
	m_DummyFire = 0;
	m_ReceivedDDNetPlayer = false;
	m_ReceivedDDNetPlayerFinishTimes = false;
	m_ReceivedDDNetPlayerFinishTimesMillis = false;

	m_Teams.Reset();
	m_GameWorld.Clear();
	m_GameWorld.m_WorldConfig.m_InfiniteAmmo = true;
	m_PredictedWorld.CopyWorld(&m_GameWorld);
	m_PrevPredictedWorld.CopyWorld(&m_PredictedWorld);
	m_RegularPredictedWorld.CopyWorldClean(&m_PredictedWorld);

	m_vSnapEntities.clear();

	std::fill(std::begin(m_aDDRaceMsgSent), std::end(m_aDDRaceMsgSent), false);
	std::fill(std::begin(m_aShowOthers), std::end(m_aShowOthers), SHOW_OTHERS_NOT_SET);
	std::fill(std::begin(m_aEnableSpectatorCount), std::end(m_aEnableSpectatorCount), -1);
	std::fill(std::begin(m_aLastUpdateTick), std::end(m_aLastUpdateTick), 0);

	m_IsDummySwapping = false;
	m_CharOrder.Reset();
	std::fill(std::begin(m_aSwitchStateTeam), std::end(m_aSwitchStateTeam), -1);

	m_MapBestTimeSeconds = FinishTime::UNSET;
	m_MapBestTimeMillis = 0;
	m_aMapDescription[0] = '\0';

	// m_MapBugs and m_aTuningList are reset in LoadMapSettings

	m_LastShowDistanceZoom = 0.0f;
	m_LastZoom = 0.0f;
	m_LastScreenAspect = 0.0f;
	m_LastDeadzone = 0.0f;
	m_LastFollowFactor = 0.0f;
	m_LastDummyConnected = false;

	m_MultiViewPersonalZoom = 0.0f;
	m_MultiViewActivated = false;
	m_MultiView.m_IsInit = false;

	m_CursorInfo.m_CursorOwnerId = -1;
	m_CursorInfo.m_NumSamples = 0;

	for(auto &pComponent : m_vpAll)
		pComponent->OnReset();

	Editor()->ResetMentions();
	Editor()->ResetIngameMoved();

	Collision()->Unload();
	Layers()->Unload();
}

void CGameClient::UpdatePositions()
{
	// local character position
	if(!Predict() && m_Snap.m_pLocalCharacter && m_Snap.m_pLocalPrevCharacter)
	{
		m_LocalCharacterPos = mix(
			vec2(m_Snap.m_pLocalPrevCharacter->m_X, m_Snap.m_pLocalPrevCharacter->m_Y),
			vec2(m_Snap.m_pLocalCharacter->m_X, m_Snap.m_pLocalCharacter->m_Y), Client()->IntraGameTick(g_Config.m_ClDummy));
	}

	// spectator position
	if(m_FastPractice.IsLocalSpectating() && Client()->State() != IClient::STATE_DEMOPLAYBACK && !m_Snap.m_ServerSpecInfo.m_Active)
	{
		m_Snap.m_SpecInfo.m_Active = true;
		m_Snap.m_SpecInfo.m_SpectatorId = m_FastPractice.LocalSpectatorId();
		m_Snap.m_SpecInfo.m_UsePosition = false;
		m_Snap.m_SpecInfo.m_HasCameraInfo = false;
		if(m_MultiViewActivated)
		{
			HandleMultiView();
		}
		else if(m_Snap.m_SpecInfo.m_SpectatorId >= 0 && m_Snap.m_SpecInfo.m_SpectatorId < MAX_CLIENTS)
		{
			const int SpecId = m_Snap.m_SpecInfo.m_SpectatorId;
			if(m_FastPractice.Active() && m_FastPractice.IsPracticeParticipant(SpecId))
			{
				if(const CCharacter *pCur = m_FastPractice.PracticeWorld().GetCharacterById(SpecId))
				{
					const CCharacter *pPrev = m_FastPractice.PracticePrevWorld().GetCharacterById(SpecId);
					const vec2 PrevPos = pPrev ? pPrev->Core()->m_Pos : pCur->Core()->m_Pos;
					m_Snap.m_SpecInfo.m_Position = mix(PrevPos, pCur->Core()->m_Pos, Client()->PredIntraGameTick(g_Config.m_ClDummy));
					m_Snap.m_SpecInfo.m_UsePosition = true;
				}
			}
			if(!m_Snap.m_SpecInfo.m_UsePosition && m_Snap.m_aCharacters[SpecId].m_Active)
			{
				m_Snap.m_SpecInfo.m_Position = mix(
					vec2(m_Snap.m_aCharacters[SpecId].m_Prev.m_X, m_Snap.m_aCharacters[SpecId].m_Prev.m_Y),
					vec2(m_Snap.m_aCharacters[SpecId].m_Cur.m_X, m_Snap.m_aCharacters[SpecId].m_Cur.m_Y),
					Client()->IntraGameTick(g_Config.m_ClDummy));
				m_Snap.m_SpecInfo.m_UsePosition = true;
			}
			if(!m_Snap.m_SpecInfo.m_UsePosition)
			{
				m_Snap.m_SpecInfo.m_SpectatorId = SPEC_FREEVIEW;
			}
		}
	}
	else if(m_Snap.m_SpecInfo.m_Active)
	{
		if(m_MultiViewActivated)
		{
			HandleMultiView();
		}
		else if(Client()->State() == IClient::STATE_DEMOPLAYBACK && m_DemoSpecId != SPEC_FOLLOW && m_Snap.m_SpecInfo.m_SpectatorId != SPEC_FREEVIEW)
		{
			m_Snap.m_SpecInfo.m_Position = mix(
				vec2(m_Snap.m_aCharacters[m_Snap.m_SpecInfo.m_SpectatorId].m_Prev.m_X, m_Snap.m_aCharacters[m_Snap.m_SpecInfo.m_SpectatorId].m_Prev.m_Y),
				vec2(m_Snap.m_aCharacters[m_Snap.m_SpecInfo.m_SpectatorId].m_Cur.m_X, m_Snap.m_aCharacters[m_Snap.m_SpecInfo.m_SpectatorId].m_Cur.m_Y),
				Client()->IntraGameTick(g_Config.m_ClDummy));
			m_Snap.m_SpecInfo.m_UsePosition = true;
		}
		else if(m_Snap.m_pSpectatorInfo && ((Client()->State() == IClient::STATE_DEMOPLAYBACK && m_DemoSpecId == SPEC_FOLLOW) || (Client()->State() != IClient::STATE_DEMOPLAYBACK && m_Snap.m_SpecInfo.m_SpectatorId != SPEC_FREEVIEW)))
		{
			if(m_Snap.m_pPrevSpectatorInfo && m_Snap.m_pPrevSpectatorInfo->m_SpectatorId == m_Snap.m_pSpectatorInfo->m_SpectatorId)
				m_Snap.m_SpecInfo.m_Position = mix(vec2(m_Snap.m_pPrevSpectatorInfo->m_X, m_Snap.m_pPrevSpectatorInfo->m_Y),
					vec2(m_Snap.m_pSpectatorInfo->m_X, m_Snap.m_pSpectatorInfo->m_Y), Client()->IntraGameTick(g_Config.m_ClDummy));
			else
				m_Snap.m_SpecInfo.m_Position = vec2(m_Snap.m_pSpectatorInfo->m_X, m_Snap.m_pSpectatorInfo->m_Y);
			m_Snap.m_SpecInfo.m_UsePosition = true;
		}
	}

	if(!m_MultiViewActivated && m_MultiView.m_IsInit)
		ResetMultiView();

	if(m_FastPractice.Enabled() && m_Snap.m_SpecInfo.m_Active)
		m_FastPractice.SyncFromPrediction();
	UpdateRenderedCharacters();
}

void CGameClient::OnRender()
{
	UpdateStreamerMode();

	const ColorRGBA ClearColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClOverlayEntities ? g_Config.m_ClBackgroundEntitiesColor : g_Config.m_ClBackgroundColor));
	Graphics()->Clear(ClearColor.r, ClearColor.g, ClearColor.b);

	const bool AnyGlassOverlayVisible =
		Client()->State() != IClient::STATE_ONLINE ||
		m_Menus.IsActive() || m_Scoreboard.IsActive() || m_Spectator.IsActive() ||
		m_Voting.IsVoting() || m_Motd.IsActive() || m_Statboard.IsActive() ||
		m_Emoticon.IsActive() || m_BindWheel.IsActive() || m_PingWheel.IsActive() ||
		m_GameConsole.IsActive();
	if(AnyGlassOverlayVisible && TClientLiquidGlass::IsAnyActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0))
	{
		static int64_t s_LastBackdropSampleTick = 0;
		static int s_LastOverlayEntities = -1;
		static int s_LastClientState = -1;
		const int64_t Now = time_get();
		const int CurState = Client()->State();
		if(CurState != s_LastClientState || g_Config.m_ClOverlayEntities != s_LastOverlayEntities || Now - s_LastBackdropSampleTick >= time_freq() / 20)
		{
			s_LastBackdropSampleTick = Now;
			s_LastOverlayEntities = g_Config.m_ClOverlayEntities;
			s_LastClientState = CurState;

			if(CurState == IClient::STATE_ONLINE || CurState == IClient::STATE_DEMOPLAYBACK)
			{
				const ColorRGBA RegBg = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClBackgroundColor));
				const ColorRGBA EntBg = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClBackgroundEntitiesColor));
				ColorRGBA MapTop = RegBg;
				ColorRGBA MapBottom = RegBg;
				if(g_Config.m_ClOverlayEntities < 100 && g_Config.m_ClBackgroundShowTilesLayers)
				{
					const bool UseCustomBg = g_Config.m_ClBackgroundEntities[0] != '\0' && str_comp(g_Config.m_ClBackgroundEntities, CURRENT_MAP) != 0;
					if(!(UseCustomBg ? m_Background.SampleBackdropColors(MapTop, MapBottom) : m_MapLayersBackground.SampleBackdropColors(MapTop, MapBottom)))
					{
						MapTop = RegBg;
						MapBottom = RegBg;
					}
				}
				const float EntMix = std::clamp(g_Config.m_ClOverlayEntities / 100.0f, 0.0f, 1.0f);
				const ColorRGBA Top(mix(MapTop.r, EntBg.r, EntMix), mix(MapTop.g, EntBg.g, EntMix), mix(MapTop.b, EntBg.b, EntMix), 1.0f);
				const ColorRGBA Bottom(mix(MapBottom.r, EntBg.r, EntMix), mix(MapBottom.g, EntBg.g, EntMix), mix(MapBottom.b, EntBg.b, EntMix), 1.0f);
				TClientLiquidGlass::UpdateAdaptiveBackdrop(Top, Bottom);
			}
			else
			{
				ColorRGBA MenuTop = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_UiColor, true));
				ColorRGBA MenuBottom = MenuTop;
				m_MenuBackground.SampleBackdropColors(MenuTop, MenuBottom);
				TClientLiquidGlass::UpdateAdaptiveBackdrop(MenuTop, MenuBottom);
			}
		}
		TClientLiquidGlass::StepAdaptiveBackdrop();
	}

	// check if multi view got activated
	if(!m_MultiView.m_IsInit && m_MultiViewActivated)
	{
		int TeamId = 0;
		if(m_Snap.m_SpecInfo.m_SpectatorId >= 0)
			TeamId = m_Teams.Team(m_Snap.m_SpecInfo.m_SpectatorId);

		if(TeamId > MAX_CLIENTS || TeamId < 0)
			TeamId = 0;

		if(!InitMultiView(TeamId))
		{
			ResetMultiView();
		}
	}

	// update the local character and spectate position
	UpdatePositions();

	// display warnings
	if(m_Menus.CanDisplayWarning())
	{
		std::optional<SWarning> Warning = Graphics()->CurrentWarning();
		if(!Warning.has_value())
		{
			Warning = Client()->CurrentWarning();
		}
		if(Warning.has_value())
		{
			const SWarning &TheWarning = Warning.value();
			m_Menus.PopupWarning(TheWarning.m_aWarningTitle[0] == '\0' ? Localize("Warning") : TheWarning.m_aWarningTitle, TheWarning.m_aWarningMsg, Localize("Ok"), TheWarning.m_AutoHide ? 10s : 0s);
		}
	}

	// update camera data prior to CControls::OnRender to allow CControls::m_aTargetPos to compensate using camera data
	m_Camera.UpdateCamera();

	UpdateSpectatorCursor();

	// render all systems
	for(auto &pComponent : m_vpAll)
		pComponent->OnRender();

	// clear all events/input for this frame
	Input()->Clear();

	CLineInput::RenderCandidates();

	const bool WasNewTick = m_NewTick;

	// clear new tick flags
	m_NewTick = false;
	m_NewPredictedTick = false;

	if(g_Config.m_ClDummy && !Client()->DummyConnected())
		g_Config.m_ClDummy = 0;

	// resend player and dummy info if it was filtered by server
	if(m_aLocalIds[0] >= 0 && Client()->State() == IClient::STATE_ONLINE && !m_Menus.IsActive() && WasNewTick)
	{
		if(m_aCheckInfo[0] == 0)
		{
			if(m_pClient->IsSixup())
			{
				if(!GotWantedSkin7(false))
					SendSkinChange7(false);
				else
					m_aCheckInfo[0] = -1;
			}
			else
			{
				if(
					str_comp(m_aClients[m_aLocalIds[0]].m_aName, Client()->PlayerName()) ||
					str_comp(m_aClients[m_aLocalIds[0]].m_aClan, g_Config.m_PlayerClan) ||
					m_aClients[m_aLocalIds[0]].m_Country != g_Config.m_PlayerCountry ||
					str_comp(m_aClients[m_aLocalIds[0]].m_aSkinName, g_Config.m_ClPlayerSkin) ||
					m_aClients[m_aLocalIds[0]].m_UseCustomColor != g_Config.m_ClPlayerUseCustomColor ||
					m_aClients[m_aLocalIds[0]].m_ColorBody != (int)g_Config.m_ClPlayerColorBody ||
					m_aClients[m_aLocalIds[0]].m_ColorFeet != (int)g_Config.m_ClPlayerColorFeet)
					SendInfo(false);
				else
					m_aCheckInfo[0] = -1;
			}
		}

		if(m_aCheckInfo[0] > 0)
		{
			m_aCheckInfo[0] -= std::min(Client()->GameTick(0) - Client()->PrevGameTick(0), m_aCheckInfo[0]);
		}

		if(m_aLocalIds[1] >= 0)
		{
			if(m_aCheckInfo[1] == 0)
			{
				if(m_pClient->IsSixup())
				{
					if(!GotWantedSkin7(true))
						SendSkinChange7(true);
					else
						m_aCheckInfo[1] = -1;
				}
				else
				{
					if(
						str_comp(m_aClients[m_aLocalIds[1]].m_aName, Client()->DummyName()) ||
						str_comp(m_aClients[m_aLocalIds[1]].m_aClan, g_Config.m_ClDummyClan) ||
						m_aClients[m_aLocalIds[1]].m_Country != g_Config.m_ClDummyCountry ||
						str_comp(m_aClients[m_aLocalIds[1]].m_aSkinName, g_Config.m_ClDummySkin) ||
						m_aClients[m_aLocalIds[1]].m_UseCustomColor != g_Config.m_ClDummyUseCustomColor ||
						m_aClients[m_aLocalIds[1]].m_ColorBody != (int)g_Config.m_ClDummyColorBody ||
						m_aClients[m_aLocalIds[1]].m_ColorFeet != (int)g_Config.m_ClDummyColorFeet)
						SendDummyInfo(false);
					else
						m_aCheckInfo[1] = -1;
				}
			}

			if(m_aCheckInfo[1] > 0)
			{
				m_aCheckInfo[1] -= std::min(Client()->GameTick(1) - Client()->PrevGameTick(1), m_aCheckInfo[1]);
			}
		}
	}

	UpdateManagedTeeRenderInfos();
}

void CGameClient::OnDummyDisconnect()
{
	m_FastPractice.InvalidateBufferedInputState();
	m_WaterHammerIndicator.OnDummyDisconnect();
	m_aReceivedPreInput[1] = false;
	m_Controls.ResetInput(1);
	m_Controls.m_aInputData[1].m_Hook = 0;
	m_Controls.ResetFastInput(1);
	m_DummyInput = {};
	m_HammerInput = {};
	m_DummyFire = 0;
	m_aAncientInputState[1] = {};
	m_aLightAncientInputState[1] = {};
	for(auto &Client : m_aClients)
	{
		for(auto &PreInput : Client.m_aaPreInputs[1])
			PreInput.m_IntendedTick = -1;
		Client.m_aFInputExtra[1] = vec2(0.0f, 0.0f);
		Client.m_aFInputGameTick[1] = 0;
		Client.m_aFInputLastTime[1] = 0.0f;
		Client.m_aFInputValid[1] = false;
	}
	m_aLocalIds[1] = -1;
	m_aDDRaceMsgSent[1] = false;
	m_aShowOthers[1] = SHOW_OTHERS_NOT_SET;
	m_aEnableSpectatorCount[1] = -1;
	m_aLastNewPredictedTick[1] = -1;
}

int CGameClient::LastRaceTick() const
{
	return m_LastRaceTick;
}

int CGameClient::CurrentRaceTime() const
{
	if(m_LastRaceTick < 0)
	{
		return 0;
	}
	return (Client()->GameTick(g_Config.m_ClDummy) - m_LastRaceTick) / Client()->GameTickSpeed();
}

bool CGameClient::IsTeamPlay() const
{
	return m_Snap.m_pGameInfoObj &&
	       (m_Snap.m_pGameInfoObj->m_GameFlags & GAMEFLAG_TEAMS) != 0;
}

int CGameClient::MinTeamSize() const
{
	// old servers only expose it if the map settings happen to contain it
	return m_GameInfo.m_MinTeamSize != 0 ? m_GameInfo.m_MinTeamSize : Config()->m_SvMinTeamSize;
}

int CGameClient::MaxTeamSize() const
{
	// old servers only expose it if the map settings happen to contain it
	return m_GameInfo.m_MaxTeamSize != 0 ? m_GameInfo.m_MaxTeamSize : Config()->m_SvMaxTeamSize;
}

bool CGameClient::IsWorldPaused() const
{
	return m_Snap.m_pGameInfoObj &&
	       (m_Snap.m_pGameInfoObj->m_GameStateFlags & (GAMESTATEFLAG_GAMEOVER | GAMESTATEFLAG_PAUSED)) != 0;
}

bool CGameClient::IsDemoPlaybackPaused() const
{
	return Client()->State() == IClient::STATE_DEMOPLAYBACK &&
	       DemoPlayer()->BaseInfo()->m_Paused;
}

float CGameClient::GetAnimationPlaybackSpeed() const
{
	if(IsWorldPaused() || IsDemoPlaybackPaused())
	{
		return 0.0f;
	}
	if(Client()->State() == IClient::STATE_DEMOPLAYBACK)
	{
		return DemoPlayer()->BaseInfo()->m_Speed;
	}
	return 1.0f;
}

int CGameClient::AntiPingPlayers() const
{
	if(m_FastPractice.ForcePredictPlayers())
		return 1;
	if(g_Config.m_ClAntiPing &&
		g_Config.m_ClAntiPingPlayers &&
		!m_Snap.m_SpecInfo.m_Active &&
		Client()->State() != IClient::STATE_DEMOPLAYBACK)
	{
		return g_Config.m_ClAntiPingPlayers;
	}
	return 0;
}

bool CGameClient::AntiPingGrenade() const
{
	if(m_FastPractice.ForcePredictGrenade())
		return true;
	return g_Config.m_ClAntiPing &&
	       g_Config.m_ClAntiPingGrenade &&
	       !m_Snap.m_SpecInfo.m_Active &&
	       Client()->State() != IClient::STATE_DEMOPLAYBACK;
}

bool CGameClient::AntiPingWeapons() const
{
	if(m_FastPractice.ForcePredictWeapons())
		return true;
	return g_Config.m_ClAntiPing &&
	       g_Config.m_ClAntiPingWeapons &&
	       !m_Snap.m_SpecInfo.m_Active &&
	       Client()->State() != IClient::STATE_DEMOPLAYBACK;
}

bool CGameClient::AntiPingGunfire() const
{
	if(m_FastPractice.ForcePredictGunfire())
		return true;
	return AntiPingGrenade() &&
	       AntiPingWeapons() &&
	       g_Config.m_ClAntiPingGunfire;
}

bool CGameClient::Predict() const
{
	return (g_Config.m_ClPredict || m_FastPractice.Enabled()) &&
	       !IsWorldPaused() &&
	       Client()->State() != IClient::STATE_DEMOPLAYBACK &&
	       !m_Snap.m_SpecInfo.m_Active &&
	       m_Snap.m_pLocalCharacter;
}

bool CGameClient::PredictDummy() const
{
	if(m_FastPractice.Active())
	{
		const int DummyId = m_FastPractice.CurrentPracticeDummyId();
		return DummyId >= 0 && DummyId < MAX_CLIENTS && m_Snap.m_LocalClientId >= 0 && !m_aClients[DummyId].m_Paused;
	}
	return g_Config.m_ClPredictDummy &&
	       Client()->DummyConnected() &&
	       m_Snap.m_LocalClientId >= 0 &&
	       m_aLocalIds[!g_Config.m_ClDummy] >= 0 &&
	       !m_aClients[m_aLocalIds[!g_Config.m_ClDummy]].m_Paused;
}

ColorRGBA CGameClient::GetDDTeamColor(int DDTeam, float Lightness) const
{
	// TClient
	if(g_Config.m_TcOldTeamColors)
		return color_cast<ColorRGBA>(ColorHSLA(DDTeam / 64.0f, 1.0f, Lightness));

	// Use golden angle to generate unique colors with distinct adjacent colors.
	// The first DDTeam (team 1) gets angle 0°, i.e. red hue.
	const float Hue = std::fmod((DDTeam - 1) * normalized_golden_angle, 1.0f);
	return color_cast<ColorRGBA>(ColorHSLA(Hue, 1.0f, Lightness));
}

void CGameClient::FormatClientId(int ClientId, char (&aClientId)[16], EClientIdFormat Format) const
{
	if(Format == EClientIdFormat::NO_INDENT)
	{
		str_format(aClientId, sizeof(aClientId), "%d", ClientId);
	}
	else
	{
		const int HighestClientId = Format == EClientIdFormat::INDENT_AUTO ? m_Snap.m_HighestClientId : 64;
		const char *pFigureSpace = " ";
		char aNumber[8];
		str_format(aNumber, sizeof(aNumber), "%d", ClientId);
		aClientId[0] = '\0';
		if(ClientId < 100 && HighestClientId >= 100)
		{
			str_append(aClientId, pFigureSpace);
		}
		if(ClientId < 10 && HighestClientId >= 10)
		{
			str_append(aClientId, pFigureSpace);
		}
		str_append(aClientId, aNumber);
	}
	str_append(aClientId, ": ");
}

void CGameClient::OnRelease()
{
	// release all systems
	for(auto &pComponent : m_vpAll)
		pComponent->OnRelease();
}

void CGameClient::OnMessage(int MsgId, CUnpacker *pUnpacker, int Conn, bool Dummy)
{
	// special messages
	static_assert((int)NETMSGTYPE_SV_TUNEPARAMS == (int)protocol7::NETMSGTYPE_SV_TUNEPARAMS, "0.6 and 0.7 tune message id do not match");
	if(MsgId == NETMSGTYPE_SV_TUNEPARAMS)
	{
		// unpack the new tuning
		CTuningParams NewTuning;

		// No jetpack on DDNet incompatible servers,
		// jetpack strength will be received by tune params
		NewTuning.m_JetpackStrength = 0;

		int *pParams = NewTuning.NetworkArray();
		for(int i = 0; i < CTuningParams::Num(); i++)
		{
			static_assert(offsetof(CTuningParams, m_LaserDamage) / sizeof(CTuneParam) == 30);
			if(i == 30 && Client()->IsSixup()) // laser_damage was removed in 0.7
			{
				continue;
			}

			const int Value = pUnpacker->GetInt();

			// check for unpacking errors
			if(pUnpacker->Error())
				break;

			pParams[i] = Value;
		}

		m_ServerMode = SERVERMODE_PURE;

		m_aReceivedTuning[Conn] = true;
		// apply new tuning
		m_aTuning[Conn] = NewTuning;
		return;
	}

	void *pRawMsg = TranslateGameMsg(&MsgId, pUnpacker, Conn);

	if(!pRawMsg)
	{
		// the 0.7 version of this error message is printed on translation
		// in sixup/translate_game.cpp
		if(!Client()->IsSixup())
		{
			log_debug("client", "dropped weird message '%s' (%d), failed on '%s'",
				m_NetObjHandler.GetMsgName(MsgId), MsgId, m_NetObjHandler.FailedMsgOn());
		}
		return;
	}

	if(MsgId == NETMSGTYPE_SV_CHANGEINFOCOOLDOWN)
	{
		CNetMsg_Sv_ChangeInfoCooldown *pMsg = (CNetMsg_Sv_ChangeInfoCooldown *)pRawMsg;
		m_aNextChangeInfo[Conn] = pMsg->m_WaitUntil;
		return;
	}

	if(MsgId == NETMSGTYPE_SV_PREINPUT)
	{
		const CNetMsg_Sv_PreInput *pMsg = static_cast<const CNetMsg_Sv_PreInput *>(pRawMsg);
		m_WaterHammerIndicator.OnPreInput(Conn, *pMsg);
		// [TClient] 审计修复：m_IntendedTick 来自网络且为有符号，负值会得到负下标
		if(Conn >= 0 && Conn < NUM_DUMMIES && pMsg->m_Owner >= 0 && pMsg->m_Owner < MAX_CLIENTS && pMsg->m_IntendedTick >= 0)
		{
			m_aReceivedPreInput[Conn] = true;
			m_aClients[pMsg->m_Owner].m_aaPreInputs[Conn][pMsg->m_IntendedTick % 200] = *pMsg;
		}
	}

	if(Dummy)
	{
		if(MsgId == NETMSGTYPE_SV_READYTOENTER)
		{
			Client()->EnterGame(Conn);
		}
		else if(MsgId == NETMSGTYPE_SV_CHAT && m_aLocalIds[0] >= 0 && m_aLocalIds[1] >= 0)
		{
			CNetMsg_Sv_Chat *pMsg = (CNetMsg_Sv_Chat *)pRawMsg;

			if((pMsg->m_Team == 1 && (m_aClients[m_aLocalIds[0]].m_Team != m_aClients[m_aLocalIds[1]].m_Team || m_Teams.Team(m_aLocalIds[0]) != m_Teams.Team(m_aLocalIds[1]))) || pMsg->m_Team > 1)
			{
				m_Chat.OnMessage(MsgId, pRawMsg);
			}
		}
		else if(MsgId == NETMSGTYPE_SV_MODERATORALERT)
		{
			m_ImportantAlert.OnMessage(MsgId, pRawMsg);
		}
		return; // no need of all that stuff for the dummy
	}

	// TODO: this should be done smarter
	for(auto &pComponent : m_vpAll)
		pComponent->OnMessage(MsgId, pRawMsg);

	if(MsgId == NETMSGTYPE_SV_READYTOENTER)
	{
		Client()->EnterGame(Conn);
	}
	else if(MsgId == NETMSGTYPE_SV_EMOTICON)
	{
		CNetMsg_Sv_Emoticon *pMsg = (CNetMsg_Sv_Emoticon *)pRawMsg;

		// SecureUnpackMsg already validates both ranges; keep a defensive check here.
		if(pMsg->m_ClientId >= 0 && pMsg->m_ClientId < MAX_CLIENTS && pMsg->m_Emoticon >= 0 && pMsg->m_Emoticon < NUM_EMOTICONS)
		{
			// apply
			m_aClients[pMsg->m_ClientId].m_Emoticon = pMsg->m_Emoticon;
			m_aClients[pMsg->m_ClientId].m_EmoticonStartTick = Client()->GameTick(Conn);
			m_aClients[pMsg->m_ClientId].m_EmoticonStartFraction = Client()->IntraGameTickSincePrev(Conn);
		}
	}
	else if(MsgId == NETMSGTYPE_SV_SOUNDGLOBAL)
	{
		if(m_SuppressEvents)
			return;

		// don't enqueue pseudo-global sounds from demos (created by PlayAndRecord)
		CNetMsg_Sv_SoundGlobal *pMsg = (CNetMsg_Sv_SoundGlobal *)pRawMsg;
		if(pMsg->m_SoundId == SOUND_CTF_DROP || pMsg->m_SoundId == SOUND_CTF_RETURN ||
			pMsg->m_SoundId == SOUND_CTF_CAPTURE || pMsg->m_SoundId == SOUND_CTF_GRAB_EN ||
			pMsg->m_SoundId == SOUND_CTF_GRAB_PL)
		{
			if(g_Config.m_SndGame)
				m_Sounds.Enqueue(CSounds::CHN_GLOBAL, pMsg->m_SoundId);
		}
		else
		{
			if(g_Config.m_SndGame)
				m_Sounds.Play(CSounds::CHN_GLOBAL, pMsg->m_SoundId, 1.0f);
		}
	}
	else if(MsgId == NETMSGTYPE_SV_TEAMSSTATE || MsgId == NETMSGTYPE_SV_TEAMSSTATELEGACY)
	{
		unsigned int i;

		for(i = 0; i < MAX_CLIENTS; i++)
		{
			const int Team = pUnpacker->GetInt();
			if(!pUnpacker->Error() && Team >= TEAM_FLOCK && Team < NUM_DDRACE_TEAMS)
			{
				m_Teams.Team(i, Team);
			}
			else
			{
				m_Teams.Team(i, 0);
				break;
			}
		}

		if(i <= VANILLA_MAX_CLIENTS)
			m_Teams.m_NumDDRaceTeams = VANILLA_MAX_CLIENTS + 1;

		m_Ghost.m_AllowRestart = true;
		m_RaceDemo.m_AllowRestart = true;
	}
	else if(MsgId == NETMSGTYPE_SV_KILLMSG)
	{
		CNetMsg_Sv_KillMsg *pMsg = (CNetMsg_Sv_KillMsg *)pRawMsg;
		// reset character prediction
		if(!(m_GameWorld.m_WorldConfig.m_IsFNG && pMsg->m_Weapon == WEAPON_LASER))
		{
			m_CharOrder.GiveWeak(pMsg->m_Victim);
			if(CCharacter *pChar = m_GameWorld.GetCharacterById(pMsg->m_Victim))
				pChar->ResetPrediction();
			m_GameWorld.ReleaseHooked(pMsg->m_Victim);
		}

		// if we are spectating a static id set (team 0) and somebody killed, and its not a guy in solo, we remove them from the list
		// never remove players from the list if it is a pvp server
		if(IsMultiViewIdSet() && m_MultiViewTeam == 0 && m_aMultiViewId[pMsg->m_Victim] && !m_aClients[pMsg->m_Victim].m_Spec && !m_MultiView.m_Solo && !m_GameInfo.m_Pvp)
		{
			m_aMultiViewId[pMsg->m_Victim] = false;

			// if everyone of a team killed, we have no ids to spectate anymore, so we disable multi view
			if(!IsMultiViewIdSet())
			{
				ResetMultiView();
			}
			else
			{
				// the "main" tee killed, search a new one
				if(m_Snap.m_SpecInfo.m_SpectatorId == pMsg->m_Victim)
				{
					int NewClientId = FindFirstMultiViewId();
					if(NewClientId < MAX_CLIENTS && NewClientId >= 0)
					{
						CleanMultiViewId(NewClientId);
						m_aMultiViewId[NewClientId] = true;
						m_Spectator.Spectate(NewClientId);
					}
				}
			}
		}
	}
	else if(MsgId == NETMSGTYPE_SV_KILLMSGTEAM)
	{
		CNetMsg_Sv_KillMsgTeam *pMsg = (CNetMsg_Sv_KillMsgTeam *)pRawMsg;

		// reset prediction
		std::vector<std::pair<int, int>> vStrongWeakSorted;
		for(int i = 0; i < MAX_CLIENTS; i++)
		{
			if(m_Teams.Team(i) == pMsg->m_Team)
			{
				if(CCharacter *pChar = m_GameWorld.GetCharacterById(i))
				{
					pChar->ResetPrediction();
					vStrongWeakSorted.emplace_back(i, pMsg->m_First == i ? MAX_CLIENTS : (pChar ? pChar->GetStrongWeakId() : 0));
				}
				m_GameWorld.ReleaseHooked(i);
			}
		}
		std::stable_sort(vStrongWeakSorted.begin(), vStrongWeakSorted.end(), [](auto &Left, auto &Right) { return Left.second > Right.second; });
		for(auto Id : vStrongWeakSorted)
		{
			m_CharOrder.GiveWeak(Id.first);
		}
	}
	else if(MsgId == NETMSGTYPE_SV_MAPSOUNDGLOBAL)
	{
		if(m_SuppressEvents)
			return;

		CNetMsg_Sv_MapSoundGlobal *pMsg = (CNetMsg_Sv_MapSoundGlobal *)pRawMsg;
		m_MapSounds.Play(CSounds::CHN_GLOBAL, pMsg->m_SoundId);
	}
	else if(MsgId == NETMSGTYPE_SV_SAVECODE)
	{
		const CNetMsg_Sv_SaveCode *pMsg = (CNetMsg_Sv_SaveCode *)pRawMsg;
		OnSaveCodeNetMessage(pMsg);
	}
	else if(MsgId == NETMSGTYPE_SV_RECORD || MsgId == NETMSGTYPE_SV_RECORDLEGACY)
	{
		CNetMsg_Sv_Record *pMsg = static_cast<CNetMsg_Sv_Record *>(pRawMsg);
		if(pMsg->m_ServerTimeBest > 0)
		{
			m_MapBestTimeSeconds = pMsg->m_ServerTimeBest / 100;
			m_MapBestTimeMillis = (pMsg->m_ServerTimeBest % 100) * 10;
		}
		else if(m_MapBestTimeSeconds == FinishTime::UNSET)
		{
			// some PvP mods based on DDNet accidentally send a best time of 0, despite having no finished races
		}
	}
	else if(MsgId == NETMSGTYPE_SV_MAPINFO)
	{
		CNetMsg_Sv_MapInfo *pMsg = static_cast<CNetMsg_Sv_MapInfo *>(pRawMsg);
		str_copy(m_aMapDescription, pMsg->m_pDescription);
	}
}

void CGameClient::OnStateChange(int NewState, int OldState)
{
	if(NewState != IClient::STATE_ONLINE)
		m_TcAutoMarginState.Restore(g_Config.m_ClPredictionMargin);

	// reset everything when not already connected (to keep gathered stuff)
	if(NewState < IClient::STATE_ONLINE)
		OnReset();

	// then change the state
	for(auto &pComponent : m_vpAll)
		pComponent->OnStateChange(NewState, OldState);
}

void CGameClient::OnShutdown()
{
	for(auto &pComponent : m_vpAll)
		pComponent->OnShutdown();

	m_LocalServer.KillServer();
}

void CGameClient::OnEnterGame()
{
}

void CGameClient::OnGameOver()
{
	if(Client()->State() != IClient::STATE_DEMOPLAYBACK && g_Config.m_ClEditor == 0)
		Client()->AutoScreenshot_Start();
}

void CGameClient::OnStartGame()
{
	if(Client()->State() != IClient::STATE_DEMOPLAYBACK && !g_Config.m_ClAutoDemoOnConnect)
		Client()->DemoRecorder_HandleAutoStart();
	m_Statboard.OnReset();
}

void CGameClient::OnStartRound()
{
	// In GamePaused or GameOver state RoundStartTick is updated on each tick
	// hence no need to reset stats until player leaves GameOver
	// and it would be a mistake to reset stats after or during the pause
	m_Statboard.OnReset();

	// Restart automatic race demo recording
	m_RaceDemo.OnReset();
}

void CGameClient::OnFlagGrab(int TeamId)
{
	if(TeamId == TEAM_RED)
		m_aStats[m_Snap.m_pGameDataObj->m_FlagCarrierRed].m_FlagGrabs++;
	else
		m_aStats[m_Snap.m_pGameDataObj->m_FlagCarrierBlue].m_FlagGrabs++;
}

void CGameClient::OnWindowResize()
{
	for(auto &pComponent : m_vpAll)
		pComponent->OnWindowResize();

	Ui()->OnWindowResize();
}

void CGameClient::OnLanguageChange()
{
	// The actual language change is delayed because it
	// might require clearing the text render font atlas,
	// which would invalidate text that is currently drawn.
	m_LanguageChanged = true;
}

void CGameClient::HandleLanguageChanged()
{
	if(!m_LanguageChanged)
		return;
	m_LanguageChanged = false;

	g_Localization.Load(g_Config.m_ClLanguagefile, Storage(), Console());

	// TClient
	char aBuf[512];
	str_format(aBuf, sizeof(aBuf), "tclient/%s", g_Config.m_ClLanguagefile);
	g_Localization.Load(aBuf, Storage(), Console(), false);

	TextRender()->SetFontLanguageVariant(g_Config.m_ClLanguagefile);

	// Clear all text containers
	Client()->OnWindowResize();
}

void CGameClient::RenderShutdownMessage()
{
	const char *pMessage = nullptr;
	if(Client()->State() == IClient::STATE_QUITTING)
		pMessage = Localize("Quitting. Please wait…");
	else if(Client()->State() == IClient::STATE_RESTARTING)
		pMessage = Localize("Restarting. Please wait…");
	else
		dbg_assert_failed("Invalid client state for quitting message");

	// This function only gets called after the render loop has already terminated, so we have to call Swap manually.
	Graphics()->Clear(0.0f, 0.0f, 0.0f);
	Ui()->MapScreen();
	TextRender()->TextColor(TextRender()->DefaultTextColor());
	Ui()->DoLabel(Ui()->Screen(), pMessage, 16.0f, TEXTALIGN_MC);
	Graphics()->Swap();
	Graphics()->Clear(0.0f, 0.0f, 0.0f);
}

void CGameClient::ProcessDemoSnapshot(CSnapshot *pSnap)
{
	for(int Index = 0; Index < pSnap->NumItems(); Index++)
	{
		const CSnapshotItem *pItem = pSnap->GetItem(Index);
		int ItemType = pSnap->GetItemType(Index);

		if(ItemType == NETOBJTYPE_PROJECTILE)
		{
			// for antiping: if the projectile netobjects from the server contains extra data, this is removed and the original content restored before recording demo
			CNetObj_Projectile *pProj = (CNetObj_Projectile *)((void *)pItem->Data());
			DemoObjectRemoveExtraProjectileInfo(pProj);
		}
		else if(ItemType == NETOBJTYPE_DDNETSPECTATORINFO)
		{
			// always record local camera info as follow mode
			CNetObj_DDNetSpectatorInfo *pDDNetSpectatorInfo = (CNetObj_DDNetSpectatorInfo *)((void *)pItem->Data());
			pDDNetSpectatorInfo->m_HasCameraInfo = true;
			pDDNetSpectatorInfo->m_Zoom = (m_Camera.m_Zooming ? m_Camera.m_ZoomSmoothingTarget : m_Camera.m_Zoom) * 1000.0f;
			pDDNetSpectatorInfo->m_Deadzone = m_Camera.Deadzone();
			pDDNetSpectatorInfo->m_FollowFactor = m_Camera.FollowFactor();
		}
	}
}

void CGameClient::OnRconType(bool UsernameReq)
{
	m_GameConsole.RequireUsername(UsernameReq);
}

void CGameClient::OnRconLine(const char *pLine)
{
	m_GameConsole.PrintLine(CGameConsole::CONSOLETYPE_REMOTE, pLine);
}

void CGameClient::ProcessEvents()
{
	if(m_SuppressEvents)
		return;

	int SnapType = IClient::SNAP_CURRENT;
	int Num = Client()->SnapNumItems(SnapType);
	for(int Index = 0; Index < Num; Index++)
	{
		const IClient::CSnapItem Item = Client()->SnapGetItem(SnapType, Index);

		// TODO: We don't have enough info about us, others, to know a correct alpha or volume value.
		const float Alpha = 1.0f;
		const float Volume = 1.0f;

		if(Item.m_Type == NETEVENTTYPE_DAMAGEIND)
		{
			const CNetEvent_DamageInd *pEvent = (const CNetEvent_DamageInd *)Item.m_pData;

			vec2 DamageIndPos = vec2(pEvent->m_X, pEvent->m_Y);
			if(!m_PredictedWorld.CheckPredictedEventHandled(CGameWorld::CPredictedEvent(Item.m_Type, DamageIndPos, -1, Client()->GameTick(g_Config.m_ClDummy), pEvent->m_Angle)))
			{
				m_Effects.DamageIndicator(vec2(pEvent->m_X, pEvent->m_Y), direction(pEvent->m_Angle / 256.0f), Alpha);
			}
		}
		else if(Item.m_Type == NETEVENTTYPE_EXPLOSION)
		{
			const CNetEvent_Explosion *pEvent = (const CNetEvent_Explosion *)Item.m_pData;

			vec2 ExplosionPos = vec2(pEvent->m_X, pEvent->m_Y);
			if(!m_PredictedWorld.CheckPredictedEventHandled(CGameWorld::CPredictedEvent(Item.m_Type, ExplosionPos, -1, Client()->GameTick(g_Config.m_ClDummy))))
			{
				// TClient 特效裁剪：服务器爆炸事件不带归属，走 others 开关
				if(!g_Config.m_TcDisableOthersExplosion)
					m_Effects.Explosion(ExplosionPos, Alpha);
			}
		}
		else if(Item.m_Type == NETEVENTTYPE_HAMMERHIT)
		{
			const CNetEvent_HammerHit *pEvent = (const CNetEvent_HammerHit *)Item.m_pData;

			vec2 HammerHitPos = vec2(pEvent->m_X, pEvent->m_Y);
			if(!m_PredictedWorld.CheckPredictedEventHandled(CGameWorld::CPredictedEvent(Item.m_Type, HammerHitPos, -1, Client()->GameTick(g_Config.m_ClDummy))))
			{
				// TClient 特效裁剪：服务器锤击事件不带归属，走 others 开关
				if(!g_Config.m_TcDisableOthersHammerHit)
					m_Effects.HammerHit(HammerHitPos, Alpha, Volume);
			}
		}
		else if(Item.m_Type == NETEVENTTYPE_BIRTHDAY)
		{
			const CNetEvent_Birthday *pEvent = (const CNetEvent_Birthday *)Item.m_pData;
			m_Effects.Confetti(vec2(pEvent->m_X, pEvent->m_Y), Alpha);
		}
		else if(Item.m_Type == NETEVENTTYPE_FINISH)
		{
			const CNetEvent_Finish *pEvent = (const CNetEvent_Finish *)Item.m_pData;
			m_Effects.Confetti(vec2(pEvent->m_X, pEvent->m_Y), Alpha);
		}
		else if(Item.m_Type == NETEVENTTYPE_SPAWN)
		{
			const CNetEvent_Spawn *pEvent = (const CNetEvent_Spawn *)Item.m_pData;
			// TClient 特效裁剪：出生事件不带归属，走 others 开关（开 own 出生特效也会被关）
			if(!g_Config.m_TcDisableOthersSpawnEffect)
				m_Effects.PlayerSpawn(vec2(pEvent->m_X, pEvent->m_Y), Alpha, Volume);
		}
		else if(Item.m_Type == NETEVENTTYPE_DEATH)
		{
			const CNetEvent_Death *pEvent = (const CNetEvent_Death *)Item.m_pData;
			// TClient 特效裁剪：死亡事件带 ClientId，可以精确区分自己(含 dummy)/他人
			const bool IsLocalDeath = pEvent->m_ClientId == m_Snap.m_LocalClientId ||
				(Client()->DummyConnected() && pEvent->m_ClientId == m_aLocalIds[!g_Config.m_ClDummy]);
			if(IsLocalDeath ? !g_Config.m_TcDisableLocalDeathEffect : !g_Config.m_TcDisableOthersDeathEffect)
				m_Effects.PlayerDeath(vec2(pEvent->m_X, pEvent->m_Y), pEvent->m_ClientId, Alpha);
		}
		else if(Item.m_Type == NETEVENTTYPE_SOUNDWORLD)
		{
			const CNetEvent_SoundWorld *pEvent = (const CNetEvent_SoundWorld *)Item.m_pData;
			if(!Config()->m_SndGame)
				continue;

			if(m_GameInfo.m_RaceSounds && ((pEvent->m_SoundId == SOUND_GUN_FIRE && !g_Config.m_SndGun) || (pEvent->m_SoundId == SOUND_PLAYER_PAIN_LONG && !g_Config.m_SndLongPain)))
				continue;

			vec2 SoundPos = vec2(pEvent->m_X, pEvent->m_Y);
			if(!m_PredictedWorld.CheckPredictedEventHandled(CGameWorld::CPredictedEvent(Item.m_Type, SoundPos, -1, Client()->GameTick(g_Config.m_ClDummy), pEvent->m_SoundId)))
			{
				m_Sounds.PlayAt(CSounds::CHN_WORLD, pEvent->m_SoundId, 1.0f, SoundPos);
			}
		}
		else if(Item.m_Type == NETEVENTTYPE_MAPSOUNDWORLD)
		{
			CNetEvent_MapSoundWorld *pEvent = (CNetEvent_MapSoundWorld *)Item.m_pData;
			m_MapSounds.PlayAt(CSounds::CHN_WORLD, pEvent->m_SoundId, vec2(pEvent->m_X, pEvent->m_Y));
		}
	}
}

static CGameInfo GetGameInfo(const CNetObj_GameInfoEx *pInfoEx, int InfoExSize, const CServerInfo *pFallbackServerInfo)
{
	int Version = -1;
	if(InfoExSize >= 12)
	{
		Version = pInfoEx->m_Version;
	}
	else if(InfoExSize >= 8)
	{
		Version = std::min(pInfoEx->m_Version, 4);
	}
	else if(InfoExSize >= 4)
	{
		Version = 0;
	}
	int Flags = 0;
	if(Version >= 0)
	{
		Flags = pInfoEx->m_Flags;
	}
	int Flags2 = 0;
	if(Version >= 5)
	{
		Flags2 = pInfoEx->m_Flags2;
	}
	bool Race;
	bool FastCap;
	bool FNG;
	bool DDRace;
	bool DDNet;
	bool BlockWorlds;
	bool City;
	bool Vanilla;
	bool Plus;
	bool FDDrace;
	if(Version < 1)
	{
		// The game type is intentionally only available inside this
		// `if`. Game type sniffing should be avoided and ideally not
		// extended. Mods should set the relevant game flags instead.
		const char *pGameType = pFallbackServerInfo->m_aGameType;
		Race = str_find_nocase(pGameType, "race") || str_find_nocase(pGameType, "fastcap");
		FastCap = str_find_nocase(pGameType, "fastcap");
		FNG = str_find_nocase(pGameType, "fng");
		DDRace = str_find_nocase(pGameType, "ddrace") || str_find_nocase(pGameType, "mkrace");
		DDNet = str_find_nocase(pGameType, "ddracenet") || str_find_nocase(pGameType, "ddnet");
		BlockWorlds = str_startswith(pGameType, "bw  ") || str_comp_nocase(pGameType, "bw") == 0;
		City = str_find_nocase(pGameType, "city");
		Vanilla = str_comp(pGameType, "DM") == 0 || str_comp(pGameType, "TDM") == 0 || str_comp(pGameType, "CTF") == 0;
		Plus = str_find(pGameType, "+");
		FDDrace = false;
	}
	else
	{
		Race = Flags & GAMEINFOFLAG_GAMETYPE_RACE;
		FastCap = Flags & GAMEINFOFLAG_GAMETYPE_FASTCAP;
		FNG = Flags & GAMEINFOFLAG_GAMETYPE_FNG;
		DDRace = Flags & GAMEINFOFLAG_GAMETYPE_DDRACE;
		DDNet = Flags & GAMEINFOFLAG_GAMETYPE_DDNET;
		BlockWorlds = Flags & GAMEINFOFLAG_GAMETYPE_BLOCK_WORLDS;
		Vanilla = Flags & GAMEINFOFLAG_GAMETYPE_VANILLA;
		Plus = Flags & GAMEINFOFLAG_GAMETYPE_PLUS;
		City = Version >= 5 && Flags2 & GAMEINFOFLAG2_GAMETYPE_CITY;
		FDDrace = Version >= 6 && Flags2 & GAMEINFOFLAG2_GAMETYPE_FDDRACE;

		// Ensure invariants upheld by the server info parsing business.
		DDRace = DDRace || DDNet || FDDrace;
		Race = Race || FastCap || DDRace;
	}

	CGameInfo Info;
	Info.m_FlagStartsRace = FastCap;
	Info.m_TimeScore = Race;
	Info.m_UnlimitedAmmo = Race;
	Info.m_DDRaceRecordMessage = DDRace && !DDNet;
	Info.m_RaceRecordMessage = DDNet || (Race && !DDRace);
	Info.m_RaceSounds = DDRace || FNG || BlockWorlds;
	Info.m_AllowEyeWheel = DDRace || BlockWorlds || City || Plus;
	Info.m_AllowHookColl = DDRace;
	Info.m_AllowZoom = Race || BlockWorlds || City;
	Info.m_BugDDRaceGhost = DDRace;
	Info.m_BugDDRaceInput = DDRace;
	Info.m_BugFNGLaserRange = FNG;
	Info.m_BugVanillaBounce = Vanilla;
	Info.m_PredictFNG = FNG;
	Info.m_PredictDDRace = DDRace;
	Info.m_PredictDDRaceTiles = DDRace && !BlockWorlds;
	Info.m_PredictVanilla = Vanilla || FastCap;
	Info.m_EntitiesDDNet = DDNet;
	Info.m_EntitiesDDRace = DDRace;
	Info.m_EntitiesRace = Race;
	Info.m_EntitiesFNG = FNG;
	Info.m_EntitiesVanilla = Vanilla;
	Info.m_EntitiesBW = BlockWorlds;
	Info.m_Race = Race;
	Info.m_Pvp = !Race;
	Info.m_DontMaskEntities = !DDNet;
	Info.m_AllowXSkins = false;
	Info.m_EntitiesFDDrace = FDDrace;
	Info.m_HudHealthArmor = true;
	Info.m_HudAmmo = true;
	Info.m_HudDDRace = false;
	Info.m_NoWeakHookAndBounce = false;
	Info.m_NoSkinChangeForFrozen = false;
	Info.m_DDRaceTeam = false;
	Info.m_PredictEvents = Vanilla;
	Info.m_MinTeamSize = 0;
	Info.m_MaxTeamSize = 0;
	Info.m_NumDDRaceTeams = 65; // `TEAM_SUPER + 1`, fallback for ddrace64 servers
	Info.m_OldLaser = false;

	if(Version >= 0)
	{
		Info.m_TimeScore = Flags & GAMEINFOFLAG_TIMESCORE;
	}
	if(Version >= 2)
	{
		Info.m_FlagStartsRace = Flags & GAMEINFOFLAG_FLAG_STARTS_RACE;
		Info.m_UnlimitedAmmo = Flags & GAMEINFOFLAG_UNLIMITED_AMMO;
		Info.m_DDRaceRecordMessage = Flags & GAMEINFOFLAG_DDRACE_RECORD_MESSAGE;
		Info.m_RaceRecordMessage = Flags & GAMEINFOFLAG_RACE_RECORD_MESSAGE;
		Info.m_AllowEyeWheel = Flags & GAMEINFOFLAG_ALLOW_EYE_WHEEL;
		Info.m_AllowHookColl = Flags & GAMEINFOFLAG_ALLOW_HOOK_COLL;
		Info.m_AllowZoom = Flags & GAMEINFOFLAG_ALLOW_ZOOM;
		Info.m_BugDDRaceGhost = Flags & GAMEINFOFLAG_BUG_DDRACE_GHOST;
		Info.m_BugDDRaceInput = Flags & GAMEINFOFLAG_BUG_DDRACE_INPUT;
		Info.m_BugFNGLaserRange = Flags & GAMEINFOFLAG_BUG_FNG_LASER_RANGE;
		Info.m_BugVanillaBounce = Flags & GAMEINFOFLAG_BUG_VANILLA_BOUNCE;
		Info.m_PredictFNG = Flags & GAMEINFOFLAG_PREDICT_FNG;
		Info.m_PredictDDRace = Flags & GAMEINFOFLAG_PREDICT_DDRACE;
		Info.m_PredictDDRaceTiles = Flags & GAMEINFOFLAG_PREDICT_DDRACE_TILES;
		Info.m_PredictVanilla = Flags & GAMEINFOFLAG_PREDICT_VANILLA;
		Info.m_EntitiesDDNet = Flags & GAMEINFOFLAG_ENTITIES_DDNET;
		Info.m_EntitiesDDRace = Flags & GAMEINFOFLAG_ENTITIES_DDRACE;
		Info.m_EntitiesRace = Flags & GAMEINFOFLAG_ENTITIES_RACE;
		Info.m_EntitiesFNG = Flags & GAMEINFOFLAG_ENTITIES_FNG;
		Info.m_EntitiesVanilla = Flags & GAMEINFOFLAG_ENTITIES_VANILLA;
	}
	if(Version >= 3)
	{
		Info.m_Race = Flags & GAMEINFOFLAG_RACE;
		Info.m_DontMaskEntities = Flags & GAMEINFOFLAG_DONT_MASK_ENTITIES;
	}
	if(Version >= 4)
	{
		Info.m_EntitiesBW = Flags & GAMEINFOFLAG_ENTITIES_BW;
	}
	if(Version >= 5)
	{
		Info.m_AllowXSkins = Flags2 & GAMEINFOFLAG2_ALLOW_X_SKINS;
	}
	if(Version >= 6)
	{
		Info.m_EntitiesFDDrace = Flags2 & GAMEINFOFLAG2_ENTITIES_FDDRACE;
	}
	if(Version >= 7)
	{
		Info.m_HudHealthArmor = Flags2 & GAMEINFOFLAG2_HUD_HEALTH_ARMOR;
		Info.m_HudAmmo = Flags2 & GAMEINFOFLAG2_HUD_AMMO;
		Info.m_HudDDRace = Flags2 & GAMEINFOFLAG2_HUD_DDRACE;
	}
	if(Version >= 8)
	{
		Info.m_NoWeakHookAndBounce = Flags2 & GAMEINFOFLAG2_NO_WEAK_HOOK;
	}
	if(Version >= 9)
	{
		Info.m_NoSkinChangeForFrozen = Flags2 & GAMEINFOFLAG2_NO_SKIN_CHANGE_FOR_FROZEN;
	}
	if(Version >= 10)
	{
		Info.m_DDRaceTeam = Flags2 & GAMEINFOFLAG2_DDRACE_TEAM;
	}
	if(Version >= 11)
	{
		Info.m_PredictEvents = Flags2 & GAMEINFOFLAG2_PREDICT_EVENTS;
	}
	if(Version >= 12)
	{
		Info.m_MinTeamSize = pInfoEx->m_MinTeamSize;
		Info.m_MaxTeamSize = pInfoEx->m_MaxTeamSize;
		Info.m_NumDDRaceTeams = pInfoEx->m_NumDDRaceTeams;
		Info.m_OldLaser = Flags2 & GAMEINFOFLAG2_OLD_LASER;
	}

	// TClient
	str_copy(Info.m_aGameType, pFallbackServerInfo->m_aGameType);

	return Info;
}

void CGameClient::InvalidateSnapshot()
{
	// clear all pointers
	mem_zero(&m_Snap, sizeof(m_Snap));
	m_Snap.m_SpecInfo.m_Zoom = 1.0f;
	m_Snap.m_LocalClientId = -1;
	SnapCollectEntities();
}

void CGameClient::OnSnapshotReceived(int Conn, int Tick, const CSnapshot *pSnapshot)
{
	m_WaterHammerIndicator.OnSnapshot(Conn, Tick, pSnapshot);
}

void CGameClient::OnNewSnapshot(bool DummySwapped)
{
	m_LastSnapshotUpdatePredictionNs = 0;
	auto &&Evolve = [this](CNetObj_Character *pCharacter, int Tick) {
		CWorldCore TempWorld;
		CCharacterCore TempCore = CCharacterCore();
		CTeamsCore TempTeams = CTeamsCore();
		TempCore.Init(&TempWorld, Collision(), &TempTeams);
		TempCore.Read(pCharacter);
		TempCore.m_ActiveWeapon = pCharacter->m_Weapon;

		while(pCharacter->m_Tick < Tick)
		{
			pCharacter->m_Tick++;
			TempCore.Tick(false);
			TempCore.Move();
			TempCore.Quantize();
		}

		TempCore.Write(pCharacter);
	};

	InvalidateSnapshot();

	m_NewTick = true;

	ProcessEvents();

	if(g_Config.m_DbgStress)
	{
		if((Client()->GameTick(g_Config.m_ClDummy) % 100) == 0)
		{
			char aMessage[64];
			int MsgLen = rand() % (sizeof(aMessage) - 1);
			for(int i = 0; i < MsgLen; i++)
				aMessage[i] = (char)('a' + (rand() % ('z' - 'a')));
			aMessage[MsgLen] = 0;

			m_Chat.SendChat(rand() & 1, aMessage);
		}
	}

	const CServerInfo &ServerInfo = Client()->ServerInfo();

	bool FoundGameInfoEx = false;
	bool GotSwitchStateTeam = false;
	bool HasUnsetDDNetFinishTimes = false;
	bool HasTrueMillisecondFinishTimes = false;
	m_aSwitchStateTeam[g_Config.m_ClDummy] = -1;

	for(auto &Client : m_aClients)
	{
		Client.m_SpecCharPresent = false;
	}

	// go through all the items in the snapshot and gather the info we want
	{
		m_Snap.m_aTeamSize[TEAM_RED] = m_Snap.m_aTeamSize[TEAM_BLUE] = 0;

		int Num = Client()->SnapNumItems(IClient::SNAP_CURRENT);
		for(int i = 0; i < Num; i++)
		{
			const IClient::CSnapItem Item = Client()->SnapGetItem(IClient::SNAP_CURRENT, i);

			if(Item.m_Type == NETOBJTYPE_CLIENTINFO)
			{
				const CNetObj_ClientInfo *pInfo = (const CNetObj_ClientInfo *)Item.m_pData;
				int ClientId = Item.m_Id;
				if(ClientId < MAX_CLIENTS)
				{
					CClientData *pClient = &m_aClients[ClientId];

					if(!IntsToStr(pInfo->m_aName, std::size(pInfo->m_aName), pClient->m_aName, std::size(pClient->m_aName)))
					{
						str_copy(pClient->m_aName, "nameless tee");
					}
					IntsToStr(pInfo->m_aClan, std::size(pInfo->m_aClan), pClient->m_aClan, std::size(pClient->m_aClan));
					pClient->m_Country = pInfo->m_Country;
					if(!in_range(pClient->m_Country, CountryCode::MINIMUM, CountryCode::MAXIMUM))
					{
						pClient->m_Country = CountryCode::DEFAULT;
					}

					IntsToStr(pInfo->m_aSkin, std::size(pInfo->m_aSkin), pClient->m_aSkinName, std::size(pClient->m_aSkinName));
					if(!CSkin::IsValidName(pClient->m_aSkinName) ||
						(!m_GameInfo.m_AllowXSkins && CSkins::IsSpecialSkin(pClient->m_aSkinName)))
					{
						str_copy(pClient->m_aSkinName, "default");
					}

					pClient->m_UseCustomColor = pInfo->m_UseCustomColor;
					pClient->m_ColorBody = pInfo->m_ColorBody;
					pClient->m_ColorFeet = pInfo->m_ColorFeet;
					// TClient: ddnet-custom-clients 皮肤颜色法——检测 alpha 字节对并剥掉
					m_ClientBadge.DetectAndStrip(ClientId, pClient->m_ColorBody, pClient->m_ColorFeet);
				}
			}
			else if(Item.m_Type == NETOBJTYPE_PLAYERINFO)
			{
				const CNetObj_PlayerInfo *pInfo = (const CNetObj_PlayerInfo *)Item.m_pData;

				if(pInfo->m_ClientId < MAX_CLIENTS && pInfo->m_ClientId == Item.m_Id)
				{
					m_aClients[pInfo->m_ClientId].m_Team = pInfo->m_Team;
					m_aClients[pInfo->m_ClientId].m_Active = true;
					m_Snap.m_apPlayerInfos[pInfo->m_ClientId] = pInfo;
					m_Snap.m_apPrevPlayerInfos[pInfo->m_ClientId] = static_cast<const CNetObj_PlayerInfo *>(Client()->SnapFindItem(IClient::SNAP_PREV, Item.m_Type, pInfo->m_ClientId));
					m_Snap.m_NumPlayers++;

					if(pInfo->m_Local)
					{
						m_Snap.m_LocalClientId = pInfo->m_ClientId;
						m_Snap.m_pLocalInfo = pInfo;

						if(pInfo->m_Team == TEAM_SPECTATORS)
						{
							m_Snap.m_SpecInfo.m_Active = true;
						}
					}

					m_Snap.m_HighestClientId = std::max(m_Snap.m_HighestClientId, pInfo->m_ClientId);

					// calculate team-balance
					if(pInfo->m_Team != TEAM_SPECTATORS)
					{
						m_Snap.m_aTeamSize[pInfo->m_Team]++;
						if(!m_aStats[pInfo->m_ClientId].IsActive())
							m_aStats[pInfo->m_ClientId].JoinGame(Client()->GameTick(g_Config.m_ClDummy));
					}
					else if(m_aStats[pInfo->m_ClientId].IsActive())
					{
						m_aStats[pInfo->m_ClientId].JoinSpec(Client()->GameTick(g_Config.m_ClDummy));
					}
				}
			}
			else if(Item.m_Type == NETOBJTYPE_DDNETPLAYER)
			{
				m_ReceivedDDNetPlayer = true;
				const CNetObj_DDNetPlayer *pInfo = (const CNetObj_DDNetPlayer *)Item.m_pData;
				if(Item.m_Id < MAX_CLIENTS)
				{
					m_aClients[Item.m_Id].m_AuthLevel = pInfo->m_AuthLevel;
					m_aClients[Item.m_Id].m_Afk = pInfo->m_Flags & EXPLAYERFLAG_AFK;
					m_aClients[Item.m_Id].m_Paused = pInfo->m_Flags & EXPLAYERFLAG_PAUSED;
					m_aClients[Item.m_Id].m_Spec = pInfo->m_Flags & EXPLAYERFLAG_SPEC;
					m_aClients[Item.m_Id].m_FinishTimeSeconds = pInfo->m_FinishTimeSeconds;
					m_aClients[Item.m_Id].m_FinishTimeMillis = pInfo->m_FinishTimeMillis;

					if(m_aClients[Item.m_Id].m_FinishTimeSeconds == FinishTime::UNSET)
						HasUnsetDDNetFinishTimes = true;
					else if(m_aClients[Item.m_Id].m_FinishTimeMillis % 10 != 0)
						HasTrueMillisecondFinishTimes = true;

					if(Item.m_Id == m_Snap.m_LocalClientId && (m_aClients[Item.m_Id].m_Paused || m_aClients[Item.m_Id].m_Spec))
					{
						m_Snap.m_SpecInfo.m_Active = true;
					}
				}
			}
			else if(Item.m_Type == NETOBJTYPE_CHARACTER)
			{
				if(Item.m_Id < MAX_CLIENTS)
				{
					const void *pOld = Client()->SnapFindItem(IClient::SNAP_PREV, NETOBJTYPE_CHARACTER, Item.m_Id);
					m_Snap.m_aCharacters[Item.m_Id].m_Cur = *((const CNetObj_Character *)Item.m_pData);
					if(pOld)
					{
						m_Snap.m_aCharacters[Item.m_Id].m_Active = true;
						m_Snap.m_aCharacters[Item.m_Id].m_Prev = *((const CNetObj_Character *)pOld);

						// limit evolving to 3 seconds
						bool EvolvePrev = Client()->PrevGameTick(g_Config.m_ClDummy) - m_Snap.m_aCharacters[Item.m_Id].m_Prev.m_Tick <= 3 * Client()->GameTickSpeed();
						bool EvolveCur = Client()->GameTick(g_Config.m_ClDummy) - m_Snap.m_aCharacters[Item.m_Id].m_Cur.m_Tick <= 3 * Client()->GameTickSpeed();

						// reuse the result from the previous evolve if the snapped character didn't change since the previous snapshot
						if(EvolveCur && m_aClients[Item.m_Id].m_Evolved.m_Tick == Client()->PrevGameTick(g_Config.m_ClDummy))
						{
							if(mem_comp(&m_Snap.m_aCharacters[Item.m_Id].m_Prev, &m_aClients[Item.m_Id].m_Snapped, sizeof(CNetObj_Character)) == 0)
								m_Snap.m_aCharacters[Item.m_Id].m_Prev = m_aClients[Item.m_Id].m_Evolved;
							if(mem_comp(&m_Snap.m_aCharacters[Item.m_Id].m_Cur, &m_aClients[Item.m_Id].m_Snapped, sizeof(CNetObj_Character)) == 0)
								m_Snap.m_aCharacters[Item.m_Id].m_Cur = m_aClients[Item.m_Id].m_Evolved;
						}

						if(EvolvePrev && m_Snap.m_aCharacters[Item.m_Id].m_Prev.m_Tick)
							Evolve(&m_Snap.m_aCharacters[Item.m_Id].m_Prev, Client()->PrevGameTick(g_Config.m_ClDummy));
						if(EvolveCur && m_Snap.m_aCharacters[Item.m_Id].m_Cur.m_Tick)
							Evolve(&m_Snap.m_aCharacters[Item.m_Id].m_Cur, Client()->GameTick(g_Config.m_ClDummy));

						m_aClients[Item.m_Id].m_Snapped = *((const CNetObj_Character *)Item.m_pData);
						m_aClients[Item.m_Id].m_Evolved = m_Snap.m_aCharacters[Item.m_Id].m_Cur;
					}
					else
					{
						m_aClients[Item.m_Id].m_Evolved.m_Tick = -1;
					}
				}
			}
			else if(Item.m_Type == NETOBJTYPE_DDNETCHARACTER)
			{
				const CNetObj_DDNetCharacter *pCharacterData = (const CNetObj_DDNetCharacter *)Item.m_pData;

				if(Item.m_Id < MAX_CLIENTS)
				{
					m_Snap.m_aCharacters[Item.m_Id].m_ExtendedData = *pCharacterData;
					m_Snap.m_aCharacters[Item.m_Id].m_pPrevExtendedData = (const CNetObj_DDNetCharacter *)Client()->SnapFindItem(IClient::SNAP_PREV, NETOBJTYPE_DDNETCHARACTER, Item.m_Id);
					m_Snap.m_aCharacters[Item.m_Id].m_HasExtendedData = true;
					m_Snap.m_aCharacters[Item.m_Id].m_HasExtendedDisplayInfo = false;
					if(pCharacterData->m_JumpedTotal != -1)
					{
						m_Snap.m_aCharacters[Item.m_Id].m_HasExtendedDisplayInfo = true;
					}
					CClientData *pClient = &m_aClients[Item.m_Id];
					// Collision
					pClient->m_Solo = pCharacterData->m_Flags & CHARACTERFLAG_SOLO;
					pClient->m_Jetpack = pCharacterData->m_Flags & CHARACTERFLAG_JETPACK;
					pClient->m_CollisionDisabled = pCharacterData->m_Flags & CHARACTERFLAG_COLLISION_DISABLED;
					pClient->m_HammerHitDisabled = pCharacterData->m_Flags & CHARACTERFLAG_HAMMER_HIT_DISABLED;
					pClient->m_GrenadeHitDisabled = pCharacterData->m_Flags & CHARACTERFLAG_GRENADE_HIT_DISABLED;
					pClient->m_LaserHitDisabled = pCharacterData->m_Flags & CHARACTERFLAG_LASER_HIT_DISABLED;
					pClient->m_ShotgunHitDisabled = pCharacterData->m_Flags & CHARACTERFLAG_SHOTGUN_HIT_DISABLED;
					pClient->m_HookHitDisabled = pCharacterData->m_Flags & CHARACTERFLAG_HOOK_HIT_DISABLED;
					pClient->m_Super = pCharacterData->m_Flags & CHARACTERFLAG_SUPER;
					pClient->m_Invincible = pCharacterData->m_Flags & CHARACTERFLAG_INVINCIBLE;

					// Endless
					pClient->m_EndlessHook = pCharacterData->m_Flags & CHARACTERFLAG_ENDLESS_HOOK;
					pClient->m_EndlessJump = pCharacterData->m_Flags & CHARACTERFLAG_ENDLESS_JUMP;

					// Freeze
					pClient->m_FreezeEnd = pCharacterData->m_FreezeEnd;
					pClient->m_DeepFrozen = pCharacterData->m_FreezeEnd == -1;
					pClient->m_LiveFrozen = (pCharacterData->m_Flags & CHARACTERFLAG_MOVEMENTS_DISABLED) != 0;

					// Telegun
					pClient->m_HasTelegunGrenade = pCharacterData->m_Flags & CHARACTERFLAG_TELEGUN_GRENADE;
					pClient->m_HasTelegunGun = pCharacterData->m_Flags & CHARACTERFLAG_TELEGUN_GUN;
					pClient->m_HasTelegunLaser = pCharacterData->m_Flags & CHARACTERFLAG_TELEGUN_LASER;

					pClient->m_Predicted.ReadDDNet(pCharacterData);

					// TClient
					pClient->m_RegularPredicted.ReadDDNet(pCharacterData);

					m_Teams.SetSolo(Item.m_Id, pClient->m_Solo);
				}
			}
			else if(Item.m_Type == NETOBJTYPE_SPECCHAR)
			{
				const CNetObj_SpecChar *pSpecCharData = (const CNetObj_SpecChar *)Item.m_pData;

				if(Item.m_Id < MAX_CLIENTS)
				{
					CClientData *pClient = &m_aClients[Item.m_Id];
					pClient->m_SpecCharPresent = true;
					pClient->m_SpecChar.x = pSpecCharData->m_X;
					pClient->m_SpecChar.y = pSpecCharData->m_Y;
				}
			}
			else if(Item.m_Type == NETOBJTYPE_SPECTATORINFO)
			{
				m_Snap.m_pSpectatorInfo = (const CNetObj_SpectatorInfo *)Item.m_pData;
				m_Snap.m_pPrevSpectatorInfo = (const CNetObj_SpectatorInfo *)Client()->SnapFindItem(IClient::SNAP_PREV, NETOBJTYPE_SPECTATORINFO, Item.m_Id);

				// needed for 0.7 survival
				// to auto spec players when dead
				if(Client()->IsSixup())
					m_Snap.m_SpecInfo.m_Active = true;
				m_Snap.m_SpecInfo.m_SpectatorId = m_Snap.m_pSpectatorInfo->m_SpectatorId;
			}
			else if(Item.m_Type == NETOBJTYPE_DDNETSPECTATORINFO)
			{
				const CNetObj_DDNetSpectatorInfo *pDDNetSpecInfo = (const CNetObj_DDNetSpectatorInfo *)Item.m_pData;
				m_Snap.m_SpecInfo.m_HasCameraInfo = pDDNetSpecInfo->m_HasCameraInfo;
				m_Snap.m_SpecInfo.m_Zoom = pDDNetSpecInfo->m_Zoom / 1000.0f;
				m_Snap.m_SpecInfo.m_Deadzone = pDDNetSpecInfo->m_Deadzone;
				m_Snap.m_SpecInfo.m_FollowFactor = pDDNetSpecInfo->m_FollowFactor;
			}
			else if(Item.m_Type == NETOBJTYPE_SPECTATORCOUNT)
			{
				const CNetObj_SpectatorCount *pSpectatorCount = (const CNetObj_SpectatorCount *)Item.m_pData;
				if(g_Config.m_Debug)
					dbg_msg("spec-count", "id=%d spectators=%d", Item.m_Id, pSpectatorCount->m_NumSpectators);
				m_Snap.m_pSpectatorCount = pSpectatorCount;
			}
			else if(Item.m_Type == NETOBJTYPE_GAMEINFO)
			{
				m_Snap.m_pGameInfoObj = (const CNetObj_GameInfo *)Item.m_pData;
				const bool CurrentTickGameOver = (m_Snap.m_pGameInfoObj->m_GameStateFlags & GAMESTATEFLAG_GAMEOVER) != 0;
				const bool CurrentTickGamePaused = (m_Snap.m_pGameInfoObj->m_GameStateFlags & GAMESTATEFLAG_PAUSED) != 0;
				if(!m_GameOver && CurrentTickGameOver)
					OnGameOver();
				else if(m_GameOver && !CurrentTickGameOver)
					OnStartGame();
				// Handle case that a new round is started (RoundStartTick changed)
				// New round is usually started after `restart` on server
				if(m_Snap.m_pGameInfoObj->m_RoundStartTick != m_LastRoundStartTick && !(CurrentTickGameOver || CurrentTickGamePaused || m_GamePaused))
					OnStartRound();
				m_LastRoundStartTick = m_Snap.m_pGameInfoObj->m_RoundStartTick;
				m_GameOver = CurrentTickGameOver;
				m_GamePaused = CurrentTickGamePaused;
			}
			else if(Item.m_Type == NETOBJTYPE_GAMEINFOEX)
			{
				if(FoundGameInfoEx)
				{
					continue;
				}
				FoundGameInfoEx = true;
				m_GameInfo = GetGameInfo((const CNetObj_GameInfoEx *)Item.m_pData, Item.m_DataSize, &ServerInfo);
			}
			else if(Item.m_Type == NETOBJTYPE_GAMEDATA)
			{
				m_Snap.m_pGameDataObj = static_cast<const CNetObj_GameData *>(Item.m_pData);
				m_Snap.m_pPrevGameDataObj = static_cast<const CNetObj_GameData *>(Client()->SnapFindItem(IClient::SNAP_PREV, Item.m_Type, Item.m_Id));
				if(m_Snap.m_pGameDataObj->m_FlagCarrierRed == FLAG_TAKEN)
				{
					if(m_aFlagDropTick[TEAM_RED] == 0)
						m_aFlagDropTick[TEAM_RED] = Client()->GameTick(g_Config.m_ClDummy);
				}
				else
				{
					m_aFlagDropTick[TEAM_RED] = 0;
				}
				if(m_Snap.m_pGameDataObj->m_FlagCarrierBlue == FLAG_TAKEN)
				{
					if(m_aFlagDropTick[TEAM_BLUE] == 0)
						m_aFlagDropTick[TEAM_BLUE] = Client()->GameTick(g_Config.m_ClDummy);
				}
				else
				{
					m_aFlagDropTick[TEAM_BLUE] = 0;
				}
				if(m_LastFlagCarrierRed == FLAG_ATSTAND && m_Snap.m_pGameDataObj->m_FlagCarrierRed >= 0)
					OnFlagGrab(TEAM_RED);
				else if(m_LastFlagCarrierBlue == FLAG_ATSTAND && m_Snap.m_pGameDataObj->m_FlagCarrierBlue >= 0)
					OnFlagGrab(TEAM_BLUE);

				m_LastFlagCarrierRed = m_Snap.m_pGameDataObj->m_FlagCarrierRed;
				m_LastFlagCarrierBlue = m_Snap.m_pGameDataObj->m_FlagCarrierBlue;
			}
			else if(Item.m_Type == NETOBJTYPE_FLAG)
			{
				const CNetObj_Flag *pPrevFlag = static_cast<const CNetObj_Flag *>(Client()->SnapFindItem(IClient::SNAP_PREV, Item.m_Type, Item.m_Id));
				if(pPrevFlag == nullptr)
				{
					continue;
				}
				m_Snap.m_apFlags[m_Snap.m_NumFlags] = static_cast<const CNetObj_Flag *>(Item.m_pData);
				m_Snap.m_apPrevFlags[m_Snap.m_NumFlags] = pPrevFlag;
				++m_Snap.m_NumFlags;
			}
			else if(Item.m_Type == NETOBJTYPE_SWITCHSTATE)
			{
				if(Item.m_DataSize < 36)
				{
					continue;
				}
				const CNetObj_SwitchState *pSwitchStateData = (const CNetObj_SwitchState *)Item.m_pData;
				int Team = std::clamp(Item.m_Id, (int)TEAM_FLOCK, NUM_DDRACE_TEAMS - 1);

				int HighestSwitchNumber = std::clamp(std::max(pSwitchStateData->m_HighestSwitchNumber, Collision()->m_HighestSwitchNumber), 0, 255);
				if(HighestSwitchNumber != std::max(0, (int)Switchers().size() - 1))
				{
					m_GameWorld.m_Core.InitSwitchers(HighestSwitchNumber);
					Collision()->m_HighestSwitchNumber = HighestSwitchNumber;
				}

				for(int j = 0; j < (int)Switchers().size(); j++)
				{
					Switchers()[j].m_aStatus[Team] = (pSwitchStateData->m_aStatus[j / 32] >> (j % 32)) & 1;
				}

				if(Item.m_DataSize >= 68)
				{
					// update the endtick of up to four timed switchers
					for(int j = 0; j < (int)std::size(pSwitchStateData->m_aEndTicks); j++)
					{
						int SwitchNumber = pSwitchStateData->m_aSwitchNumbers[j];
						int EndTick = pSwitchStateData->m_aEndTicks[j];
						if(EndTick > 0 && SwitchNumber >= 0 && SwitchNumber < (int)Switchers().size())
						{
							Switchers()[SwitchNumber].m_aEndTick[Team] = EndTick;
						}
					}
				}

				// update switch types
				for(auto &Switcher : Switchers())
				{
					if(Switcher.m_aStatus[Team])
						Switcher.m_aType[Team] = Switcher.m_aEndTick[Team] ? TILE_SWITCHTIMEDOPEN : TILE_SWITCHOPEN;
					else
						Switcher.m_aType[Team] = Switcher.m_aEndTick[Team] ? TILE_SWITCHTIMEDCLOSE : TILE_SWITCHCLOSE;
				}

				if(!GotSwitchStateTeam)
					m_aSwitchStateTeam[g_Config.m_ClDummy] = Team;
				else
					m_aSwitchStateTeam[g_Config.m_ClDummy] = -1;
				GotSwitchStateTeam = true;
			}
			else if(Item.m_Type == NETOBJTYPE_MAPBESTTIME)
			{
				const CNetObj_MapBestTime *pMapBestTimeData = static_cast<const CNetObj_MapBestTime *>(Item.m_pData);
				m_MapBestTimeSeconds = pMapBestTimeData->m_MapBestTimeSeconds;
				m_MapBestTimeMillis = pMapBestTimeData->m_MapBestTimeMillis;
			}
		}
	}

	if(!FoundGameInfoEx)
	{
		m_GameInfo = GetGameInfo(nullptr, 0, &ServerInfo);
	}

	// Sv_TeamsState can arrive before the first snapshot, so derive this here instead of in the message handler
	m_Teams.m_NumDDRaceTeams = m_GameInfo.m_NumDDRaceTeams;

	for(CClientData &Client : m_aClients)
	{
		Client.UpdateSkinInfo();
	}

	m_Snap.m_ServerSpecInfo = m_Snap.m_SpecInfo;
	if(m_FastPractice.IsLocalSpectating() && Client()->State() != IClient::STATE_DEMOPLAYBACK && !m_Snap.m_ServerSpecInfo.m_Active)
	{
		m_Snap.m_SpecInfo.m_Active = true;
		m_Snap.m_SpecInfo.m_SpectatorId = m_FastPractice.LocalSpectatorId();
		m_Snap.m_SpecInfo.m_UsePosition = false;
		m_Snap.m_SpecInfo.m_HasCameraInfo = false;
	}

	// setup local pointers
	if(m_Snap.m_LocalClientId >= 0)
	{
		m_aLocalIds[g_Config.m_ClDummy] = m_Snap.m_LocalClientId;

		CSnapState::CCharacterInfo *pChr = &m_Snap.m_aCharacters[m_Snap.m_LocalClientId];
		if(pChr->m_Active)
		{
			if(!m_Snap.m_SpecInfo.m_Active)
			{
				m_Snap.m_pLocalCharacter = &pChr->m_Cur;
				m_Snap.m_pLocalPrevCharacter = &pChr->m_Prev;
				m_LocalCharacterPos = vec2(m_Snap.m_pLocalCharacter->m_X, m_Snap.m_pLocalCharacter->m_Y);
			}
		}
		else if(Client()->SnapFindItem(IClient::SNAP_PREV, NETOBJTYPE_CHARACTER, m_Snap.m_LocalClientId))
		{
			// player died
			m_Controls.OnPlayerDeath();
		}
	}
	if(Client()->State() == IClient::STATE_DEMOPLAYBACK)
	{
		if(m_Snap.m_LocalClientId == -1 && m_DemoSpecId == SPEC_FOLLOW)
		{
			// TODO: can this be done in the translation layer?
			if(!Client()->IsSixup())
				m_DemoSpecId = SPEC_FREEVIEW;
		}
		if(m_DemoSpecId != SPEC_FOLLOW)
		{
			m_Snap.m_SpecInfo.m_Active = true;
			if(m_DemoSpecId > SPEC_FREEVIEW && m_Snap.m_aCharacters[m_DemoSpecId].m_Active)
				m_Snap.m_SpecInfo.m_SpectatorId = m_DemoSpecId;
			else
				m_Snap.m_SpecInfo.m_SpectatorId = SPEC_FREEVIEW;
		}
	}

	// clear out unneeded client data
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(!m_Snap.m_apPlayerInfos[i] && m_aClients[i].m_Active)
		{
			m_aClients[i].Reset();
			m_aStats[i].Reset();
		}
	}

	if(Client()->State() == IClient::STATE_ONLINE)
	{
		m_pDiscord->UpdatePlayerCount(m_Snap.m_NumPlayers);
	}

	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		// update friend state
		m_aClients[i].m_Friend = !(i == m_Snap.m_LocalClientId || !m_Snap.m_apPlayerInfos[i] || !Friends()->IsFriend(m_aClients[i].m_aName, m_aClients[i].m_aClan, true));

		// update foe state
		m_aClients[i].m_Foe = !(i == m_Snap.m_LocalClientId || !m_Snap.m_apPlayerInfos[i] || !Foes()->IsFriend(m_aClients[i].m_aName, m_aClients[i].m_aClan, true));
	}

	// check if we received all finish times
	m_ReceivedDDNetPlayerFinishTimes = m_ReceivedDDNetPlayer && !HasUnsetDDNetFinishTimes;
	m_ReceivedDDNetPlayerFinishTimesMillis = m_ReceivedDDNetPlayer && HasTrueMillisecondFinishTimes;

	// sort player infos by name
	mem_copy(m_Snap.m_apInfoByName, m_Snap.m_apPlayerInfos, sizeof(m_Snap.m_apInfoByName));
	std::stable_sort(m_Snap.m_apInfoByName, m_Snap.m_apInfoByName + MAX_CLIENTS,
		[this](const CNetObj_PlayerInfo *pPlayer1, const CNetObj_PlayerInfo *pPlayer2) -> bool {
			if(!pPlayer2)
				return static_cast<bool>(pPlayer1);
			if(!pPlayer1)
				return false;
			return str_comp_nocase(m_aClients[pPlayer1->m_ClientId].m_aName, m_aClients[pPlayer2->m_ClientId].m_aName) < 0;
		});

	bool TimeScore = m_GameInfo.m_TimeScore;
	bool Race7 = Client()->IsSixup() && m_Snap.m_pGameInfoObj && m_Snap.m_pGameInfoObj->m_GameFlags & protocol7::GAMEFLAG_RACE;

	// sort player infos by score
	mem_copy(m_Snap.m_apInfoByScore, m_Snap.m_apInfoByName, sizeof(m_Snap.m_apInfoByScore));
	auto TimeComparator = CGameClient::GetScoreComparator(TimeScore, m_ReceivedDDNetPlayerFinishTimes, Race7);
	auto SortByTimeScore = [TimeComparator, this](const CNetObj_PlayerInfo *pPlayer1, const CNetObj_PlayerInfo *pPlayer2) -> bool {
		if(!pPlayer2)
			return static_cast<bool>(pPlayer1);
		if(!pPlayer1)
			return false;
		if(m_ReceivedDDNetPlayerFinishTimes)
			return TimeComparator(m_aClients[pPlayer1->m_ClientId].m_FinishTimeSeconds, m_aClients[pPlayer2->m_ClientId].m_FinishTimeSeconds, m_aClients[pPlayer1->m_ClientId].m_FinishTimeMillis, m_aClients[pPlayer2->m_ClientId].m_FinishTimeMillis);
		return TimeComparator(pPlayer1->m_Score, pPlayer2->m_Score, 0, 0);
	};
	std::stable_sort(m_Snap.m_apInfoByScore, m_Snap.m_apInfoByScore + MAX_CLIENTS, SortByTimeScore);

	// sort player infos by DDRace Team (and score between)
	int Index = 0;
	for(int Team = TEAM_FLOCK; Team < NUM_DDRACE_TEAMS; ++Team)
	{
		for(int i = 0; i < MAX_CLIENTS && Index < MAX_CLIENTS; ++i)
		{
			if(m_Snap.m_apInfoByScore[i] && m_Teams.Team(m_Snap.m_apInfoByScore[i]->m_ClientId) == Team)
				m_Snap.m_apInfoByDDTeamScore[Index++] = m_Snap.m_apInfoByScore[i];
		}
	}

	// sort player infos by DDRace Team (and name between)
	Index = 0;
	for(int Team = TEAM_FLOCK; Team < NUM_DDRACE_TEAMS; ++Team)
	{
		for(int i = 0; i < MAX_CLIENTS && Index < MAX_CLIENTS; ++i)
		{
			if(m_Snap.m_apInfoByName[i] && m_Teams.Team(m_Snap.m_apInfoByName[i]->m_ClientId) == Team)
				m_Snap.m_apInfoByDDTeamName[Index++] = m_Snap.m_apInfoByName[i];
		}
	}

	if(ServerInfo.m_aGameType[0] != '0')
	{
		// Vanilla servers send laser_bounce_num 1, DDNet has laser_bounce_num 1000 since ~2014
		CTuningParams VanillaTuning;
		VanillaTuning.m_LaserBounceNum = 1;
		if(str_comp(ServerInfo.m_aGameType, "DM") != 0 && str_comp(ServerInfo.m_aGameType, "TDM") != 0 && str_comp(ServerInfo.m_aGameType, "CTF") != 0)
			m_ServerMode = SERVERMODE_MOD;
		else if(mem_comp(&VanillaTuning, &m_aTuning[g_Config.m_ClDummy], 33 * sizeof(CTuneParam)) == 0)
			m_ServerMode = SERVERMODE_PURE;
		else
			m_ServerMode = SERVERMODE_PUREMOD;
	}

	// add tuning to demo when new recording was started, because server tune message was already received before
	std::bitset<RECORDER_MAX> CurrentRecordings;
	for(int i = 0; i < RECORDER_MAX; i++)
	{
		if(DemoRecorder(i)->IsRecording())
		{
			CurrentRecordings.set(i);
		}
	}
	const bool HasNewRecordings = (CurrentRecordings & ~m_ActiveRecordings).any();
	m_ActiveRecordings = CurrentRecordings;
	if(HasNewRecordings)
	{
		CMsgPacker Msg(NETMSGTYPE_SV_TUNEPARAMS);
		int *pParams = (int *)&m_aTuning[g_Config.m_ClDummy];
		for(unsigned i = 0; i < sizeof(m_aTuning[0]) / sizeof(int); i++)
			Msg.AddInt(pParams[i]);
		Client()->SendMsgActive(&Msg, MSGFLAG_RECORD | MSGFLAG_NOSEND);
	}

	for(int i = 0; i < 2; i++)
	{
		if(m_aDDRaceMsgSent[i] || !m_Snap.m_pLocalInfo)
		{
			continue;
		}
		if(i == IClient::CONN_DUMMY && !Client()->DummyConnected())
		{
			continue;
		}
		CMsgPacker Msg(NETMSGTYPE_CL_ISDDNETLEGACY, false);
		Msg.AddInt(DDNetVersion());
		Client()->SendMsg(i, &Msg, MSGFLAG_VITAL);
		m_aDDRaceMsgSent[i] = true;
	}

	if(m_Snap.m_SpecInfo.m_Active && m_MultiViewActivated)
	{
		// dont show other teams while spectating in multi view
		CNetMsg_Cl_ShowOthers Msg;
		Msg.m_Show = SHOW_OTHERS_ONLY_TEAM;
		Client()->SendPackMsgActive(&Msg, MSGFLAG_VITAL);

		// update state
		m_aShowOthers[g_Config.m_ClDummy] = SHOW_OTHERS_ONLY_TEAM;
	}
	else if(m_aShowOthers[g_Config.m_ClDummy] == SHOW_OTHERS_NOT_SET || m_aShowOthers[g_Config.m_ClDummy] != g_Config.m_ClShowOthers)
	{
		{
			CNetMsg_Cl_ShowOthers Msg;
			Msg.m_Show = g_Config.m_ClShowOthers;
			Client()->SendPackMsgActive(&Msg, MSGFLAG_VITAL);
		}

		// update state
		m_aShowOthers[g_Config.m_ClDummy] = g_Config.m_ClShowOthers;
	}

	if(m_aEnableSpectatorCount[0] == -1 || m_aEnableSpectatorCount[0] != g_Config.m_ClShowhudSpectatorCount)
	{
		CNetMsg_Cl_EnableSpectatorCount Msg;
		Msg.m_Enable = g_Config.m_ClShowhudSpectatorCount;
		Client()->SendPackMsg(0, &Msg, MSGFLAG_VITAL);
		m_aEnableSpectatorCount[0] = g_Config.m_ClShowhudSpectatorCount;
	}
	if(Client()->DummyConnected() && (m_aEnableSpectatorCount[1] == -1 || m_aEnableSpectatorCount[1] != g_Config.m_ClShowhudSpectatorCount))
	{
		CNetMsg_Cl_EnableSpectatorCount Msg;
		Msg.m_Enable = g_Config.m_ClShowhudSpectatorCount;
		Client()->SendPackMsg(1, &Msg, MSGFLAG_VITAL);
		m_aEnableSpectatorCount[1] = g_Config.m_ClShowhudSpectatorCount;
	}

	if(DummySwapped)
		m_Camera.UpdateCamera();

	float ShowDistanceZoom = m_Camera.m_Zoom;
	float Zoom = m_Camera.m_Zoom;
	if(m_Camera.m_Zooming)
	{
		if(m_Camera.m_ZoomSmoothingTarget > m_Camera.m_Zoom) // Zooming out
			ShowDistanceZoom = m_Camera.m_ZoomSmoothingTarget;
		else if(m_Camera.m_ZoomSmoothingTarget < m_Camera.m_Zoom && m_LastShowDistanceZoom > 0) // Zooming in
			ShowDistanceZoom = m_LastShowDistanceZoom;

		Zoom = m_Camera.m_ZoomSmoothingTarget;
	}

	float Deadzone = m_Camera.Deadzone();
	float FollowFactor = m_Camera.FollowFactor();

	if(m_Snap.m_SpecInfo.m_Active)
	{
		// don't send camera information when spectating
		Zoom = m_LastZoom;
		Deadzone = m_LastDeadzone;
		FollowFactor = m_LastFollowFactor;
	}

	// initialize dummy vital when first connected
	if(Client()->DummyConnected() && !m_LastDummyConnected)
	{
		{
			CNetMsg_Cl_ShowDistance Msg;
			float x, y;
			Graphics()->CalcScreenParams(Graphics()->ScreenAspect(), ShowDistanceZoom, &x, &y);
			Msg.m_X = x;
			Msg.m_Y = y;
			CMsgPacker Packer(&Msg);
			Msg.Pack(&Packer);
			Client()->SendMsg(IClient::CONN_DUMMY, &Packer, MSGFLAG_VITAL);
		}
		{
			CNetMsg_Cl_CameraInfo Msg;
			Msg.m_Zoom = round_truncate(Zoom * 1000.f);
			Msg.m_Deadzone = Deadzone;
			Msg.m_FollowFactor = FollowFactor;
			CMsgPacker Packer(&Msg);
			Msg.Pack(&Packer);
			Client()->SendMsg(IClient::CONN_DUMMY, &Packer, MSGFLAG_VITAL);
		}
	}

	// send show distance
	if(ShowDistanceZoom != m_LastShowDistanceZoom || Graphics()->ScreenAspect() != m_LastScreenAspect)
	{
		CNetMsg_Cl_ShowDistance Msg;
		float x, y;
		Graphics()->CalcScreenParams(Graphics()->ScreenAspect(), ShowDistanceZoom, &x, &y);
		Msg.m_X = x;
		Msg.m_Y = y;
		Client()->ChecksumData()->m_Zoom = ShowDistanceZoom;
		CMsgPacker Packer(&Msg);
		Msg.Pack(&Packer);

		Client()->SendMsg(IClient::CONN_MAIN, &Packer, MSGFLAG_VITAL);
		if(Client()->DummyConnected() && m_LastDummyConnected)
			Client()->SendMsg(IClient::CONN_DUMMY, &Packer, MSGFLAG_VITAL);
	}

	// send camera info
	if(Zoom != m_LastZoom || Deadzone != m_LastDeadzone || FollowFactor != m_LastFollowFactor)
	{
		CNetMsg_Cl_CameraInfo Msg;
		Msg.m_Zoom = round_truncate(Zoom * 1000.f);
		Msg.m_Deadzone = Deadzone;
		Msg.m_FollowFactor = FollowFactor;
		CMsgPacker Packer(&Msg);
		Msg.Pack(&Packer);

		Client()->SendMsg(IClient::CONN_MAIN, &Packer, MSGFLAG_VITAL);
		if(Client()->DummyConnected() && m_LastDummyConnected)
			Client()->SendMsg(IClient::CONN_DUMMY, &Packer, MSGFLAG_VITAL);
	}

	m_LastShowDistanceZoom = ShowDistanceZoom;
	m_LastZoom = Zoom;
	m_LastScreenAspect = Graphics()->ScreenAspect();
	m_LastDeadzone = Deadzone;
	m_LastFollowFactor = FollowFactor;
	m_LastDummyConnected = Client()->DummyConnected();

	for(auto &pComponent : m_vpAll)
		pComponent->OnNewSnapshot();

	// notify editor when local character moved
	UpdateEditorIngameMoved();

	// detect air jump for other players
	for(int i = 0; i < MAX_CLIENTS; i++)
	{
		if(m_Snap.m_aCharacters[i].m_Active && (m_Snap.m_aCharacters[i].m_Cur.m_Jumped & 2) && !(m_Snap.m_aCharacters[i].m_Prev.m_Jumped & 2))
		{
			bool IsDummy = Client()->DummyConnected() && i == m_aLocalIds[!g_Config.m_ClDummy];
			bool IsLocalPlayer = i == m_Snap.m_LocalClientId;

			if(!Predict() || (!IsLocalPlayer && !AntiPingPlayers()) || (!IsLocalPlayer && !IsDummy))
			{
				vec2 Pos = mix(vec2(m_Snap.m_aCharacters[i].m_Prev.m_X, m_Snap.m_aCharacters[i].m_Prev.m_Y),
					vec2(m_Snap.m_aCharacters[i].m_Cur.m_X, m_Snap.m_aCharacters[i].m_Cur.m_Y),
					Client()->IntraGameTick(g_Config.m_ClDummy));
				float Alpha = 1.0f;
				if(IsOtherTeam(i))
					Alpha = g_Config.m_ClShowOthersAlpha / 100.0f;
				const float Volume = 1.0f; // TODO snd_game_volume_others

				// TClient 特效裁剪：快照探测的空中跳跃，按本地(含 dummy)/他人分流
				if((IsLocalPlayer || IsDummy) ? !g_Config.m_TcDisableLocalAirJump : !g_Config.m_TcDisableOthersAirJump)
				{
					const bool Grounded = Collision()->IsOnGround(vec2(m_Snap.m_aCharacters[i].m_Prev.m_X, m_Snap.m_aCharacters[i].m_Prev.m_Y), CCharacterCore::PhysicalSize());
					if(!Grounded)
					{
						m_Effects.AirJump(Pos, Alpha, Volume);
					}
				}
			}
		}
	}

	if(g_Config.m_ClFreezeStars && !m_SuppressEvents)
	{
		for(auto &Character : m_Snap.m_aCharacters)
		{
			if(Character.m_Active && Character.m_HasExtendedData && Character.m_pPrevExtendedData)
			{
				int FreezeTimeNow = Character.m_ExtendedData.m_FreezeEnd - Client()->GameTick(g_Config.m_ClDummy);
				int FreezeTimePrev = Character.m_pPrevExtendedData->m_FreezeEnd - Client()->PrevGameTick(g_Config.m_ClDummy);
				vec2 Pos = vec2(Character.m_Cur.m_X, Character.m_Cur.m_Y);
				int StarsNow = (FreezeTimeNow + 1) / Client()->GameTickSpeed();
				int StarsPrev = (FreezeTimePrev + 1) / Client()->GameTickSpeed();
				if(StarsNow < StarsPrev || (StarsPrev == 0 && StarsNow > 0))
				{
					int Amount = StarsNow + 1;
					float Mid = 3 * pi / 2;
					float Min = Mid - pi / 3;
					float Max = Mid + pi / 3;
					for(int j = 0; j < Amount; j++)
					{
						float Angle = mix(Min, Max, (j + 1) / (float)(Amount + 2));
						m_Effects.DamageIndicator(Pos, direction(Angle), 1.0f);
					}
				}
			}
		}
	}

	// Record m_LastRaceTick for g_Config.m_ClConfirmDisconnect/QuitTime
	if(m_GameInfo.m_Race &&
		Client()->State() == IClient::STATE_ONLINE &&
		m_Snap.m_pGameInfoObj &&
		!m_Snap.m_SpecInfo.m_Active &&
		m_Snap.m_pLocalCharacter &&
		m_Snap.m_pLocalPrevCharacter)
	{
		const bool RaceFlag = m_Snap.m_pGameInfoObj->m_GameStateFlags & GAMESTATEFLAG_RACETIME;
		m_LastRaceTick = RaceFlag ? -m_Snap.m_pGameInfoObj->m_WarmupTimer : -1;
	}

	SnapCollectEntities(); // creates a collection that associates EntityEx snap items with the entities they belong to

	UpdateLocalTuning();
	// TClient: 自动余量/NovaPilot jitter 的本地延迟样本采集（每快照一次，m_pLocalInfo 已填充）。
	TcAutoMarginCollectSample();
	// 同轮可能连续应用多张快照，不能遗漏中间的死亡、暂停或数据缺失。
	TcTaterPlusUpdateDiagState();
	m_IsDummySwapping = 0;
	if(Client()->State() != IClient::STATE_DEMOPLAYBACK)
	{
		const bool SnapshotTimingEnabled = g_Config.m_TcSnapshotTimingDiag != 0;
		const int64_t StartNs = SnapshotTimingEnabled ? time_get_nanoseconds().count() : 0;
		UpdatePrediction();
		if(SnapshotTimingEnabled)
			m_LastSnapshotUpdatePredictionNs = time_get_nanoseconds().count() - StartNs;
	}
}

std::function<bool(int, int, int, int)> CGameClient::GetScoreComparator(bool TimeScore, bool ReceivedMillisecondFinishTimes, bool Race7)
{
	// 0.7 race score
	if(Race7)
	{
		auto CompareTimeMillis07 = [](int TimeMillis1, int TimeMillis2, int, int) {
			TimeMillis1 = TimeMillis1 == protocol7::FinishTime::NOT_FINISHED ? std::numeric_limits<int>::max() : TimeMillis1;
			TimeMillis2 = TimeMillis2 == protocol7::FinishTime::NOT_FINISHED ? std::numeric_limits<int>::max() : TimeMillis2;
			return TimeMillis1 < TimeMillis2;
		};
		return CompareTimeMillis07;
	}

	// normal scores (like points), biggest score is highest in scoreboard
	if(!TimeScore)
	{
		auto CompareScore = [](int Score1, int Score2, int, int) {
			return Score1 > Score2;
		};
		return CompareScore;
	}

	// 'classical' times, times are send negative, so biggest value has shortest time
	if(!ReceivedMillisecondFinishTimes)
	{
		auto CompareTimeScore = [](int TimeScore1, int TimeScore2, int, int) {
			TimeScore1 = TimeScore1 == FinishTime::NOT_FINISHED_TIMESCORE ? std::numeric_limits<int>::min() : TimeScore1;
			TimeScore2 = TimeScore2 == FinishTime::NOT_FINISHED_TIMESCORE ? std::numeric_limits<int>::min() : TimeScore2;
			return TimeScore1 > TimeScore2;
		};
		return CompareTimeScore;
	}

	// long precise times, smallest value first, subsorting by milliseconds
	auto CompareTimeMillis = [](int TimeSeconds1, int TimeSeconds2, int TimeMillis1, int TimeMillis2) {
		TimeSeconds1 = TimeSeconds1 == FinishTime::NOT_FINISHED_MILLIS ? std::numeric_limits<int>::max() : TimeSeconds1;
		TimeSeconds2 = TimeSeconds2 == FinishTime::NOT_FINISHED_MILLIS ? std::numeric_limits<int>::max() : TimeSeconds2;
		if(TimeSeconds1 == TimeSeconds2)
			return TimeMillis1 < TimeMillis2;
		return TimeSeconds1 < TimeSeconds2;
	};
	return CompareTimeMillis;
}

void CGameClient::UpdateEditorIngameMoved()
{
	const bool LocalCharacterMoved = m_Snap.m_pLocalCharacter && m_Snap.m_pLocalPrevCharacter && (m_Snap.m_pLocalCharacter->m_X != m_Snap.m_pLocalPrevCharacter->m_X || m_Snap.m_pLocalCharacter->m_Y != m_Snap.m_pLocalPrevCharacter->m_Y);
	if(!g_Config.m_ClEditor)
	{
		m_EditorMovementDelay = 5;
	}
	else if(m_EditorMovementDelay > 0 && !LocalCharacterMoved)
	{
		--m_EditorMovementDelay;
	}
	if(m_EditorMovementDelay == 0 && LocalCharacterMoved)
	{
		Editor()->OnIngameMoved();
	}
}

// TClient
bool CGameClient::GetDummyFastInput(CNetObj_PlayerInput &DummyFastInput, const CNetObj_PlayerInput *pDummyInputData, const CCharacter *pDummyChar, int LocalTee, int DummyTee) const
{
	if(!PredictDummy() || !pDummyChar)
		return false;

	if(g_Config.m_ClDummyHammer)
	{
		DummyFastInput = m_HammerInput;
		return true;
	}

	if(g_Config.m_ClDummyCopyMoves)
	{
		DummyFastInput = m_Controls.GetFastInput(LocalTee);
		DummyFastInput.m_Fire = m_Controls.GetFastInput(DummyTee).m_Fire;
		DummyFastInput.m_WantedWeapon = m_Controls.GetFastInput(DummyTee).m_WantedWeapon;
		DummyFastInput.m_NextWeapon = m_Controls.GetFastInput(DummyTee).m_NextWeapon;
		DummyFastInput.m_PrevWeapon = m_Controls.GetFastInput(DummyTee).m_PrevWeapon;
		if(g_Config.m_ClDummyControl)
		{
			const CNetObj_PlayerInput BaseDummyInput = pDummyInputData ? *pDummyInputData : CNetObj_PlayerInput{};
			DummyFastInput.m_Jump = BaseDummyInput.m_Jump;
			DummyFastInput.m_Fire = BaseDummyInput.m_Fire;
			DummyFastInput.m_Hook = BaseDummyInput.m_Hook;
		}
		return true;
	}

	if(g_Config.m_ClDummyControl)
	{
		const CNetObj_PlayerInput BaseDummyInput = pDummyInputData ? *pDummyInputData : CNetObj_PlayerInput{};
		DummyFastInput = BaseDummyInput;
		DummyFastInput.m_Direction = m_Controls.GetFastInput(DummyTee).m_Direction;
		DummyFastInput.m_PlayerFlags = m_Controls.GetFastInput(DummyTee).m_PlayerFlags;
		DummyFastInput.m_TargetX = m_Controls.GetFastInput(DummyTee).m_TargetX;
		DummyFastInput.m_TargetY = m_Controls.GetFastInput(DummyTee).m_TargetY;
		DummyFastInput.m_WantedWeapon = m_Controls.GetFastInput(DummyTee).m_WantedWeapon;
		DummyFastInput.m_NextWeapon = m_Controls.GetFastInput(DummyTee).m_NextWeapon;
		DummyFastInput.m_PrevWeapon = m_Controls.GetFastInput(DummyTee).m_PrevWeapon;
		return true;
	}

	return false;
}

void CGameClient::ApplyPreInputs(int Tick, bool Direct, CGameWorld &GameWorld)
{
	if(!g_Config.m_ClAntiPingPreInput)
		return;

	for(int ClientId = 0; ClientId < MAX_CLIENTS; ClientId++)
	{
		if(CCharacter *pChar = GameWorld.GetCharacterById(ClientId))
		{
			if(ClientId == m_aLocalIds[0] || (Client()->DummyConnected() && ClientId == m_aLocalIds[1]))
				continue;

			const CNetMsg_Sv_PreInput PreInput = m_aClients[ClientId].m_aaPreInputs[g_Config.m_ClDummy][Tick % 200];

			if(PreInput.m_IntendedTick != Tick)
				continue;

			//convert preinput to input
			CNetObj_PlayerInput Input = {0};
			Input.m_Direction = PreInput.m_Direction;
			Input.m_TargetX = PreInput.m_TargetX;
			Input.m_TargetY = PreInput.m_TargetY;
			Input.m_Jump = PreInput.m_Jump;
			Input.m_Fire = PreInput.m_Fire;
			Input.m_Hook = PreInput.m_Hook;
			Input.m_WantedWeapon = PreInput.m_WantedWeapon;
			Input.m_NextWeapon = PreInput.m_NextWeapon;
			Input.m_PrevWeapon = PreInput.m_PrevWeapon;

			if(Direct)
			{
				pChar->OnDirectInput(&Input);
			}
			else
			{
				pChar->OnPredictedInput(&Input);
			}
		}
	}
}

void CGameClient::OnPredict()
{
	const bool CollectTaterPlusPerf = g_Config.m_TcFastInputDiag != 0 && g_Config.m_TcFastInput != 0 && (FastInputMode() == 17 || FastInputMode() == 20) && m_Snap.m_LocalClientId >= 0;
	const int PerfConnection = std::clamp(g_Config.m_ClDummy, 0, NUM_DUMMIES - 1);
	constexpr int64_t PerfFrequency = 1000000000;
	const int64_t PredictionStart = CollectTaterPlusPerf ? time_get_nanoseconds().count() : 0;
	int64_t ExtraTickUs = 0;
	int ExtraTicks = 0;
	const auto RecordPrediction = [&]() {
		if(!CollectTaterPlusPerf)
			return;
		const int64_t End = time_get_nanoseconds().count();
		m_aTaterPlusPerfStats[PerfConnection].AddPrediction(time_get(),
			FastInput::ElapsedMicroseconds(PredictionStart, End, PerfFrequency), ExtraTickUs, ExtraTicks);
	};

	// store the previous values so we can detect prediction errors
	CCharacterCore BeforePrevChar = m_PredictedPrevChar;
	CCharacterCore BeforeChar = m_PredictedChar;

	// we can't predict without our own id or own character
	if(m_Snap.m_LocalClientId == -1 || !m_Snap.m_aCharacters[m_Snap.m_LocalClientId].m_Active)
	{
		m_FastPractice.SyncFromPrediction();
		RecordPrediction();
		return;
	}

	// don't predict anything if we are paused
	if(m_Snap.m_pGameInfoObj && m_Snap.m_pGameInfoObj->m_GameStateFlags & GAMESTATEFLAG_PAUSED)
	{
		if(m_Snap.m_pLocalCharacter)
		{
			m_PredictedChar.Read(m_Snap.m_pLocalCharacter);
			m_PredictedChar.m_ActiveWeapon = m_Snap.m_pLocalCharacter->m_Weapon;
		}
		if(m_Snap.m_pLocalPrevCharacter)
		{
			m_PredictedPrevChar.Read(m_Snap.m_pLocalPrevCharacter);
			m_PredictedPrevChar.m_ActiveWeapon = m_Snap.m_pLocalPrevCharacter->m_Weapon;
		}
		m_FastPractice.SyncFromPrediction();
		RecordPrediction();
		return;
	}

	const bool SnapshotInputMode = IsSnapshotInputMode();
	vec2 aBeforeRender[MAX_CLIENTS];
	for(int i = 0; i < MAX_CLIENTS; i++)
	{
		if(SnapshotInputMode)
			aBeforeRender[i] = mix(m_aClients[i].m_PrevPredicted.m_Pos, m_aClients[i].m_Predicted.m_Pos, Client()->PredIntraGameTick(g_Config.m_ClDummy));
		else
			aBeforeRender[i] = GetSmoothPos(i);
	}

	const bool PracticeEnabled = m_FastPractice.Enabled();
	CNetObj_PlayerInput PracticeNeutralInput{};
	CNetObj_PlayerInput PracticeNeutralDummyInput{};
	if(PracticeEnabled)
	{
		m_FastPractice.BuildNeutralInput(PracticeNeutralInput, m_IsDummySwapping != 0);
		m_FastPractice.BuildNeutralInput(PracticeNeutralDummyInput, (m_IsDummySwapping ^ 1) != 0);
	}

	// init
	bool Dummy = g_Config.m_ClDummy ^ m_IsDummySwapping;

	// PredictedEvents are only handled in predicted world, so update them here
	m_GameWorld.m_PredictedEvents = m_PredictedWorld.m_PredictedEvents;
	m_PredictedWorld.CopyWorld(&m_GameWorld);

	// don't predict inactive players, or entities from other teams
	for(int i = 0; i < MAX_CLIENTS; i++)
		if(CCharacter *pChar = m_PredictedWorld.GetCharacterById(i))
			if((!m_Snap.m_aCharacters[i].m_Active && pChar->m_SnapTicks > 10) || IsOtherTeam(i))
				pChar->Destroy();

	CProjectile *pProjNext = nullptr;
	for(CProjectile *pProj = (CProjectile *)m_PredictedWorld.FindFirst(CGameWorld::ENTTYPE_PROJECTILE); pProj; pProj = pProjNext)
	{
		pProjNext = (CProjectile *)pProj->TypeNext();
		if(IsOtherTeam(pProj->GetOwner()))
		{
			pProj->Destroy();
		}
	}

	CCharacter *pLocalChar = m_PredictedWorld.GetCharacterById(m_Snap.m_LocalClientId);
	if(!pLocalChar)
	{
		m_FastPractice.SyncFromPrediction();
		RecordPrediction();
		return;
	}
	CCharacter *pDummyChar = nullptr;
	if(PredictDummy())
		pDummyChar = m_PredictedWorld.GetCharacterById(m_aLocalIds[!g_Config.m_ClDummy]);

	bool RealPredTick = false;
	// predict

	int FastInputTicks = 0;
	if(g_Config.m_TcFastInput)
		FastInputTicks = GetFastInputPredictionTicks();

	int FinalTickRegular = Client()->PredGameTick(g_Config.m_ClDummy); // The vanilla final tick disregarding fast input

	const int FastInputTicksOthers = GetFastInputOtherTicks();
	const bool FastInputOthers = FastInputTicksOthers > 0;
	int FinalTickSelf = FinalTickRegular + FastInputTicks; // the final tick for just our local tee
	int FinalTickOthers = FinalTickRegular + FastInputTicksOthers;

	int LocalTee = g_Config.m_ClDummy ^ m_IsDummySwapping;
	int DummyTee = LocalTee ^ 1;

	for(int Tick = Client()->GameTick(g_Config.m_ClDummy) + 1; Tick <= FinalTickSelf; Tick++)
	{
		const bool MeasureExtraTick = CollectTaterPlusPerf && Tick > FinalTickRegular;
		const int64_t ExtraTickStart = MeasureExtraTick ? time_get_nanoseconds().count() : 0;
		// fetch the previous characters
		if(Tick == FinalTickSelf)
		{
			m_PrevPredictedWorld.CopyWorld(&m_PredictedWorld);
			m_PredictedPrevChar = pLocalChar->GetCore();
			m_aClients[m_Snap.m_LocalClientId].m_PrevPredicted = pLocalChar->GetCore();
		}
		if(Tick == FinalTickOthers)
		{
			for(int i = 0; i < MAX_CLIENTS; i++)
				if(CCharacter *pChar = m_PredictedWorld.GetCharacterById(i))
					m_aClients[i].m_PrevPredicted = pChar->GetCore();
		}

		if(Tick == Client()->PredGameTick(g_Config.m_ClDummy))
		{
			m_PredictedPrevChar = pLocalChar->GetCore();
			m_aClients[m_Snap.m_LocalClientId].m_PrevPredicted = pLocalChar->GetCore();

			if(pDummyChar)
				m_aClients[m_aLocalIds[!g_Config.m_ClDummy]].m_PrevPredicted = pDummyChar->GetCore();
		}

		if(Tick == FinalTickRegular)
		{
			for(int i = 0; i < MAX_CLIENTS; i++)
				if(CCharacter *pChar = m_PredictedWorld.GetCharacterById(i))
					m_aClients[i].m_PrevRegularPredicted = pChar->GetCore();
		}

		// optionally allow some movement in freeze by not predicting freeze the last one to two ticks
		if(g_Config.m_ClPredictFreeze == 2 && Client()->PredGameTick(g_Config.m_ClDummy) - 1 - Client()->PredGameTick(g_Config.m_ClDummy) % 2 <= Tick)
			pLocalChar->m_CanMoveInFreeze = true;

		// apply inputs and tick
		CNetObj_PlayerInput *pInputData = (CNetObj_PlayerInput *)Client()->GetInput(Tick, m_IsDummySwapping);
		CNetObj_PlayerInput *pDummyInputData = !pDummyChar ? nullptr : (CNetObj_PlayerInput *)Client()->GetInput(Tick, m_IsDummySwapping ^ 1);
		CNetObj_PlayerInput DummyFastInput{};
		bool DummyFirst = pInputData && pDummyInputData && pDummyChar->GetCid() < pLocalChar->GetCid();

		if(g_Config.m_TcFastInput && Tick > FinalTickRegular)
		{
			pInputData = &m_Controls.GetFastInput(LocalTee);
			if(FastInputMode() != 9 && GetDummyFastInput(DummyFastInput, pDummyInputData, pDummyChar, LocalTee, DummyTee))
				pDummyInputData = &DummyFastInput;
		}
		if(PracticeEnabled)
		{
			// Keep the server world alive without replaying practice controls into it.
			pInputData = &PracticeNeutralInput;
			pDummyInputData = pDummyChar ? &PracticeNeutralDummyInput : nullptr;
			DummyFirst = pDummyChar && pDummyChar->GetCid() < pLocalChar->GetCid();
		}

		// TClient
		// Disable predicted events during fastinput over-run prediction ticks because they are not real
		// This has to be before direct input because physics happens in there
		bool TempPredEventState = m_PredictedWorld.m_WorldConfig.m_PredictEvents;
		if(Tick > FinalTickRegular)
			m_PredictedWorld.m_WorldConfig.m_PredictEvents = false;

		if(DummyFirst)
			pDummyChar->OnDirectInput(pDummyInputData);
		if(pInputData)
			pLocalChar->OnDirectInput(pInputData);
		if(pDummyInputData && !DummyFirst)
			pDummyChar->OnDirectInput(pDummyInputData);

		ApplyPreInputs(Tick, true, m_PredictedWorld);

		m_PredictedWorld.m_GameTick = Tick;
		if(pInputData)
			pLocalChar->OnPredictedInput(pInputData);
		if(pDummyInputData)
			pDummyChar->OnPredictedInput(pDummyInputData);

		ApplyPreInputs(Tick, false, m_PredictedWorld);

		m_PredictedWorld.Tick();

		// TClient
		m_PredictedWorld.m_WorldConfig.m_PredictEvents = TempPredEventState;

		// fetch the current characters
		if(Tick == FinalTickSelf)
		{
			m_PredictedChar = pLocalChar->GetCore();
			m_aClients[m_Snap.m_LocalClientId].m_Predicted = pLocalChar->GetCore();
		}
		if(Tick == FinalTickOthers)
		{
			for(int i = 0; i < MAX_CLIENTS; i++)
				if(CCharacter *pChar = m_PredictedWorld.GetCharacterById(i))
					m_aClients[i].m_Predicted = pChar->GetCore();
		}
		if(Tick == FinalTickRegular)
		{
			for(int i = 0; i < MAX_CLIENTS; i++)
				if(CCharacter *pChar = m_PredictedWorld.GetCharacterById(i))
					m_aClients[i].m_RegularPredicted = pChar->GetCore();
		}

		if(Tick == Client()->PredGameTick(g_Config.m_ClDummy))
		{
			m_PredictedChar = pLocalChar->GetCore();
			m_aClients[m_Snap.m_LocalClientId].m_Predicted = pLocalChar->GetCore();

			if(pDummyChar)
				m_aClients[m_aLocalIds[!g_Config.m_ClDummy]].m_Predicted = pDummyChar->GetCore();
		}

		for(int i = 0; i < MAX_CLIENTS; i++)
			if(CCharacter *pChar = m_PredictedWorld.GetCharacterById(i))
			{
					if(SnapshotInputMode && Tick > FinalTickOthers && !IsFastInputLocal(i) &&
						!(FastInputMode() == 12 && TcLightIsHookLinkedClient(i)))
					continue;
				m_aClients[i].m_aPredPos[Tick % 200] = pChar->Core()->m_Pos;
				m_aClients[i].m_aPredTick[Tick % 200] = Tick;
			}

		// check if we want to trigger effects
		if(Tick > m_aLastNewPredictedTick[Dummy] && (Tick <= FinalTickRegular))
		{
			m_aLastNewPredictedTick[Dummy] = Tick;
			m_NewPredictedTick = true;
			RealPredTick = true;
			vec2 Pos = pLocalChar->Core()->m_Pos;
			int Events = pLocalChar->Core()->m_TriggeredEvents;

			if(g_Config.m_ClPredict && !m_SuppressEvents && !g_Config.m_TcDisableLocalAirJump)
				if(Events & COREEVENT_AIR_JUMP)
					m_Effects.AirJump(Pos, 1.0f, 1.0f);
			if(g_Config.m_SndGame && !m_SuppressEvents)
			{
				if(Events & COREEVENT_GROUND_JUMP)
					m_Sounds.PlayAndRecord(CSounds::CHN_WORLD, SOUND_PLAYER_JUMP, 1.0f, Pos);
				if(Events & COREEVENT_HOOK_ATTACH_GROUND)
					m_Sounds.PlayAndRecord(CSounds::CHN_WORLD, SOUND_HOOK_ATTACH_GROUND, 1.0f, Pos);
				if(Events & COREEVENT_HOOK_HIT_NOHOOK)
					m_Sounds.PlayAndRecord(CSounds::CHN_WORLD, SOUND_HOOK_NOATTACH, 1.0f, Pos);
				if(Events & COREEVENT_HOOK_ATTACH_PLAYER)
				{
					m_PredictedWorld.CreatePredictedSound(Pos, SOUND_HOOK_ATTACH_PLAYER, pLocalChar->GetCid());
				}
			}
		}

		// check if we want to trigger predicted airjump for dummy
		if(AntiPingPlayers() && pDummyChar && Tick > m_aLastNewPredictedTick[!Dummy])
		{
			m_aLastNewPredictedTick[!Dummy] = Tick;
			vec2 Pos = pDummyChar->Core()->m_Pos;
			int Events = pDummyChar->Core()->m_TriggeredEvents;
			if(g_Config.m_ClPredict && !m_SuppressEvents && !g_Config.m_TcDisableLocalAirJump)
				if(Events & COREEVENT_AIR_JUMP)
					m_Effects.AirJump(Pos, 1.0f, 1.0f);
		}

		if(Tick <= FinalTickRegular)
			HandlePredictedEvents(Tick);

		if(Tick == FinalTickRegular &&
			TClientPrediction::ShouldCopyRegularPredictedWorld(FastInputTicks, g_Config.m_TcAntiPingImproved))
			m_RegularPredictedWorld.CopyWorldClean(&m_PredictedWorld);

		if(MeasureExtraTick)
		{
			const int64_t Now = time_get_nanoseconds().count();
			ExtraTickUs += FastInput::ElapsedMicroseconds(ExtraTickStart, Now, PerfFrequency);
			++ExtraTicks;
		}
	}

	if(FastInputTicks > 0)
	{
		m_PredictedWorld.CopyWorld(&m_RegularPredictedWorld);
	}

	if(g_Config.m_TcRemoveAnti)
	{
		m_ExtraPredictedWorld.CopyWorldClean(&m_PredictedWorld);

		// Remove other tees to reduce lag and because they aren't really important in this case
		for(int i = 0; i < MAX_CLIENTS; i++)
			if(i != m_Snap.m_LocalClientId)
				if(CCharacter *pDelChar = m_ExtraPredictedWorld.GetCharacterById(i))
					pDelChar->Destroy();

		CCharacter *pExtraChar = m_ExtraPredictedWorld.GetCharacterById(m_Snap.m_LocalClientId);
		if(pExtraChar)
		{
			bool Unfrozen = false;
			bool Frozen = false;
			for(int i = 0; i < g_Config.m_TcUnfreezeLagDelayTicks; i++)
			{
				if(!pExtraChar)
					continue;

				if(Frozen && pExtraChar->m_AliveAccumulation > 0)
					Unfrozen = true;

				if(pExtraChar->m_AliveAccumulation < 0)
					Frozen = true;

				if(!Unfrozen)
				{
					m_ExtraPredictedWorld.m_GameTick++;
					m_ExtraPredictedWorld.Tick();
				}
				else
				{
					pExtraChar->m_AliveAccumulation = std::max(pExtraChar->m_AliveAccumulation, 1);
					pExtraChar->m_AliveAccumulation = std::min(pExtraChar->m_AliveAccumulation + 1, g_Config.m_TcUnfreezeLagDelayTicks);
				}
			}
		}
	}

	// detect mispredictions of other players and make corrections smoother when possible
	if(!SnapshotInputMode && FastInputMode() != 17 && FastInputMode() != 18 && g_Config.m_ClAntiPingSmooth &&
		Predict() && AntiPingPlayers() &&
		m_NewTick && m_PredictedTick >= MIN_TICK)
	{
		const int PredTime = std::clamp(Client()->GetPredictionTime(), 0, 800);
		const int64_t Len = AntiPingSmoothing::WindowLength(PredTime, time_freq());
		const int64_t SmoothResetTime = time_get() - time_freq();
		const int SnapshotTickGap = Client()->GameTick(g_Config.m_ClDummy) - Client()->PrevGameTick(g_Config.m_ClDummy);
		const bool PredictionContinuous = absolute(m_PredictedTick - Client()->PredGameTick(g_Config.m_ClDummy)) <= 1;
		const auto TouchesTeleport = [this](vec2 Pos) {
			const CTeleTile *pTiles = Collision()->TeleLayer();
			return pTiles && AntiPingSmoothing::IsCharacterTeleportTile(pTiles[Collision()->GetPureMapIndex(Pos)].m_Type);
		};

		for(int i = 0; i < MAX_CLIENTS; i++)
		{
			if(i == m_Snap.m_LocalClientId || i == m_aLocalIds[!g_Config.m_ClDummy])
				continue;

			const auto &Character = m_Snap.m_aCharacters[i];
			auto ResetSmooth = [&]() {
				for(int Axis = 0; Axis < 2; Axis++)
				{
					m_aClients[i].m_aSmoothStart[Axis] = SmoothResetTime;
					m_aClients[i].m_aSmoothLen[Axis] = 1;
				}
			};
			if(!PredictionContinuous || !Character.m_Active || !m_aLastActive[i])
			{
				ResetSmooth();
				continue;
			}

			const auto &Cur = Character.m_ExtendedData;
			const auto *pPrev = Character.m_pPrevExtendedData;
			const bool FreezeStateStable = AntiPingSmoothing::HasStableFreezeState(Character.m_HasExtendedData, pPrev != nullptr,
				Cur.m_FreezeEnd, pPrev ? pPrev->m_FreezeEnd : 0, (Cur.m_Flags & CHARACTERFLAG_MOVEMENTS_DISABLED) != 0,
				pPrev && (pPrev->m_Flags & CHARACTERFLAG_MOVEMENTS_DISABLED) != 0);
			const bool CheckpointStable = AntiPingSmoothing::HasStableTeleportCheckpoint(Character.m_HasExtendedData, pPrev != nullptr,
				Cur.m_TeleCheckpoint, pPrev ? pPrev->m_TeleCheckpoint : -1);
			const bool HookStateStable = Character.m_Prev.m_HookState == Character.m_Cur.m_HookState &&
						     Character.m_Prev.m_HookedPlayer == Character.m_Cur.m_HookedPlayer;
			const vec2 PreviousSnapshotPos(Character.m_Prev.m_X, Character.m_Prev.m_Y);
			const vec2 CurrentSnapshotPos(Character.m_Cur.m_X, Character.m_Cur.m_Y);
			const vec2 NewPos = m_aClients[i].m_Predicted.m_Pos;
			const float CorrectionDistance = distance(m_aLastPos[i], NewPos);
			const float SnapshotStep = distance(PreviousSnapshotPos, CurrentSnapshotPos);
			if(!AntiPingSmoothing::CanSmoothCorrection(Character.m_Active, m_aLastActive[i], FreezeStateStable,
				   HookStateStable, CheckpointStable, SnapshotTickGap, CorrectionDistance, SnapshotStep) ||
				TouchesTeleport(PreviousSnapshotPos) || TouchesTeleport(CurrentSnapshotPos))
			{
				ResetSmooth();
				continue;
			}

			const int CorrectionTime = std::max(1, std::min(PredTime, 200));
			vec2 PredErr = (m_aLastPos[i] - NewPos) / (float)CorrectionTime;
			if(in_range(length(PredErr), 0.05f, 5.f))
			{
				vec2 PredPos = mix(m_aClients[i].m_PrevPredicted.m_Pos, m_aClients[i].m_Predicted.m_Pos, Client()->PredIntraGameTick(g_Config.m_ClDummy));
				vec2 CurPos = mix(
					vec2(m_Snap.m_aCharacters[i].m_Prev.m_X, m_Snap.m_aCharacters[i].m_Prev.m_Y),
					vec2(m_Snap.m_aCharacters[i].m_Cur.m_X, m_Snap.m_aCharacters[i].m_Cur.m_Y),
					Client()->IntraGameTick(g_Config.m_ClDummy));
				vec2 RenderDiff = PredPos - aBeforeRender[i];
				vec2 PredDiff = PredPos - CurPos;

				float aMixAmount[2];
				for(int j = 0; j < 2; j++)
				{
					aMixAmount[j] = 1.0f;
					if(absolute(PredErr[j]) > 0.05f)
					{
						aMixAmount[j] = 0.0f;
						if(absolute(RenderDiff[j]) > 0.01f)
						{
							aMixAmount[j] = 1.f - std::clamp(RenderDiff[j] / PredDiff[j], 0.f, 1.f);
							aMixAmount[j] = 1.f - std::pow(1.f - aMixAmount[j], 1 / 1.2f);
						}
					}
					int64_t TimePassed = time_get() - m_aClients[i].m_aSmoothStart[j];
					if(in_range(TimePassed, (int64_t)0, Len - 1))
						aMixAmount[j] = std::min(aMixAmount[j], (float)(TimePassed / (double)Len));
				}
				for(int j = 0; j < 2; j++)
					if(absolute(RenderDiff[j]) < 0.01f && absolute(PredDiff[j]) < 0.01f && absolute(m_aClients[i].m_PrevPredicted.m_Pos[j] - m_aClients[i].m_Predicted.m_Pos[j]) < 0.01f && aMixAmount[j] > aMixAmount[j ^ 1])
						aMixAmount[j] = aMixAmount[j ^ 1];
				for(int j = 0; j < 2; j++)
				{
					// Keep corrections short and avoid one axis lagging far behind the other.
					int64_t Remaining = std::min({
						(1.f - aMixAmount[j]) * Len,
						time_freq() * 0.250f,
						(1.f - aMixAmount[j ^ 1]) * Len + time_freq() * 0.100f,
					});
					int64_t Start = time_get() - (Len - Remaining);
					if(!in_range(Start + Len, m_aClients[i].m_aSmoothStart[j], m_aClients[i].m_aSmoothStart[j] + Len))
					{
						m_aClients[i].m_aSmoothStart[j] = Start;
						m_aClients[i].m_aSmoothLen[j] = Len;
					}
				}
			}
		}
	}

	// TClient
	// New antiping smoothing
	CCharacter *pSmoothLocalChar = m_PredSmoothingWorld.GetCharacterById(m_Snap.m_LocalClientId);
	if(g_Config.m_TcAntiPingImproved &&
		(!SnapshotInputMode || FastInputOthers) &&
		Predict() && AntiPingPlayers() &&
		pSmoothLocalChar &&
		RealPredTick && m_PredictedTick >= MIN_TICK)
	{
		int PredTime = std::clamp(Client()->GetPredictionTime(), 0, 8000); // Milliseconds for some reason?? TODO: Use more precision
		const int PredEndTick = SnapshotInputMode ? FinalTickRegular + FastInputTicksOthers : FinalTickRegular;
		const int SmoothTick = PredEndTick;

		// Nightmare: in order to get 100% accurate comparison to detect mispredictions we must
		// tick the PREVIOUS predicted world with our CURRENT predicted inputs
		CCharacter *pSmoothDummyChar = nullptr;
		CCharacter *pPredDummyChar = nullptr;
		if(PredictDummy())
		{
			pSmoothDummyChar = m_PredSmoothingWorld.GetCharacterById(m_aLocalIds[!g_Config.m_ClDummy]);
			pPredDummyChar = m_PredictedWorld.GetCharacterById(m_aLocalIds[!g_Config.m_ClDummy]);
		}
		CNetObj_PlayerInput *pInputData = m_PredictedWorld.GetCharacterById(m_Snap.m_LocalClientId)->LatestInput();
		CNetObj_PlayerInput *pDummyInputData = !pPredDummyChar ? nullptr : m_PredictedWorld.GetCharacterById(m_aLocalIds[!g_Config.m_ClDummy])->LatestInput();
		bool DummyFirst = pSmoothLocalChar && pSmoothDummyChar && pSmoothDummyChar->GetCid() < pSmoothLocalChar->GetCid();

		if(DummyFirst && pSmoothDummyChar && pDummyInputData)
			pSmoothDummyChar->OnDirectInput(pDummyInputData);

		if(pInputData && pSmoothLocalChar)
			pSmoothLocalChar->OnDirectInput(pInputData);

		if(!DummyFirst && pSmoothDummyChar && pDummyInputData)
			pSmoothDummyChar->OnDirectInput(pDummyInputData);

		ApplyPreInputs(SmoothTick, true, m_PredSmoothingWorld);
		m_PredSmoothingWorld.m_GameTick = SmoothTick;

		if(pInputData && pSmoothLocalChar)
			pSmoothLocalChar->OnPredictedInput(pInputData);

		if(pDummyInputData && pSmoothDummyChar)
			pSmoothDummyChar->OnPredictedInput(pDummyInputData);
		ApplyPreInputs(SmoothTick, false, m_PredSmoothingWorld);
		m_PredSmoothingWorld.Tick();

		const int GameTick = Client()->GameTick(g_Config.m_ClDummy) + static_cast<int>(Client()->IntraGameTick(g_Config.m_ClDummy));
		for(int i = 0; i < MAX_CLIENTS; i++)
		{
			if(!m_Snap.m_aCharacters[i].m_Active || !m_aLastActive[i])
			{
				m_aClients[i].m_ValidAntipingSmooth = false;
				continue;
			}

			if(i == m_aLocalIds[!g_Config.m_ClDummy] || i == m_Snap.m_LocalClientId)
			{
				m_aClients[i].m_PrevImprovedPredPos = m_aClients[i].m_PrevPredicted.m_Pos;
				m_aClients[i].m_ImprovedPredPos = m_aClients[i].m_Predicted.m_Pos;
				continue;
			}

			CCharacter *pChar = m_PredSmoothingWorld.GetCharacterById(i);
			if(!pChar)
				continue;

			vec2 PredPos = m_aClients[i].m_RegularPredicted.m_Pos;
			if(SnapshotInputMode)
			{
				int PredTick = Client()->PredGameTick(g_Config.m_ClDummy);
				float PredIntra = Client()->PredIntraGameTick(g_Config.m_ClDummy);
				ApplyFastInputOffset(i, PredTick, PredIntra);
				if(!SnapshotTryGetPredPos(i, PredTick, PredIntra, PredPos))
					PredPos = mix(m_aClients[i].m_PrevPredicted.m_Pos, m_aClients[i].m_Predicted.m_Pos, Client()->PredIntraGameTick(g_Config.m_ClDummy));
			}

			vec2 PrevPredPos = pChar->GetCore().m_Pos;

			vec2 ServerPos = m_aClients[i].m_aPredPos[GameTick % 200];
			vec2 PrevServerPos = m_aClients[i].m_aPredPos[(GameTick - 1) % 200];

			vec2 PredDir = normalize(PredPos - ServerPos);
			vec2 LastDir = normalize(PrevPredPos - ServerPos);

			vec2 MaxPos = vec2(0, 0);
			vec2 MinPos = vec2(0, 0);
			bool FoundBoundingBox = false;
			// Get a bounding box for our final prediction position to minimize going through walls
			for(int Tick = GameTick - 1; Tick <= PredEndTick; Tick++)
			{
				if(m_aClients[i].m_aPredTick[Tick % 200] != Tick)
					continue;
				vec2 Pos = m_aClients[i].m_aPredPos[Tick % 200];
				if(!FoundBoundingBox)
				{
					MaxPos = Pos;
					MinPos = Pos;
					FoundBoundingBox = true;
				}
				else
				{
					MaxPos.x = std::max(Pos.x, MaxPos.x);
					MaxPos.y = std::max(Pos.y, MaxPos.y);
					MinPos.x = std::min(Pos.x, MinPos.x);
					MinPos.y = std::min(Pos.y, MinPos.y);
				}
			}
			int PredStartTick = GameTick;
			int HistoryStartTick = PredStartTick - (PredEndTick - PredStartTick);
			HistoryStartTick = std::max(1, HistoryStartTick);
			vec2 HistoryVector = vec2(0, 0);
			float HistoryDistance = 0.0f;
			int HistoryCount = 0;
			// Find the average history vector
			for(int Tick = HistoryStartTick; Tick <= PredStartTick; Tick++)
			{
				if(m_aClients[i].m_aPredTick[Tick % 200] != Tick || m_aClients[i].m_aPredTick[(Tick - 1) % 200] != Tick - 1)
					continue;
				vec2 DirVector = m_aClients[i].m_aPredPos[Tick % 200] - m_aClients[i].m_aPredPos[(Tick - 1) % 200];
				HistoryVector += DirVector;
				HistoryDistance += length(DirVector);
				HistoryCount++;
			}

			bool ValidRecentPositions = m_aClients[i].m_aPredTick[GameTick % 200] == GameTick && m_aClients[i].m_aPredTick[(GameTick - 1) % 200] == GameTick - 1;
			// Not enough history data
			if(!ValidRecentPositions || !FoundBoundingBox || HistoryCount == 0 || /*HistoryDistance <= 0.0f ||*/ GameTick <= 0)
			{
				m_aClients[i].m_PrevImprovedPredPos = PrevPredPos;
				m_aClients[i].m_ImprovedPredPos = PredPos;
				continue;
			}

			HistoryVector = HistoryVector / HistoryCount;
			HistoryVector = normalize(HistoryVector);
			float Variance = 0.0f;
			// Find the variance over the history window
			if(length(HistoryVector) > 0.0f)
			{
				for(int Tick = HistoryStartTick; Tick <= PredStartTick; Tick++)
				{
					if(m_aClients[i].m_aPredTick[Tick % 200] != Tick || m_aClients[i].m_aPredTick[(Tick - 1) % 200] != Tick - 1)
						continue;
					vec2 DirVector = m_aClients[i].m_aPredPos[Tick % 200] - m_aClients[i].m_aPredPos[(Tick - 1) % 200];
					vec2 Diff = normalize(DirVector) - HistoryVector;
					Variance += dot(Diff, Diff);
				}
				Variance /= HistoryCount;
			}
			else
			{
				Variance = 0.0f;
			}
			float Sigma = 1.5f; // Can be adjusted
			float SigmaScale = length(PredPos - ServerPos) / HistoryDistance;
			if(SigmaScale > 0)
				Sigma /= SigmaScale;
			float TrustFactor = std::max(0.0f, 1.0f - (std::sqrt(Variance) / Sigma));
			vec2 TrustedVector = HistoryVector;

			// Detect mispredictions
			float Confidence = 1.0f;
			if(PredDir == vec2(0, 0))
				Confidence = 1.0f;
			else
			{
				Confidence = std::max(0.0f, dot(LastDir, PredDir));
				Confidence = std::pow(Confidence, 4.0f); // Can be adjusted
			}
			float Uncertainty = 1.0f - Confidence;
			float TickDuration = (float)1000 / (float)Client()->GameTickSpeed();

			// Manage uncertainty value
			float PredTimeScale = (float)g_Config.m_TcAntiPingUncertaintyScale / 100.0f;
			float TickSize = TickDuration / ((float)PredTime * PredTimeScale); // 20ms / PredTime
			float PrevConfidence = 1.0f - m_aClients[i].m_Uncertainty;
			float NewConfidence = PrevConfidence - Uncertainty + TickSize;
			float MinConfidence = g_Config.m_TcAntiPingNegativeBuffer ? -1.0f : 0.0f;
			NewConfidence = std::clamp(NewConfidence, MinConfidence, 1.0f); // A certain about of "negative buffer" is allowed
			m_aClients[i].m_Uncertainty = 1.0f - NewConfidence;
			NewConfidence = std::max(0.0f, NewConfidence);

			// Decompose prediction vector into 2 components based on the trusted vector
			vec2 PredVector = PredPos - ServerPos;
			vec2 Forward = normalize(TrustedVector);
			float DotPf = std::max(0.0f, dot(normalize(PredVector), Forward));
			vec2 ConfidenceParallel = Forward * DotPf * length(PredVector);
			if(DotPf == 0.0f)
				ConfidenceParallel = vec2(0, 0);
			vec2 ConfidencePerp = PredVector - ConfidenceParallel;

			if(!g_Config.m_TcAntiPingStableDirection)
				TrustFactor = 0.0f;

			vec2 ConfidenceVector = ConfidenceParallel * std::max(TrustFactor, NewConfidence) + ConfidencePerp * NewConfidence;

			// Minor safe guard against insane predictions
			if(length(ConfidenceVector) > HistoryDistance)
				ConfidenceVector = mix(normalize(ConfidenceVector) * HistoryDistance, ConfidenceVector, NewConfidence);

			vec2 ConfidencePos = ServerPos + ConfidenceVector;

			// Clamp final position to bounding box
			ConfidencePos.x = std::clamp(ConfidencePos.x, MinPos.x, MaxPos.x);
			ConfidencePos.y = std::clamp(ConfidencePos.y, MinPos.y, MaxPos.y);

			m_aClients[i].m_PrevImprovedPredPos = m_aClients[i].m_ImprovedPredPos;
			m_aClients[i].m_ImprovedPredPos = ConfidencePos;
			if(distance(ServerPos, PrevServerPos) > 600.0f || distance(m_aClients[i].m_PrevImprovedPredPos, m_aClients[i].m_ImprovedPredPos) > 600.0f)
			{
				m_aClients[i].m_PrevImprovedPredPos = m_aClients[i].m_ImprovedPredPos;
			}
			m_aClients[i].m_ValidAntipingSmooth = true;
		}
	}
	// Copy the current pred world so on the next tick we have the "previous" pred world to advance and test against
	if(m_NewPredictedTick && g_Config.m_TcAntiPingImproved)
		m_PredSmoothingWorld.CopyWorldClean(&m_RegularPredictedWorld);

	for(int i = 0; i < MAX_CLIENTS; i++)
	{
		if(m_Snap.m_aCharacters[i].m_Active)
		{
			if(m_NewPredictedTick)
			{
				m_aLastPos[i] = m_aClients[i].m_Predicted.m_Pos;
				m_aLastActive[i] = true;
			}
		}
		else
		{
			m_aLastActive[i] = false;
		}
	}

	if(g_Config.m_Debug && g_Config.m_ClPredict && FastInputTicks == 0 && m_PredictedTick == Client()->PredGameTick(g_Config.m_ClDummy))
	{
		CNetObj_CharacterCore Before = {0}, Now = {0}, BeforePrev = {0}, NowPrev = {0};
		BeforeChar.Write(&Before);
		BeforePrevChar.Write(&BeforePrev);
		m_PredictedChar.Write(&Now);
		m_PredictedPrevChar.Write(&NowPrev);

		if(mem_comp(&Before, &Now, sizeof(CNetObj_CharacterCore)) != 0)
		{
			log_trace("client", "prediction error");
			for(unsigned i = 0; i < sizeof(CNetObj_CharacterCore) / sizeof(int); i++)
			{
				if(((int *)&Before)[i] != ((int *)&Now)[i])
				{
					log_trace("client", "	%d %d %d (%d %d)", i, ((int *)&Before)[i], ((int *)&Now)[i], ((int *)&BeforePrev)[i], ((int *)&NowPrev)[i]);
				}
			}
		}
	}

	m_PredictedTick = FinalTickRegular;

	m_FastPractice.SyncFromPrediction();
	if(m_NewPredictedTick)
		m_Ghost.OnNewPredictedSnapshot();

	RecordPrediction();
}

void CGameClient::OnActivateEditor()
{
	OnRelease();
}

CGameClient::CClientStats::CClientStats()
{
	Reset();
}

void CGameClient::CClientStats::Reset()
{
	m_JoinTick = 0;
	m_IngameTicks = 0;
	m_Active = false;

	std::fill(std::begin(m_aFragsWith), std::end(m_aFragsWith), 0);
	std::fill(std::begin(m_aDeathsFrom), std::end(m_aDeathsFrom), 0);
	m_Frags = 0;
	m_Deaths = 0;
	m_Suicides = 0;
	m_BestSpree = 0;
	m_CurrentSpree = 0;

	m_FlagGrabs = 0;
	m_FlagCaptures = 0;
}

void CGameClient::CClientData::UpdateSkinInfo()
{
	const CSkinDescriptor SkinDescriptor = ToSkinDescriptor();
	if(SkinDescriptor.m_Flags == 0)
	{
		return;
	}

	const auto &&ApplySkinProperties = [&]() {
		if(SkinDescriptor.m_Flags & CSkinDescriptor::FLAG_SIX)
		{
			if(m_pGameClient->ShouldHideStreamerSkin(ClientId()))
				m_pSkinInfo->TeeRenderInfo().ApplyColors(false, 0, 0);
			else
				m_pSkinInfo->TeeRenderInfo().ApplyColors(m_UseCustomColor, m_ColorBody, m_ColorFeet);
		}
		if(SkinDescriptor.m_Flags & CSkinDescriptor::FLAG_SEVEN)
		{
			for(int Dummy = 0; Dummy < NUM_DUMMIES; Dummy++)
			{
				const CClientData::CSixup &SixupData = m_aSixup[Dummy];
				CTeeRenderInfo::CSixup &SixupSkinInfo = m_pSkinInfo->TeeRenderInfo().m_aSixup[Dummy];
				for(int Part = 0; Part < protocol7::NUM_SKINPARTS; Part++)
				{
					m_pGameClient->m_Skins7.ApplyColorTo(SixupSkinInfo, SixupData.m_aUseCustomColors[Part], SixupData.m_aSkinPartColors[Part], Part);
				}
				UpdateSkin7HatSprite(Dummy);
				UpdateSkin7BotDecoration(Dummy);
			}
		}
		m_pSkinInfo->TeeRenderInfo().m_Size = 64.0f;
	};

	if(m_pSkinInfo == nullptr)
	{
		CTeeRenderInfo TeeRenderInfo;
		m_pSkinInfo = m_pGameClient->CreateManagedTeeRenderInfo(TeeRenderInfo, SkinDescriptor);
		m_pSkinInfo->SetRefreshCallback([&]() { UpdateRenderInfo(); });
		ApplySkinProperties();
		m_pSkinInfo->m_RefreshCallback();
	}
	else if(m_pSkinInfo->SkinDescriptor() != SkinDescriptor)
	{
		m_pSkinInfo->m_SkinDescriptor = SkinDescriptor;
		m_pGameClient->RefreshSkin(m_pSkinInfo);
		ApplySkinProperties();
	}
	else
	{
		ApplySkinProperties();
		m_pSkinInfo->m_RefreshCallback();
	}
}

void CGameClient::CClientData::UpdateRenderInfo()
{
	if(m_pSkinInfo == nullptr)
	{
		// 切服/重连或玩家离开时 Reset() 会先清空 skin info，渐变等路径仍可能在本帧请求刷新。
		// 没有 skin info 时不能解引用，否则会在拷贝 m_RenderInfo 处空指针崩溃。
		m_RenderInfo.Reset();
		return;
	}

	m_RenderInfo = m_pSkinInfo->TeeRenderInfo();

	// force team colors
	if(m_pGameClient->IsTeamPlay())
	{
		m_RenderInfo.m_CustomColoredSkin = true;
		for(auto &Sixup : m_RenderInfo.m_aSixup)
		{
			std::fill(std::begin(Sixup.m_aUseCustomColors), std::end(Sixup.m_aUseCustomColors), true);
		}

		if(m_Team >= TEAM_RED && m_Team <= TEAM_BLUE)
		{
			const int aTeamColors[2] = {65461, 10223541};
			m_RenderInfo.m_ColorBody = color_cast<ColorRGBA>(ColorHSLA(aTeamColors[m_Team]));
			m_RenderInfo.m_ColorFeet = color_cast<ColorRGBA>(ColorHSLA(aTeamColors[m_Team]));

			// 0.7
			for(auto &Sixup : m_RenderInfo.m_aSixup)
			{
				const ColorRGBA aTeamColorsSixup[2] = {
					ColorRGBA(0.753f, 0.318f, 0.318f, 1.0f),
					ColorRGBA(0.318f, 0.471f, 0.753f, 1.0f)};
				const ColorRGBA aMarkingColorsSixup[2] = {
					ColorRGBA(0.824f, 0.345f, 0.345f, 1.0f),
					ColorRGBA(0.345f, 0.514f, 0.824f, 1.0f)};
				float MarkingAlpha = Sixup.m_aColors[protocol7::SKINPART_MARKING].a;
				for(auto &Color : Sixup.m_aColors)
				{
					Color = aTeamColorsSixup[m_Team];
				}
				if(MarkingAlpha > 0.1f)
				{
					Sixup.m_aColors[protocol7::SKINPART_MARKING] = aMarkingColorsSixup[m_Team];
				}
			}
		}
		else
		{
			m_RenderInfo.m_ColorBody = color_cast<ColorRGBA>(ColorHSLA(12829350));
			m_RenderInfo.m_ColorFeet = color_cast<ColorRGBA>(ColorHSLA(12829350));
			for(auto &Sixup : m_RenderInfo.m_aSixup)
			{
				for(auto &Color : Sixup.m_aColors)
				{
					Color = color_cast<ColorRGBA>(ColorHSLA(12829350));
				}
			}
		}
	}
}

void CGameClient::CClientData::Reset()
{
	m_UseCustomColor = 0;
	m_ColorBody = 0;
	m_ColorFeet = 0;
	m_pGameClient->m_ClientBadge.Clear(m_ClientId); // TClient: 玩家离开清企鹅徽标标记

	m_aName[0] = '\0';
	m_aClan[0] = '\0';
	m_Country = CountryCode::DEFAULT;
	str_copy(m_aSkinName, "default");

	m_Team = 0;
	m_Emoticon = 0;
	m_EmoticonStartFraction = 0;
	m_EmoticonStartTick = -1;

	m_Solo = false;
	m_Jetpack = false;
	m_CollisionDisabled = false;
	m_EndlessHook = false;
	m_EndlessJump = false;
	m_HammerHitDisabled = false;
	m_GrenadeHitDisabled = false;
	m_LaserHitDisabled = false;
	m_ShotgunHitDisabled = false;
	m_HookHitDisabled = false;
	m_Super = false;
	m_Invincible = false;
	m_HasTelegunGun = false;
	m_HasTelegunGrenade = false;
	m_HasTelegunLaser = false;
	m_FreezeEnd = 0;
	m_DeepFrozen = false;
	m_LiveFrozen = false;

	m_Predicted.Reset();
	m_PrevPredicted.Reset();

	// TClient
	m_RegularPredicted.Reset();
	m_PrevRegularPredicted.Reset();
	std::fill(std::begin(m_aFInputExtra), std::end(m_aFInputExtra), vec2(0.0f, 0.0f));
	std::fill(std::begin(m_aFInputGameTick), std::end(m_aFInputGameTick), 0);
	std::fill(std::begin(m_aFInputLastTime), std::end(m_aFInputLastTime), 0.0f);
	std::fill(std::begin(m_aFInputValid), std::end(m_aFInputValid), false);

	if(m_pSkinInfo != nullptr)
	{
		// Make sure other `shared_ptr`s to this skin info will not use the refresh callback that refers to this reset client data
		m_pSkinInfo->SetRefreshCallback(nullptr);
		m_pSkinInfo = nullptr;
	}
	m_RenderInfo.Reset();

	m_Angle = 0.0f;
	m_Active = false;
	m_ChatIgnore = false;
	m_EmoticonIgnore = false;
	m_Friend = false;
	m_Foe = false;

	m_AuthLevel = AUTHED_NO;
	m_Afk = false;
	m_Paused = false;
	m_Spec = false;

	std::fill(std::begin(m_aSwitchStates), std::end(m_aSwitchStates), 0);

	m_Snapped.m_Tick = -1;
	m_Evolved.m_Tick = -1;

	for(auto &aPreInputs : m_aaPreInputs)
	{
		for(auto &PreInput : aPreInputs)
			PreInput.m_IntendedTick = -1;
	}

	m_RenderCur.m_Tick = -1;
	m_RenderPrev.m_Tick = -1;
	m_RenderPos = vec2(0.0f, 0.0f);
	m_IsPredicted = false;
	m_IsPredictedLocal = false;
	std::fill(std::begin(m_aSmoothStart), std::end(m_aSmoothStart), 0);
	std::fill(std::begin(m_aSmoothLen), std::end(m_aSmoothLen), 0);
	std::fill(std::begin(m_aPredPos), std::end(m_aPredPos), vec2(0.0f, 0.0f));
	std::fill(std::begin(m_aPredTick), std::end(m_aPredTick), 0);
	m_SpecCharPresent = false;
	m_SpecChar = vec2(0.0f, 0.0f);

	for(auto &Info : m_aSixup)
		Info.Reset();
}

CSkinDescriptor CGameClient::CClientData::ToSkinDescriptor() const
{
	CSkinDescriptor SkinDescriptor;

	CTranslationContext::CClientData &TranslatedClient = m_pGameClient->m_pClient->m_TranslationContext.m_aClients[ClientId()];
	if(m_Active && m_pGameClient->ShouldHideStreamerSkin(ClientId()))
	{
		SkinDescriptor.m_Flags |= CSkinDescriptor::FLAG_SIX;
		str_copy(SkinDescriptor.m_aSkinName, "default");
	}
	else if(m_Active && !TranslatedClient.m_Active)
	{
		SkinDescriptor.m_Flags |= CSkinDescriptor::FLAG_SIX;
		str_copy(SkinDescriptor.m_aSkinName, m_aSkinName);
	}
	else if(TranslatedClient.m_Active)
	{
		SkinDescriptor.m_Flags |= CSkinDescriptor::FLAG_SEVEN;
		for(int Dummy = 0; Dummy < NUM_DUMMIES; Dummy++)
		{
			for(int Part = 0; Part < protocol7::NUM_SKINPARTS; Part++)
			{
				str_copy(SkinDescriptor.m_aSixup[Dummy].m_aaSkinPartNames[Part], m_aSixup[Dummy].m_aaSkinPartNames[Part]);
			}
			SkinDescriptor.m_aSixup[Dummy].m_XmasHat = time_season() == ETimeSeason::XMAS;
			SkinDescriptor.m_aSixup[Dummy].m_BotDecoration = (TranslatedClient.m_PlayerFlags7 & protocol7::PLAYERFLAG_BOT) != 0;
		}
	}

	return SkinDescriptor;
}

void CGameClient::CClientData::CSixup::Reset()
{
	for(int i = 0; i < protocol7::NUM_SKINPARTS; ++i)
	{
		m_aaSkinPartNames[i][0] = '\0';
		m_aUseCustomColors[i] = 0;
		m_aSkinPartColors[i] = 0;
	}
}

void CGameClient::SendSwitchTeam(int Team)
{
	if(m_FastPractice.ConsumeSwitchTeam(Team))
		return;
	CNetMsg_Cl_SetTeam Msg;
	Msg.m_Team = Team;
	Client()->SendPackMsgActive(&Msg, MSGFLAG_VITAL);
}

void CGameClient::SendStartInfo7(bool Dummy)
{
	protocol7::CNetMsg_Cl_StartInfo Msg;
	Msg.m_pName = Dummy ? Client()->DummyName() : Client()->PlayerName();
	Msg.m_pClan = Dummy ? Config()->m_ClDummyClan : Config()->m_PlayerClan;
	Msg.m_Country = Dummy ? Config()->m_ClDummyCountry : Config()->m_PlayerCountry;
	for(int p = 0; p < protocol7::NUM_SKINPARTS; p++)
	{
		Msg.m_apSkinPartNames[p] = CSkins7::ms_apSkinVariables[(int)Dummy][p];
		Msg.m_aUseCustomColors[p] = *CSkins7::ms_apUCCVariables[(int)Dummy][p];
		Msg.m_aSkinPartColors[p] = *CSkins7::ms_apColorVariables[(int)Dummy][p];
	}
	CMsgPacker Packer(&Msg, false, true);
	if(Msg.Pack(&Packer))
		return;
	Client()->SendMsg((int)Dummy, &Packer, MSGFLAG_VITAL | MSGFLAG_FLUSH);
	m_aCheckInfo[(int)Dummy] = -1;
}

void CGameClient::SendSkinChange7(bool Dummy)
{
	protocol7::CNetMsg_Cl_SkinChange Msg;
	for(int p = 0; p < protocol7::NUM_SKINPARTS; p++)
	{
		Msg.m_apSkinPartNames[p] = CSkins7::ms_apSkinVariables[(int)Dummy][p];
		Msg.m_aUseCustomColors[p] = *CSkins7::ms_apUCCVariables[(int)Dummy][p];
		Msg.m_aSkinPartColors[p] = *CSkins7::ms_apColorVariables[(int)Dummy][p];
	}
	CMsgPacker Packer(&Msg, false, true);
	if(Msg.Pack(&Packer))
		return;
	Client()->SendMsg((int)Dummy, &Packer, MSGFLAG_VITAL | MSGFLAG_FLUSH);
	m_aCheckInfo[(int)Dummy] = Client()->GameTickSpeed();
}

bool CGameClient::GotWantedSkin7(bool Dummy)
{
	// validate the wanted skinparts before comparison
	// because the skin parts we compare against are also validated
	// otherwise it tries to resend the skin info when the eyes are set to "negative"
	// in team based modes
	char aSkinParts[protocol7::NUM_SKINPARTS][protocol7::MAX_SKIN_ARRAY_SIZE];
	char *apSkinPartsPtr[protocol7::NUM_SKINPARTS];
	int aUCCVars[protocol7::NUM_SKINPARTS];
	int aColorVars[protocol7::NUM_SKINPARTS];
	for(int SkinPart = 0; SkinPart < protocol7::NUM_SKINPARTS; SkinPart++)
	{
		str_copy(aSkinParts[SkinPart], CSkins7::ms_apSkinVariables[(int)Dummy][SkinPart], protocol7::MAX_SKIN_ARRAY_SIZE);
		apSkinPartsPtr[SkinPart] = aSkinParts[SkinPart];
		aUCCVars[SkinPart] = *CSkins7::ms_apUCCVariables[(int)Dummy][SkinPart];
		aColorVars[SkinPart] = *CSkins7::ms_apColorVariables[(int)Dummy][SkinPart];
	}
	m_Skins7.ValidateSkinParts(apSkinPartsPtr, aUCCVars, aColorVars, m_pClient->m_TranslationContext.m_GameFlags);

	for(int SkinPart = 0; SkinPart < protocol7::NUM_SKINPARTS; SkinPart++)
	{
		if(str_comp(m_aClients[m_aLocalIds[(int)Dummy]].m_aSixup[g_Config.m_ClDummy].m_aaSkinPartNames[SkinPart], apSkinPartsPtr[SkinPart]))
			return false;
		if(m_aClients[m_aLocalIds[(int)Dummy]].m_aSixup[g_Config.m_ClDummy].m_aUseCustomColors[SkinPart] != aUCCVars[SkinPart])
			return false;
		if(m_aClients[m_aLocalIds[(int)Dummy]].m_aSixup[g_Config.m_ClDummy].m_aSkinPartColors[SkinPart] != aColorVars[SkinPart])
			return false;
	}

	// TODO: add name change ddnet extension to 0.7 protocol
	// if(str_comp(m_aClients[m_aLocalIds[(int)Dummy]].m_aName, Dummy ? Client()->DummyName() : Client()->PlayerName()))
	// 	return false;
	// if(str_comp(m_aClients[m_aLocalIds[(int)Dummy]].m_aClan, Dummy ? g_Config.m_ClDummyClan : g_Config.m_PlayerClan))
	// 	return false;
	// if(m_aClients[m_aLocalIds[(int)Dummy]].m_Country != (Dummy ? g_Config.m_ClDummyCountry : g_Config.m_PlayerCountry))
	// 	return false;

	return true;
}

void CGameClient::SendInfo(bool Start)
{
	if(m_pClient->IsSixup())
	{
		if(Start)
			SendStartInfo7(false);
		else
			SendSkinChange7(false);
		return;
	}
	if(Start)
	{
		CNetMsg_Cl_StartInfo Msg;
		Msg.m_pName = Client()->PlayerName();
		Msg.m_pClan = g_Config.m_PlayerClan;
		Msg.m_Country = g_Config.m_PlayerCountry;
		Msg.m_pSkin = g_Config.m_ClPlayerSkin;
		Msg.m_UseCustomColor = g_Config.m_ClPlayerUseCustomColor;
		Msg.m_ColorBody = g_Config.m_ClPlayerColorBody;
		Msg.m_ColorFeet = g_Config.m_ClPlayerColorFeet;
		// TClient: ddnet-custom-clients 皮肤颜色法——alpha 字节承载客户端标识
		// 身份始终广播，me_client_badge 只控制自己是否显示徽标
		TcBadgeInsertColors(Msg.m_ColorBody, Msg.m_ColorFeet);
		CMsgPacker Packer(&Msg);
		Msg.Pack(&Packer);
		Client()->SendMsg(IClient::CONN_MAIN, &Packer, MSGFLAG_VITAL | MSGFLAG_FLUSH);
		m_aCheckInfo[0] = -1;
	}
	else
	{
		CNetMsg_Cl_ChangeInfo Msg;
		Msg.m_pName = Client()->PlayerName();
		Msg.m_pClan = g_Config.m_PlayerClan;
		Msg.m_Country = g_Config.m_PlayerCountry;
		Msg.m_pSkin = g_Config.m_ClPlayerSkin;
		Msg.m_UseCustomColor = g_Config.m_ClPlayerUseCustomColor;
		Msg.m_ColorBody = g_Config.m_ClPlayerColorBody;
		Msg.m_ColorFeet = g_Config.m_ClPlayerColorFeet;
		// TClient: ddnet-custom-clients 皮肤颜色法——alpha 字节承载客户端标识
		// 身份始终广播，me_client_badge 只控制自己是否显示徽标
		TcBadgeInsertColors(Msg.m_ColorBody, Msg.m_ColorFeet);
		CMsgPacker Packer(&Msg);
		Msg.Pack(&Packer);
		Client()->SendMsg(IClient::CONN_MAIN, &Packer, MSGFLAG_VITAL);
		m_aCheckInfo[0] = Client()->GameTickSpeed();
	}
}

void CGameClient::SendDummyInfo(bool Start)
{
	if(m_pClient->IsSixup())
	{
		if(Start)
			SendStartInfo7(true);
		else
			SendSkinChange7(true);
		return;
	}
	if(Start)
	{
		CNetMsg_Cl_StartInfo Msg;
		Msg.m_pName = Client()->DummyName();
		Msg.m_pClan = g_Config.m_ClDummyClan;
		Msg.m_Country = g_Config.m_ClDummyCountry;
		Msg.m_pSkin = g_Config.m_ClDummySkin;
		Msg.m_UseCustomColor = g_Config.m_ClDummyUseCustomColor;
		Msg.m_ColorBody = g_Config.m_ClDummyColorBody;
		Msg.m_ColorFeet = g_Config.m_ClDummyColorFeet;
		// TClient: ddnet-custom-clients 皮肤颜色法——alpha 字节承载客户端标识
		// 身份始终广播，me_client_badge 只控制自己是否显示徽标
		TcBadgeInsertColors(Msg.m_ColorBody, Msg.m_ColorFeet);
		CMsgPacker Packer(&Msg);
		Msg.Pack(&Packer);
		Client()->SendMsg(IClient::CONN_DUMMY, &Packer, MSGFLAG_VITAL);
		m_aCheckInfo[1] = -1;
	}
	else
	{
		CNetMsg_Cl_ChangeInfo Msg;
		Msg.m_pName = Client()->DummyName();
		Msg.m_pClan = g_Config.m_ClDummyClan;
		Msg.m_Country = g_Config.m_ClDummyCountry;
		Msg.m_pSkin = g_Config.m_ClDummySkin;
		Msg.m_UseCustomColor = g_Config.m_ClDummyUseCustomColor;
		Msg.m_ColorBody = g_Config.m_ClDummyColorBody;
		Msg.m_ColorFeet = g_Config.m_ClDummyColorFeet;
		// TClient: ddnet-custom-clients 皮肤颜色法——alpha 字节承载客户端标识
		// 身份始终广播，me_client_badge 只控制自己是否显示徽标
		TcBadgeInsertColors(Msg.m_ColorBody, Msg.m_ColorFeet);
		CMsgPacker Packer(&Msg);
		Msg.Pack(&Packer);
		Client()->SendMsg(IClient::CONN_DUMMY, &Packer, MSGFLAG_VITAL);
		m_aCheckInfo[1] = Client()->GameTickSpeed();
	}
}

void CGameClient::SendKill()
{
	if(m_FastPractice.ConsumeKillCommand())
		return;

	CNetMsg_Cl_Kill Msg;
	Client()->SendPackMsgActive(&Msg, MSGFLAG_VITAL);

	if(g_Config.m_ClDummyCopyMoves)
	{
		CMsgPacker MsgP(NETMSGTYPE_CL_KILL, false);
		Client()->SendMsg(!g_Config.m_ClDummy, &MsgP, MSGFLAG_VITAL);
	}
}

void CGameClient::SendReadyChange7() // NOLINT(readability-make-member-function-const)
{
	if(!Client()->IsSixup())
	{
		log_error("client", "You have to be connected to a 0.7 server to use 'ready_change'");
		return;
	}
	protocol7::CNetMsg_Cl_ReadyChange Msg;
	Client()->SendPackMsgActive(&Msg, MSGFLAG_VITAL, true);
}

void CGameClient::ConTeam(IConsole::IResult *pResult, void *pUserData)
{
	((CGameClient *)pUserData)->SendSwitchTeam(pResult->GetInteger(0));
}

void CGameClient::ConKill(IConsole::IResult *pResult, void *pUserData)
{
	((CGameClient *)pUserData)->SendKill();
}

void CGameClient::ConReadyChange7(IConsole::IResult *pResult, void *pUserData)
{
	CGameClient *pClient = static_cast<CGameClient *>(pUserData);
	if(pClient->Client()->State() == IClient::STATE_ONLINE)
		pClient->SendReadyChange7();
}

void CGameClient::ConchainLanguageUpdate(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	CGameClient *pThis = static_cast<CGameClient *>(pUserData);
	const bool Changed = pThis->Client()->GlobalTime() && pResult->NumArguments() && str_comp(pResult->GetString(0), g_Config.m_ClLanguagefile) != 0;
	pfnCallback(pResult, pCallbackUserData);
	if(Changed)
	{
		pThis->OnLanguageChange();
	}
}

void CGameClient::ConchainSpecialInfoupdate(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	pfnCallback(pResult, pCallbackUserData);
	if(pResult->NumArguments())
		((CGameClient *)pUserData)->SendInfo(false);
}

void CGameClient::ConchainSpecialDummyInfoupdate(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	pfnCallback(pResult, pCallbackUserData);
	if(pResult->NumArguments())
		((CGameClient *)pUserData)->SendDummyInfo(false);
}

void CGameClient::ConchainSpecialDummy(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	pfnCallback(pResult, pCallbackUserData);
	if(pResult->NumArguments())
	{
		if(g_Config.m_ClDummy && !((CGameClient *)pUserData)->Client()->DummyConnected())
			g_Config.m_ClDummy = 0;
	}
}

IGameClient *CreateGameClient()
{
	return new CGameClient();
}

int CGameClient::IntersectCharacter(vec2 HookPos, vec2 NewPos, vec2 &NewPos2, int OwnId, vec2 *pPlayerPosition)
{
	float Distance = 0.0f;
	int ClosestId = -1;

	const float HookRadius = CCharacterCore::PhysicalSize() + 2.0f;
	const uint64_t Frame = Client()->RenderFrameId();
	const bool CacheKeyChanged = tclient_hook_tile::PredictionCacheKeyChanged(
		m_IntersectCharacterCacheFrame, m_IntersectCharacterCacheOwnId, Frame, OwnId);
	if(!m_IntersectCharacterCacheValid || CacheKeyChanged)
	{
		m_IntersectCharacterCacheValid = true;
		m_IntersectCharacterCacheFrame = Frame;
		m_IntersectCharacterCacheOwnId = OwnId;
		m_NumIntersectCharacterCandidates = 0;

		const CClientData &OwnClientData = m_aClients[OwnId];
		const float Intra = Client()->IntraGameTick(g_Config.m_ClDummy);
		for(int i = 0; i < MAX_CLIENTS; i++)
		{
			if(i == OwnId)
				continue;

			const CClientData &Data = m_aClients[i];
			if(!Data.m_Active || !m_Snap.m_aCharacters[i].m_Active)
				continue;

			const bool IsOneSuper = Data.m_Super || OwnClientData.m_Super;
			const bool IsOneSolo = Data.m_Solo || OwnClientData.m_Solo;
			if(!IsOneSuper && (!m_Teams.SameTeam(i, OwnId) || IsOneSolo || OwnClientData.m_HookHitDisabled))
				continue;

			const CNetObj_Character &Prev = m_Snap.m_aCharacters[i].m_Prev;
			const CNetObj_Character &Player = m_Snap.m_aCharacters[i].m_Cur;
			m_aIntersectCharacterCandidateIds[m_NumIntersectCharacterCandidates] = i;
			m_aIntersectCharacterCandidatePositions[m_NumIntersectCharacterCandidates] = mix(vec2(Prev.m_X, Prev.m_Y), vec2(Player.m_X, Player.m_Y), Intra);
			++m_NumIntersectCharacterCandidates;
		}
	}

	for(int CandidateIndex = 0; CandidateIndex < m_NumIntersectCharacterCandidates; ++CandidateIndex)
	{
		const int i = m_aIntersectCharacterCandidateIds[CandidateIndex];
		const vec2 Position = m_aIntersectCharacterCandidatePositions[CandidateIndex];
		if(!tclient_hook_tile::SegmentBoundsMayIntersect(HookPos, NewPos, Position, HookRadius))
			continue;

		vec2 ClosestPoint;
		if(closest_point_on_line(HookPos, NewPos, Position, ClosestPoint) && distance(Position, ClosestPoint) < HookRadius)
		{
			const float CandidateDistance = distance(HookPos, Position);
			if(ClosestId == -1 || CandidateDistance < Distance)
			{
				NewPos2 = ClosestPoint;
				ClosestId = i;
				Distance = CandidateDistance;
				if(pPlayerPosition)
					*pPlayerPosition = Position;
			}
		}
	}

	return ClosestId;
}

ColorRGBA CalculateNameColor(ColorHSLA TextColorHSL)
{
	return color_cast<ColorRGBA>(ColorHSLA(TextColorHSL.h, TextColorHSL.s * 0.68f, TextColorHSL.l * 0.81f));
}

void CGameClient::UpdateLocalTuning()
{
	m_GameWorld.m_WorldConfig.m_UseTuneZones = m_GameInfo.m_PredictDDRaceTiles;

	// always update default tune zone, even without character
	if(!m_GameWorld.m_WorldConfig.m_UseTuneZones)
		m_GameWorld.TuningList()[0] = m_aTuning[g_Config.m_ClDummy];

	if(!m_Snap.m_pLocalCharacter && !m_Snap.m_pSpectatorInfo)
		return;

	vec2 LocalPos = m_Snap.m_pLocalCharacter ? vec2(m_Snap.m_pLocalCharacter->m_X, m_Snap.m_pLocalCharacter->m_Y) : vec2(m_Snap.m_pSpectatorInfo->m_X, m_Snap.m_pSpectatorInfo->m_Y);

	// update the tuning at the local position with the latest tunings received before the new snapshot
	// [TClient] 审计修复（2026-11-20 P2，上游 DDNet 同款先行本地加固）：纯观战时
	// LocalClientId 为 -1，直接索引 m_aCharacters[-1] 会把相邻成员当 TuneZone
	// 垃圾写进 TuningList() 下标；观战期无本地调参，整体跳过。
	if(m_GameWorld.m_WorldConfig.m_UseTuneZones && m_Snap.m_LocalClientId >= 0 && m_Snap.m_LocalClientId < MAX_CLIENTS)
	{
		int TuneZone =
			m_Snap.m_aCharacters[m_Snap.m_LocalClientId].m_HasExtendedData &&
					m_Snap.m_aCharacters[m_Snap.m_LocalClientId].m_ExtendedData.m_TuneZoneOverride != TuneZone::OVERRIDE_NONE ?
				m_Snap.m_aCharacters[m_Snap.m_LocalClientId].m_ExtendedData.m_TuneZoneOverride :
				Collision()->IsTune(Collision()->GetMapIndex(LocalPos));

		if(TuneZone != m_aLocalTuneZone[g_Config.m_ClDummy])
		{
			// our tunezone changed, expecting tuning message
			m_aLocalTuneZone[g_Config.m_ClDummy] = m_aExpectingTuningForZone[g_Config.m_ClDummy] = TuneZone;
			m_aExpectingTuningSince[g_Config.m_ClDummy] = 0;
		}

		// tunezone could have changed, send dummy tuning to demo
		if(m_ActiveRecordings.any() && m_IsDummySwapping && m_aLocalTuneZone[0] != m_aLocalTuneZone[1])
		{
			CMsgPacker Msg(NETMSGTYPE_SV_TUNEPARAMS);
			int *pParams = (int *)&m_aTuning[g_Config.m_ClDummy];
			for(unsigned i = 0; i < sizeof(m_aTuning[0]) / sizeof(int); i++)
				Msg.AddInt(pParams[i]);
			Client()->SendMsgActive(&Msg, MSGFLAG_RECORD | MSGFLAG_NOSEND);
		}

		if(m_aExpectingTuningForZone[g_Config.m_ClDummy] >= 0)
		{
			if(m_aReceivedTuning[g_Config.m_ClDummy])
			{
				TuningList()[m_aExpectingTuningForZone[g_Config.m_ClDummy]] = m_aTuning[g_Config.m_ClDummy];
				m_GameWorld.TuningList()[m_aExpectingTuningForZone[g_Config.m_ClDummy]] = m_aTuning[g_Config.m_ClDummy];
				m_aReceivedTuning[g_Config.m_ClDummy] = false;
				m_aExpectingTuningForZone[g_Config.m_ClDummy] = -1;
			}
			else if(m_aExpectingTuningSince[g_Config.m_ClDummy] >= 5)
			{
				// if we are expecting tuning for more than 10 snaps (less than a quarter of a second)
				// it is probably dropped or it was received out of order
				// or applied to another tunezone.
				// we need to fallback to current tuning to fix ourselves.
				m_aExpectingTuningForZone[g_Config.m_ClDummy] = -1;
				m_aExpectingTuningSince[g_Config.m_ClDummy] = 0;
				m_aReceivedTuning[g_Config.m_ClDummy] = false;
				log_debug("tunezone", "the tuning was missed");
			}
			else
			{
				// if we are expecting tuning and have not received one yet.
				// do not update any tuning, so we don't apply it to the wrong tunezone.
				log_debug("tunezone", "waiting for tuning for zone %d", m_aExpectingTuningForZone[g_Config.m_ClDummy]);
				m_aExpectingTuningSince[g_Config.m_ClDummy]++;
			}
		}
		else
		{
			// if we have processed what we need, and the tuning is still wrong due to out of order message
			// fix our tuning by using the current one
			m_GameWorld.TuningList()[TuneZone] = m_aTuning[g_Config.m_ClDummy];
			m_aExpectingTuningSince[g_Config.m_ClDummy] = 0;
			m_aReceivedTuning[g_Config.m_ClDummy] = false;
		}
	}
}

void CGameClient::UpdatePrediction()
{
	m_GameWorld.m_WorldConfig.m_IsVanilla = m_GameInfo.m_PredictVanilla;
	m_GameWorld.m_WorldConfig.m_IsDDRace = m_GameInfo.m_PredictDDRace;
	m_GameWorld.m_WorldConfig.m_IsFNG = m_GameInfo.m_PredictFNG;
	m_GameWorld.m_WorldConfig.m_PredictDDRace = m_GameInfo.m_PredictDDRace;
	m_GameWorld.m_WorldConfig.m_PredictTiles = m_GameInfo.m_PredictDDRace && m_GameInfo.m_PredictDDRaceTiles;
	m_GameWorld.m_WorldConfig.m_PredictFreeze = g_Config.m_ClPredictFreeze;
	m_GameWorld.m_WorldConfig.m_PredictWeapons = AntiPingWeapons();
	m_GameWorld.m_WorldConfig.m_BugDDRaceInput = m_GameInfo.m_BugDDRaceInput;
	m_GameWorld.m_WorldConfig.m_NoWeakHookAndBounce = m_GameInfo.m_NoWeakHookAndBounce;
	m_GameWorld.m_WorldConfig.m_PredictEvents = m_GameInfo.m_PredictEvents;
	m_GameWorld.m_WorldConfig.m_OldLaser = m_GameInfo.m_OldLaser;

	if(!m_Snap.m_pLocalCharacter)
	{
		if(CCharacter *pLocalChar = m_GameWorld.GetCharacterById(m_Snap.m_LocalClientId))
			pLocalChar->Destroy();
		return;
	}

	if(m_Snap.m_pLocalCharacter->m_AmmoCount > 0 && m_Snap.m_pLocalCharacter->m_Weapon != WEAPON_NINJA)
		m_GameWorld.m_WorldConfig.m_InfiniteAmmo = false;
	m_GameWorld.m_WorldConfig.m_IsSolo = !m_Snap.m_aCharacters[m_Snap.m_LocalClientId].m_HasExtendedData && !m_aTuning[g_Config.m_ClDummy].m_PlayerCollision && !m_aTuning[g_Config.m_ClDummy].m_PlayerHooking;

	CCharacter *pLocalChar = m_GameWorld.GetCharacterById(m_Snap.m_LocalClientId);
	CCharacter *pDummyChar = nullptr;
	if(PredictDummy())
		pDummyChar = m_GameWorld.GetCharacterById(m_aLocalIds[!g_Config.m_ClDummy]);

	const bool PracticeEnabled = m_FastPractice.Enabled();
	CNetObj_PlayerInput PracticeNeutralInput{};
	CNetObj_PlayerInput PracticeNeutralDummyInput{};
	if(PracticeEnabled)
	{
		m_FastPractice.BuildNeutralInput(PracticeNeutralInput, m_IsDummySwapping != 0, true);
		m_FastPractice.BuildNeutralInput(PracticeNeutralDummyInput, (m_IsDummySwapping ^ 1) != 0, true);
	}

	// update strong and weak hook
	if(pLocalChar && !m_Snap.m_SpecInfo.m_Active && Client()->State() != IClient::STATE_DEMOPLAYBACK && (m_aTuning[g_Config.m_ClDummy].m_PlayerCollision || m_aTuning[g_Config.m_ClDummy].m_PlayerHooking))
	{
		if(m_Snap.m_aCharacters[m_Snap.m_LocalClientId].m_HasExtendedData)
		{
			int aIds[MAX_CLIENTS];
			for(int &Id : aIds)
				Id = -1;
			for(int i = 0; i < MAX_CLIENTS; i++)
				if(CCharacter *pChar = m_GameWorld.GetCharacterById(i))
					aIds[pChar->GetStrongWeakId()] = i;
			for(int Id : aIds)
				if(Id >= 0)
					m_CharOrder.GiveStrong(Id);
		}
		else
		{
			// manual detection
			DetectStrongHook();
		}
		for(int i : m_CharOrder.m_Ids)
		{
			if(CCharacter *pChar = m_GameWorld.GetCharacterById(i))
			{
				m_GameWorld.RemoveEntity(pChar);
				m_GameWorld.InsertEntity(pChar);
			}
		}
	}

	// advance the gameworld to the current gametick
	if(pLocalChar && absolute(m_GameWorld.GameTick() - Client()->GameTick(g_Config.m_ClDummy)) < Client()->GameTickSpeed())
	{
		for(int Tick = m_GameWorld.GameTick() + 1; Tick <= Client()->GameTick(g_Config.m_ClDummy); Tick++)
		{
				CNetObj_PlayerInput *pInput = (CNetObj_PlayerInput *)Client()->GetInput(Tick);
				CNetObj_PlayerInput *pDummyInput = nullptr;
				if(pDummyChar)
					pDummyInput = (CNetObj_PlayerInput *)Client()->GetInput(Tick, 1);
				if(PracticeEnabled)
				{
					pInput = &PracticeNeutralInput;
					pDummyInput = pDummyChar ? &PracticeNeutralDummyInput : nullptr;
				}
				if(pInput)

				pLocalChar->OnDirectInput(pInput);
			if(pDummyInput)
				pDummyChar->OnDirectInput(pDummyInput);

			ApplyPreInputs(Tick, true, m_GameWorld);

			m_GameWorld.m_GameTick = Tick;
			if(pInput)
				pLocalChar->OnPredictedInput(pInput);
			if(pDummyInput)
				pDummyChar->OnPredictedInput(pDummyInput);

			ApplyPreInputs(Tick, false, m_GameWorld);

			m_GameWorld.Tick();

			for(int i = 0; i < MAX_CLIENTS; i++)
				if(CCharacter *pChar = m_GameWorld.GetCharacterById(i))
				{
					m_aClients[i].m_aPredPos[Tick % 200] = pChar->Core()->m_Pos;
					m_aClients[i].m_aPredTick[Tick % 200] = Tick;
				}
		}
	}
	else
	{
		// skip to current gametick
		m_GameWorld.m_GameTick = Client()->GameTick(g_Config.m_ClDummy);
		if(PracticeEnabled)
		{
			if(pLocalChar)
				pLocalChar->SetInput(&PracticeNeutralInput);
			if(pDummyChar)
				pDummyChar->SetInput(&PracticeNeutralDummyInput);
		}
		else
		{
			if(pLocalChar)
				if(CNetObj_PlayerInput *pInput = (CNetObj_PlayerInput *)Client()->GetInput(Client()->GameTick(g_Config.m_ClDummy)))
					pLocalChar->SetInput(pInput);
			if(pDummyChar)
				if(CNetObj_PlayerInput *pInput = (CNetObj_PlayerInput *)Client()->GetInput(Client()->GameTick(g_Config.m_ClDummy), 1))
					pDummyChar->SetInput(pInput);
		}
	}

	for(int i = 0; i < MAX_CLIENTS; i++)
		if(CCharacter *pChar = m_GameWorld.GetCharacterById(i))
		{
			m_aClients[i].m_aPredPos[Client()->GameTick(g_Config.m_ClDummy) % 200] = pChar->Core()->m_Pos;
			m_aClients[i].m_aPredTick[Client()->GameTick(g_Config.m_ClDummy) % 200] = Client()->GameTick(g_Config.m_ClDummy);
		}

	// update the local gameworld with the new snapshot
	m_GameWorld.NetObjBegin(m_Teams, m_Snap.m_LocalClientId);

	for(int i = 0; i < MAX_CLIENTS; i++)
		if(m_Snap.m_aCharacters[i].m_Active)
		{
			bool IsLocal = (i == m_Snap.m_LocalClientId || (PredictDummy() && i == m_aLocalIds[!g_Config.m_ClDummy]));
			int GameTeam = IsTeamPlay() ? m_aClients[i].m_Team : i;
			m_GameWorld.NetCharAdd(i, &m_Snap.m_aCharacters[i].m_Cur,
				m_Snap.m_aCharacters[i].m_HasExtendedData ? &m_Snap.m_aCharacters[i].m_ExtendedData : nullptr,
				GameTeam, IsLocal);
		}

	for(const CSnapEntities &EntData : SnapEntities())
		m_GameWorld.NetObjAdd(EntData.m_Item.m_Id, EntData.m_Item.m_Type, EntData.m_Item.m_pData, EntData.m_pDataEx);

	m_GameWorld.NetObjEnd();
}

void CGameClient::UpdateSpectatorCursor()
{
	int CursorOwnerId = m_Snap.m_LocalClientId;
	if(m_Snap.m_SpecInfo.m_Active)
	{
		CursorOwnerId = m_Snap.m_SpecInfo.m_SpectatorId;
	}

	if(CursorOwnerId != m_CursorInfo.m_CursorOwnerId)
	{
		// reset cursor sample count upon changing spectating character
		m_CursorInfo.m_NumSamples = 0;
		m_CursorInfo.m_CursorOwnerId = CursorOwnerId;
	}

	if(m_MultiViewActivated || CursorOwnerId < 0 || CursorOwnerId >= MAX_CLIENTS)
	{
		// do not show spec cursor in multi-view
		m_CursorInfo.m_Available = false;
		m_CursorInfo.m_NumSamples = 0;
		return;
	}

	const CSnapState::CCharacterInfo &CharInfo = m_Snap.m_aCharacters[CursorOwnerId];
	const CClientData &CursorOwnerClient = m_aClients[CursorOwnerId];
	// [TClient] tc_spec_cursor_always：观战指针常驻，被观战者暂停时也显示
	if(!CharInfo.m_HasExtendedDisplayInfo || !CursorOwnerClient.m_Active || (!g_Config.m_Debug && !g_Config.m_TcSpecCursorAlways && CursorOwnerClient.m_Paused))
	{
		// hide cursor when the spectating player is paused
		m_CursorInfo.m_Available = false;
		m_CursorInfo.m_NumSamples = 0;
		return;
	}

	m_CursorInfo.m_Available = true;
	m_CursorInfo.m_Position = CursorOwnerClient.m_RenderPos;
	m_CursorInfo.m_Weapon = CharInfo.m_Cur.m_Weapon;

	const vec2 Target = vec2(CharInfo.m_ExtendedData.m_TargetX, CharInfo.m_ExtendedData.m_TargetY);

	if(IsDemoPlaybackPaused())
	{
		m_CursorInfo.m_CursorOwnerId = -1;
		m_CursorInfo.m_NumSamples = 0;
		const vec2 TargetNew = vec2(CharInfo.m_ExtendedData.m_TargetX, CharInfo.m_ExtendedData.m_TargetY);
		if(CharInfo.m_pPrevExtendedData)
		{
			const vec2 TargetOld = vec2(CharInfo.m_pPrevExtendedData->m_TargetX, CharInfo.m_pPrevExtendedData->m_TargetY);
			m_CursorInfo.m_Target = mix(TargetOld, TargetNew, Client()->IntraGameTick(g_Config.m_ClDummy));
		}
		else
		{
			m_CursorInfo.m_Target = TargetNew;
		}
	}
	else
	{
		// interpolate cursor positions
		const double Tick = Client()->GameTick(g_Config.m_ClDummy);

		const bool HasSample = m_CursorInfo.m_NumSamples > 0;
		const vec2 LastInput = HasSample ? m_CursorInfo.m_aTargetSamplesData[m_CursorInfo.m_NumSamples - 1] : vec2(0.0f, 0.0f);
		const double LastTime = HasSample ? m_CursorInfo.m_aTargetSamplesTime[m_CursorInfo.m_NumSamples - 1] : 0.0;
		bool NewSample = LastInput != Target || LastTime + CCursorInfo::REST_THRESHOLD < Tick;

		if(LastTime > Tick)
		{
			// clear samples when time flows backwards
			m_CursorInfo.m_NumSamples = 0;
			NewSample = true;
		}

		if(m_CursorInfo.m_NumSamples == 0)
		{
			m_CursorInfo.m_aTargetSamplesTime[0] = Tick - CCursorInfo::INTERP_DELAY;
			m_CursorInfo.m_aTargetSamplesData[0] = Target;
		}

		if(NewSample)
		{
			if(m_CursorInfo.m_NumSamples == CCursorInfo::CURSOR_SAMPLES)
			{
				m_CursorInfo.m_NumSamples--;
				mem_move(m_CursorInfo.m_aTargetSamplesTime, m_CursorInfo.m_aTargetSamplesTime + 1, m_CursorInfo.m_NumSamples * sizeof(double));
				mem_move(m_CursorInfo.m_aTargetSamplesData, m_CursorInfo.m_aTargetSamplesData + 1, m_CursorInfo.m_NumSamples * sizeof(vec2));
			}
			m_CursorInfo.m_aTargetSamplesTime[m_CursorInfo.m_NumSamples] = Tick;
			m_CursorInfo.m_aTargetSamplesData[m_CursorInfo.m_NumSamples] = Target;
			m_CursorInfo.m_NumSamples++;
		}

		// using double to avoid precision loss when converting int tick to decimal type
		const double DisplayTime = Tick - CCursorInfo::INTERP_DELAY + double(Client()->IntraGameTickSincePrev(g_Config.m_ClDummy));
		double aTime[CCursorInfo::SAMPLE_FRAME_WINDOW];
		vec2 aData[CCursorInfo::SAMPLE_FRAME_WINDOW];

		// find the available sample timing
		int Index = m_CursorInfo.m_NumSamples;
		for(int i = 0; i < m_CursorInfo.m_NumSamples; i++)
		{
			if(m_CursorInfo.m_aTargetSamplesTime[i] > DisplayTime)
			{
				Index = i;
				break;
			}
		}

		for(int i = 0; i < CCursorInfo::SAMPLE_FRAME_WINDOW; i++)
		{
			const int Offset = i - CCursorInfo::SAMPLE_FRAME_OFFSET;
			const int SampleIndex = Index + Offset;
			if(SampleIndex < 0)
			{
				aTime[i] = m_CursorInfo.m_aTargetSamplesTime[0] + CCursorInfo::REST_THRESHOLD * Offset;
				aData[i] = m_CursorInfo.m_aTargetSamplesData[0];
			}
			else if(SampleIndex >= m_CursorInfo.m_NumSamples)
			{
				aTime[i] = m_CursorInfo.m_aTargetSamplesTime[m_CursorInfo.m_NumSamples - 1] + CCursorInfo::REST_THRESHOLD * (Offset + 1);
				aData[i] = m_CursorInfo.m_aTargetSamplesData[m_CursorInfo.m_NumSamples - 1];
			}
			else
			{
				aTime[i] = m_CursorInfo.m_aTargetSamplesTime[SampleIndex];
				aData[i] = m_CursorInfo.m_aTargetSamplesData[SampleIndex];
			}
		}

		m_CursorInfo.m_Target = mix_polynomial(aTime, aData, CCursorInfo::SAMPLE_FRAME_WINDOW, DisplayTime, vec2(0.0f, 0.0f));
	}

	vec2 TargetCameraOffset(0, 0);
	float l = length(m_CursorInfo.m_Target);

	if(l > 0.0001f) // make sure that this isn't 0
	{
		float OffsetAmount = std::max(l - m_Snap.m_SpecInfo.m_Deadzone, 0.0f) * (m_Snap.m_SpecInfo.m_FollowFactor / 100.0f);
		TargetCameraOffset = normalize(m_CursorInfo.m_Target) * OffsetAmount;
	}

	// if we are in auto spec mode, use camera zoom to smooth out cursor transitions
	const float Zoom = (m_Camera.m_Zooming && m_Camera.m_AutoSpecCameraZooming) ? m_Camera.m_Zoom : m_Snap.m_SpecInfo.m_Zoom;
	m_CursorInfo.m_WorldTarget = m_CursorInfo.m_Position + (m_CursorInfo.m_Target - TargetCameraOffset) * Zoom + TargetCameraOffset;
}

bool CGameClient::TcTaterPlusUpdateDiagState()
{
	const int Mode = FastInputMode();
	if(g_Config.m_TcFastInputDiag == 0 || g_Config.m_TcFastInput == 0 || (Mode != 17 && Mode != 18 && Mode != 19 && Mode != 20))
	{
		for(auto &Stats : m_aTaterPlusPerfStats)
			Stats = {};
		return false;
	}
	for(auto &Stats : m_aTaterPlusPerfStats)
		Stats.SetMode(Mode);
	const int LocalId = m_Snap.m_LocalClientId;
	const int Connection = std::clamp(g_Config.m_ClDummy, 0, NUM_DUMMIES - 1);
	auto *pGraphics = Kernel()->RequestInterface<IEngineGraphics>();
	const bool Active = LocalId >= 0 && LocalId < MAX_CLIENTS &&
		Client()->State() == IClient::STATE_ONLINE && pGraphics->WindowActive() != 0 && pGraphics->WindowOpen() != 0 &&
		!IsWorldPaused() && !m_aClients[LocalId].m_Paused && !m_aClients[LocalId].m_Spec && Predict() &&
		m_Snap.m_aCharacters[LocalId].m_Active && m_Snap.m_aCharacters[LocalId].m_HasExtendedData;
	for(int i = 0; i < NUM_DUMMIES; ++i)
		if(!Active || i != Connection)
			m_aTaterPlusPerfStats[i].BreakFrameSequence();
	return Active;
}

void CGameClient::UpdateRenderedCharacters()
{
	if(g_Config.m_TcFastInputDiag == 0 || g_Config.m_TcFastInput == 0 || (FastInputMode() != 0 && FastInputMode() != 17))
		for(auto &State : m_aTaterDiagState)
			State = {};
	const bool TaterPlusPerfEnabled = TcTaterPlusUpdateDiagState();
	const bool MeasuredWork = FastInputMode() == 17 || FastInputMode() == 20;
	const int PerfConnection = std::clamp(g_Config.m_ClDummy, 0, NUM_DUMMIES - 1);
	m_aTaterPlusPerfStats[PerfConnection].m_SampleDiag = {};
	m_aTaterPlusPerfStats[PerfConnection].m_CollectSample = TaterPlusPerfEnabled;
	const bool SnapshotInputMode = IsSnapshotInputMode();
	const bool SnapshotInputOthers = SnapshotInputMode && GetFastInputOtherTicks() > 0;
	const bool PracticeActive = m_FastPractice.Active();
	const int PracticeControlledId = PracticeActive ? m_FastPractice.ControlledPracticeId() : -1;
	const int PracticePartnerId = PracticeActive ? m_FastPractice.PartnerPracticeId() : -1;
	if(SnapshotInputMode)
	{
		for(auto &Data : m_aClients)
		{
			Data.m_aSmoothStart[0] = 0;
			Data.m_aSmoothStart[1] = 0;
			if(!SnapshotInputOthers)
				Data.m_ValidAntipingSmooth = false;
		}
	}

	for(int i = 0; i < MAX_CLIENTS; i++)
	{
		const bool IsPracticeParticipant = PracticeActive && m_FastPractice.IsPracticeParticipant(i);
		if(!m_Snap.m_aCharacters[i].m_Active && !IsPracticeParticipant)
		{
			if(i == m_Snap.m_LocalClientId && TaterPlusPerfEnabled)
				m_aTaterPlusPerfStats[PerfConnection].BreakFrameSequence();
			continue;
		}
		m_aClients[i].m_RenderCur = m_Snap.m_aCharacters[i].m_Cur;
		m_aClients[i].m_RenderPrev = m_Snap.m_aCharacters[i].m_Prev;
		m_aClients[i].m_IsPredicted = false;
		m_aClients[i].m_IsPredictedLocal = false;
		vec2 UnpredPos = mix(
			vec2(m_Snap.m_aCharacters[i].m_Prev.m_X, m_Snap.m_aCharacters[i].m_Prev.m_Y),
			vec2(m_Snap.m_aCharacters[i].m_Cur.m_X, m_Snap.m_aCharacters[i].m_Cur.m_Y),
			Client()->IntraGameTick(g_Config.m_ClDummy));
		vec2 Pos = UnpredPos;
		CCharacter *pChar = IsPracticeParticipant ? m_FastPractice.PracticeWorld().GetCharacterById(i) : m_PredictedWorld.GetCharacterById(i);

		// TClient TODO: Remove
		if(i == (PracticeActive ? PracticeControlledId : m_Snap.m_LocalClientId))
			Client()->m_IsLocalFrozen = pChar && pChar->m_FreezeTime > 0;

		if(IsPracticeParticipant && pChar)
		{
			CNetObj_Character PracticePrev{};
			CNetObj_Character PracticeCur{};
			if(m_FastPractice.GetFastInputRenderCharacter(i, PracticePrev, PracticeCur))
			{
				m_aClients[i].m_RenderPrev = PracticePrev;
				m_aClients[i].m_RenderCur = PracticeCur;
			}
			else
			{
				m_aClients[i].m_PrevPredicted.Write(&m_aClients[i].m_RenderPrev);
				m_aClients[i].m_Predicted.Write(&m_aClients[i].m_RenderCur);
				m_aClients[i].m_RenderCur.m_AttackTick = pChar->GetAttackTick();
				m_aClients[i].m_RenderCur.m_Weapon = m_aClients[i].m_Predicted.m_ActiveWeapon;
			}
			m_aClients[i].m_IsPredicted = true;
			m_aClients[i].m_IsPredictedLocal = i == PracticeControlledId || i == PracticePartnerId;
			Pos = mix(
				vec2(m_aClients[i].m_RenderPrev.m_X, m_aClients[i].m_RenderPrev.m_Y),
				vec2(m_aClients[i].m_RenderCur.m_X, m_aClients[i].m_RenderCur.m_Y),
				Client()->PredIntraGameTick(g_Config.m_ClDummy));
			m_aClients[i].m_RenderPos = Pos;
			if(i == PracticeControlledId)
				m_LocalCharacterPos = Pos;
			continue;
		}

		const bool IsDummy = PredictDummy() && i == m_aLocalIds[!g_Config.m_ClDummy];
		bool AntiPingPlayer = AntiPingPlayers() == 1 || (AntiPingPlayers() >= 2 && (IsDummy || (pChar && pChar->IsInterfering())));
		if(Predict() && (i == m_Snap.m_LocalClientId || (AntiPingPlayer && !IsOtherTeam(i))) && pChar)
		{
			m_aClients[i].m_Predicted.Write(&m_aClients[i].m_RenderCur);
			m_aClients[i].m_PrevPredicted.Write(&m_aClients[i].m_RenderPrev);

			m_aClients[i].m_IsPredicted = true;

			Pos = mix(
				vec2(m_aClients[i].m_RenderPrev.m_X, m_aClients[i].m_RenderPrev.m_Y),
				vec2(m_aClients[i].m_RenderCur.m_X, m_aClients[i].m_RenderCur.m_Y),
				m_aClients[i].m_IsPredicted ? Client()->PredIntraGameTick(g_Config.m_ClDummy) : Client()->IntraGameTick(g_Config.m_ClDummy));

			if(g_Config.m_TcRemoveAnti)
				Pos = GetFreezePos(i);
			else if(g_Config.m_TcFastInput && FastInputActive(i, false) && (i == m_Snap.m_LocalClientId || IsDummy))
				Pos = GetFastInputPos(i);

			if(i == m_Snap.m_LocalClientId || IsDummy)
			{
				m_aClients[i].m_IsPredictedLocal = true;
				if(AntiPingGunfire() && ((pChar->m_NinjaJetpack && pChar->m_FreezeTime == 0) || m_Snap.m_aCharacters[i].m_Cur.m_Weapon != WEAPON_NINJA || m_Snap.m_aCharacters[i].m_Cur.m_Weapon == m_aClients[i].m_Predicted.m_ActiveWeapon))
				{
					m_aClients[i].m_RenderCur.m_AttackTick = pChar->GetAttackTick();
					if(m_Snap.m_aCharacters[i].m_Cur.m_Weapon != WEAPON_NINJA && !(pChar->m_NinjaJetpack && pChar->Core()->m_ActiveWeapon == WEAPON_GUN))
						m_aClients[i].m_RenderCur.m_Weapon = m_aClients[i].m_Predicted.m_ActiveWeapon;
				}
			}
			else
			{
				// use unpredicted values for other players
				if(!(SnapshotInputMode && SnapshotInputOthers))
				{
					m_aClients[i].m_RenderPrev.m_Angle = m_Snap.m_aCharacters[i].m_Prev.m_Angle;
					m_aClients[i].m_RenderCur.m_Angle = m_Snap.m_aCharacters[i].m_Cur.m_Angle;
				}

				if(g_Config.m_ClAntiPingSmooth && !SnapshotInputMode)
					Pos = GetSmoothPos(i);

					const bool SnowAffected = (FastInputMode() == 2 || FastInputMode() == 12) && IsSnowHookAffected(i);
					const bool LightHookLinked = FastInputMode() == 12 && IsSnowHookAffected(i);
					const bool IndependentSmooth = (FastInputMode() == 1 || FastInputMode() == 18 || FastInputMode() == 5) && FastInputActive(i, false);
					if(FastInputImmediateOthers())
						Pos = GetFastInputPos(i);
					else if(g_Config.m_TcAntiPingImproved && !LightHookLinked && (SnapshotInputMode ? SnapshotInputOthers : (m_aClients[i].m_ValidAntipingSmooth || IndependentSmooth)))
						Pos = mix(m_aClients[i].m_PrevImprovedPredPos, m_aClients[i].m_ImprovedPredPos, Client()->PredIntraGameTick(g_Config.m_ClDummy));

					if(g_Config.m_TcRemoveAnti && m_pClient->m_IsLocalFrozen)
						Pos = GetFreezePos(i);
					else if(FastInputMode() == 20 && FastInputActive(i, true))
						Pos = GetFastInputPos(i);
					else if((FastInputMode() == 6 || FastInputMode() == 14) && FastInputActive(i, true))
						Pos = ApplyAncientInputPost(i, Pos);
					else if(SnapshotInputMode && (SnapshotInputOthers || LightHookLinked) && (!g_Config.m_TcAntiPingImproved || LightHookLinked))
						Pos = GetFastInputPos(i);
					else if((FastInputActive(i, true) && (FastInputMode() == 3 || !g_Config.m_TcAntiPingImproved)) || SnowAffected)
						Pos = GetFastInputPos(i);

				if(g_Config.m_TcShowOthersGhosts && g_Config.m_TcSwapGhosts && !(m_aClients[i].m_FreezeEnd > 0 && g_Config.m_TcHideFrozenGhosts))
					Pos = UnpredPos;

				if(g_Config.m_TcUnpredOthersInFreeze && Client()->m_IsLocalFrozen)
					Pos = UnpredPos;
			}
		}
		if(i == m_Snap.m_LocalClientId && m_aClients[i].m_IsPredicted &&
			FastInputActive(i, false) && FastInputMode() != 17 && FastInputMode() != 20 && !g_Config.m_TcRemoveAnti && g_Config.m_TcHookPullVisual != 100 &&
			(m_Snap.m_aCharacters[i].m_Cur.m_HookState == HOOK_GRABBED ||
				m_Snap.m_aCharacters[i].m_Cur.m_HookState == HOOK_FLYING))
		{
			// 锚定预测位置而不是输入档严格槽位：模式 0 的严格槽位在出钩/重预测
			// 期间会间歇性读取失败，渲染位置在"缩放/不缩放"两档之间来回跳，
			// 玩家感知为"出钩就卡"。预测位置每帧必然可用，缩放连续无抖动。
			// tc_hook_pull_visual = 100 时整个块短路（原生），语义不变。
			const vec2 PredPos = m_aClients[i].m_Predicted.m_Pos;
			Pos = PredPos + (Pos - PredPos) * (g_Config.m_TcHookPullVisual / 100.0f);
		}
		if(i == m_Snap.m_LocalClientId && g_Config.m_TcFastInputDiag &&
			(FastInputMode() == 0 || FastInputMode() == 17))
		{
			if(!pChar)
				TcTaterInputDiag(i, 3, Client()->PredGameTick(g_Config.m_ClDummy), UnpredPos, Pos, Pos);
			else if(FastInputMode() == 0)
			{
				const int Index = FastInput::FinitePos(Pos) ? Collision()->GetPureMapIndex(Pos) : -1;
				const int Reason = !FastInput::FinitePos(Pos) ? 2 :
					(FastInput::TaterPlusHazardTile(Collision()->GetTileIndex(Index)) ||
					 FastInput::TaterPlusHazardTile(Collision()->GetFrontTileIndex(Index)) ? 1 : 0);
				const auto &Data = m_aClients[i];
				const vec2 Base = mix(Data.m_PrevRegularPredicted.m_Pos, Data.m_RegularPredicted.m_Pos, Client()->PredIntraGameTick(g_Config.m_ClDummy));
				TcTaterInputDiag(i, Reason, Client()->PredGameTick(g_Config.m_ClDummy), Base, Pos, Pos);
			}
		}
		if(i == m_Snap.m_LocalClientId && TaterPlusPerfEnabled)
		{
			const auto &Data = m_aClients[i];
			const vec2 RegularPos = mix(Data.m_PrevRegularPredicted.m_Pos, Data.m_RegularPredicted.m_Pos, Client()->PredIntraGameTick(g_Config.m_ClDummy));
			auto &Stats = m_aTaterPlusPerfStats[PerfConnection];
			if(pChar && Data.m_IsPredicted && m_Snap.m_aCharacters[i].m_HasExtendedData &&
				FastInput::FinitePos(Pos) && FastInput::FinitePos(RegularPos))
			{
				Stats.AddFrame(time_get(), Pos, RegularPos, m_Snap.m_aCharacters[i].m_Cur.m_HookState);
				const bool PredFrozen = pChar->m_FreezeTime > 0 || pChar->Core()->m_DeepFrozen || pChar->Core()->m_LiveFrozen;
				const bool SnapFrozen = Data.m_DeepFrozen || Data.m_LiveFrozen ||
					(Data.m_FreezeEnd > 0 && Data.m_FreezeEnd > Client()->GameTick(PerfConnection));
				// 相邻本地角色渲染采样点间隔；包含主循环等待，不是 GPU 耗时。
				const auto Frame = Stats.m_FrameDiag.AddFrame(time_get_nanoseconds().count(), PredFrozen, SnapFrozen, m_TaterPlusFrameLogLimiter);
				if(Frame.m_ShouldLog)
					log_info("tater-diag", "[DEBUG-TATER-FRAME] connection=%d interval_us=%lld prediction_us=%lld extra_us=%lld sample_us=%lld pred_change=%d snap_change=%d pred_frozen=%d snap_frozen=%d freeze_ticks=%d freeze_end=%d pred_deep=%d pred_live=%d snap_deep=%d snap_live=%d game_tick=%d pred_tick=%d freeze_adjusted=%d mode=%d ahead_ticks=%.3f frame_delta=%.2f prediction_delta=%.2f fallback_flags=%d render_id=%llu predict_includes_extra=1",
						PerfConnection, static_cast<long long>(Frame.m_IntervalUs), static_cast<long long>(MeasuredWork ? Frame.m_PredictionUs : -1),
						static_cast<long long>(MeasuredWork ? Frame.m_ExtraUs : -1), static_cast<long long>(MeasuredWork ? Frame.m_SampleUs : -1),
						Frame.m_PredFreezeChange, Frame.m_SnapFreezeChange, PredFrozen, SnapFrozen, pChar->m_FreezeTime, Data.m_FreezeEnd,
						pChar->Core()->m_DeepFrozen, pChar->Core()->m_LiveFrozen, Data.m_DeepFrozen, Data.m_LiveFrozen,
						Client()->GameTick(PerfConnection), Client()->PredGameTick(PerfConnection), g_Config.m_TcRemoveAnti,
						FastInputMode(), Stats.m_SampleDiag.m_AheadTicks, Stats.m_FrameDelta, Stats.m_PredictionDifference, Stats.m_SampleDiag.m_FallbackFlags,
						static_cast<unsigned long long>(Client()->RenderFrameId()));
			}
			else
				Stats.BreakFrameSequence();
		}
		m_aClients[i].m_RenderPos = Pos;
		if(Predict() && i == m_Snap.m_LocalClientId)
			m_LocalCharacterPos = Pos;
	}

	m_aTaterPlusPerfStats[PerfConnection].m_CollectSample = false;
	if(TaterPlusPerfEnabled && MeasuredWork)
	{
		const int64_t Now = time_get();
		const int64_t Frequency = time_freq();
		auto &Stats = m_aTaterPlusPerfStats[PerfConnection];
		if(Stats.ReadyToLog(Now, Frequency))
		{
			log_info("tater-diag", "[DEBUG-TATER-PERF] predict_calls=%d predict_us=%lld predict_max_us=%lld extra_ticks=%d extra_us=%lld extra_max_us=%lld sample_calls=%d sample_us=%lld sample_max_us=%lld scans=%d tile_reads=%d tile_cache_hits=%d fallback_hazard=%d fallback_invalid=%d frame_delta_max=%.2f prediction_delta_max=%.2f hook=%d mode=%d predict_includes_extra=1",
				Stats.m_PredictionCalls, static_cast<long long>(Stats.m_PredictionUs), static_cast<long long>(Stats.m_MaxPredictionUs),
				Stats.m_ExtraTicks, static_cast<long long>(Stats.m_ExtraTickUs), static_cast<long long>(Stats.m_MaxExtraTickUs),
				Stats.m_SampleCalls, static_cast<long long>(Stats.m_SampleUs), static_cast<long long>(Stats.m_MaxSampleUs),
				Stats.m_HazardChecks, Stats.m_TileReads, Stats.m_TileCacheHits, Stats.m_FallbackHazard, Stats.m_FallbackInvalid,
				Stats.m_MaxFrameDelta, Stats.m_MaxPredictionDifference, Stats.m_HookState, FastInputMode());
			Stats.ResetWindow(Now);
		}
	}
}

void CGameClient::HandlePredictedEvents(const int Tick)
{
	const float Alpha = 1.0f;
	const float Volume = 1.0f;

	auto EventsIterator = m_PredictedWorld.m_PredictedEvents.begin();
	while(EventsIterator != m_PredictedWorld.m_PredictedEvents.end())
	{
		if(!EventsIterator->m_Handled && EventsIterator->m_Tick <= Tick)
		{
			if(EventsIterator->m_EventId == NETEVENTTYPE_SOUNDWORLD)
			{
				if(m_GameInfo.m_RaceSounds && ((EventsIterator->m_ExtraInfo == SOUND_GUN_FIRE && !g_Config.m_SndGun) || (EventsIterator->m_ExtraInfo == SOUND_PLAYER_PAIN_LONG && !g_Config.m_SndLongPain)))
				{
					EventsIterator = m_PredictedWorld.m_PredictedEvents.erase(EventsIterator);
					continue;
				}
				m_Sounds.PlayAt(CSounds::CHN_WORLD, EventsIterator->m_ExtraInfo, 1.0f, EventsIterator->m_Pos);
			}
			else if(EventsIterator->m_EventId == NETEVENTTYPE_EXPLOSION)
			{
				// TClient 特效裁剪：预测事件来自本地角色，走 local 开关
				if(!g_Config.m_TcDisableLocalExplosion)
					m_Effects.Explosion(EventsIterator->m_Pos, Alpha);
			}
			else if(EventsIterator->m_EventId == NETEVENTTYPE_HAMMERHIT)
			{
				if(!g_Config.m_TcDisableLocalHammerHit)
					m_Effects.HammerHit(EventsIterator->m_Pos, Alpha, Volume);
			}
			else if(EventsIterator->m_EventId == NETEVENTTYPE_DAMAGEIND)
			{
				m_Effects.DamageIndicator(EventsIterator->m_Pos, direction(EventsIterator->m_ExtraInfo / 256.0f), Alpha);
			}

			EventsIterator->m_Handled = true;
			++EventsIterator;
			continue;
		}
		else if(Tick - EventsIterator->m_Tick > 3 * Client()->GameTickSpeed()) // 3 seconds
		{
			// remove too old events
			EventsIterator = m_PredictedWorld.m_PredictedEvents.erase(EventsIterator);
		}
		else
		{
			++EventsIterator;
		}
	}
}

void CGameClient::DetectStrongHook()
{
	// attempt to detect strong/weak between players
	for(int FromPlayer = 0; FromPlayer < MAX_CLIENTS; FromPlayer++)
	{
		if(!m_Snap.m_aCharacters[FromPlayer].m_Active)
			continue;
		int ToPlayer = m_Snap.m_aCharacters[FromPlayer].m_Prev.m_HookedPlayer;
		if(ToPlayer < 0 || ToPlayer >= MAX_CLIENTS || !m_Snap.m_aCharacters[ToPlayer].m_Active || ToPlayer != m_Snap.m_aCharacters[FromPlayer].m_Cur.m_HookedPlayer)
			continue;
		if(absolute(std::min(m_aLastUpdateTick[ToPlayer], m_aLastUpdateTick[FromPlayer]) - Client()->GameTick(g_Config.m_ClDummy)) < Client()->GameTickSpeed() / 4)
			continue;
		if(m_Snap.m_aCharacters[FromPlayer].m_Prev.m_Direction != m_Snap.m_aCharacters[FromPlayer].m_Cur.m_Direction || m_Snap.m_aCharacters[ToPlayer].m_Prev.m_Direction != m_Snap.m_aCharacters[ToPlayer].m_Cur.m_Direction)
			continue;

		CCharacter *pFromCharWorld = m_GameWorld.GetCharacterById(FromPlayer);
		CCharacter *pToCharWorld = m_GameWorld.GetCharacterById(ToPlayer);
		if(!pFromCharWorld || !pToCharWorld)
			continue;

		m_aLastUpdateTick[ToPlayer] = m_aLastUpdateTick[FromPlayer] = Client()->GameTick(g_Config.m_ClDummy);

		float aPredictErr[2];
		CCharacterCore ToCharCur;
		ToCharCur.Read(&m_Snap.m_aCharacters[ToPlayer].m_Cur);

		CWorldCore World;

		for(int Direction = 0; Direction < 2; Direction++)
		{
			CCharacterCore ToChar = pFromCharWorld->GetCore();
			ToChar.Init(&World, Collision(), &m_Teams);
			World.m_apCharacters[ToPlayer] = &ToChar;
			ToChar.Read(&m_Snap.m_aCharacters[ToPlayer].m_Prev);

			CCharacterCore FromChar = pFromCharWorld->GetCore();
			FromChar.Init(&World, Collision(), &m_Teams);
			World.m_apCharacters[FromPlayer] = &FromChar;
			FromChar.Read(&m_Snap.m_aCharacters[FromPlayer].m_Prev);

			for(int Tick = Client()->PrevGameTick(g_Config.m_ClDummy); Tick < Client()->GameTick(g_Config.m_ClDummy); Tick++)
			{
				if(Direction == 0)
				{
					FromChar.Tick(false);
					ToChar.Tick(false);
				}
				else
				{
					ToChar.Tick(false);
					FromChar.Tick(false);
				}
				FromChar.Move();
				FromChar.Quantize();
				ToChar.Move();
				ToChar.Quantize();
			}
			aPredictErr[Direction] = distance(ToChar.m_Vel, ToCharCur.m_Vel);
		}
		const float LOW = 0.0001f;
		const float HIGH = 0.07f;
		if(aPredictErr[1] < LOW && aPredictErr[0] > HIGH)
		{
			if(m_CharOrder.HasStrongAgainst(ToPlayer, FromPlayer))
			{
				if(ToPlayer != m_Snap.m_LocalClientId)
					m_CharOrder.GiveWeak(ToPlayer);
				else
					m_CharOrder.GiveStrong(FromPlayer);
			}
		}
		else if(aPredictErr[0] < LOW && aPredictErr[1] > HIGH)
		{
			if(m_CharOrder.HasStrongAgainst(FromPlayer, ToPlayer))
			{
				if(ToPlayer != m_Snap.m_LocalClientId)
					m_CharOrder.GiveStrong(ToPlayer);
				else
					m_CharOrder.GiveWeak(FromPlayer);
			}
		}
	}
}

vec2 CGameClient::GetSmoothPos(int ClientId)
{
	const int Mode = FastInputMode();
	auto *pDiag = g_Config.m_TcFastInputDiag != 0 && Mode == 18 ? m_aTaterPlusPerfStats[std::clamp(g_Config.m_ClDummy, 0, NUM_DUMMIES - 1)].SampleDiag(ClientId == m_Snap.m_LocalClientId) : nullptr;
	const bool Active = FastInputActive(ClientId, false);
	const bool Local = IsFastInputLocal(ClientId);
	const bool SnapshotInputMode = IsSnapshotInputMode();
	const int OtherTicks = GetFastInputOtherTicks();
	const vec2 BasePos = mix(m_aClients[ClientId].m_PrevPredicted.m_Pos, m_aClients[ClientId].m_Predicted.m_Pos, Client()->PredIntraGameTick(g_Config.m_ClDummy));
	if(Active && SnapshotInputMode && (Local || OtherTicks > 0 || (Mode == 12 && TcLightIsHookLinkedClient(ClientId))))
		return GetFastInputPos(ClientId);
	if(Active && !Local && ((Mode == 3 && OtherTicks > 0) || FastInputImmediateOthers()))
		return GetFastInputPos(ClientId);
	const int ExtraTicks = Active ? (Local ? GetFastInputPredictionTicks() : OtherTicks) : 0;
	const int UpperTick = Client()->PredGameTick(g_Config.m_ClDummy) + ExtraTicks;
	vec2 Pos = BasePos;
	// Ancient 的动态量每次调用只计算一次，两轴共享同一份 EMA 结果。
	const float AncientAmount = Active && Mode == 6 ? GetAncientInputAmount(ClientId) : 0.0f;
	auto ApplyOffset = [&](int &Tick, float &Intra) {
		if(Active && Mode == 6)
			FastInput::OffsetAncient(AncientAmount, Tick, Intra);
		else
			ApplyFastInputOffset(ClientId, Tick, Intra);
	};
	if(Active && (Mode == 1 || Mode == 18 || Mode == 5 || Mode == 6 || Mode == 8))
	{
		int Tick = Client()->PredGameTick(g_Config.m_ClDummy);
		float Intra = Client()->PredIntraGameTick(g_Config.m_ClDummy);
		ApplyOffset(Tick, Intra);
		const int InterpolationMode = Mode == 5 ? g_Config.m_TcSalatikInputInterpolation : Mode == 8 ? g_Config.m_TcBestInputInterpolation : 0;
		if(!ReadFastInputPos(ClientId, Tick, Intra, UpperTick, Pos, InterpolationMode) && pDiag)
			pDiag->m_FallbackFlags |= FastInput::CTaterPlusSampleDiag::INVALID_SLOTS;
	}
	const int64_t Now = time_get();
	for(int Axis = 0; Axis < 2; Axis++)
	{
		const int64_t Len = std::clamp(m_aClients[ClientId].m_aSmoothLen[Axis], (int64_t)1, time_freq());
		const int64_t TimePassed = Now - m_aClients[ClientId].m_aSmoothStart[Axis];
		if(!in_range(TimePassed, (int64_t)0, Len - 1))
			continue;
		// TClient: tc_input_linear_visual（对齐 Nova nc_input_linear_visual）开启时跳过平滑追赶，
		// 用恒定速率（线性）插值渲染，纯视觉；MixAmount=0 时 GetSmoothTick 回到原始渲染时间。
		const float MixAmount = g_Config.m_TcInputLinearVisual ? 0.0f : 1.0f - std::pow(1.0f - TimePassed / (float)Len, 1.2f);
		int Tick;
		float Intra;
		Client()->GetSmoothTick(&Tick, &Intra, MixAmount);
		if(Active && (Mode == 0 || Mode == 7))
		{
			if(ClientId != m_Snap.m_LocalClientId && FastInputActive(ClientId, true) && ExtraTicks > 0)
				Tick += ExtraTicks;
		}
		else if(Active && Mode != 3)
			ApplyOffset(Tick, Intra);
		vec2 Candidate;
		if(ReadFastInputPos(ClientId, Tick, Intra, UpperTick, Candidate))
		{
			if(Active && (Mode == 5 || Mode == 8))
			{
				const float Prev = m_aClients[ClientId].m_aPredPos[(Tick - 1) % 200][Axis];
				const float Cur = m_aClients[ClientId].m_aPredPos[Tick % 200][Axis];
				const int InterpolationMode = Mode == 5 ? g_Config.m_TcSalatikInputInterpolation : g_Config.m_TcBestInputInterpolation;
				Candidate[Axis] = mix(Prev, Cur, FastInput::InterpolationIntra(Intra, std::abs(Cur - Prev), InterpolationMode));
			}
			Pos[Axis] = Candidate[Axis];
		}
		else if(pDiag)
			pDiag->m_FallbackFlags |= FastInput::CTaterPlusSampleDiag::INVALID_SLOTS;
	}
	return Pos;
}

vec2 CGameClient::GetFastInputPos(int ClientId)
{
	const int Mode = FastInputMode();
	auto *pDiag = g_Config.m_TcFastInputDiag != 0 && Mode == 19 ? m_aTaterPlusPerfStats[std::clamp(g_Config.m_ClDummy, 0, NUM_DUMMIES - 1)].SampleDiag(ClientId == m_Snap.m_LocalClientId) : nullptr;
	const bool Local = IsFastInputLocal(ClientId);
	const bool LightAncientActive = Mode == 14 && FastInputActive(ClientId, !Local);
	const float LightAncientAmount = LightAncientActive ? GetAncientInputAmount(ClientId) : 0.0f;
	if(FastInputActive(ClientId, false) && (Mode == 1 || Mode == 18 || Mode == 5))
		return GetSmoothPos(ClientId);
	if(FastInputActive(ClientId, !IsFastInputLocal(ClientId)) && Mode == 7)
		return GetFInputPos(ClientId);
	int Tick = Client()->PredGameTick(g_Config.m_ClDummy);
	float Intra = Client()->PredIntraGameTick(g_Config.m_ClDummy);
	vec2 Pos = (Mode == 11 || Mode == 20) ? m_aClients[ClientId].m_RegularPredicted.m_Pos :
		mix(m_aClients[ClientId].m_PrevPredicted.m_Pos, m_aClients[ClientId].m_Predicted.m_Pos, Intra);
	if(Mode == 11 || Mode == 20)
	{
		vec2 Candidate = Pos;
		if(SnapshotTryGetPredPos(ClientId, Tick, Intra, Candidate) && (Mode == 11 || FastInput::FinitePos(Candidate)))
			Pos = Candidate;
	}
	if(!FastInputActive(ClientId, !Local) && !((Mode == 2 || Mode == 12) && IsSnowHookAffected(ClientId)))
		return Pos;
	if(Mode == 20)
		return TcCloudPlusSamplePos(ClientId, Tick, Intra, Pos);
	if(Mode == 14)
		return TcBclAncientSamplePos(ClientId, GetAncientInputAmount(ClientId), true, Tick, Intra);
	if(Mode == 17)
	{
		const auto &Data = m_aClients[ClientId];
		Pos = mix(Data.m_PrevRegularPredicted.m_Pos, Data.m_RegularPredicted.m_Pos, Intra);
		return TcTaterPlusSamplePos(ClientId, Tick, Intra, Pos);
	}
		if(Mode == 16 || Mode == 19)
		{
			// 偏移后严格槽采样；曲线和位置钳制按所选 NovaPilot 模式的独立开关控制。
			ApplyFastInputOffset(ClientId, Tick, Intra);
			TcNovaPilotSamplePos(ClientId, Tick, Intra, Pos, pDiag);
			return Pos;
		}

	if(LightAncientActive)
		FastInput::OffsetTicks(LightAncientAmount * std::max(1, Client()->GameTickSpeed()) / 1000.0f, Tick, Intra);
	else
		ApplyFastInputOffset(ClientId, Tick, Intra);
	if(IsSnapshotInputMode())
		SnapshotTryGetPredPos(ClientId, Tick, Intra, Pos);
	else
	{
		const int ExtraTicks = Local ? GetFastInputPredictionTicks() : GetFastInputOtherTicks();
		const int InterpolationMode = Mode == 8 ? g_Config.m_TcBestInputInterpolation : 0;
		ReadFastInputPos(ClientId, Tick, Intra, Client()->PredGameTick(g_Config.m_ClDummy) + ExtraTicks, Pos, InterpolationMode);
	}
	if(LightAncientActive)
	{
		const auto &Data = m_aClients[ClientId];
		const vec2 Regular = Data.m_RegularPredicted.m_Pos;
		if(Data.m_Predicted.m_FreezeEnd != Data.m_RegularPredicted.m_FreezeEnd || Data.m_Predicted.m_HookState != Data.m_RegularPredicted.m_HookState || Data.m_Predicted.HookedPlayer() != Data.m_RegularPredicted.HookedPlayer())
			return Regular;
		vec2 Delta = Pos - Regular;
		const float Cap = std::max(24.0f, 18.0f + length(Data.m_RegularPredicted.m_Vel) * (LightAncientAmount / 1000.0f) * 1.75f);
		const float Length = length(Delta);
		if(Length > Cap && Length > 0.0f)
			Pos = Regular + Delta * (Cap / Length);
	}
	return Pos;
}

vec2 CGameClient::GetFreezePos(int ClientId)
{
	const int Mode = FastInputMode();
	auto *pDiag = g_Config.m_TcFastInputDiag != 0 && (Mode == 18 || Mode == 19) ? m_aTaterPlusPerfStats[std::clamp(g_Config.m_ClDummy, 0, NUM_DUMMIES - 1)].SampleDiag(ClientId == m_Snap.m_LocalClientId) : nullptr;
	const bool Active = FastInputActive(ClientId, false);
	const bool Local = IsFastInputLocal(ClientId);
	if((IsSnapshotInputMode() && Active) || (Mode == 3 && Active && !Local))
	{
		if(Mode >= 12 && Mode <= 14 && !Local && (FastInputActive(ClientId, true) || (Mode == 12 && TcLightIsHookLinkedClient(ClientId))))
			return GetFastInputPos(ClientId);

		vec2 Pos = mix(m_aClients[ClientId].m_PrevPredicted.m_Pos, m_aClients[ClientId].m_Predicted.m_Pos, Client()->PredIntraGameTick(g_Config.m_ClDummy));
		CCharacter *pChar = m_PredictedWorld.GetCharacterById(m_Snap.m_LocalClientId);
		CCharacter *pExtraChar = m_ExtraPredictedWorld.GetCharacterById(m_Snap.m_LocalClientId);
		int AdjustTicks = 0;
		int FreezeTime = 0;
		if(pExtraChar && pChar)
		{
			AdjustTicks = pChar->m_FreezeAccumulation;
			if(pExtraChar->m_AliveAccumulation > 0)
				AdjustTicks -= pExtraChar->m_AliveAccumulation;
			AdjustTicks = std::max(AdjustTicks, 0);
			FreezeTime = pChar->m_FreezeTime;
			AdjustTicks = std::min(FreezeTime, AdjustTicks);
		}
		float MixAmount = 1.0f;
		if(g_Config.m_TcRemoveAnti && pChar && AdjustTicks > 0 && FreezeTime > 0)
			MixAmount = mix(0.0f, 1.0f, 1.0f - AdjustTicks / (float)g_Config.m_TcUnfreezeLagDelayTicks);
		int Tick;
		float Intra;
		Client()->GetSmoothFreezeTick(&Tick, &Intra, MixAmount);
		m_SmoothTick = Tick;
		m_SmoothIntraTick = Intra;
		if(Mode == 20)
		{
			vec2 Regular = m_aClients[ClientId].m_RegularPredicted.m_Pos;
			vec2 Candidate = Regular;
			if(SnapshotTryGetPredPos(ClientId, Client()->PredGameTick(g_Config.m_ClDummy), Client()->PredIntraGameTick(g_Config.m_ClDummy), Candidate) && FastInput::FinitePos(Candidate))
				Regular = Candidate;
			return TcCloudPlusSamplePos(ClientId, Tick, Intra, Regular);
		}
		if(Mode == 14 && Local)
			return TcBclAncientSamplePos(ClientId, GetAncientInputAmount(ClientId), true, Tick, Intra);
		ApplyFastInputOffset(ClientId, Tick, Intra);
			if((Mode == 16 || Mode == 19) && FastInputActive(ClientId, !Local))

		{
			TcNovaPilotSamplePos(ClientId, Tick, Intra, Pos, pDiag);
			return Pos;
		}
		const int Ticks = (Mode == 12 || Local) ? GetFastInputPredictionTicks() : GetFastInputOtherTicks();
		ReadFastInputPos(ClientId, Tick, Intra, Client()->PredGameTick(g_Config.m_ClDummy) + Ticks, Pos);
		return Pos;
	}
	if(Active && !Local && ((Mode == 3 && GetFastInputOtherTicks() > 0) || FastInputImmediateOthers()))
		return GetFastInputPos(ClientId);

	const auto &Data = m_aClients[ClientId];
	vec2 Pos = mix(Data.m_PrevPredicted.m_Pos, Data.m_Predicted.m_Pos, Client()->PredIntraGameTick(g_Config.m_ClDummy));
	CCharacter *pChar = m_PredictedWorld.GetCharacterById(m_Snap.m_LocalClientId);
	CCharacter *pExtraChar = m_ExtraPredictedWorld.GetCharacterById(m_Snap.m_LocalClientId);

	// 保留原来的解冻恢复计算；记录的时间始终是快输偏移之前的时间。
	auto GetFreezeTime = [&](int &Tick, float &Intra) {
		int AdjustTicks = 0;
		int FreezeTime = 0;
		const int DelayTicks = g_Config.m_TcUnfreezeLagDelayTicks;
		if(pExtraChar && pChar)
		{
			AdjustTicks = pChar->m_FreezeAccumulation;
			if(pExtraChar->m_AliveAccumulation > 0)
				AdjustTicks -= pExtraChar->m_AliveAccumulation;
			AdjustTicks = std::max(AdjustTicks, 0);
			FreezeTime = pChar->m_FreezeTime;
			AdjustTicks = std::min(FreezeTime, AdjustTicks);
		}
		float MixAmount = 1.0f;
		if(g_Config.m_TcRemoveAnti && pChar && AdjustTicks > 0 && FreezeTime > 0)
			MixAmount = mix(0.0f, 1.0f, 1.0f - AdjustTicks / (float)DelayTicks);
		Client()->GetSmoothFreezeTick(&Tick, &Intra, MixAmount);
		m_SmoothTick = Tick;
		m_SmoothIntraTick = Intra;
	};

	const int ExtraTicks = Active && Mode == 3 && !Local ? GetFastInputOtherTicks() : GetFastInputPredictionTicks();
	const int UpperTick = Client()->PredGameTick(g_Config.m_ClDummy) + ExtraTicks;

	// 冻结补偿只调整基础时间线，不能丢弃所选快速输入的偏移。
	// Meow 不依赖普通 AntiPing 平滑窗口；Best/Saiko/Delta/Cloud 也必须参与采样。
	if(Active && (Mode == 1 || Mode == 18 || (Mode >= 8 && Mode <= 11)))
	{
		int Tick;
		float Intra;
		GetFreezeTime(Tick, Intra);
		ApplyFastInputOffset(ClientId, Tick, Intra);
		const int MaxTick = Client()->PredGameTick(g_Config.m_ClDummy) + (Local ? GetFastInputPredictionTicks() : GetFastInputOtherTicks());
		if(Tick > 0 && Tick <= MaxTick && Data.m_aPredTick[(Tick - 1) % 200] == Tick - 1 && Data.m_aPredTick[Tick % 200] == Tick)
		{
			const vec2 Prev = Data.m_aPredPos[(Tick - 1) % 200];
			const vec2 Cur = Data.m_aPredPos[Tick % 200];
				if(Mode == 8 && (Local || FastInputActive(ClientId, true)))
					Intra = FastInput::InterpolationIntra(Intra, distance(Prev, Cur), g_Config.m_TcBestInputInterpolation);
			Pos = mix(Prev, Cur, Intra);
		}
		else if(pDiag)
			pDiag->m_FallbackFlags |= FastInput::CTaterPlusSampleDiag::INVALID_SLOTS;
		return Pos;
	}

	if(Active && Mode == 5)
	{
		// Salatik 的初始位置严格匹配两个槽号，此阶段没有额外上界判断。
		int Tick = Client()->PredGameTick(g_Config.m_ClDummy);
		float Intra = Client()->PredIntraGameTick(g_Config.m_ClDummy);
		ApplyFastInputOffset(ClientId, Tick, Intra);
		if(Tick > 0)
		{
			const int Prev = (Tick - 1) % 200;
			const int Cur = Tick % 200;
			if(Data.m_aPredTick[Prev] == Tick - 1 && Data.m_aPredTick[Cur] == Tick)
			{
				const float Weight = FastInput::SalatikIntra(Intra, distance(Data.m_aPredPos[Prev], Data.m_aPredPos[Cur]), g_Config.m_TcSalatikInputInterpolation);
				Pos = mix(Data.m_aPredPos[Prev], Data.m_aPredPos[Cur], Weight);
			}
		}
	}

	if(Active && (Mode == 1 || Mode == 18 || Mode == 2 || Mode == 5))
	{
		// 仅 Meow 用逐轴时间窗；Snow、Salatik 每个轴都重新取得冻结时间。
		const int64_t Now = (Mode == 1 || Mode == 18) ? time_get() : 0;
		for(int Axis = 0; Axis < 2; Axis++)
		{
			if(Mode == 1 || Mode == 18)
			{
				const int64_t Len = std::clamp(Data.m_aSmoothLen[Axis], (int64_t)1, time_freq());
				const int64_t TimePassed = Now - Data.m_aSmoothStart[Axis];
				if(!in_range(TimePassed, (int64_t)0, Len - 1))
					continue;
			}
			int Tick;
			float Intra;
			GetFreezeTime(Tick, Intra);
			// Snow 的受影响角色和钩偏移分支由统一分发负责。
			ApplyFastInputOffset(ClientId, Tick, Intra);
			vec2 Candidate;
			if(ReadFastInputPos(ClientId, Tick, Intra, UpperTick, Candidate))
			{
				if(Mode == 5)
				{
					// 后续逐轴读采用范围界，曲线距离是该轴差值而非二维长度。
					const float Prev = Data.m_aPredPos[(Tick - 1) % 200][Axis];
					const float Cur = Data.m_aPredPos[Tick % 200][Axis];
					Candidate[Axis] = mix(Prev, Cur, FastInput::SalatikIntra(Intra, std::abs(Cur - Prev), g_Config.m_TcSalatikInputInterpolation));
				}
				Pos[Axis] = Candidate[Axis];
			}
		}
		return Pos;
	}

	int Tick;
	float Intra;
	GetFreezeTime(Tick, Intra);
	if(Mode == 17 && FastInputActive(ClientId, !Local))
	{
		const vec2 Regular = mix(Data.m_PrevRegularPredicted.m_Pos, Data.m_RegularPredicted.m_Pos, Client()->PredIntraGameTick(g_Config.m_ClDummy));
		return TcTaterPlusSamplePos(ClientId, Tick, Intra, Regular);
	}
	if(Active && (Mode == 3 || Mode == 6 || Mode == 15))
	{
		// 冻结补偿保留各模式偏移；Next 的额外一 tick 仅扩展预测上界。
		ApplyFastInputOffset(ClientId, Tick, Intra);
		ReadFastInputPos(ClientId, Tick, Intra, UpperTick, Pos);
		return Pos;
	}

	// Tater/F 与无快输模式共用尾部；F 冻结路径不使用渲染残差限幅。
	int WholeTicks = 0;
	float Fraction = 0.0f;
	if(Active && Mode == 7)
	{
		float Whole;
		Fraction = std::modf(g_Config.m_TcFInput / 1000.0f, &Whole);
		WholeTicks = static_cast<int>(Whole);
	}
	else if(Active && Mode == 0)
	{
		WholeTicks = g_Config.m_TcFastInputAmount / 20;
		Fraction = (g_Config.m_TcFastInputAmount % 20) / 20.0f;
	}
	float Carry;
	const float FinalIntra = std::modf(Intra + Fraction, &Carry);
	const int OffsetTicks = WholeTicks + static_cast<int>(Carry);
	if(Active && (Mode == 0 || Mode == 7) && (Local || FastInputActive(ClientId, true)))
	{
		Tick += OffsetTicks;
		Intra = FinalIntra;
	}
	const int FinalUpperTick = Client()->PredGameTick(g_Config.m_ClDummy) + (Active && Mode == 7 ? ExtraTicks : OffsetTicks);
	ReadFastInputPos(ClientId, Tick, Intra, FinalUpperTick, Pos);
	return Pos;
}

// 快速输入：Tater/Ancient/钩偏移用毫秒，其余直接换算为 tick。

int CGameClient::FastInputMode() const
{
	return g_Config.m_TcFastInputMode;
}

bool CGameClient::HasSnowHookInteraction(int ClientId) const
{
	const int Mode = FastInputMode();
	if(!g_Config.m_TcFastInput || (Mode != 2 && Mode != 12) ||
		(Mode == 2 ? g_Config.m_TcSnowInput : g_Config.m_TcLightInput) <= 0)
		return false;
	if(ClientId < 0 || ClientId >= MAX_CLIENTS)
		return false;
	if(!m_Snap.m_aCharacters[ClientId].m_Active)
		return false;
	auto HookedOrHookActive = [](int HookState, int HookedPlayer) {
		return (HookState != -1 && HookState != 0) || HookedPlayer >= 0;
	};
	if(HookedOrHookActive(m_Snap.m_aCharacters[ClientId].m_Cur.m_HookState, m_Snap.m_aCharacters[ClientId].m_Cur.m_HookedPlayer))
		return true;
	if(HookedOrHookActive(m_Snap.m_aCharacters[ClientId].m_Prev.m_HookState, m_Snap.m_aCharacters[ClientId].m_Prev.m_HookedPlayer))
		return true;
	if(m_aClients[ClientId].m_Predicted.m_HookState != -1 && m_aClients[ClientId].m_Predicted.m_HookState != 0)
		return true;
	if(m_aClients[ClientId].m_Predicted.HookedPlayer() >= 0)
		return true;
	if(m_aClients[ClientId].m_PrevPredicted.m_HookState != -1 && m_aClients[ClientId].m_PrevPredicted.m_HookState != 0)
		return true;
	if(m_aClients[ClientId].m_PrevPredicted.HookedPlayer() >= 0)
		return true;
	for(int j = 0; j < MAX_CLIENTS; j++)
	{
		if(j == ClientId || !m_Snap.m_aCharacters[j].m_Active)
			continue;
		if(m_Snap.m_aCharacters[j].m_Cur.m_HookedPlayer == ClientId ||
			m_Snap.m_aCharacters[j].m_Prev.m_HookedPlayer == ClientId ||
			m_aClients[j].m_Predicted.HookedPlayer() == ClientId ||
			m_aClients[j].m_PrevPredicted.HookedPlayer() == ClientId)
			return true;
	}
	return false;
}

bool CGameClient::IsSnowHookActive() const
{
	const int Mode = FastInputMode();
	if(!g_Config.m_TcFastInput || (Mode != 2 && Mode != 12) ||
		(Mode == 2 ? g_Config.m_TcSnowInput : g_Config.m_TcLightInput) <= 0)
		return false;
	if(HasSnowHookInteraction(m_Snap.m_LocalClientId))
		return true;
	if(PredictDummy() && HasSnowHookInteraction(m_aLocalIds[!g_Config.m_ClDummy]))
		return true;
	return false;
}

bool CGameClient::IsSnowHookAffected(int ClientId) const
{
	if(!IsSnowHookActive() || ClientId < 0 || ClientId >= MAX_CLIENTS || !m_Snap.m_aCharacters[ClientId].m_Active)
		return false;
	if(IsFastInputLocal(ClientId))
		return true;
	const int aLocalIds[] = {m_Snap.m_LocalClientId, PredictDummy() ? m_aLocalIds[!g_Config.m_ClDummy] : -1};
	const auto Hooks = [&](int From, int To) {
		return m_aClients[From].m_Predicted.HookedPlayer() == To ||
			m_aClients[From].m_PrevPredicted.HookedPlayer() == To ||
			m_Snap.m_aCharacters[From].m_Prev.m_HookedPlayer == To ||
			m_Snap.m_aCharacters[From].m_Cur.m_HookedPlayer == To;
	};
	for(int LocalId : aLocalIds)
	{
		if(LocalId >= 0 && LocalId < MAX_CLIENTS && m_Snap.m_aCharacters[LocalId].m_Active &&
			(Hooks(LocalId, ClientId) || Hooks(ClientId, LocalId)))
			return true;
	}
	return false;
}

// TClient: Light(mode 12) 钩链检测——忠实移植 BestClient-Light CLightInput（c56daba94）。
// 之前复用 Snow 的 IsSnowHookActive/GetSnowHookTicks 属于移植简化，与原版语义不同：
// 原版有 8 条件钩状态检测（core/snap/双向 HookedPlayer 搜索）与独立的 HookTickOffset 公式。
int CGameClient::TcLightHookAmountMs() const
{
	if(g_Config.m_TcLightInputHook)
		return g_Config.m_TcLightInputHookAmount;
	return (g_Config.m_TcLightInput + 2) / 5;
}

int CGameClient::TcLightHookTickOffset() const
{
	return (TcLightHookAmountMs() + 19) / 20;
}

bool CGameClient::TcLightUseHookLogic() const
{
	if(!IsSnapshotInputMode() || FastInputMode() != 12)
		return false;
	if(TcLightIsHookClient(m_Snap.m_LocalClientId))
		return true;
	if(PredictDummy())
		return TcLightIsHookClient(m_aLocalIds[!g_Config.m_ClDummy]);
	return false;
}

bool CGameClient::TcLightIsHookClient(int ClientId) const
{
	if(FastInputMode() != 12 || ClientId < 0 || ClientId >= MAX_CLIENTS || !m_Snap.m_aCharacters[ClientId].m_Active)
		return false;
	const auto HasCoreHook = [](const CCharacterCore &Core) {
		return Core.m_HookState != HOOK_IDLE && Core.m_HookState != HOOK_RETRACTED;
	};
	const auto HasSnapHook = [](const CNetObj_Character &Char) {
		return Char.m_HookState != HOOK_IDLE && Char.m_HookState != HOOK_RETRACTED;
	};
	if(HasCoreHook(m_aClients[ClientId].m_Predicted) ||
		HasCoreHook(m_aClients[ClientId].m_PrevPredicted) ||
		HasSnapHook(m_Snap.m_aCharacters[ClientId].m_Cur) ||
		HasSnapHook(m_Snap.m_aCharacters[ClientId].m_Prev) ||
		m_aClients[ClientId].m_Predicted.HookedPlayer() >= 0 ||
		m_aClients[ClientId].m_PrevPredicted.HookedPlayer() >= 0 ||
		m_Snap.m_aCharacters[ClientId].m_Cur.m_HookedPlayer >= 0 ||
		m_Snap.m_aCharacters[ClientId].m_Prev.m_HookedPlayer >= 0)
		return true;
	for(int i = 0; i < MAX_CLIENTS; i++)
	{
		if(i == ClientId || !m_Snap.m_aCharacters[i].m_Active)
			continue;
		if(m_aClients[i].m_Predicted.HookedPlayer() == ClientId ||
			m_aClients[i].m_PrevPredicted.HookedPlayer() == ClientId ||
			m_Snap.m_aCharacters[i].m_Cur.m_HookedPlayer == ClientId ||
			m_Snap.m_aCharacters[i].m_Prev.m_HookedPlayer == ClientId)
			return true;
	}
	return false;
}

bool CGameClient::TcLightIsHookLinkedClient(int ClientId) const
{
	if(!TcLightUseHookLogic() || ClientId < 0 || ClientId >= MAX_CLIENTS || !m_Snap.m_aCharacters[ClientId].m_Active)
		return false;
	if(IsFastInputLocal(ClientId))
		return true;
	const auto HooksPlayer = [&](int From, int To) {
		if(From < 0 || From >= MAX_CLIENTS || To < 0 || To >= MAX_CLIENTS || !m_Snap.m_aCharacters[From].m_Active)
			return false;
		return m_aClients[From].m_Predicted.HookedPlayer() == To ||
		       m_aClients[From].m_PrevPredicted.HookedPlayer() == To ||
		       m_Snap.m_aCharacters[From].m_Cur.m_HookedPlayer == To ||
		       m_Snap.m_aCharacters[From].m_Prev.m_HookedPlayer == To;
	};
	const int aLocalIds[] = {m_Snap.m_LocalClientId, PredictDummy() ? m_aLocalIds[!g_Config.m_ClDummy] : -1};
	for(const int LocalId : aLocalIds)
	{
		if(LocalId >= 0 && LocalId < MAX_CLIENTS && m_Snap.m_aCharacters[LocalId].m_Active &&
			(HooksPlayer(LocalId, ClientId) || HooksPlayer(ClientId, LocalId)))
			return true;
	}
	return false;
}
int CGameClient::GetSnowHookTicks() const
{
	// Snow 钩子交互：X = hook_amount(毫秒) 或 (snow_input+2)/5；tick = (X+19)/20 = ceil(X/20)
	int X = FastInputMode() == 12 ?
		(g_Config.m_TcLightInputHook ? g_Config.m_TcLightInputHookAmount : (g_Config.m_TcLightInput + 2) / 5) :
		(g_Config.m_TcSnowInputHookAmountEnabled ? g_Config.m_TcSnowInputHookAmount : (g_Config.m_TcSnowInput + 2) / 5);
	return (X + 19) / 20;
}

bool CGameClient::FastInputActive(int ClientId, bool Others) const
{
	if(!g_Config.m_TcFastInput)
		return false;
	switch(FastInputMode())
	{
	case 0: // Tater = 原版
		return Others ? g_Config.m_TcFastInputOthers : true;
	case 1: // Meow
		return g_Config.m_TcMeowInput > 0 && (Others ? g_Config.m_TcMeowInputOthers : true);
	case 18: // Meow+：参数和 Meow 完全分离。
		return g_Config.m_TcMeowPlusInput > 0 && (!Others || g_Config.m_TcMeowPlusInputOthers != 0);
	case 2: // Snow
		return g_Config.m_TcSnowInput > 0 && (Others ? g_Config.m_TcSnowInputOthers : true);
	case 3: // Next
		return g_Config.m_TcNextInput > 0 && (Others ? g_Config.m_TcNextInputOthers : true);
	case 5: // Salatik
		return g_Config.m_TcSalatikInputOffset > 0 && (Others ? g_Config.m_TcSalatikInputOthers : true);
	case 6: // Ancient
		return std::clamp(g_Config.m_TcAncientInput, 0, 100) > 0 &&
			(!Others || (g_Config.m_TcAncientInputOthers && std::clamp(g_Config.m_TcAncientInputOthersAmount, 0, 100) > 0));
	case 7: // F
		return g_Config.m_TcFInput > 0 && (Others ? g_Config.m_TcFInputOthers : true);
	case 8: // Best
		return g_Config.m_TcBestInput > 0 && (Others ? g_Config.m_TcBestInputOthers : true);
	case 9: // Saiko
		return g_Config.m_TcSaikoInput > 0 && (Others ? g_Config.m_TcSaikoInputOthers : true);
	case 10: // Delta
		return g_Config.m_TcDeltaInput > 0 && (Others ? g_Config.m_TcDeltaInputOthers : true);
	case 11: // Cloud
		return g_Config.m_TcCloudInput > 0 && (Others ? g_Config.m_TcCloudInputOthers : true);
	case 20: // Cloud+：独立参数，保留 Cloud 的快照输入管线。
		return g_Config.m_TcCloudPlusInput > 0 && (!Others || g_Config.m_TcCloudPlusInputOthers != 0);
	case 12: // Light
		return g_Config.m_TcLightInput > 0 && (Others ? g_Config.m_TcLightInputOthers : true);
	case 13: // Azure
		return g_Config.m_TcAzureInput > 0 && (Others ? g_Config.m_TcAzureInputOthers : true);
	case 14: // BestClient-Light Ancient
		return g_Config.m_TcLightAncientInput > 0 && (!Others || (g_Config.m_TcLightAncientInputOthers && g_Config.m_TcLightAncientInputOthersAmount > 0));
	case 15: // Fast (JuKKi)：本机量>0，他人按开关（Nova 0x14020f290/0x1402103f0）
		return g_Config.m_TcJukkiInput > 0 && (Others ? g_Config.m_TcJukkiInputOthers : true);
		case 16: // NovaPilot：本机量>0，他人按开关（Nova nc_novapilot_input_others）
			return g_Config.m_TcNovapilotInput > 0 && (Others ? g_Config.m_TcNovapilotInputOthers : true);
		case 19: // NovaPilot+：复用 NovaPilot 算法，参数与原模式完全独立。
			return g_Config.m_TcNovapilotPlusInput > 0 && (Others ? g_Config.m_TcNovapilotPlusInputOthers : true);
		case 17: // Tater+：独立参数，不读取原 Tater 的量和 others 开关。

		return g_Config.m_TcTaterPlusInput > 0 && (!Others || g_Config.m_TcTaterPlusInputOthers);
	default:
		return false;
	}
}

bool CGameClient::IsSnapshotInputMode() const
{
	if(m_Snap.m_LocalClientId < 0 || !FastInputActive(m_Snap.m_LocalClientId, false))
		return false;
	const int Mode = FastInputMode();
	// NovaPilot / NovaPilot+ 走严格槽读取 + Catmull-Rom/钳制渲染管线。
	return (Mode >= 11 && Mode <= 14) || Mode == 16 || Mode == 19 || Mode == 20;
}

bool CGameClient::FastInputImmediateOthers() const
{
	const int Mode = FastInputMode();
	return Mode >= 8 && Mode <= 10 && GetFastInputOtherTicks() > 0;
}

int CGameClient::SnapshotInputMaxTick(int ClientId) const
{
	const int BaseTick = Client()->PredGameTick(g_Config.m_ClDummy);
	if(!IsSnapshotInputMode())
		return BaseTick;
	if(FastInputMode() == 12)
		return BaseTick + (TcLightUseHookLogic() ? TcLightHookTickOffset() : static_cast<int>(std::ceil(g_Config.m_TcLightInput / 100.0f)));
	if(FastInputMode() == 16 || FastInputMode() == 19)
		return BaseTick + static_cast<int>(std::ceil(TcNovaPilotTickOffset()));
	return BaseTick + (IsFastInputLocal(ClientId) ? GetFastInputPredictionTicks() : GetFastInputOtherTicks());
}

bool CGameClient::SnapshotTryGetPredPos(int ClientId, int Tick, float Intra, vec2 &Pos) const
{
	if(!IsSnapshotInputMode() || ClientId < 0 || ClientId >= MAX_CLIENTS || Tick <= 0 || Tick > SnapshotInputMaxTick(ClientId))
		return false;
	const auto &Data = m_aClients[ClientId];
	if(Data.m_aPredTick[(Tick - 1) % 200] != Tick - 1 || Data.m_aPredTick[Tick % 200] != Tick)
		return false;
	Pos = mix(Data.m_aPredPos[(Tick - 1) % 200], Data.m_aPredPos[Tick % 200], Intra);
	return true;
}

int CGameClient::GetFastInputPredictionTicks() const
{
	if(!FastInputActive(m_Snap.m_LocalClientId, false))
		return 0;
	switch(FastInputMode())
	{
	case 0:
		return FastInput::PredictionTicks(g_Config.m_TcFastInputAmount / 20.0f);
	case 1:
		return static_cast<int>(std::ceil(g_Config.m_TcMeowInput));
	case 18:
		return static_cast<int>(std::ceil(g_Config.m_TcMeowPlusInput));
	case 2:
		return IsSnowHookActive() ? GetSnowHookTicks() : static_cast<int>(std::ceil(g_Config.m_TcSnowInput / 100.0f));
	case 3:
		return static_cast<int>(std::ceil(g_Config.m_TcNextInput / 100.0f + 1.0f));
	case 5:
		return static_cast<int>(std::ceil(FastInput::SalatikAmount(g_Config.m_TcSalatikInputOffset, g_Config.m_TcSalatikInputSmoothing, g_Config.m_TcSalatikInputLatencyComp)));
	case 6:
		return FastInput::AncientTicks(static_cast<float>(std::clamp(g_Config.m_TcAncientInput, 0, 100)));
	case 7:
		return FastInput::PredictionTicks(g_Config.m_TcFInput / 1000.0f);
	case 8:
		return FastInput::PredictionTicks(FastInput::BestAmount(g_Config.m_TcBestInput, g_Config.m_TcBestInputSmoothing, g_Config.m_TcBestInputLatencyComp));
	case 9:
		return FastInput::PredictionTicks(g_Config.m_TcSaikoInput / 100.0f);
	case 10:
		return FastInput::PredictionTicks(g_Config.m_TcDeltaInput / 100.0f);
	case 11:
		return FastInput::PredictionTicks(g_Config.m_TcCloudInput / 100.0f);
	case 20:
		return FastInput::PredictionTicks(g_Config.m_TcCloudPlusInput / 100.0f);
	case 12:
		// TClient: 忠实 CLightInput::PredictionTickOffset——钩拉偏移单独处理
		return static_cast<int>(std::ceil(g_Config.m_TcLightInput / 100.0f));
	case 13:
		return static_cast<int>(std::ceil(g_Config.m_TcAzureInput / 100.0f + 1.0f));
	case 14:
		return static_cast<int>(std::ceil(g_Config.m_TcLightAncientInput * std::max(1, Client()->GameTickSpeed()) / 1000.0f - 0.0001f));
	case 15:
		// Fast (JuKKi)：ticks = amount/1000（Nova 0x14020f42f）
		return FastInput::PredictionTicks(FastInput::JukkiAmount(g_Config.m_TcJukkiInput));
		case 16:
		case 19:
			// NovaPilot / NovaPilot+：ticks = amount/100 + 自适应 jitter。
			return FastInput::PredictionTicks(TcNovaPilotTickOffset());
		case 17:

		return FastInput::PredictionTicks(g_Config.m_TcTaterPlusInput / 20.0f);
	default:
		return 0;
	}
}

int CGameClient::GetFastInputOtherTicks() const
{
	if(!FastInputActive(m_Snap.m_LocalClientId, true))
		return 0;
	if(FastInputMode() == 12)
		return TcLightUseHookLogic() ? TcLightHookTickOffset() : static_cast<int>(std::ceil(g_Config.m_TcLightInput / 100.0f));
	if(FastInputMode() == 6)
		return FastInput::AncientTicks(static_cast<float>(std::min(std::clamp(g_Config.m_TcAncientInput, 0, 100), std::clamp(g_Config.m_TcAncientInputOthersAmount, 0, 100))));
	if(FastInputMode() == 14)
		return static_cast<int>(std::ceil(std::min(g_Config.m_TcLightAncientInput, g_Config.m_TcLightAncientInputOthersAmount) * std::max(1, Client()->GameTickSpeed()) / 1000.0f - 0.0001f));
	if(FastInputMode() == 13)
		return static_cast<int>(std::ceil(g_Config.m_TcAzureInput / 100.0f));
	if(FastInputMode() == 3)
		return static_cast<int>(std::ceil(g_Config.m_TcNextInput / 100.0f));
	if(FastInputMode() == 15)
		// Fast (JuKKi)：他人恒 +1 整 tick，与本机量无关（前提本机量>0 = 模式激活；
		// Nova 0x1402103f0 dl==0 mode==13 分支 amount>0 ? 1 : 0，调用点传入本机量）。
		return 1;
	if(FastInputMode() == 16 || FastInputMode() == 19)
		// NovaPilot / NovaPilot+：他人同管线（各自的 others 开关已由 FastInputActive 把关），含 jitter。
		return static_cast<int>(std::ceil(TcNovaPilotTickOffset()));
	// Cloud only shifts other players after this connection has received pre-input data.
	if(FastInputMode() == 11 || FastInputMode() == 20)
		return m_aReceivedPreInput[g_Config.m_ClDummy] ? 1 : 0;
	return GetFastInputPredictionTicks();
}

bool CGameClient::IsFastInputLocal(int ClientId) const
{
	return ClientId == m_Snap.m_LocalClientId || (PredictDummy() && ClientId == m_aLocalIds[!g_Config.m_ClDummy]);
}

void CGameClient::ApplyFastInputOffset(int ClientId, int &Tick, float &Intra)
{
	const bool Local = IsFastInputLocal(ClientId);
	const bool SnowAffected = FastInputMode() == 2 && IsSnowHookAffected(ClientId);
	const bool LightHookLinked = FastInputMode() == 12 && TcLightUseHookLogic() && TcLightIsHookLinkedClient(ClientId);
	if(!FastInputActive(ClientId, !Local) && !SnowAffected && !LightHookLinked)
		return;
	auto *pDiag = g_Config.m_TcFastInputDiag != 0 ? m_aTaterPlusPerfStats[std::clamp(g_Config.m_ClDummy, 0, NUM_DUMMIES - 1)].SampleDiag(ClientId == m_Snap.m_LocalClientId) : nullptr;
	const int BaseTick = Tick;
	const float BaseIntra = Intra;
	switch(FastInputMode())
	{
	case 0:
		FastInput::OffsetMillis(g_Config.m_TcFastInputAmount, Tick, Intra);
		break;
	case 17:
		FastInput::OffsetMillis(g_Config.m_TcTaterPlusInput, Tick, Intra);
		break;
	case 1:
		FastInput::OffsetAbsolute(g_Config.m_TcMeowInput, Tick, Intra);
		break;
	case 18:
		FastInput::OffsetAbsolute(g_Config.m_TcMeowPlusInput, Tick, Intra);
		break;
	case 2:
		if(IsSnowHookActive() && (SnowAffected || FastInputActive(ClientId, true)))
			FastInput::OffsetMillis(g_Config.m_TcSnowInputHookAmountEnabled ? g_Config.m_TcSnowInputHookAmount : (g_Config.m_TcSnowInput + 2) / 5, Tick, Intra);
		else if(Local)
			FastInput::OffsetTicks(g_Config.m_TcSnowInput / 100.0f, Tick, Intra);
		else
			Tick += GetFastInputOtherTicks();
		break;
	case 3:
		FastInput::OffsetTicks(g_Config.m_TcNextInput / 100.0f, Tick, Intra);
		break;
	case 5:
		FastInput::OffsetTicks(FastInput::SalatikAmount(g_Config.m_TcSalatikInputOffset, g_Config.m_TcSalatikInputSmoothing, g_Config.m_TcSalatikInputLatencyComp), Tick, Intra);
		break;
	case 6:
		FastInput::OffsetAncient(GetAncientInputAmount(ClientId), Tick, Intra);
		break;
	case 7:
		FastInput::OffsetTicks(g_Config.m_TcFInput / 1000.0f, Tick, Intra);
		break;
	case 8:
		FastInput::OffsetTicks(FastInput::BestAmount(g_Config.m_TcBestInput, g_Config.m_TcBestInputSmoothing, g_Config.m_TcBestInputLatencyComp), Tick, Intra);
		break;
	case 9:
		FastInput::OffsetTicks(g_Config.m_TcSaikoInput / 100.0f, Tick, Intra);
		break;
	case 10:
		FastInput::OffsetTicks(g_Config.m_TcDeltaInput / 100.0f, Tick, Intra);
		break;
	case 12:
	{
		// TClient: 忠实移植 CLightInput::ApplySampleOffset
		const bool HookLogic = TcLightUseHookLogic();
		const bool HookLinked = TcLightIsHookLinkedClient(ClientId);
		if(HookLogic && (HookLinked || g_Config.m_TcLightInputOthers))
			FastInput::OffsetTicks(TcLightHookTickOffset(), Tick, Intra);
		else if(Local)
			FastInput::OffsetTicks(g_Config.m_TcLightInput / 100.0f, Tick, Intra);
		else if(g_Config.m_TcLightInputOthers)
			Tick += HookLogic ? TcLightHookTickOffset() : static_cast<int>(std::ceil(g_Config.m_TcLightInput / 100.0f));
		break;
	}
	case 13:
		FastInput::OffsetTicks(g_Config.m_TcAzureInput / 100.0f, Tick, Intra);
		break;
	case 14:
		FastInput::OffsetTicks(GetAncientInputAmount(ClientId) * std::max(1, Client()->GameTickSpeed()) / 1000.0f, Tick, Intra);
		break;
	case 15:
		// Fast (JuKKi)：本机 amount/1000 进位；他人恒 +1 整 tick（Nova 0x14020f42f/0x1402103f0）。
		if(Local)
			FastInput::OffsetTicks(FastInput::JukkiAmount(g_Config.m_TcJukkiInput), Tick, Intra);
		else
			Tick += 1;
		break;
		case 16:
		case 19:
			// NovaPilot / NovaPilot+：本机/他人同管线，各自读取独立量和 jitter 设置。
			FastInput::OffsetTicks(TcNovaPilotTickOffset(), Tick, Intra);
			break;

	case 11:
	case 20:
		// Cloud / Cloud+ 本机量独立，他人仅使用当前连接的一个 pre-input tick。
		if(Local)
			FastInput::OffsetAbsolute((FastInputMode() == 20 ? g_Config.m_TcCloudPlusInput : g_Config.m_TcCloudInput) / 100.0f, Tick, Intra);
		else if(m_aReceivedPreInput[g_Config.m_ClDummy])
			Tick += GetFastInputOtherTicks();
		break;
	}
	if(pDiag)
		pDiag->RecordOffset(BaseTick, BaseIntra, Tick, Intra);
}

bool CGameClient::ReadFastInputPos(int ClientId, int Tick, float Intra, int UpperTick, vec2 &Pos, int InterpolationMode) const
{
	if(ClientId < 0 || ClientId >= MAX_CLIENTS || Tick <= 0)
		return false;
	const auto &Data = m_aClients[ClientId];
	const int Prev = (Tick - 1) % 200;
	const int Cur = Tick % 200;
	const int Mode = FastInputMode();
	const bool AuthorityStrictSlots = g_Config.m_TcFastInput && (Mode == 0 || (Mode >= 8 && Mode <= 17) || Mode == 19 || Mode == 20);
	const bool StrictSlots = ((Mode == 1 || Mode == 18) && FastInputActive(ClientId, false)) || AuthorityStrictSlots;
	if(StrictSlots)
	{
		if(Data.m_aPredTick[Prev] != Tick - 1 || Data.m_aPredTick[Cur] != Tick || Tick > UpperTick)
			return false;
	}
	else if(Data.m_aPredTick[Prev] < Client()->PrevGameTick(g_Config.m_ClDummy) || Data.m_aPredTick[Cur] > UpperTick)
		return false;
	if(InterpolationMode > 0)
		Intra = FastInput::InterpolationIntra(Intra, distance(Data.m_aPredPos[Prev], Data.m_aPredPos[Cur]), InterpolationMode);
	Pos = mix(Data.m_aPredPos[Prev], Data.m_aPredPos[Cur], Intra);
	return true;
}

float CGameClient::GetAncientInputAmount(int ClientId)
{
	const bool LightAncient = FastInputMode() == 14;
	const float Main = static_cast<float>(std::clamp(LightAncient ? g_Config.m_TcLightAncientInput : g_Config.m_TcAncientInput, 0, 100));
	if(!IsFastInputLocal(ClientId))
		return FastInputActive(ClientId, true) ? std::min(Main, static_cast<float>(std::clamp(LightAncient ? g_Config.m_TcLightAncientInputOthersAmount : g_Config.m_TcAncientInputOthersAmount, 0, 100))) : 0.0f;
	const int Slot = ClientId == m_aLocalIds[0] ? 0 : ClientId == m_aLocalIds[1] ? 1 : -1;
	if(Slot < 0)
		return Main;
	const vec2 Velocity = m_aClients[ClientId].m_Predicted.m_Vel;
	if(LightAncient)
		return FastInput::AncientAmount(m_aLightAncientInputState[Slot], Main, m_Controls.GetFastInput(Slot).m_Direction, Velocity.x, Velocity.y, Client()->PredGameTick(g_Config.m_ClDummy));
	return FastInput::AncientAmount(m_aAncientInputState[Slot], Main, m_Controls.GetFastInput(Slot).m_Direction, Velocity.x, Velocity.y, Client()->PredGameTick(g_Config.m_ClDummy));
}


// TClient: 忠实移植 BestClient-Light CAncientInput::SamplePos（c56daba94）——
// 基准插值 → 按 Ancient 量前移（SplitAmount 拆 tick/intra）→ 严格门控读取预测
// 数组 → SafeGuard：冻结/钩状态变化回退 RegularPos，前移超安全帽截断。
// mode 14 的本地/他人位置统一走这里，替换之前散装的多路偏移。
vec2 CGameClient::TcBclAncientSamplePos(int ClientId, float AmountMs, bool SafeGuard, int BaseTick, float BaseIntraTick) const
{
	float PredIntraTick = BaseIntraTick;
	int PredTick = BaseTick;
	const auto &Data = m_aClients[ClientId];
	vec2 Pos = mix(Data.m_PrevPredicted.m_Pos, Data.m_Predicted.m_Pos, PredIntraTick);
	const vec2 RegularPos = Data.m_RegularPredicted.m_Pos;

	int FastInputTicks = 0;
	float FastInputIntra = 0.0f;
	const float StepMs = 1000.0f / (float)std::max(1, Client()->GameTickSpeed());
	const float TotalTicks = std::max(0.0f, AmountMs) / StepMs;
	float WholeTicks = 0.0f;
	FastInputIntra = std::modf(TotalTicks, &WholeTicks);
	FastInputTicks = std::max(0, (int)WholeTicks);

	const float CombinedIntra = PredIntraTick + FastInputIntra;
	float WholeIntra = 0.0f;
	const float FinalIntra = std::modf(CombinedIntra, &WholeIntra);
	FastInputTicks += (int)WholeIntra;
	const int FinalTick = PredTick + FastInputTicks;

	if(FinalTick > 0 &&
		Data.m_aPredTick[(FinalTick - 1) % 200] >= Client()->PrevGameTick(g_Config.m_ClDummy) &&
		Data.m_aPredTick[FinalTick % 200] <= Client()->PredGameTick(g_Config.m_ClDummy) + FastInputTicks)
	{
		Pos = mix(Data.m_aPredPos[(FinalTick - 1) % 200], Data.m_aPredPos[FinalTick % 200], FinalIntra);
	}

	if(!SafeGuard)
		return Pos;

	const bool StateChanged =
		Data.m_Predicted.m_FreezeEnd != Data.m_RegularPredicted.m_FreezeEnd ||
		Data.m_Predicted.m_HookState != Data.m_RegularPredicted.m_HookState ||
		Data.m_Predicted.HookedPlayer() != Data.m_RegularPredicted.HookedPlayer();
	if(StateChanged)
		return RegularPos;

	const float MaxAdvance = std::max(24.0f, length(Data.m_RegularPredicted.m_Vel) * (AmountMs / 1000.0f) * 1.75f + 18.0f);
	const vec2 Delta = Pos - RegularPos;
	const float DeltaLength = length(Delta);
	if(DeltaLength > MaxAdvance && DeltaLength > 0.0f)
		Pos = RegularPos + Delta * (MaxAdvance / DeltaLength);

	return Pos;
}

vec2 CGameClient::ApplyAncientInputPost(int ClientId, vec2 BasePos)
{
	if(!FastInputActive(ClientId, true))
		return BasePos;
	const float Amount = GetAncientInputAmount(ClientId);
	if(Amount <= 0.0f)
		return BasePos;
	int Tick = Client()->PredGameTick(g_Config.m_ClDummy);
	float Intra = Client()->PredIntraGameTick(g_Config.m_ClDummy);
	if(FastInputMode() == 14)
		FastInput::OffsetTicks(Amount * std::max(1, Client()->GameTickSpeed()) / 1000.0f, Tick, Intra);
	else
		FastInput::OffsetAncient(Amount, Tick, Intra);
	vec2 Future = mix(m_aClients[ClientId].m_PrevPredicted.m_Pos, m_aClients[ClientId].m_Predicted.m_Pos, Client()->PredIntraGameTick(g_Config.m_ClDummy));
	if(FastInputMode() == 14)
	{
		if(Tick > 0 && m_aClients[ClientId].m_aPredTick[(Tick - 1) % 200] >= Client()->PrevGameTick(g_Config.m_ClDummy) && m_aClients[ClientId].m_aPredTick[Tick % 200] <= Tick)
			Future = mix(m_aClients[ClientId].m_aPredPos[(Tick - 1) % 200], m_aClients[ClientId].m_aPredPos[Tick % 200], Intra);
	}
	else if(!ReadFastInputPos(ClientId, Tick, Intra, Client()->PredGameTick(g_Config.m_ClDummy) + GetFastInputOtherTicks(), Future))
		return BasePos;
	const auto &Data = m_aClients[ClientId];
	if(Data.m_Predicted.m_FreezeEnd != Data.m_RegularPredicted.m_FreezeEnd ||
		Data.m_Predicted.m_HookState != Data.m_RegularPredicted.m_HookState ||
		Data.m_Predicted.HookedPlayer() != Data.m_RegularPredicted.HookedPlayer())
		return BasePos;
	const vec2 Regular = FastInputMode() == 14 ? Data.m_RegularPredicted.m_Pos :
		mix(Data.m_PrevRegularPredicted.m_Pos, Data.m_RegularPredicted.m_Pos, Client()->PredIntraGameTick(g_Config.m_ClDummy));
	vec2 Delta = Future - Regular;
	const float Cap = std::max(24.0f, 18.0f + length(Data.m_RegularPredicted.m_Vel) * (Amount / 1000.0f) * 1.75f);
	const float Length = length(Delta);
	if(Length > Cap && Length > 0.0f)
		Delta *= Cap / Length;
	return BasePos + Delta;
}

vec2 CGameClient::GetFInputPos(int ClientId)
{
	if(ClientId < 0 || ClientId >= MAX_CLIENTS)
		return vec2(0.0f, 0.0f);
	auto &Data = m_aClients[ClientId];
	const int Connection = std::clamp(g_Config.m_ClDummy, 0, NUM_DUMMIES - 1);
	auto &FInputExtra = Data.m_aFInputExtra[Connection];
	auto &FInputGameTick = Data.m_aFInputGameTick[Connection];
	auto &FInputLastTime = Data.m_aFInputLastTime[Connection];
	auto &FInputValid = Data.m_aFInputValid[Connection];
	const float Amount = g_Config.m_TcFInput / 1000.0f;
	const int Whole = std::min(static_cast<int>(Amount), 2);
	const int Tick = Client()->PredGameTick(g_Config.m_ClDummy) + Whole;
	const float Intra = Client()->PredIntraGameTick(g_Config.m_ClDummy);
	vec2 Pos = mix(Data.m_PrevPredicted.m_Pos, Data.m_Predicted.m_Pos, Intra);
	if(!ReadFastInputPos(ClientId, Tick, Intra, Client()->PredGameTick(g_Config.m_ClDummy) + GetFastInputPredictionTicks(), Pos))
	{
		FInputValid = false;
		FInputLastTime = 0.0f;
		return Pos;
	}
	const float Residual = Amount - static_cast<float>(Whole);
	if(Residual <= 0.0f)
	{
		FInputValid = false;
		FInputLastTime = 0.0f;
		return Pos;
	}
	vec2 Velocity = Data.m_aPredPos[Tick % 200] - Data.m_aPredPos[(Tick - 1) % 200];
	if(Whole >= 2 && Data.m_aPredTick[(Tick - 2) % 200] >= Client()->PrevGameTick(g_Config.m_ClDummy))
		Velocity = (Data.m_aPredPos[Tick % 200] - Data.m_aPredPos[(Tick - 2) % 200]) * 0.5f;
	const vec2 RawExtra = Velocity * Residual;
	const int GameTick = Client()->GameTick(g_Config.m_ClDummy);
	const float Now = Client()->LocalTime();
	vec2 Extra = RawExtra;
	if(FInputValid && FInputGameTick >= GameTick - 3)
	{
		const float Alpha = FastInput::FBlendAlpha(Residual, Now - FInputLastTime);
		Extra = mix(FInputExtra, RawExtra, Alpha);
	}
	FInputExtra = Extra;
	FInputGameTick = GameTick;
	FInputLastTime = Now;
	FInputValid = true;
	return Pos + Extra;
}

void CGameClient::TcTaterInputDiag(int ClientId, int Reason, int Tick, vec2 Base, vec2 Candidate, vec2 Result)
{
	if(ClientId != m_Snap.m_LocalClientId)
		return;
	const int Connection = std::clamp(g_Config.m_ClDummy, 0, NUM_DUMMIES - 1);
	const int Mode = FastInputMode();
	if(!m_aTaterDiagState[Connection].ShouldLog(g_Config.m_TcFastInputDiag && g_Config.m_TcFastInput,
		Mode, Reason, time_get(), time_freq()))
		return;
	const int Index = FastInput::FinitePos(Candidate) ? Collision()->GetPureMapIndex(Candidate) : -1;
	const CCharacter *pChar = m_PredictedWorld.GetCharacterById(ClientId);
	log_info("tater-diag", "[DEBUG-TATER-SAMPLE] mode=%d amount_ms=%d reason=%d tick=%d base=(%.2f,%.2f) candidate=(%.2f,%.2f) result=(%.2f,%.2f) game=%d front=%d present=%d freeze=%d",
		Mode, Mode == 17 ? g_Config.m_TcTaterPlusInput : g_Config.m_TcFastInputAmount, Reason, Tick,
		Base.x, Base.y, Candidate.x, Candidate.y, Result.x, Result.y,
		Collision()->GetTileIndex(Index), Collision()->GetFrontTileIndex(Index), pChar != nullptr, pChar ? pChar->m_FreezeTime : -1);
}

vec2 CGameClient::TcCloudPlusSamplePos(int ClientId, int BaseTick, float BaseIntra, vec2 RegularPos)
{
	const bool CollectPerf = ClientId == m_Snap.m_LocalClientId && g_Config.m_TcFastInputDiag != 0 && g_Config.m_TcFastInput != 0 && FastInputMode() == 20;
	const int PerfConnection = std::clamp(g_Config.m_ClDummy, 0, NUM_DUMMIES - 1);
	constexpr int64_t PerfFrequency = 1000000000;
	const int64_t SampleStart = CollectPerf ? time_get_nanoseconds().count() : 0;
	auto *pDiag = CollectPerf ? m_aTaterPlusPerfStats[PerfConnection].SampleDiag(true) : nullptr;
	int HazardChecks = 0;
	int TileReads = 0;
	int TileCacheHits = 0;
	const auto RecordSample = [&](vec2 Pos, int Flags) {
		if(CollectPerf)
		{
			if(pDiag)
				pDiag->m_FallbackFlags |= Flags;
			const int Reason = Flags == 0 ? 0 : (Flags & FastInput::CTaterPlusSampleDiag::HAZARD) != 0 ? 1 : 2;
			m_aTaterPlusPerfStats[PerfConnection].AddSample(time_get(),
				FastInput::ElapsedMicroseconds(SampleStart, time_get_nanoseconds().count(), PerfFrequency), HazardChecks, TileReads, TileCacheHits, Reason);
		}
		return Pos;
	};
	const int UpperTick = SnapshotInputMaxTick(ClientId);
	int TargetTick = BaseTick;
	float TargetIntra = BaseIntra;
	ApplyFastInputOffset(ClientId, TargetTick, TargetIntra);
	if(ClientId < 0 || ClientId >= MAX_CLIENTS || BaseTick <= 0 || TargetTick < BaseTick ||
		TargetTick - BaseTick > 5 || TargetTick > UpperTick ||
		!std::isfinite(BaseIntra) || BaseIntra < 0.0f || BaseIntra > 1.0f)
		return RecordSample(RegularPos, std::isfinite(BaseIntra) ? FastInput::CTaterPlusSampleDiag::INVALID_SLOTS : FastInput::CTaterPlusSampleDiag::NONFINITE);
	const auto &Data = m_aClients[ClientId];
	for(int Tick = BaseTick - 1; Tick <= TargetTick; ++Tick)
		if(Data.m_aPredTick[Tick % 200] != Tick || !FastInput::FinitePos(Data.m_aPredPos[Tick % 200]))
			return RecordSample(RegularPos, Data.m_aPredTick[Tick % 200] != Tick ? FastInput::CTaterPlusSampleDiag::INVALID_SLOTS : FastInput::CTaterPlusSampleDiag::NONFINITE);

	FastInput::CTaterPlusTileCache TileCache;
	const auto ReadTiles = [&](int Index, int &GameTile, int &FrontTile) {
		if(!TileCache.TryGet(Index, GameTile, FrontTile))
		{
			if(CollectPerf)
				TileReads += 2;
			GameTile = Collision()->GetTileIndex(Index);
			FrontTile = Collision()->GetFrontTileIndex(Index);
			TileCache.Store(Index, GameTile, FrontTile);
		}
		else if(CollectPerf)
			++TileCacheHits;
	};
	const auto IsHazard = [&](vec2 Pos) {
		if(CollectPerf)
			++HazardChecks;
		int GameTile;
		int FrontTile;
		ReadTiles(Collision()->GetPureMapIndex(Pos), GameTile, FrontTile);
		if(FastInput::TaterPlusHazardTile(GameTile) || FastInput::TaterPlusHazardTile(FrontTile))
			return true;
		constexpr float Offset = CCharacterCore::PhysicalSize() / 3.0f;
		for(const float X : {-Offset, Offset})
			for(const float Y : {-Offset, Offset})
			{
				ReadTiles(Collision()->GetPureMapIndex(Pos + vec2(X, Y)), GameTile, FrontTile);
				if(GameTile == TILE_DEATH || FrontTile == TILE_DEATH)
					return true;
			}
		return false;
	};
	// 普通时间线已落水时交还普通位置，不用滞后的冻结时钟把角色拉回岸上。
	if(!FastInput::FinitePos(RegularPos))
		return RecordSample(RegularPos, FastInput::CTaterPlusSampleDiag::NONFINITE);
	if(IsHazard(RegularPos))
		return RecordSample(RegularPos, FastInput::CTaterPlusSampleDiag::HAZARD);
	vec2 Previous = mix(Data.m_aPredPos[(BaseTick - 1) % 200], Data.m_aPredPos[BaseTick % 200], BaseIntra);
	if(IsHazard(Previous))
		return RecordSample(RegularPos, FastInput::CTaterPlusSampleDiag::HAZARD);
	// 只约束额外路径；逐 tick 检查，遇到危险取最后安全点，传送跳变不直线外推。
	for(int Tick = BaseTick; Tick <= TargetTick; ++Tick)
	{
		const float SegmentDistance = distance(Data.m_aPredPos[(Tick - 1) % 200], Data.m_aPredPos[Tick % 200]);
		if(!std::isfinite(SegmentDistance) || SegmentDistance > 256.0f)
			return RecordSample(Previous, std::isfinite(SegmentDistance) ? FastInput::CTaterPlusSampleDiag::INVALID_PATH : FastInput::CTaterPlusSampleDiag::NONFINITE);
		const vec2 Candidate = Tick == TargetTick ? mix(Data.m_aPredPos[(Tick - 1) % 200], Data.m_aPredPos[Tick % 200], TargetIntra) : Data.m_aPredPos[Tick % 200];
		vec2 LastSafe = Previous;
		if(!FastInput::TaterPlusSegmentSafe(Previous, Candidate, IsHazard, &LastSafe))
			return RecordSample(LastSafe, FastInput::CTaterPlusSampleDiag::HAZARD);
		Previous = Candidate;
	}
	return RecordSample(Previous, 0);
}

vec2 CGameClient::TcTaterPlusSamplePos(int ClientId, int BaseTick, float BaseIntra, vec2 BasePos)
{
	const bool CollectPerf = ClientId == m_Snap.m_LocalClientId && g_Config.m_TcFastInputDiag != 0 && g_Config.m_TcFastInput != 0 && FastInputMode() == 17;
	const int PerfConnection = std::clamp(g_Config.m_ClDummy, 0, NUM_DUMMIES - 1);
	constexpr int64_t PerfFrequency = 1000000000;
	const int64_t SampleStart = CollectPerf ? time_get_nanoseconds().count() : 0;
	auto *pDiag = CollectPerf ? m_aTaterPlusPerfStats[PerfConnection].SampleDiag(true) : nullptr;
	int HazardChecks = 0;
	int TileReads = 0;
	int TileCacheHits = 0;
	const auto RecordSample = [&](int Reason) {
		if(!CollectPerf)
			return;
		if(pDiag && Reason == 1)
			pDiag->m_FallbackFlags |= FastInput::CTaterPlusSampleDiag::HAZARD;
		const int64_t End = time_get_nanoseconds().count();
		m_aTaterPlusPerfStats[PerfConnection].AddSample(time_get(),
			FastInput::ElapsedMicroseconds(SampleStart, End, PerfFrequency), HazardChecks, TileReads, TileCacheHits, Reason);
	};

	const int UpperTick = Client()->PredGameTick(g_Config.m_ClDummy) +
		(IsFastInputLocal(ClientId) ? GetFastInputPredictionTicks() : GetFastInputOtherTicks());
	int TargetTick = BaseTick;
	float TargetIntra = BaseIntra;
	ApplyFastInputOffset(ClientId, TargetTick, TargetIntra);
	const auto &Data = m_aClients[ClientId];
	const auto Fallback = [&](int Reason, vec2 Candidate) {
		RecordSample(Reason);
		TcTaterInputDiag(ClientId, Reason, TargetTick, BasePos, Candidate, BasePos);
		return BasePos;
	};
	if(BaseTick <= 0 || TargetTick < BaseTick || TargetTick - BaseTick > 5 || TargetTick > UpperTick ||
		!std::isfinite(BaseIntra) || BaseIntra < 0.0f || BaseIntra > 1.0f)
	{
		if(pDiag)
			pDiag->m_FallbackFlags |= std::isfinite(BaseIntra) ? FastInput::CTaterPlusSampleDiag::INVALID_SLOTS : FastInput::CTaterPlusSampleDiag::NONFINITE;
		return Fallback(2, BasePos);
	}
	// 先验证整段槽位，不能读到上一轮/另一连接的残留位置。
	for(int Tick = BaseTick - 1; Tick <= TargetTick; ++Tick)
		if(Data.m_aPredTick[Tick % 200] != Tick || !FastInput::FinitePos(Data.m_aPredPos[Tick % 200]))
		{
			if(pDiag)
				pDiag->m_FallbackFlags |= Data.m_aPredTick[Tick % 200] != Tick ? FastInput::CTaterPlusSampleDiag::INVALID_SLOTS : FastInput::CTaterPlusSampleDiag::NONFINITE;
			return Fallback(2, BasePos);
		}
	const vec2 RegularPos = BasePos;
	BasePos = mix(Data.m_aPredPos[(BaseTick - 1) % 200], Data.m_aPredPos[BaseTick % 200], BaseIntra);
	FastInput::CTaterPlusTileCache TileCache;
	const auto ReadTiles = [&](int Index, int &GameTile, int &FrontTile) {
		if(TileCache.TryGet(Index, GameTile, FrontTile))
		{
			if(CollectPerf)
				++TileCacheHits;
			return;
		}
		if(CollectPerf)
			TileReads += 2;
		GameTile = Collision()->GetTileIndex(Index);
		FrontTile = Collision()->GetFrontTileIndex(Index);
		TileCache.Store(Index, GameTile, FrontTile);
	};
	const auto IsHazard = [&](vec2 Pos) {
		if(CollectPerf)
			++HazardChecks;
		const int Index = Collision()->GetPureMapIndex(Pos);
		int GameTile;
		int FrontTile;
		ReadTiles(Index, GameTile, FrontTile);
		if(FastInput::TaterPlusHazardTile(GameTile) || FastInput::TaterPlusHazardTile(FrontTile))
			return true;
		// 死亡砖也检查与预测角色相同的四角，冻结砖仍按中心路径。
		constexpr float Offset = CCharacterCore::PhysicalSize() / 3.0f;
		for(const float X : {-Offset, Offset})
			for(const float Y : {-Offset, Offset})
			{
				const int Corner = Collision()->GetPureMapIndex(Pos + vec2(X, Y));
				ReadTiles(Corner, GameTile, FrontTile);
				if(GameTile == TILE_DEATH || FrontTile == TILE_DEATH)
					return true;
			}
		return false;
	};
	// 普通时间线已经进水时不伪装成仍在岸上；新模式只约束额外提前量。
	if(IsHazard(RegularPos))
	{
		RecordSample(1);
		TcTaterInputDiag(ClientId, 1, TargetTick, RegularPos, BasePos, RegularPos);
		return RegularPos;
	}
	if(IsHazard(BasePos))
		return Fallback(1, BasePos);
	FastInput::CTaterPlusVisualSample aSamples[6];
	size_t Count = 0;
	vec2 Previous = BasePos;
	vec2 Candidate = BasePos;
	int Reason = 0;
	for(int Tick = BaseTick; Tick <= TargetTick; ++Tick)
	{
		Candidate = Tick == TargetTick ? mix(Data.m_aPredPos[(Tick - 1) % 200], Data.m_aPredPos[Tick % 200], TargetIntra) : Data.m_aPredPos[Tick % 200];
		vec2 LastSafeSegmentPos = Previous;
		if(!FastInput::TaterPlusSegmentSafe(Previous, Candidate, IsHazard, &LastSafeSegmentPos))
		{
			const float SegmentDistance = distance(Previous, Candidate);
			Reason = std::isfinite(SegmentDistance) && SegmentDistance <= 256.0f ? 1 : 2;
			if(pDiag && Reason == 2)
				pDiag->m_FallbackFlags |= std::isfinite(SegmentDistance) ? FastInput::CTaterPlusSampleDiag::INVALID_PATH : FastInput::CTaterPlusSampleDiag::NONFINITE;
			aSamples[Count++] = {LastSafeSegmentPos, Tick, TILE_AIR, TILE_AIR};
			break;
		}
		aSamples[Count++] = {Candidate, Tick, TILE_AIR, TILE_AIR};
		Previous = Candidate;
	}
	const vec2 Pos = FastInput::TaterPlusSafeVisualPos(BasePos, aSamples, Count, BaseTick);
	RecordSample(Reason);
	TcTaterInputDiag(ClientId, Reason, TargetTick, BasePos, Candidate, Pos);
	return Pos;
}

// NovaPilot / NovaPilot+ 的 tick 偏移 = 各自 amount/100 + 自适应 jitter，共用同一延迟样本环。
float CGameClient::TcNovaPilotTickOffset() const
{
	const bool Plus = FastInputMode() == 19;
	const int Amount = Plus ? g_Config.m_TcNovapilotPlusInput : g_Config.m_TcNovapilotInput;
	const bool Jitter = Plus ? g_Config.m_TcNovapilotPlusJitter != 0 : g_Config.m_TcNovapilotJitter != 0;
	return FastInput::NovaPilotTickOffset(Amount, Jitter,
		m_aTcNovaPilotLatencySamples, m_TcNovaPilotLatencySampleCount);
}

// NovaPilot：严格预测槽采样，四槽连续时尝试曲线插值，异常时整体回退。
// 冻结钳制检查游戏层和前景层原始地块，修正 Nova 过滤后读取无法命中的分支。
void CGameClient::TcNovaPilotSamplePos(int ClientId, int Tick, float Intra, vec2 &Pos, FastInput::CTaterPlusSampleDiag *pDiag) const
{
	const bool Plus = FastInputMode() == 19;
	const auto &Data = m_aClients[ClientId];
	const vec2 Base = Pos;
	if(!SnapshotTryGetPredPos(ClientId, Tick, Intra, Pos))
	{
		if(pDiag)
			pDiag->m_FallbackFlags |= FastInput::CTaterPlusSampleDiag::INVALID_SLOTS;
		return;
	}
	if((Plus ? g_Config.m_TcNovapilotPlusCurved : g_Config.m_TcNovapilotCurved) && Tick >= 2)
	{
		const auto &Slots = Data.m_aPredTick;
		const auto &PredPos = Data.m_aPredPos;
		const int SlotPrev2 = (Tick - 2) % 200;
		const int SlotPrev = (Tick - 1) % 200;
		const int SlotCur = Tick % 200;
		const int SlotNext = (Tick + 1) % 200;
		if(Slots[SlotPrev2] == Tick - 2 && Slots[SlotPrev] == Tick - 1 && Slots[SlotCur] == Tick && Slots[SlotNext] == Tick + 1)
		{
			bool CurveFallback = false;
			Pos = FastInput::NovaPilotCurvedPos(PredPos[SlotPrev2], PredPos[SlotPrev], PredPos[SlotCur], PredPos[SlotNext], Intra, Pos, pDiag ? &CurveFallback : nullptr);
			if(pDiag && CurveFallback)
				pDiag->m_FallbackFlags |= FastInput::CTaterPlusSampleDiag::CURVE_REJECTED;
		}
		else if(pDiag)
			pDiag->m_FallbackFlags |= FastInput::CTaterPlusSampleDiag::CURVE_SLOTS;
	}
	if(!FastInput::FinitePos(Pos))
	{
		if(pDiag)
			pDiag->m_FallbackFlags |= FastInput::CTaterPlusSampleDiag::NONFINITE;
		Pos = Base;
		return;
	}
	if(Plus ? g_Config.m_TcNovapilotPlusClamp : g_Config.m_TcNovapilotClamp)
	{
		if(FastInput::NovaPilotRejectPosition(Base, Pos))
		{
			if(pDiag)
				pDiag->m_FallbackFlags |= FastInput::CTaterPlusSampleDiag::CLAMP;
			Pos = Base;
			return;
		}
		const int Index = Collision()->GetPureMapIndex(Pos);
		if(FastInput::NovaPilotFreezeTile(Collision()->GetTileIndex(Index)) ||
			FastInput::NovaPilotFreezeTile(Collision()->GetFrontTileIndex(Index)))
		{
			if(pDiag)
				pDiag->m_FallbackFlags |= FastInput::CTaterPlusSampleDiag::FREEZE;
			Pos = Base;
		}
	}
}

// TClient: 自动余量——每快照收集本地延迟样本（Nova bc_auto_margin 样本源 =
// m_Snap.m_pLocalInfo->m_Latency；jitter 环同源）。在 OnNewSnapshot 尾部调用。
void CGameClient::TcAutoMarginCollectSample()
{
	if(Client()->State() != IClient::STATE_ONLINE || !m_Snap.m_pLocalInfo)
		return;
	const int Latency = std::max(0, m_Snap.m_pLocalInfo->m_Latency);
	m_TcAutoMarginState.Window.AddSample((float)Latency);
	if(m_TcNovaPilotLatencySampleCount < FastInput::NovaPilotJitterSampleSlots)
	{
		m_aTcNovaPilotLatencySamples[m_TcNovaPilotLatencySampleCount++] = Latency;
	}
	else
	{
		// 满 16 前移一位 + 尾写（Nova 0x1402103a0 的 memmove 60 字节 + 尾部写入）。
		memmove(m_aTcNovaPilotLatencySamples, m_aTcNovaPilotLatencySamples + 1, (FastInput::NovaPilotJitterSampleSlots - 1) * sizeof(int));
		m_aTcNovaPilotLatencySamples[FastInput::NovaPilotJitterSampleSlots - 1] = Latency;
	}
}

// TClient: 自动余量帧驱动（BC-Light CBcAutoMargin::OnUpdate / Nova 0x14020eb92）。
// 写回 cl_prediction_margin；沿用引擎的 margin 平滑和服务器能力判断。
void CGameClient::TcAutoMarginUpdate()
{
	AutoMargin::CUpdateInput Input;
	Input.Enabled = g_Config.m_TcAutoMargin != 0;
	Input.Online = Client()->State() == IClient::STATE_ONLINE && m_Snap.m_pLocalInfo != nullptr;
	Input.DeltaTime = Client()->RenderFrameTime();
	Input.CurrentMargin = g_Config.m_ClPredictionMargin;
	const AutoMargin::CStep Step = AutoMargin::Update(m_TcAutoMarginState, Input);
	if(Step.SaveMargin)
		m_TcAutoMarginState.SavedMargin = g_Config.m_ClPredictionMargin;
	if(Step.RestoreMargin && Step.RestoreValue >= 0)
		g_Config.m_ClPredictionMargin = Step.RestoreValue;
	if(Step.AdjustMargin)
		g_Config.m_ClPredictionMargin = Step.MarginTarget;
}

void CGameClient::Echo(const char *pString)
{
	m_Chat.Echo(pString);
}

bool CGameClient::IsOtherTeam(int ClientId) const
{
	bool Local = m_Snap.m_LocalClientId == ClientId;

	if(m_Snap.m_LocalClientId < 0)
	{
		return false;
	}
	// [TClient] 审计修复（2026-11-20 P3，上游同款）：ClientId/SpecId 网络来源，越界一律不可比较
	else if((m_Snap.m_SpecInfo.m_Active && m_Snap.m_SpecInfo.m_SpectatorId == SPEC_FREEVIEW) || ClientId < 0 || ClientId >= MAX_CLIENTS)
	{
		return false;
	}
	else if(m_Snap.m_SpecInfo.m_Active && m_Snap.m_SpecInfo.m_SpectatorId != SPEC_FREEVIEW)
	{
		if(m_Snap.m_SpecInfo.m_SpectatorId < 0 || m_Snap.m_SpecInfo.m_SpectatorId >= MAX_CLIENTS)
			return false;
		if(m_Teams.Team(ClientId) == m_Teams.TeamSuper() || m_Teams.Team(m_Snap.m_SpecInfo.m_SpectatorId) == m_Teams.TeamSuper())
			return false;
		return m_Teams.Team(ClientId) != m_Teams.Team(m_Snap.m_SpecInfo.m_SpectatorId);
	}
	else if((m_aClients[m_Snap.m_LocalClientId].m_Solo || m_aClients[ClientId].m_Solo) && !Local)
	{
		return true;
	}

	if(m_Teams.Team(ClientId) == m_Teams.TeamSuper() || m_Teams.Team(m_Snap.m_LocalClientId) == m_Teams.TeamSuper())
		return false;

	return m_Teams.Team(ClientId) != m_Teams.Team(m_Snap.m_LocalClientId);
}

int CGameClient::SwitchStateTeam() const
{
	if(m_aSwitchStateTeam[g_Config.m_ClDummy] >= 0)
		return m_aSwitchStateTeam[g_Config.m_ClDummy];
	else if(m_Snap.m_LocalClientId < 0)
		return 0;
	else if(m_Snap.m_SpecInfo.m_Active && m_Snap.m_SpecInfo.m_SpectatorId != SPEC_FREEVIEW)
		return m_Teams.Team(m_Snap.m_SpecInfo.m_SpectatorId);
	return m_Teams.Team(m_Snap.m_LocalClientId);
}

bool CGameClient::IsLocalCharSuper() const
{
	if(m_Snap.m_LocalClientId < 0)
		return false;
	return m_aClients[m_Snap.m_LocalClientId].m_Super;
}

CGameClient::CImageAsset CGameClient::LoadAssetFromPath(const char *pPath, bool AsDir, int AssetId, const char *pDirectory) const
{
	CImageAsset LoadedAsset;
	LoadedAsset.m_IsDefault = str_comp(pPath, "default") == 0;
	if(LoadedAsset.m_IsDefault)
	{
		str_copy(LoadedAsset.m_aPath, g_pData->m_aImages[AssetId].m_pFilename);
	}
	else if(AsDir)
	{
		str_format(LoadedAsset.m_aPath, sizeof(LoadedAsset.m_aPath), "assets/%s/%s/%s", pDirectory, pPath, g_pData->m_aImages[AssetId].m_pFilename);
	}
	else
	{
		str_format(LoadedAsset.m_aPath, sizeof(LoadedAsset.m_aPath), "assets/%s/%s.png", pDirectory, pPath);
	}

	Graphics()->LoadPng(LoadedAsset.m_ImageInfo, LoadedAsset.m_aPath, IStorage::TYPE_ALL);

	if(!LoadedAsset.m_IsDefault && LoadedAsset.IsLoaded())
	{
		CImageInfo ImgDefaultInfo;
		if(Graphics()->LoadPng(ImgDefaultInfo, g_pData->m_aImages[AssetId].m_pFilename, IStorage::TYPE_ALL))
			LoadedAsset.m_FallbackImageInfo = std::move(ImgDefaultInfo);
	}
	return LoadedAsset;
}

void CGameClient::LoadGameSkin(const char *pPath, bool AsDir)
{
	if(m_GameSkinLoaded)
	{
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteHealthFull);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteHealthEmpty);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteArmorFull);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteArmorEmpty);

		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponHammerCursor);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponGunCursor);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponShotgunCursor);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponGrenadeCursor);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponNinjaCursor);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponLaserCursor);

		for(auto &SpriteWeaponCursor : m_GameSkin.m_aSpriteWeaponCursors)
		{
			SpriteWeaponCursor = IGraphics::CTextureHandle();
		}

		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteHookChain);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteHookHead);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponHammer);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponGun);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponShotgun);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponGrenade);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponNinja);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponLaser);

		for(auto &SpriteWeapon : m_GameSkin.m_aSpriteWeapons)
		{
			SpriteWeapon = IGraphics::CTextureHandle();
		}

		for(auto &SpriteParticle : m_GameSkin.m_aSpriteParticles)
		{
			Graphics()->UnloadTexture(&SpriteParticle);
		}

		for(auto &SpriteStar : m_GameSkin.m_aSpriteStars)
		{
			Graphics()->UnloadTexture(&SpriteStar);
		}

		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponGunProjectile);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponShotgunProjectile);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponGrenadeProjectile);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponHammerProjectile);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponNinjaProjectile);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteWeaponLaserProjectile);

		for(auto &SpriteWeaponProjectile : m_GameSkin.m_aSpriteWeaponProjectiles)
		{
			SpriteWeaponProjectile = IGraphics::CTextureHandle();
		}

		for(int i = 0; i < 3; ++i)
		{
			Graphics()->UnloadTexture(&m_GameSkin.m_aSpriteWeaponGunMuzzles[i]);
			Graphics()->UnloadTexture(&m_GameSkin.m_aSpriteWeaponShotgunMuzzles[i]);
			Graphics()->UnloadTexture(&m_GameSkin.m_aaSpriteWeaponNinjaMuzzles[i]);

			for(auto &SpriteWeaponsMuzzle : m_GameSkin.m_aaSpriteWeaponsMuzzles)
			{
				SpriteWeaponsMuzzle[i] = IGraphics::CTextureHandle();
			}
		}

		Graphics()->UnloadTexture(&m_GameSkin.m_SpritePickupHealth);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpritePickupFreeze);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpritePickupArmor);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpritePickupArmorShotgun);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpritePickupArmorGrenade);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpritePickupArmorLaser);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpritePickupArmorNinja);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpritePickupGrenade);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpritePickupShotgun);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpritePickupLaser);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpritePickupNinja);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpritePickupGun);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpritePickupHammer);

		for(auto &SpritePickupWeapon : m_GameSkin.m_aSpritePickupWeapons)
		{
			SpritePickupWeapon = IGraphics::CTextureHandle();
		}

		for(auto &SpritePickupWeaponArmor : m_GameSkin.m_aSpritePickupWeaponArmor)
		{
			SpritePickupWeaponArmor = IGraphics::CTextureHandle();
		}

		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteFlagBlue);
		Graphics()->UnloadTexture(&m_GameSkin.m_SpriteFlagRed);

		if(m_GameSkin.IsSixup())
		{
			Graphics()->UnloadTexture(&m_GameSkin.m_SpriteNinjaBarFullLeft);
			Graphics()->UnloadTexture(&m_GameSkin.m_SpriteNinjaBarFull);
			Graphics()->UnloadTexture(&m_GameSkin.m_SpriteNinjaBarEmpty);
			Graphics()->UnloadTexture(&m_GameSkin.m_SpriteNinjaBarEmptyRight);
		}

		m_GameSkinLoaded = false;
	}

	CImageAsset LoadedAsset = LoadAssetFromPath(pPath, AsDir, IMAGE_GAME, "game");
	CImageInfo &ImgInfo = LoadedAsset.m_ImageInfo;
	std::optional<CImageInfo> &FallbackImgInfo = LoadedAsset.m_FallbackImageInfo;
	if(!LoadedAsset.IsLoaded() && !LoadedAsset.m_IsDefault)
	{
		if(AsDir)
			LoadGameSkin("default");
		else
			LoadGameSkin(pPath, true);
	}
	else if(LoadedAsset.IsLoaded() && Graphics()->CheckImageDivisibility(LoadedAsset.m_aPath, ImgInfo, g_pData->m_aSprites[SPRITE_HEALTH_FULL].m_pSet->m_Gridx, g_pData->m_aSprites[SPRITE_HEALTH_FULL].m_pSet->m_Gridy, true) && Graphics()->IsImageFormatRgba(LoadedAsset.m_aPath, ImgInfo))
	{
		m_GameSkin.m_SpriteHealthFull = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HEALTH_FULL]);
		m_GameSkin.m_SpriteHealthEmpty = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HEALTH_EMPTY]);
		m_GameSkin.m_SpriteArmorFull = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_ARMOR_FULL]);
		m_GameSkin.m_SpriteArmorEmpty = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_ARMOR_EMPTY]);

		m_GameSkin.m_SpriteWeaponHammerCursor = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_HAMMER_CURSOR]);
		m_GameSkin.m_SpriteWeaponGunCursor = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_GUN_CURSOR]);
		m_GameSkin.m_SpriteWeaponShotgunCursor = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_SHOTGUN_CURSOR]);
		m_GameSkin.m_SpriteWeaponGrenadeCursor = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_GRENADE_CURSOR]);
		m_GameSkin.m_SpriteWeaponNinjaCursor = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_NINJA_CURSOR]);
		m_GameSkin.m_SpriteWeaponLaserCursor = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_LASER_CURSOR]);

		m_GameSkin.m_aSpriteWeaponCursors[0] = m_GameSkin.m_SpriteWeaponHammerCursor;
		m_GameSkin.m_aSpriteWeaponCursors[1] = m_GameSkin.m_SpriteWeaponGunCursor;
		m_GameSkin.m_aSpriteWeaponCursors[2] = m_GameSkin.m_SpriteWeaponShotgunCursor;
		m_GameSkin.m_aSpriteWeaponCursors[3] = m_GameSkin.m_SpriteWeaponGrenadeCursor;
		m_GameSkin.m_aSpriteWeaponCursors[4] = m_GameSkin.m_SpriteWeaponLaserCursor;
		m_GameSkin.m_aSpriteWeaponCursors[5] = m_GameSkin.m_SpriteWeaponNinjaCursor;

		// weapons and hook
		m_GameSkin.m_SpriteHookChain = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HOOK_CHAIN]);
		m_GameSkin.m_SpriteHookHead = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HOOK_HEAD]);
		m_GameSkin.m_SpriteWeaponHammer = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_HAMMER_BODY]);
		m_GameSkin.m_SpriteWeaponGun = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_GUN_BODY]);
		m_GameSkin.m_SpriteWeaponShotgun = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_SHOTGUN_BODY]);
		m_GameSkin.m_SpriteWeaponGrenade = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_GRENADE_BODY]);
		m_GameSkin.m_SpriteWeaponNinja = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_NINJA_BODY]);
		m_GameSkin.m_SpriteWeaponLaser = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_LASER_BODY]);

		m_GameSkin.m_aSpriteWeapons[0] = m_GameSkin.m_SpriteWeaponHammer;
		m_GameSkin.m_aSpriteWeapons[1] = m_GameSkin.m_SpriteWeaponGun;
		m_GameSkin.m_aSpriteWeapons[2] = m_GameSkin.m_SpriteWeaponShotgun;
		m_GameSkin.m_aSpriteWeapons[3] = m_GameSkin.m_SpriteWeaponGrenade;
		m_GameSkin.m_aSpriteWeapons[4] = m_GameSkin.m_SpriteWeaponLaser;
		m_GameSkin.m_aSpriteWeapons[5] = m_GameSkin.m_SpriteWeaponNinja;

		// particles
		for(int i = 0; i < 9; ++i)
		{
			m_GameSkin.m_aSpriteParticles[i] = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PART1 + i]);
		}

		// stars
		for(int i = 0; i < 3; ++i)
		{
			m_GameSkin.m_aSpriteStars[i] = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_STAR1 + i]);
		}

		// projectiles
		m_GameSkin.m_SpriteWeaponGunProjectile = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_GUN_PROJ]);
		m_GameSkin.m_SpriteWeaponShotgunProjectile = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_SHOTGUN_PROJ]);
		m_GameSkin.m_SpriteWeaponGrenadeProjectile = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_GRENADE_PROJ]);

		// these weapons have no projectiles
		m_GameSkin.m_SpriteWeaponHammerProjectile = IGraphics::CTextureHandle();
		m_GameSkin.m_SpriteWeaponNinjaProjectile = IGraphics::CTextureHandle();

		m_GameSkin.m_SpriteWeaponLaserProjectile = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_LASER_PROJ]);

		m_GameSkin.m_aSpriteWeaponProjectiles[0] = m_GameSkin.m_SpriteWeaponHammerProjectile;
		m_GameSkin.m_aSpriteWeaponProjectiles[1] = m_GameSkin.m_SpriteWeaponGunProjectile;
		m_GameSkin.m_aSpriteWeaponProjectiles[2] = m_GameSkin.m_SpriteWeaponShotgunProjectile;
		m_GameSkin.m_aSpriteWeaponProjectiles[3] = m_GameSkin.m_SpriteWeaponGrenadeProjectile;
		m_GameSkin.m_aSpriteWeaponProjectiles[4] = m_GameSkin.m_SpriteWeaponLaserProjectile;
		m_GameSkin.m_aSpriteWeaponProjectiles[5] = m_GameSkin.m_SpriteWeaponNinjaProjectile;

		// muzzles
		for(int i = 0; i < 3; ++i)
		{
			m_GameSkin.m_aSpriteWeaponGunMuzzles[i] = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_GUN_MUZZLE1 + i]);
			m_GameSkin.m_aSpriteWeaponShotgunMuzzles[i] = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_SHOTGUN_MUZZLE1 + i]);
			m_GameSkin.m_aaSpriteWeaponNinjaMuzzles[i] = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_WEAPON_NINJA_MUZZLE1 + i]);

			m_GameSkin.m_aaSpriteWeaponsMuzzles[1][i] = m_GameSkin.m_aSpriteWeaponGunMuzzles[i];
			m_GameSkin.m_aaSpriteWeaponsMuzzles[2][i] = m_GameSkin.m_aSpriteWeaponShotgunMuzzles[i];
			m_GameSkin.m_aaSpriteWeaponsMuzzles[5][i] = m_GameSkin.m_aaSpriteWeaponNinjaMuzzles[i];
		}

		// pickups
		m_GameSkin.m_SpritePickupHealth = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PICKUP_HEALTH]);
		m_GameSkin.m_SpritePickupFreeze = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PICKUP_FREEZE]);
		m_GameSkin.m_SpritePickupArmor = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PICKUP_ARMOR]);
		m_GameSkin.m_SpritePickupHammer = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PICKUP_HAMMER]);
		m_GameSkin.m_SpritePickupGun = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PICKUP_GUN]);
		m_GameSkin.m_SpritePickupShotgun = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PICKUP_SHOTGUN]);
		m_GameSkin.m_SpritePickupGrenade = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PICKUP_GRENADE]);
		m_GameSkin.m_SpritePickupLaser = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PICKUP_LASER]);
		m_GameSkin.m_SpritePickupNinja = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PICKUP_NINJA]);
		m_GameSkin.m_SpritePickupArmorShotgun = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PICKUP_ARMOR_SHOTGUN]);
		m_GameSkin.m_SpritePickupArmorGrenade = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PICKUP_ARMOR_GRENADE]);
		m_GameSkin.m_SpritePickupArmorNinja = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PICKUP_ARMOR_NINJA]);
		m_GameSkin.m_SpritePickupArmorLaser = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PICKUP_ARMOR_LASER]);

		m_GameSkin.m_aSpritePickupWeapons[0] = m_GameSkin.m_SpritePickupHammer;
		m_GameSkin.m_aSpritePickupWeapons[1] = m_GameSkin.m_SpritePickupGun;
		m_GameSkin.m_aSpritePickupWeapons[2] = m_GameSkin.m_SpritePickupShotgun;
		m_GameSkin.m_aSpritePickupWeapons[3] = m_GameSkin.m_SpritePickupGrenade;
		m_GameSkin.m_aSpritePickupWeapons[4] = m_GameSkin.m_SpritePickupLaser;
		m_GameSkin.m_aSpritePickupWeapons[5] = m_GameSkin.m_SpritePickupNinja;

		m_GameSkin.m_aSpritePickupWeaponArmor[0] = m_GameSkin.m_SpritePickupArmorShotgun;
		m_GameSkin.m_aSpritePickupWeaponArmor[1] = m_GameSkin.m_SpritePickupArmorGrenade;
		m_GameSkin.m_aSpritePickupWeaponArmor[2] = m_GameSkin.m_SpritePickupArmorNinja;
		m_GameSkin.m_aSpritePickupWeaponArmor[3] = m_GameSkin.m_SpritePickupArmorLaser;

		// flags
		m_GameSkin.m_SpriteFlagBlue = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_FLAG_BLUE]);
		m_GameSkin.m_SpriteFlagRed = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_FLAG_RED]);

		// ninja bar (0.7)
		if(!Graphics()->IsSpriteTextureFullyTransparent(ImgInfo, &client_data7::g_pData->m_aSprites[client_data7::SPRITE_NINJA_BAR_FULL_LEFT]) ||
			!Graphics()->IsSpriteTextureFullyTransparent(ImgInfo, &client_data7::g_pData->m_aSprites[client_data7::SPRITE_NINJA_BAR_FULL]) ||
			!Graphics()->IsSpriteTextureFullyTransparent(ImgInfo, &client_data7::g_pData->m_aSprites[client_data7::SPRITE_NINJA_BAR_EMPTY]) ||
			!Graphics()->IsSpriteTextureFullyTransparent(ImgInfo, &client_data7::g_pData->m_aSprites[client_data7::SPRITE_NINJA_BAR_EMPTY_RIGHT]))
		{
			m_GameSkin.m_SpriteNinjaBarFullLeft = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &client_data7::g_pData->m_aSprites[client_data7::SPRITE_NINJA_BAR_FULL_LEFT]);
			m_GameSkin.m_SpriteNinjaBarFull = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &client_data7::g_pData->m_aSprites[client_data7::SPRITE_NINJA_BAR_FULL]);
			m_GameSkin.m_SpriteNinjaBarEmpty = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &client_data7::g_pData->m_aSprites[client_data7::SPRITE_NINJA_BAR_EMPTY]);
			m_GameSkin.m_SpriteNinjaBarEmptyRight = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &client_data7::g_pData->m_aSprites[client_data7::SPRITE_NINJA_BAR_EMPTY_RIGHT]);
		}

		m_GameSkinLoaded = true;
	}
	ImgInfo.Free();
	if(FallbackImgInfo.has_value())
		FallbackImgInfo.value().Free();
}

void CGameClient::LoadEmoticonsSkin(const char *pPath, bool AsDir)
{
	if(m_EmoticonsSkinLoaded)
	{
		for(auto &SpriteEmoticon : m_EmoticonsSkin.m_aSpriteEmoticons)
			Graphics()->UnloadTexture(&SpriteEmoticon);

		m_EmoticonsSkinLoaded = false;
	}

	CImageAsset LoadedAsset = LoadAssetFromPath(pPath, AsDir, IMAGE_EMOTICONS, "emoticons");
	CImageInfo &ImgInfo = LoadedAsset.m_ImageInfo;
	std::optional<CImageInfo> &FallbackImgInfo = LoadedAsset.m_FallbackImageInfo;
	if(!LoadedAsset.IsLoaded() && !LoadedAsset.m_IsDefault)
	{
		if(AsDir)
			LoadEmoticonsSkin("default");
		else
			LoadEmoticonsSkin(pPath, true);
	}
	else if(LoadedAsset.IsLoaded() && Graphics()->CheckImageDivisibility(LoadedAsset.m_aPath, ImgInfo, g_pData->m_aSprites[SPRITE_OOP].m_pSet->m_Gridx, g_pData->m_aSprites[SPRITE_OOP].m_pSet->m_Gridy, true) && Graphics()->IsImageFormatRgba(LoadedAsset.m_aPath, ImgInfo))
	{
		for(int i = 0; i < 16; ++i)
			m_EmoticonsSkin.m_aSpriteEmoticons[i] = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_OOP + i]);

		m_EmoticonsSkinLoaded = true;
	}
	ImgInfo.Free();
	if(FallbackImgInfo.has_value())
		FallbackImgInfo.value().Free();
}

void CGameClient::LoadParticlesSkin(const char *pPath, bool AsDir)
{
	if(m_ParticlesSkinLoaded)
	{
		Graphics()->UnloadTexture(&m_ParticlesSkin.m_SpriteParticleSlice);
		Graphics()->UnloadTexture(&m_ParticlesSkin.m_SpriteParticleBall);
		for(auto &SpriteParticleSplat : m_ParticlesSkin.m_aSpriteParticleSplat)
			Graphics()->UnloadTexture(&SpriteParticleSplat);
		Graphics()->UnloadTexture(&m_ParticlesSkin.m_SpriteParticleSmoke);
		Graphics()->UnloadTexture(&m_ParticlesSkin.m_SpriteParticleShell);
		Graphics()->UnloadTexture(&m_ParticlesSkin.m_SpriteParticleExpl);
		Graphics()->UnloadTexture(&m_ParticlesSkin.m_SpriteParticleAirJump);
		Graphics()->UnloadTexture(&m_ParticlesSkin.m_SpriteParticleHit);

		for(auto &SpriteParticle : m_ParticlesSkin.m_aSpriteParticles)
			SpriteParticle = IGraphics::CTextureHandle();

		m_ParticlesSkinLoaded = false;
	}

	CImageAsset LoadedAsset = LoadAssetFromPath(pPath, AsDir, IMAGE_PARTICLES, "particles");
	CImageInfo &ImgInfo = LoadedAsset.m_ImageInfo;
	std::optional<CImageInfo> &FallbackImgInfo = LoadedAsset.m_FallbackImageInfo;
	if(!LoadedAsset.IsLoaded() && !LoadedAsset.m_IsDefault)
	{
		if(AsDir)
			LoadParticlesSkin("default");
		else
			LoadParticlesSkin(pPath, true);
	}
	else if(LoadedAsset.IsLoaded() && Graphics()->CheckImageDivisibility(LoadedAsset.m_aPath, ImgInfo, g_pData->m_aSprites[SPRITE_PART_SLICE].m_pSet->m_Gridx, g_pData->m_aSprites[SPRITE_PART_SLICE].m_pSet->m_Gridy, true) && Graphics()->IsImageFormatRgba(LoadedAsset.m_aPath, ImgInfo))
	{
		m_ParticlesSkin.m_SpriteParticleSlice = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PART_SLICE]);
		m_ParticlesSkin.m_SpriteParticleBall = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PART_BALL]);
		for(int i = 0; i < 3; ++i)
			m_ParticlesSkin.m_aSpriteParticleSplat[i] = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PART_SPLAT01 + i]);
		m_ParticlesSkin.m_SpriteParticleSmoke = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PART_SMOKE]);
		m_ParticlesSkin.m_SpriteParticleShell = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PART_SHELL]);
		m_ParticlesSkin.m_SpriteParticleExpl = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PART_EXPL01]);
		m_ParticlesSkin.m_SpriteParticleAirJump = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PART_AIRJUMP]);
		m_ParticlesSkin.m_SpriteParticleHit = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PART_HIT01]);

		m_ParticlesSkin.m_aSpriteParticles[0] = m_ParticlesSkin.m_SpriteParticleSlice;
		m_ParticlesSkin.m_aSpriteParticles[1] = m_ParticlesSkin.m_SpriteParticleBall;
		for(int i = 0; i < 3; ++i)
			m_ParticlesSkin.m_aSpriteParticles[2 + i] = m_ParticlesSkin.m_aSpriteParticleSplat[i];
		m_ParticlesSkin.m_aSpriteParticles[5] = m_ParticlesSkin.m_SpriteParticleSmoke;
		m_ParticlesSkin.m_aSpriteParticles[6] = m_ParticlesSkin.m_SpriteParticleShell;
		m_ParticlesSkin.m_aSpriteParticles[7] = m_ParticlesSkin.m_SpriteParticleExpl;
		m_ParticlesSkin.m_aSpriteParticles[8] = m_ParticlesSkin.m_SpriteParticleAirJump;
		m_ParticlesSkin.m_aSpriteParticles[9] = m_ParticlesSkin.m_SpriteParticleHit;

		m_ParticlesSkinLoaded = true;
	}
	ImgInfo.Free();
	if(FallbackImgInfo.has_value())
		FallbackImgInfo.value().Free();
}

void CGameClient::LoadHudSkin(const char *pPath, bool AsDir)
{
	if(m_HudSkinLoaded)
	{
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudAirjump);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudAirjumpEmpty);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudSolo);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudCollisionDisabled);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudEndlessJump);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudEndlessHook);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudJetpack);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudFreezeBarFullLeft);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudFreezeBarFull);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudFreezeBarEmpty);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudFreezeBarEmptyRight);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudNinjaBarFullLeft);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudNinjaBarFull);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudNinjaBarEmpty);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudNinjaBarEmptyRight);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudHookHitDisabled);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudHammerHitDisabled);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudShotgunHitDisabled);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudGrenadeHitDisabled);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudLaserHitDisabled);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudGunHitDisabled);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudDeepFrozen);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudLiveFrozen);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudTeleportGrenade);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudTeleportGun);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudTeleportLaser);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudPracticeMode);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudLockMode);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudTeam0Mode);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudDummyHammer);
		Graphics()->UnloadTexture(&m_HudSkin.m_SpriteHudDummyCopy);
		m_HudSkinLoaded = false;
	}

	CImageAsset LoadedAsset = LoadAssetFromPath(pPath, AsDir, IMAGE_HUD, "hud");
	CImageInfo &ImgInfo = LoadedAsset.m_ImageInfo;
	std::optional<CImageInfo> &FallbackImgInfo = LoadedAsset.m_FallbackImageInfo;
	if(!LoadedAsset.IsLoaded() && !LoadedAsset.m_IsDefault)
	{
		if(AsDir)
			LoadHudSkin("default");
		else
			LoadHudSkin(pPath, true);
	}
	else if(LoadedAsset.IsLoaded() && Graphics()->CheckImageDivisibility(LoadedAsset.m_aPath, ImgInfo, g_pData->m_aSprites[SPRITE_HUD_AIRJUMP].m_pSet->m_Gridx, g_pData->m_aSprites[SPRITE_HUD_AIRJUMP].m_pSet->m_Gridy, true) && Graphics()->IsImageFormatRgba(LoadedAsset.m_aPath, ImgInfo))
	{
		m_HudSkin.m_SpriteHudAirjump = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_AIRJUMP]);
		m_HudSkin.m_SpriteHudAirjumpEmpty = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_AIRJUMP_EMPTY]);
		m_HudSkin.m_SpriteHudSolo = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_SOLO]);
		m_HudSkin.m_SpriteHudCollisionDisabled = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_COLLISION_DISABLED]);
		m_HudSkin.m_SpriteHudEndlessJump = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_ENDLESS_JUMP]);
		m_HudSkin.m_SpriteHudEndlessHook = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_ENDLESS_HOOK]);
		m_HudSkin.m_SpriteHudJetpack = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_JETPACK]);
		m_HudSkin.m_SpriteHudFreezeBarFullLeft = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_FREEZE_BAR_FULL_LEFT]);
		m_HudSkin.m_SpriteHudFreezeBarFull = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_FREEZE_BAR_FULL]);
		m_HudSkin.m_SpriteHudFreezeBarEmpty = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_FREEZE_BAR_EMPTY]);
		m_HudSkin.m_SpriteHudFreezeBarEmptyRight = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_FREEZE_BAR_EMPTY_RIGHT]);
		m_HudSkin.m_SpriteHudNinjaBarFullLeft = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_NINJA_BAR_FULL_LEFT]);
		m_HudSkin.m_SpriteHudNinjaBarFull = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_NINJA_BAR_FULL]);
		m_HudSkin.m_SpriteHudNinjaBarEmpty = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_NINJA_BAR_EMPTY]);
		m_HudSkin.m_SpriteHudNinjaBarEmptyRight = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_NINJA_BAR_EMPTY_RIGHT]);
		m_HudSkin.m_SpriteHudHookHitDisabled = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_HOOK_HIT_DISABLED]);
		m_HudSkin.m_SpriteHudHammerHitDisabled = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_HAMMER_HIT_DISABLED]);
		m_HudSkin.m_SpriteHudShotgunHitDisabled = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_SHOTGUN_HIT_DISABLED]);
		m_HudSkin.m_SpriteHudGrenadeHitDisabled = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_GRENADE_HIT_DISABLED]);
		m_HudSkin.m_SpriteHudLaserHitDisabled = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_LASER_HIT_DISABLED]);
		m_HudSkin.m_SpriteHudGunHitDisabled = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_GUN_HIT_DISABLED]);
		m_HudSkin.m_SpriteHudDeepFrozen = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_DEEP_FROZEN]);
		m_HudSkin.m_SpriteHudLiveFrozen = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_LIVE_FROZEN]);
		m_HudSkin.m_SpriteHudTeleportGrenade = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_TELEPORT_GRENADE]);
		m_HudSkin.m_SpriteHudTeleportGun = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_TELEPORT_GUN]);
		m_HudSkin.m_SpriteHudTeleportLaser = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_TELEPORT_LASER]);
		m_HudSkin.m_SpriteHudPracticeMode = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_PRACTICE_MODE]);
		m_HudSkin.m_SpriteHudLockMode = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_LOCK_MODE]);
		m_HudSkin.m_SpriteHudTeam0Mode = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_TEAM0_MODE]);
		m_HudSkin.m_SpriteHudDummyHammer = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_DUMMY_HAMMER]);
		m_HudSkin.m_SpriteHudDummyCopy = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_HUD_DUMMY_COPY]);

		m_HudSkinLoaded = true;
	}
	ImgInfo.Free();
	if(FallbackImgInfo.has_value())
		FallbackImgInfo.value().Free();
}

void CGameClient::LoadExtrasSkin(const char *pPath, bool AsDir)
{
	if(m_ExtrasSkinLoaded)
	{
		Graphics()->UnloadTexture(&m_ExtrasSkin.m_SpriteParticleSnowflake);
		Graphics()->UnloadTexture(&m_ExtrasSkin.m_SpriteParticleSparkle);
		Graphics()->UnloadTexture(&m_ExtrasSkin.m_SpritePulley);
		Graphics()->UnloadTexture(&m_ExtrasSkin.m_SpriteHectagon);

		for(auto &SpriteParticle : m_ExtrasSkin.m_aSpriteParticles)
			SpriteParticle = IGraphics::CTextureHandle();

		m_ExtrasSkinLoaded = false;
	}

	CImageAsset LoadedAsset = LoadAssetFromPath(pPath, AsDir, IMAGE_EXTRAS, "extras");
	CImageInfo &ImgInfo = LoadedAsset.m_ImageInfo;
	std::optional<CImageInfo> &FallbackImgInfo = LoadedAsset.m_FallbackImageInfo;
	if(!LoadedAsset.IsLoaded() && !LoadedAsset.m_IsDefault)
	{
		if(AsDir)
			LoadExtrasSkin("default");
		else
			LoadExtrasSkin(pPath, true);
	}
	else if(LoadedAsset.IsLoaded() && Graphics()->CheckImageDivisibility(LoadedAsset.m_aPath, ImgInfo, g_pData->m_aSprites[SPRITE_PART_SNOWFLAKE].m_pSet->m_Gridx, g_pData->m_aSprites[SPRITE_PART_SNOWFLAKE].m_pSet->m_Gridy, true) && Graphics()->IsImageFormatRgba(LoadedAsset.m_aPath, ImgInfo))
	{
		m_ExtrasSkin.m_SpriteParticleSnowflake = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PART_SNOWFLAKE]);
		m_ExtrasSkin.m_SpriteParticleSparkle = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PART_SPARKLE]);
		m_ExtrasSkin.m_SpritePulley = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PART_PULLEY]);
		m_ExtrasSkin.m_SpriteHectagon = Graphics()->LoadSpriteTexture(ImgInfo, FallbackImgInfo, &g_pData->m_aSprites[SPRITE_PART_HECTAGON]);

		m_ExtrasSkin.m_aSpriteParticles[0] = m_ExtrasSkin.m_SpriteParticleSnowflake;
		m_ExtrasSkin.m_aSpriteParticles[1] = m_ExtrasSkin.m_SpriteParticleSparkle;
		m_ExtrasSkin.m_aSpriteParticles[2] = m_ExtrasSkin.m_SpritePulley;
		m_ExtrasSkin.m_aSpriteParticles[3] = m_ExtrasSkin.m_SpriteHectagon;

		m_ExtrasSkinLoaded = true;
	}
	ImgInfo.Free();
	if(FallbackImgInfo.has_value())
		FallbackImgInfo.value().Free();
}

void CGameClient::RefreshSkin(const std::shared_ptr<CManagedTeeRenderInfo> &pManagedTeeRenderInfo)
{
	CTeeRenderInfo &TeeInfo = pManagedTeeRenderInfo->TeeRenderInfo();
	const CSkinDescriptor &SkinDescriptor = pManagedTeeRenderInfo->SkinDescriptor();

	if(SkinDescriptor.m_Flags & CSkinDescriptor::FLAG_SIX)
	{
		TeeInfo.Apply(m_Skins.Find(SkinDescriptor.m_aSkinName));
	}

	if(SkinDescriptor.m_Flags & CSkinDescriptor::FLAG_SEVEN)
	{
		for(int Dummy = 0; Dummy < NUM_DUMMIES; Dummy++)
		{
			for(int Part = 0; Part < protocol7::NUM_SKINPARTS; Part++)
			{
				m_Skins7.FindSkinPart(Part, SkinDescriptor.m_aSixup[Dummy].m_aaSkinPartNames[Part], true)->ApplyTo(TeeInfo.m_aSixup[Dummy]);

				if(SkinDescriptor.m_aSixup[Dummy].m_XmasHat)
				{
					TeeInfo.m_aSixup[Dummy].m_HatTexture = m_Skins7.XmasHatTexture();
				}
				else
				{
					TeeInfo.m_aSixup[Dummy].m_HatTexture.Invalidate();
				}

				if(SkinDescriptor.m_aSixup[Dummy].m_BotDecoration)
				{
					TeeInfo.m_aSixup[Dummy].m_BotTexture = m_Skins7.BotDecorationTexture();
				}
				else
				{
					TeeInfo.m_aSixup[Dummy].m_BotTexture.Invalidate();
				}
			}
		}
	}

	if(SkinDescriptor.m_Flags != 0 && pManagedTeeRenderInfo->m_RefreshCallback)
	{
		pManagedTeeRenderInfo->m_RefreshCallback();
	}
}

void CGameClient::RefreshSkins(int SkinDescriptorFlags)
{
	dbg_assert(SkinDescriptorFlags != 0, "SkinDescriptorFlags invalid");

	const auto SkinStartLoadTime = time_get_nanoseconds();
	const auto &&ProgressCallback = [&]() {
		// if skin refreshing takes to long, swap to a loading screen
		if(time_get_nanoseconds() - SkinStartLoadTime > 500ms)
		{
			m_Menus.RenderLoading(Localize("Loading skin files"), "", 0);
		}
	};
	if(SkinDescriptorFlags & CSkinDescriptor::FLAG_SIX)
	{
		m_Skins.Refresh(ProgressCallback);
	}
	if(SkinDescriptorFlags & CSkinDescriptor::FLAG_SEVEN)
	{
		m_Skins7.Refresh(ProgressCallback);
	}

	for(std::shared_ptr<CManagedTeeRenderInfo> &pManagedTeeRenderInfo : m_vpManagedTeeRenderInfos)
	{
		if(!(pManagedTeeRenderInfo->SkinDescriptor().m_Flags & SkinDescriptorFlags))
		{
			continue;
		}
		RefreshSkin(pManagedTeeRenderInfo);
	}
}

void CGameClient::OnSkinUpdate(const char *pSkinName)
{
	// If the refreshed skin's name starts with the current skin prefix, we also have to
	// refresh skins matching the unprefixed skin name, e.g. if "santa_cammo" is refreshed
	// with prefix "santa" we need to refresh both "santa_cammo" and "cammo".
	const char *pSkinPrefix = m_Skins.SkinPrefix();
	const int SkinPrefixLength = str_length(pSkinPrefix);
	char aSkinNameWithoutPrefix[MAX_SKIN_LENGTH];
	if(SkinPrefixLength > 0 &&
		str_comp_num(pSkinName, pSkinPrefix, SkinPrefixLength) == 0 &&
		pSkinName[SkinPrefixLength] == '_' &&
		pSkinName[SkinPrefixLength + 1] != '\0')
	{
		str_copy(aSkinNameWithoutPrefix, &pSkinName[SkinPrefixLength + 1]);
	}
	else
	{
		aSkinNameWithoutPrefix[0] = '\0';
	}
	const auto &&NameMatches = [&](const char *pCheckName) {
		if(str_comp(pCheckName, pSkinName) == 0)
		{
			return true;
		}
		if(aSkinNameWithoutPrefix[0] != '\0' &&
			str_comp(pCheckName, aSkinNameWithoutPrefix) == 0)
		{
			return true;
		}
		return false;
	};

	for(std::shared_ptr<CManagedTeeRenderInfo> &pManagedTeeRenderInfo : m_vpManagedTeeRenderInfos)
	{
		if(!(pManagedTeeRenderInfo->SkinDescriptor().m_Flags & CSkinDescriptor::FLAG_SIX) ||
			!NameMatches(pManagedTeeRenderInfo->SkinDescriptor().m_aSkinName))
		{
			continue;
		}
		RefreshSkin(pManagedTeeRenderInfo);
	}
}

std::shared_ptr<CManagedTeeRenderInfo> CGameClient::CreateManagedTeeRenderInfo(const CTeeRenderInfo &TeeRenderInfo, const CSkinDescriptor &SkinDescriptor)
{
	std::shared_ptr<CManagedTeeRenderInfo> pManagedTeeRenderInfo = std::make_shared<CManagedTeeRenderInfo>(TeeRenderInfo, SkinDescriptor);
	RefreshSkin(pManagedTeeRenderInfo);
	m_vpManagedTeeRenderInfos.emplace_back(pManagedTeeRenderInfo);
	return pManagedTeeRenderInfo;
}

std::shared_ptr<CManagedTeeRenderInfo> CGameClient::CreateManagedTeeRenderInfo(const CClientData &Client)
{
	return CreateManagedTeeRenderInfo(Client.m_RenderInfo, Client.ToSkinDescriptor());
}

void CGameClient::UpdateManagedTeeRenderInfos()
{
	while(!m_vpManagedTeeRenderInfos.empty())
	{
		auto UnusedInfo = std::find_if(m_vpManagedTeeRenderInfos.begin(), m_vpManagedTeeRenderInfos.end(), [&](const auto &pItem) {
			return pItem.use_count() <= 1;
		});
		if(UnusedInfo == m_vpManagedTeeRenderInfos.end())
		{
			break;
		}
		m_vpManagedTeeRenderInfos.erase(UnusedInfo);
	}
}

void CGameClient::CollectManagedTeeRenderInfos(const std::function<void(const char *pSkinName)> &ActiveSkinAcceptor)
{
	for(const std::shared_ptr<CManagedTeeRenderInfo> &pManagedTeeRenderInfo : m_vpManagedTeeRenderInfos)
	{
		if(pManagedTeeRenderInfo->m_SkinDescriptor.m_Flags & CSkinDescriptor::FLAG_SIX)
		{
			ActiveSkinAcceptor(pManagedTeeRenderInfo->m_SkinDescriptor.m_aSkinName);
		}
	}
}

void CGameClient::ConchainRefreshSkins(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	CGameClient *pThis = static_cast<CGameClient *>(pUserData);
	pfnCallback(pResult, pCallbackUserData);
	if(pResult->NumArguments() && pThis->m_Menus.IsInit())
	{
		pThis->RefreshSkins(CSkinDescriptor::FLAG_SIX);
	}
}

void CGameClient::ConchainRefreshEventSkins(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	CGameClient *pThis = static_cast<CGameClient *>(pUserData);
	pfnCallback(pResult, pCallbackUserData);
	if(pResult->NumArguments() && pThis->m_Menus.IsInit())
	{
		pThis->m_Skins.RefreshEventSkins();
		pThis->RefreshSkins(CSkinDescriptor::FLAG_SIX);
	}
}

static bool UnknownMapSettingCallback(const char *pCommand, void *pUser)
{
	return true;
}

class CUnknownMapSettingCallbackGuard
{
	IConsole *m_pConsole;

public:
	explicit CUnknownMapSettingCallbackGuard(IConsole *pConsole) :
		m_pConsole(pConsole)
	{
		m_pConsole->SetUnknownCommandCallback(UnknownMapSettingCallback, nullptr);
	}

	~CUnknownMapSettingCallbackGuard()
	{
		m_pConsole->SetUnknownCommandCallback(IConsole::EmptyUnknownCommandCallback, nullptr);
	}
};

void CGameClient::LoadMapSettings()
{
	m_MapBugs = CMapBugs::Create(Map()->BaseName(), Map()->Size(), Map()->Sha256());

	// Reset Tunezones
	for(int TuneZone = 0; TuneZone < TuneZone::NUM; TuneZone++)
	{
		TuningList()[TuneZone] = CTuningParams::DEFAULT;
		TuningList()[TuneZone].Set("gun_curvature", 0);
		TuningList()[TuneZone].Set("gun_speed", 1400);
		TuningList()[TuneZone].Set("shotgun_curvature", 0);
		TuningList()[TuneZone].Set("shotgun_speed", 500);
		TuningList()[TuneZone].Set("shotgun_speeddiff", 0);
	}

	// Load map tunings
	int Start, Num;
	Map()->GetType(MAPITEMTYPE_INFO, &Start, &Num);
	for(int i = Start; i < Start + Num; i++)
	{
		int ItemId;
		CMapItemInfoSettings *pItem = (CMapItemInfoSettings *)Map()->GetItem(i, nullptr, &ItemId);
		int ItemSize = Map()->GetItemSize(i);
		if(!pItem || ItemId != 0)
			continue;

		if(ItemSize < (int)sizeof(CMapItemInfoSettings))
			break;
		if(!(pItem->m_Settings > -1))
			break;

		const int Size = Map()->GetDataSize(pItem->m_Settings);
		const char *pSettings = (const char *)Map()->GetData(pItem->m_Settings);
		{
			CUnknownMapSettingCallbackGuard CallbackGuard(Console());
			if(!ForEachMapSetting(pSettings, Size, [&](const char *pCommand, size_t) {
				Console()->ExecuteLine(pCommand, IConsole::CLIENT_ID_GAME);
			}))
				dbg_msg("map/settings", "ignoring invalid map settings data");
		}
		// Keep the data cached until the map is unloaded; other map items may share this index.
		break;
	}
}

void CGameClient::ConTuneParam(IConsole::IResult *pResult, void *pUserData)
{
	CGameClient *pSelf = (CGameClient *)pUserData;
	const char *pParamName = pResult->GetString(0);
	if(pResult->NumArguments() == 2)
	{
		float NewValue = pResult->GetFloat(1);
		pSelf->TuningList()[0].Set(pParamName, NewValue);
	}
}

void CGameClient::ConTuneZone(IConsole::IResult *pResult, void *pUserData)
{
	CGameClient *pSelf = (CGameClient *)pUserData;
	int List = pResult->GetInteger(0);
	const char *pParamName = pResult->GetString(1);
	float NewValue = pResult->GetFloat(2);

	if(List >= 0 && List < TuneZone::NUM)
		pSelf->TuningList()[List].Set(pParamName, NewValue);
}

void CGameClient::ConMapbug(IConsole::IResult *pResult, void *pUserData)
{
	CGameClient *pSelf = (CGameClient *)pUserData;
	const char *pMapBugName = pResult->GetString(0);

	switch(pSelf->m_MapBugs.Update(pMapBugName))
	{
	case EMapBugUpdate::OK:
		break;
	case EMapBugUpdate::OVERRIDDEN:
		log_debug("mapbugs", "map-internal setting overridden by database");
		break;
	case EMapBugUpdate::NOTFOUND:
		log_debug("mapbugs", "unknown map bug '%s', ignoring", pMapBugName);
		break;
	default:
		dbg_assert_failed("unreachable");
	}
}

void CGameClient::ConchainMenuMap(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	CGameClient *pSelf = (CGameClient *)pUserData;
	if(pResult->NumArguments())
	{
		if(str_comp(g_Config.m_ClMenuMap, pResult->GetString(0)) != 0)
		{
			str_copy(g_Config.m_ClMenuMap, pResult->GetString(0));
			pSelf->m_MenuBackground.LoadMenuBackground();
		}
	}
	else
	{
		pfnCallback(pResult, pCallbackUserData);
	}
}

void CGameClient::ConchainMeowInput(IConsole::IResult *pResult, void *pUserData, IConsole::FCommandCallback pfnCallback, void *pCallbackUserData)
{
	CGameClient *pThis = static_cast<CGameClient *>(pUserData);
	const char *pValue = pResult->NumArguments() ? pResult->GetString(0) : nullptr;
	// 先校验，只有真正有效的显式赋值才锁定原生优先级（预测重放等游戏内执行不锁定）。
	float Parsed;
	const bool ValidExplicit = pValue && pValue[0] != '\0' && str_tofloat(pValue, &Parsed) && std::isfinite(Parsed) && pResult->m_ClientId != IConsole::CLIENT_ID_GAME;
	pfnCallback(pResult, pCallbackUserData);
	if(ValidExplicit)
		pThis->m_MeowInputCanonicalSeen = true;
}

void CGameClient::ConMeowInputLegacy(IConsole::IResult *pResult, void *pUserData)
{
	CGameClient *pThis = static_cast<CGameClient *>(pUserData);
	if(!pResult->NumArguments())
	{
		char aBuf[64];
		str_format(aBuf, sizeof(aBuf), "Value: %.9g (migrated to meow_input)", (double)g_Config.m_TcMeowInput);
		pThis->Console()->Print(IConsole::OUTPUT_LEVEL_STANDARD, "config", aBuf);
		return;
	}
	// 原生 meow_input 已被显式指定时，忽略旧键，避免旧客户端回写覆盖新精度。
	if(pThis->m_MeowInputCanonicalSeen)
		return;
	const int Legacy = std::clamp(pResult->GetInteger(0), 0, 500);
	g_Config.m_TcMeowInput = Legacy / 100.0f;
}

void CGameClient::DummyResetInput()
{
	if(!Client()->DummyConnected())
		return;

	if((m_DummyInput.m_Fire & 1) != 0)
		m_DummyInput.m_Fire++;

	m_Controls.ResetInput(!g_Config.m_ClDummy);
	m_Controls.m_aInputData[!g_Config.m_ClDummy].m_Hook = 0;
	m_Controls.m_aInputData[!g_Config.m_ClDummy].m_Fire = m_DummyInput.m_Fire;

	m_DummyInput = m_Controls.m_aInputData[!g_Config.m_ClDummy];
}

bool CGameClient::CanDisplayWarning() const
{
	return m_Menus.CanDisplayWarning();
}

CNetObjHandler *CGameClient::GetNetObjHandler()
{
	return &m_NetObjHandler;
}

protocol7::CNetObjHandler *CGameClient::GetNetObjHandler7()
{
	return &m_NetObjHandler7;
}

void CGameClient::SnapCollectEntities()
{
	int NumSnapItems = Client()->SnapNumItems(IClient::SNAP_CURRENT);

	std::vector<CSnapEntities> vItemData;
	std::vector<CSnapEntities> vItemEx;

	for(int Index = 0; Index < NumSnapItems; Index++)
	{
		const IClient::CSnapItem Item = Client()->SnapGetItem(IClient::SNAP_CURRENT, Index);
		if(Item.m_Type == NETOBJTYPE_ENTITYEX)
			vItemEx.push_back({Item, nullptr});
		else if(Item.m_Type == NETOBJTYPE_PICKUP || Item.m_Type == NETOBJTYPE_DDNETPICKUP || Item.m_Type == NETOBJTYPE_LASER || Item.m_Type == NETOBJTYPE_DDNETLASER || Item.m_Type == NETOBJTYPE_PROJECTILE || Item.m_Type == NETOBJTYPE_DDRACEPROJECTILE || Item.m_Type == NETOBJTYPE_DDNETPROJECTILE)
			vItemData.push_back({Item, nullptr});
	}

	// sort by id
	class CEntComparer
	{
	public:
		bool operator()(const CSnapEntities &Lhs, const CSnapEntities &Rhs) const
		{
			return Lhs.m_Item.m_Id < Rhs.m_Item.m_Id;
		}
	};

	std::sort(vItemData.begin(), vItemData.end(), CEntComparer());
	std::sort(vItemEx.begin(), vItemEx.end(), CEntComparer());

	// merge extended items with items they belong to
	m_vSnapEntities.clear();

	size_t IndexEx = 0;
	for(const CSnapEntities &Ent : vItemData)
	{
		while(IndexEx < vItemEx.size() && vItemEx[IndexEx].m_Item.m_Id < Ent.m_Item.m_Id)
			IndexEx++;

		const CNetObj_EntityEx *pDataEx = nullptr;
		if(IndexEx < vItemEx.size() && vItemEx[IndexEx].m_Item.m_Id == Ent.m_Item.m_Id)
			pDataEx = (const CNetObj_EntityEx *)vItemEx[IndexEx].m_Item.m_pData;

		m_vSnapEntities.push_back({Ent.m_Item, pDataEx});
	}
}

void CGameClient::OnSaveCodeNetMessage(const CNetMsg_Sv_SaveCode *pMsg)
{
	char aBuf[512];
	if(pMsg->m_pError[0] != '\0')
		m_Chat.AddLine(-1, TEAM_ALL, pMsg->m_pError);

	int State = pMsg->m_State;
	if(State == SAVESTATE_PENDING)
	{
		if(pMsg->m_pCode[0] == '\0')
		{
			str_format(aBuf, sizeof(aBuf),
				Localize("Team save in progress. You'll be able to load with '/load %s'"),
				pMsg->m_pGeneratedCode);
		}
		else
		{
			str_format(aBuf, sizeof(aBuf),
				Localize("Team save in progress. You'll be able to load with '/load %s' if save is successful or with '/load %s' if it fails"),
				pMsg->m_pCode,
				pMsg->m_pGeneratedCode);
		}
		m_Chat.AddLine(-1, TEAM_ALL, aBuf);
	}
	else if(State == SAVESTATE_DONE)
	{
		if(pMsg->m_pServerName[0] == '\0')
		{
			str_format(aBuf, sizeof(aBuf),
				"Team successfully saved by %s. Use '/load %s' to continue",
				pMsg->m_pSaveRequester,
				pMsg->m_pCode[0] ? pMsg->m_pCode : pMsg->m_pGeneratedCode);
		}
		else
		{
			str_format(aBuf, sizeof(aBuf),
				"Team successfully saved by %s. Use '/load %s' on %s to continue",
				pMsg->m_pSaveRequester,
				pMsg->m_pCode[0] ? pMsg->m_pCode : pMsg->m_pGeneratedCode,
				pMsg->m_pServerName);
		}
		m_Chat.AddLine(-1, TEAM_ALL, aBuf);
	}
	else if(State == SAVESTATE_FALLBACKFILE)
	{
		if(pMsg->m_pServerName[0] == '\0')
		{
			str_format(aBuf, sizeof(aBuf),
				Localize("Team successfully saved by %s. The database connection failed, using generated save code instead to avoid collisions. Use '/load %s' to continue"),
				pMsg->m_pSaveRequester,
				pMsg->m_pGeneratedCode);
		}
		else
		{
			str_format(aBuf, sizeof(aBuf),
				Localize("Team successfully saved by %s. The database connection failed, using generated save code instead to avoid collisions. Use '/load %s' on %s to continue"),
				pMsg->m_pSaveRequester,
				pMsg->m_pGeneratedCode,
				pMsg->m_pServerName);
		}
		m_Chat.AddLine(-1, TEAM_ALL, aBuf);
	}
	else if(State == SAVESTATE_ERROR)
	{
		m_Chat.AddLine(-1, TEAM_ALL, Localize("Save failed!"));
	}

	if(State != SAVESTATE_PENDING && State != SAVESTATE_ERROR && Client()->State() != IClient::STATE_DEMOPLAYBACK)
	{
		StoreSave(pMsg->m_pTeamMembers, pMsg->m_pCode[0] ? pMsg->m_pCode : pMsg->m_pGeneratedCode);
	}
}

void CGameClient::StoreSave(const char *pTeamMembers, const char *pGeneratedCode) const
{
	static constexpr const char *SAVES_HEADER[] = {
		"Time",
		"Players",
		"Map",
		"Code",
	};

	char aTimestamp[20];
	str_timestamp_format(aTimestamp, sizeof(aTimestamp), TimestampFormat::SPACE);

	const bool SavesFileExists = Storage()->FileExists(SAVES_FILE, IStorage::TYPE_SAVE);
	IOHANDLE File = Storage()->OpenFile(SAVES_FILE, IOFLAG_APPEND, IStorage::TYPE_SAVE);
	if(!File)
	{
		log_error("saves", "Failed to open the saves file '%s'", SAVES_FILE);
		return;
	}

	const char *apColumns[std::size(SAVES_HEADER)] = {
		aTimestamp,
		pTeamMembers,
		Map()->BaseName(),
		pGeneratedCode,
	};

	if(!SavesFileExists)
	{
		CsvWrite(File, std::size(SAVES_HEADER), SAVES_HEADER);
	}
	CsvWrite(File, std::size(SAVES_HEADER), apColumns);
	io_close(File);
}

// TClient

bool CGameClient::CheckNewInput()
{
	return m_Controls.CheckNewInput();
}

void CGameClient::SetConnectInfo(const NETADDR *pAddress)
{
	m_ConnectServerInfo = std::nullopt;
	if(!pAddress)
		return;
	const auto *pEntry = ServerBrowser()->Find(*pAddress);
	if(!pEntry)
		return;
	m_ConnectServerInfo = pEntry->m_Info;
	const CNetObj_GameInfoEx GameInfoEx = {.m_Version = 0};
	m_GameInfo = GetGameInfo(&GameInfoEx, 0, &*m_ConnectServerInfo);
}
