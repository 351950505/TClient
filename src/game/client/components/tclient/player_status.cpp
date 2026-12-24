#include "player_status.h"

#include <base/color.h>
#include <base/math.h>

#include <engine/font_icons.h>
#include <engine/friends.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <generated/protocol.h>

#include <game/client/components/tclient/liquid_glass.h>
#include <game/client/components/tclient/stack_tee_hint.h>
#include <game/client/gameclient.h>
#include <game/collision.h>
#include <game/gamecore.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace
{
	constexpr int BADGE_TEX_SIZE = 128;
	constexpr float BADGE_DISC_FRACTION = 0.36f;

	float SmoothStep(float Edge0, float Edge1, float Value)
	{
		const float T = std::clamp((Value - Edge0) / (Edge1 - Edge0), 0.0f, 1.0f);
		return T * T * (3.0f - 2.0f * T);
	}

	float SdSegment(vec2 Point, vec2 A, vec2 B)
	{
		const vec2 Pa = Point - A;
		const vec2 Ba = B - A;
		const float H = std::clamp(dot(Pa, Ba) / dot(Ba, Ba), 0.0f, 1.0f);
		return length(Pa - Ba * H);
	}

	float SmoothMin(float A, float B, float K)
	{
		const float H = std::clamp(0.5f + 0.5f * (B - A) / K, 0.0f, 1.0f);
		return mix(B, A, H) - K * H * (1.0f - H);
	}

	float SdTaperedTooth(float Px, float Py, float R0, float R1, float W0, float W1, float CornerR)
	{
		const float Ay = std::fabs(Py);
		const float T = std::clamp((Px - R0) / (R1 - R0), 0.0f, 1.0f);
		const float WidthAtX = mix(W0, W1, T);
		const bool Inside = Px >= R0 && Px <= R1 && Ay <= WidthAtX;
		const float Dist = std::min({
			SdSegment(vec2(Px, Ay), vec2(R0, W0), vec2(R1, W1)),
			SdSegment(vec2(Px, Ay), vec2(R1, 0.0f), vec2(R1, W1)),
			SdSegment(vec2(Px, Ay), vec2(R0, 0.0f), vec2(R0, W0)),
		});
		return (Inside ? -Dist : Dist) - CornerR;
	}

	// SF Symbols `gearshape.fill` 风格：8 枚圆润锥形齿 + 平滑齿根过渡 + 干净圆心孔
	float EvalAppleGearSdf(vec2 Uv)
	{
		const float Radius = length(Uv);
		const float Body = Radius - 0.390f;
		constexpr float Sector = pi / 4.0f;
		float Angle = std::fmod(std::atan2(Uv.y, Uv.x) + Sector * 0.5f, Sector);
		if(Angle < 0.0f)
			Angle += Sector;
		Angle -= Sector * 0.5f;
		const float Tooth = SdTaperedTooth(Radius * std::cos(Angle), Radius * std::sin(Angle), 0.335f, 0.545f, 0.092f, 0.060f, 0.038f);
		const float Outer = SmoothMin(Body, Tooth, 0.045f);
		const float Hole = 0.195f - Radius;
		return std::max(Outer, Hole);
	}

	// SF Symbols `arrow.down.to.line`（Semibold 笔重，圆端竖杆 + 90° 箭头 + 圆端落点横线）
	float EvalStackArrowSdf(vec2 Uv)
	{
		constexpr float HalfStroke = 0.070f;
		const float Stem = SdSegment(Uv, vec2(0.0f, -0.45f), vec2(0.0f, 0.10f)) - HalfStroke;
		const float LeftArm = SdSegment(Uv, vec2(-0.26f, -0.15f), vec2(0.0f, 0.11f)) - HalfStroke;
		const float RightArm = SdSegment(Uv, vec2(0.26f, -0.15f), vec2(0.0f, 0.11f)) - HalfStroke;
		const float LandingBar = SdSegment(Uv, vec2(-0.31f, 0.36f), vec2(0.31f, 0.36f)) - HalfStroke;
		return std::min({Stem, LeftArm, RightArm, LandingBar});
	}

	IGraphics::CTextureHandle BakeBadgeDiscTexture(IGraphics *pGraphics, bool ProminentGreen, const char *pTexName)
	{
		CImageInfo Image;
		Image.m_Width = BADGE_TEX_SIZE;
		Image.m_Height = BADGE_TEX_SIZE;
		Image.m_Format = CImageInfo::FORMAT_RGBA;
		Image.Allocate();
		if(!Image.m_pData)
			return IGraphics::CTextureHandle();

		const float Center = BADGE_TEX_SIZE * 0.5f;
		const float DiscR = BADGE_TEX_SIZE * BADGE_DISC_FRACTION;
		const float Aa = 1.25f / DiscR;

		for(int y = 0; y < BADGE_TEX_SIZE; ++y)
		{
			for(int x = 0; x < BADGE_TEX_SIZE; ++x)
			{
				const float Ux = ((float)x + 0.5f - Center) / DiscR;
				const float Uy = ((float)y + 0.5f - Center) / DiscR;
				const float R = std::hypot(Ux, Uy);

				const float Rs = std::hypot(Ux, Uy - 0.075f);
				const float ShadowDist = std::max(0.0f, Rs - 0.96f);
				const float ShadowAlpha = 0.26f * std::exp(-ShadowDist * ShadowDist * 22.0f) * SmoothStep(1.32f, 0.98f, Rs);

				const float DiscCov = 1.0f - SmoothStep(1.0f - Aa, 1.0f + Aa, R);
				float OutR = 0.0f;
				float OutG = 0.0f;
				float OutB = 0.0f;
				float OutA = ShadowAlpha;

				if(DiscCov > 0.001f)
				{
					const float GradT = std::clamp((Uy * 0.78f + Ux * 0.22f + 1.0f) * 0.5f, 0.0f, 1.0f);
					float Br = ProminentGreen ? mix(0.196f, 0.110f, GradT) : mix(0.145f, 0.075f, GradT);
					float Bg = ProminentGreen ? mix(0.780f, 0.610f, GradT) : mix(0.160f, 0.088f, GradT);
					float Bb = ProminentGreen ? mix(0.355f, 0.255f, GradT) : mix(0.195f, 0.112f, GradT);
					float Ba = ProminentGreen ? mix(0.91f, 0.95f, GradT) : mix(0.80f, 0.88f, GradT);

					const float Sheen = SmoothStep(0.10f, -0.95f, Uy) * SmoothStep(1.0f, 0.65f, R) * (ProminentGreen ? 0.11f : 0.07f);
					Br = std::clamp(Br + Sheen * (1.0f - Br), 0.0f, 1.0f);
					Bg = std::clamp(Bg + Sheen * (1.0f - Bg), 0.0f, 1.0f);
					Bb = std::clamp(Bb + Sheen * (1.0f - Bb), 0.0f, 1.0f);

					const float RimBand = SmoothStep(1.0f - 0.062f, 1.0f - 0.008f, R);
					const float RimLight = std::clamp(0.5f - 0.45f * Uy - 0.18f * Ux, 0.0f, 1.0f);
					const float RimAlpha = RimBand * mix(0.10f, ProminentGreen ? 0.56f : 0.46f, RimLight);
					Br = mix(Br, 1.0f, RimAlpha);
					Bg = mix(Bg, 1.0f, RimAlpha);
					Bb = mix(Bb, 1.0f, RimAlpha);
					Ba = std::clamp(Ba + RimAlpha * (1.0f - Ba), 0.0f, 1.0f);

					const float SrcA = Ba * DiscCov;
					const float CompA = SrcA + OutA * (1.0f - SrcA);
					if(CompA > 1e-5f)
					{
						OutR = (Br * SrcA + OutR * OutA * (1.0f - SrcA)) / CompA;
						OutG = (Bg * SrcA + OutG * OutA * (1.0f - SrcA)) / CompA;
						OutB = (Bb * SrcA + OutB * OutA * (1.0f - SrcA)) / CompA;
						OutA = CompA;
					}
				}

				uint8_t *pPixel = Image.m_pData + ((size_t)y * BADGE_TEX_SIZE + (size_t)x) * 4;
				pPixel[0] = (uint8_t)std::lround(std::clamp(OutR, 0.0f, 1.0f) * 255.0f);
				pPixel[1] = (uint8_t)std::lround(std::clamp(OutG, 0.0f, 1.0f) * 255.0f);
				pPixel[2] = (uint8_t)std::lround(std::clamp(OutB, 0.0f, 1.0f) * 255.0f);
				pPixel[3] = (uint8_t)std::lround(std::clamp(OutA, 0.0f, 1.0f) * 255.0f);
			}
		}

		return pGraphics->LoadTextureRawMove(Image, 0, pTexName);
	}

	template<typename FEvalSdf>
	IGraphics::CTextureHandle BakeGlyphMaskTexture(IGraphics *pGraphics, FEvalSdf EvalSdf, const char *pTexName)
	{
		CImageInfo Image;
		Image.m_Width = BADGE_TEX_SIZE;
		Image.m_Height = BADGE_TEX_SIZE;
		Image.m_Format = CImageInfo::FORMAT_RGBA;
		Image.Allocate();
		if(!Image.m_pData)
			return IGraphics::CTextureHandle();

		const float Center = BADGE_TEX_SIZE * 0.5f;
		const float DiscR = BADGE_TEX_SIZE * BADGE_DISC_FRACTION;
		const float Aa = 1.25f / DiscR;

		for(int y = 0; y < BADGE_TEX_SIZE; ++y)
		{
			for(int x = 0; x < BADGE_TEX_SIZE; ++x)
			{
				const vec2 Uv(((float)x + 0.5f - Center) / DiscR, ((float)y + 0.5f - Center) / DiscR);
				const float Coverage = 1.0f - SmoothStep(-Aa, Aa, EvalSdf(Uv));
				uint8_t *pPixel = Image.m_pData + ((size_t)y * BADGE_TEX_SIZE + (size_t)x) * 4;
				pPixel[0] = 255;
				pPixel[1] = 255;
				pPixel[2] = 255;
				pPixel[3] = (uint8_t)std::lround(std::clamp(Coverage, 0.0f, 1.0f) * 255.0f);
			}
		}

		return pGraphics->LoadTextureRawMove(Image, 0, pTexName);
	}
}

void CPlayerStatus::EnsureBadgeTextures()
{
	if(!m_DarkBadgeTexture.IsValid())
		m_DarkBadgeTexture = BakeBadgeDiscTexture(Graphics(), false, "tc-status-badge-dark");
	if(!m_GreenBadgeTexture.IsValid())
		m_GreenBadgeTexture = BakeBadgeDiscTexture(Graphics(), true, "tc-status-badge-green");
	if(!m_GearGlyphTexture.IsValid())
		m_GearGlyphTexture = BakeGlyphMaskTexture(Graphics(), EvalAppleGearSdf, "tc-status-glyph-gear");
	if(!m_StackGlyphTexture.IsValid())
		m_StackGlyphTexture = BakeGlyphMaskTexture(Graphics(), EvalStackArrowSdf, "tc-status-glyph-stack");
}

void CPlayerStatus::OnShutdown()
{
	if(m_DarkBadgeTexture.IsValid())
		Graphics()->UnloadTexture(&m_DarkBadgeTexture);
	if(m_GreenBadgeTexture.IsValid())
		Graphics()->UnloadTexture(&m_GreenBadgeTexture);
	if(m_GearGlyphTexture.IsValid())
		Graphics()->UnloadTexture(&m_GearGlyphTexture);
	if(m_StackGlyphTexture.IsValid())
		Graphics()->UnloadTexture(&m_StackGlyphTexture);
}

bool CPlayerStatus::SettingsOpen(int ClientId) const
{
	if(ClientId < 0 || ClientId >= MAX_CLIENTS)
		return false;
	// 原版协议标志位：服务器把每个玩家的输入 PlayerFlags 原样塞进 Character 快照
	const CGameClient::CSnapState::CCharacterInfo &Character = GameClient()->m_Snap.m_aCharacters[ClientId];
	if(!Character.m_Active)
		return false;
	return (Character.m_Cur.m_PlayerFlags & PLAYERFLAG_IN_MENU) != 0;
}

void CPlayerStatus::OnRender()
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;
	if(g_Config.m_TcShowSettingsGear != 0)
		RenderGears();
	RenderBlacklistSkulls();
	if(g_Config.m_MeStackTeeHint != 0)
		RenderStackTeeHint();
}

void CPlayerStatus::RenderGears()
{
	// 自己开着菜单时全屏被盖住，画了也看不见；聊天/控制台同理
	if(GameClient()->m_Menus.IsActive() || GameClient()->m_Chat.IsActive() || GameClient()->m_GameConsole.IsActive())
		return;

	const vec2 Center = GameClient()->m_Camera.m_Center;
	const CScreenRect WorldRect = Graphics()->MapScreenToWorld(Center.x, Center.y, 100.0f, 100.0f, 100.0f, 0, 0, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);
	const float ScreenW = (float)Graphics()->ScreenWidth();
	const float ScreenH = (float)Graphics()->ScreenHeight();
	const float WorldScale = ScreenH / WorldRect.Height();

	vec2 aGearPixels[MAX_CLIENTS];
	int NumGears = 0;
	for(int i = 0; i < MAX_CLIENTS; i++)
	{
		const CNetObj_PlayerInfo *pInfo = GameClient()->m_Snap.m_apPlayerInfos[i];
		if(!pInfo || pInfo->m_Local)
			continue;
		if(!SettingsOpen(i))
			continue;
		const vec2 Pos = GameClient()->m_aClients[i].m_RenderPos + vec2(0.0f, -46.0f);
		if(!WorldRect.Inside(Pos))
			continue;
		aGearPixels[NumGears++] = vec2(
			(Pos.x - WorldRect.m_TopLeft.x) * ScreenW / WorldRect.Width(),
			(Pos.y - WorldRect.m_TopLeft.y) * WorldScale);
	}
	if(NumGears == 0)
		return;

	EnsureBadgeTextures();
	if(!m_DarkBadgeTexture.IsValid() || !m_GearGlyphTexture.IsValid())
		return;

	const CScreenRect PrevRect = Graphics()->GetScreen();
	const float UiScale = std::max(0.75f, ScreenH / 1080.0f);
	// 圆盘可视半径与旧 13 世界单位对齐，远镜头保底清晰可读，近镜头克制不傻大
	const float DiscRadius = std::clamp(12.6f * WorldScale, 10.5f * UiScale, 18.0f * UiScale);
	const float QuadSize = DiscRadius / BADGE_DISC_FRACTION;
	const float HalfQuad = QuadSize * 0.5f;
	const float ShadowOffY = std::max(0.8f, 0.9f * UiScale);
	const ColorRGBA GearColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcSettingsGearColor)).WithAlpha(0.98f);

	Graphics()->MapScreen(CScreenRect(0.0f, 0.0f, ScreenW, ScreenH));

	Graphics()->TextureSet(m_DarkBadgeTexture);
	Graphics()->QuadsBegin();
	Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
	Graphics()->QuadsSetSubset(0.0f, 0.0f, 1.0f, 1.0f);
	for(int GearIndex = 0; GearIndex < NumGears; ++GearIndex)
	{
		const vec2 &Gear = aGearPixels[GearIndex];
		const IGraphics::CQuadItem Quad(Gear.x - HalfQuad, Gear.y - HalfQuad, QuadSize, QuadSize);
		Graphics()->QuadsDrawTL(&Quad, 1);
	}
	Graphics()->QuadsEnd();

	Graphics()->TextureSet(m_GearGlyphTexture);
	Graphics()->QuadsBegin();
	Graphics()->QuadsSetSubset(0.0f, 0.0f, 1.0f, 1.0f);
	Graphics()->SetColor(0.0f, 0.0f, 0.0f, 0.24f);
	for(int GearIndex = 0; GearIndex < NumGears; ++GearIndex)
	{
		const vec2 &Gear = aGearPixels[GearIndex];
		const IGraphics::CQuadItem ShadowQuad(Gear.x - HalfQuad, Gear.y - HalfQuad + ShadowOffY, QuadSize, QuadSize);
		Graphics()->QuadsDrawTL(&ShadowQuad, 1);
	}
	Graphics()->SetColor(GearColor);
	for(int GearIndex = 0; GearIndex < NumGears; ++GearIndex)
	{
		const vec2 &Gear = aGearPixels[GearIndex];
		const IGraphics::CQuadItem GlyphQuad(Gear.x - HalfQuad, Gear.y - HalfQuad, QuadSize, QuadSize);
		Graphics()->QuadsDrawTL(&GlyphQuad, 1);
	}
	Graphics()->QuadsEnd();

	Graphics()->TextureClear();
	Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
	Graphics()->MapScreen(PrevRect);
}

void CPlayerStatus::RenderBlacklistSkulls()
{
	if(GameClient()->m_Menus.IsActive() || GameClient()->m_GameConsole.IsActive() || GameClient()->Foes()->NumFriends() <= 0)
		return;

	// 先快速扫一遍当前服是否有存活的黑名单角色，无命中时绝不压入任何 MapScreen 渲染命令
	bool HasActiveFoe = false;
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		const CNetObj_PlayerInfo *pInfo = GameClient()->m_Snap.m_apPlayerInfos[i];
		if(pInfo && !pInfo->m_Local && GameClient()->m_Snap.m_aCharacters[i].m_Active && GameClient()->m_aClients[i].m_Foe)
		{
			HasActiveFoe = true;
			break;
		}
	}
	if(!HasActiveFoe)
		return;

	const CScreenRect PrevRect = Graphics()->GetScreen();
	const vec2 Center = GameClient()->m_Camera.m_Center;
	const CScreenRect WorldRect = Graphics()->MapScreenToWorld(Center.x, Center.y, 100.0f, 100.0f, 100.0f, 0, 0, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);

	vec2 aSkullPixels[MAX_CLIENTS];
	int NumSkulls = 0;
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		const CNetObj_PlayerInfo *pInfo = GameClient()->m_Snap.m_apPlayerInfos[i];
		if(!pInfo || pInfo->m_Local)
			continue;
		if(!GameClient()->m_Snap.m_aCharacters[i].m_Active)
			continue;
		if(!GameClient()->m_aClients[i].m_Foe)
			continue;

		// Keep a stable head anchor above the settings gear (-46), independent of nameplates.
		constexpr float OffsetY = -74.0f;

		const vec2 Pos = GameClient()->m_aClients[i].m_RenderPos + vec2(0.0f, OffsetY);
		if(!WorldRect.Inside(Pos))
			continue;
		if(NumSkulls == 0)
			Graphics()->MapScreen(WorldRect);
		Graphics()->TextureClear();
		Graphics()->QuadsBegin();
		Graphics()->SetColor(0.65f, 0.12f, 0.14f, 0.42f);
		Graphics()->DrawCircle(Pos.x, Pos.y, 14.5f, 32);
		Graphics()->SetColor(0.08f, 0.03f, 0.05f, 0.68f);
		Graphics()->DrawCircle(Pos.x, Pos.y, 13.0f, 32);
		Graphics()->QuadsEnd();

		const float Scale = Graphics()->ScreenHeight() / WorldRect.Height();
		aSkullPixels[NumSkulls++] = vec2(
			(Pos.x - WorldRect.m_TopLeft.x) * Graphics()->ScreenWidth() / WorldRect.Width(),
			(Pos.y - WorldRect.m_TopLeft.y) * Scale);
	}
	if(NumSkulls > 0)
	{
		const ColorRGBA PrevTextColor = TextRender()->GetTextColor();
		Graphics()->MapScreen(CScreenRect(0.0f, 0.0f, (float)Graphics()->ScreenWidth(), (float)Graphics()->ScreenHeight()));
		const float SkullSize = std::clamp(20.0f * Graphics()->ScreenHeight() / WorldRect.Height(), 10.0f, 96.0f);
		const float SkullFontScale = std::clamp(g_Config.m_TcFontSize / 100.0f, 0.5f, 2.0f);
		const float SkullFontSize = SkullSize / SkullFontScale;
		TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
		TextRender()->TextColor(ColorRGBA(1.0f, 0.32f, 0.30f, 0.96f));
		static float s_CachedSkullSize = -1.0f;
		static int s_CachedSkullTcFont = -1;
		static float s_CachedSkullWidth = 0.0f;
		if(std::abs(SkullSize - s_CachedSkullSize) > 0.05f || s_CachedSkullTcFont != g_Config.m_TcFontSize)
		{
			s_CachedSkullSize = SkullSize;
			s_CachedSkullTcFont = g_Config.m_TcFontSize;
			s_CachedSkullWidth = TextRender()->TextWidth(SkullFontSize, FontIcon::SKULL, -1, -1.0f);
		}
		for(int SkullIndex = 0; SkullIndex < NumSkulls; ++SkullIndex)
		{
			const vec2 &Skull = aSkullPixels[SkullIndex];
			TextRender()->Text(Skull.x - s_CachedSkullWidth / 2.0f, Skull.y - SkullSize / 2.0f, SkullFontSize, FontIcon::SKULL, -1.0f);
		}
		TextRender()->TextColor(PrevTextColor);
		TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
		Graphics()->MapScreen(PrevRect);
	}
}

bool CPlayerStatus::CollectStackTeeTargets(std::vector<tclient_stack_tee::SStackTeeTarget> &vOutTargets, bool &HasAlignedTarget) const
{
	vOutTargets.clear();
	HasAlignedTarget = false;

	if(g_Config.m_MeStackTeeHint == 0 || GameClient()->m_Snap.m_SpecInfo.m_Active)
		return false;

	const int LocalId = GameClient()->m_Snap.m_LocalClientId;
	if(LocalId < 0 || LocalId >= MAX_CLIENTS || !GameClient()->m_Snap.m_aCharacters[LocalId].m_Active ||
		!GameClient()->m_Snap.m_apPlayerInfos[LocalId])
		return false;

	const auto &Local = GameClient()->m_aClients[LocalId];
	const CCharacterCore &LocalCore = g_Config.m_TcFastInput != 0 ? Local.m_RegularPredicted : Local.m_Predicted;
	const bool LocalFrozen = LocalCore.m_FreezeEnd != 0 || LocalCore.m_DeepFrozen || LocalCore.m_LiveFrozen;
	if(LocalFrozen)
		return false;

	const vec2 LocalPos = Local.m_RenderPos;
	const int LocalTeam = GameClient()->m_Teams.Team(LocalId);
	const int LocalX = round_to_int(LocalPos.x);
	const float HalfSize = CCharacterCore::PhysicalSize() * 0.5f;
	const float PlayerCollisionRadius = CCharacterCore::PhysicalSize() * 1.25f;

	const tclient_stack_tee::CStackTeeCollisionState LocalCollisionState{
		LocalCore.m_Super, LocalCore.m_Solo, LocalCore.m_CollisionDisabled};
	const auto CanCollideWithClient = [&](int ClientId, const CCharacterCore &OtherCore) {
		const tclient_stack_tee::CStackTeeCollisionState OtherCollisionState{
			OtherCore.m_Super, OtherCore.m_Solo, OtherCore.m_CollisionDisabled};
		return tclient_stack_tee::CanPlayersCollide(GameClient()->m_Teams.CanCollide(LocalId, ClientId),
			LocalCore.m_Tuning.m_PlayerCollision, LocalCollisionState, OtherCollisionState);
	};

	const CCollision *pCollision = Collision();
	const float MapWidth = pCollision->GetWidth() * tclient_stack_tee::TILE_SIZE;
	const float MapHeight = pCollision->GetHeight() * tclient_stack_tee::TILE_SIZE;
	if(LocalPos.y < 0.0f || LocalPos.y >= MapHeight)
		return false;

	class CStackTeeSwitchQuery
	{
	public:
		const std::vector<SSwitchers> *m_pSwitchers;
		int m_Team;
		int m_SuperTeam;
	};
	const auto &Switchers = GameClient()->PredSwitchers();
	const CStackTeeSwitchQuery SwitchQuery{&Switchers, LocalTeam, GameClient()->m_Teams.TeamSuper()};
	const auto IsSwitchActive = [](unsigned char Number, void *pUser) {
		const auto &Query = *static_cast<const CStackTeeSwitchQuery *>(pUser);
		return Query.m_Team >= 0 && Query.m_Team < NUM_DDRACE_TEAMS && Query.m_Team != Query.m_SuperTeam &&
		       Number < Query.m_pSwitchers->size() && (*Query.m_pSwitchers)[Number].m_aStatus[Query.m_Team];
	};

	const tclient_stack_tee::CStackTeeHintCharacter LocalHint(true, LocalFrozen, LocalId, LocalX, LocalPos.y);

	for(int ClientId = 0; ClientId < MAX_CLIENTS; ++ClientId)
	{
		if(ClientId == LocalId || !GameClient()->m_aClients[ClientId].m_Active ||
			!GameClient()->m_Snap.m_aCharacters[ClientId].m_Active || !GameClient()->m_Snap.m_apPlayerInfos[ClientId])
			continue;

		const auto &Target = GameClient()->m_aClients[ClientId];
		const bool TargetFrozen = Target.m_FreezeEnd != 0 || Target.m_DeepFrozen || Target.m_LiveFrozen;
		if(!TargetFrozen)
			continue;

		const vec2 TargetPos = Target.m_RenderPos;
		if(TargetPos.y <= LocalPos.y || !tclient_stack_tee::IsWithinNearbyXRange(LocalPos.x, TargetPos.x))
			continue;

		const CCharacterCore &TargetCore = g_Config.m_TcFastInput != 0 ? Target.m_RegularPredicted : Target.m_Predicted;
		if(!CanCollideWithClient(ClientId, TargetCore))
			continue;

		const int TargetX = round_to_int(TargetPos.x);
		const tclient_stack_tee::CStackTeeHintCharacter TargetHint(true, TargetFrozen, ClientId, TargetX, TargetPos.y);
		const bool Stackable = tclient_stack_tee::IsCandidateStackable(
			true, LocalHint, TargetHint, LocalPos.x, TargetPos.x, [&] {
				if(TargetPos.x - HalfSize < 0.0f || TargetPos.x + HalfSize >= MapWidth ||
					TargetPos.y < 0.0f || TargetPos.y >= MapHeight)
					return false;

				const vec2 Start(TargetPos.x, LocalPos.y);
				if((pCollision->GetMoveRestrictions(IsSwitchActive, (void *)&SwitchQuery, Start, 0.0f) & CANTMOVE_DOWN) != 0)
					return false;

				// Simulate falling straight down at TargetPos.x until bottom touches the frozen tee.
				const vec2 End(TargetPos.x, TargetPos.y - 2.0f * HalfSize);
				for(int OtherId = 0; OtherId < MAX_CLIENTS; ++OtherId)
				{
					if(OtherId == LocalId || OtherId == ClientId || !GameClient()->m_aClients[OtherId].m_Active ||
						!GameClient()->m_Snap.m_aCharacters[OtherId].m_Active || !GameClient()->m_Snap.m_apPlayerInfos[OtherId])
						continue;
					const auto &Other = GameClient()->m_aClients[OtherId];
					const CCharacterCore &OtherCore = g_Config.m_TcFastInput != 0 ? Other.m_RegularPredicted : Other.m_Predicted;
					if(!CanCollideWithClient(OtherId, OtherCore))
						continue;
					if(round_to_int(Other.m_RenderPos.x) == TargetX && Other.m_RenderPos.y > LocalPos.y && Other.m_RenderPos.y < TargetPos.y)
						return false;
					if(!tclient_stack_tee::DropPathClearOfTee(Start, End, Other.m_RenderPos, PlayerCollisionRadius))
						return false;
				}

				return tclient_stack_tee::ClearDropPath(Start, End, [&](vec2 Point) {
					if(pCollision->TestBox(Point, CCharacterCore::PhysicalSizeVec2()))
						return false;

					const int MapIndex = pCollision->GetMapIndex(Point);
					if(tclient_stack_tee::TileStopsDrop(pCollision->GetTileIndex(MapIndex)) ||
						tclient_stack_tee::TileStopsDrop(pCollision->GetFrontTileIndex(MapIndex)))
						return false;

					if(tclient_stack_tee::HasSpeedupAtIndex(MapIndex, [&](int Index) { return pCollision->IsSpeedup(Index); }) ||
						pCollision->IsTeleport(MapIndex) || pCollision->IsEvilTeleport(MapIndex) ||
						pCollision->IsCheckTeleport(MapIndex) || pCollision->IsCheckEvilTeleport(MapIndex))
						return false;

					return (pCollision->GetMoveRestrictions(IsSwitchActive, (void *)&SwitchQuery, Point, HalfSize + 4.0f) & CANTMOVE_DOWN) == 0;
				});
			});
		if(!Stackable)
			continue;

		tclient_stack_tee::SStackTeeTarget Entry;
		Entry.m_ClientId = ClientId;
		Entry.m_WorldX = TargetX;
		Entry.m_DeltaWorldX = TargetX - LocalX;
		Entry.m_PosX = TargetPos.x;
		Entry.m_PosY = TargetPos.y;
		Entry.m_TileX = tclient_stack_tee::WorldXToHudTileX(TargetPos.x);
		Entry.m_DeltaXWorld = TargetPos.x - LocalPos.x;
		Entry.m_DeltaXTiles = tclient_stack_tee::WorldDeltaXToHudTileOffset(LocalX, TargetX);
		Entry.m_Aligned = TargetX == LocalX;
		vOutTargets.push_back(Entry);
	}

	tclient_stack_tee::SortTargets(vOutTargets);
	HasAlignedTarget = !vOutTargets.empty() && vOutTargets.front().m_Aligned;
	return !vOutTargets.empty();
}

void CPlayerStatus::RenderStackTeeHint()
{
	if(GameClient()->m_Menus.IsActive() || GameClient()->m_Chat.IsActive() || GameClient()->m_GameConsole.IsActive() ||
		GameClient()->m_Snap.m_SpecInfo.m_Active)
		return;

	std::vector<tclient_stack_tee::SStackTeeTarget> vTargets;
	bool HasAligned = false;
	if(!CollectStackTeeTargets(vTargets, HasAligned) || !HasAligned)
		return;

	const int LocalId = GameClient()->m_Snap.m_LocalClientId;
	const vec2 LocalPos = GameClient()->m_aClients[LocalId].m_RenderPos;
	const vec2 HintPos = LocalPos + vec2(0.0f, -48.0f);
	const vec2 Center = GameClient()->m_Camera.m_Center;
	const CScreenRect WorldRect = Graphics()->MapScreenToWorld(Center.x, Center.y, 100.0f, 100.0f, 100.0f, 0, 0, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);
	if(!WorldRect.Inside(HintPos))
		return;

	EnsureBadgeTextures();
	const bool IngameGlass = TClientLiquidGlass::IsIngameActive(g_Config.m_TcUiLiquidGlass, Client()->State(), g_Config.m_ClEditor != 0);
	const IGraphics::CTextureHandle &BadgeTex = IngameGlass ? m_GreenBadgeTexture : m_DarkBadgeTexture;
	if(!BadgeTex.IsValid() || !m_StackGlyphTexture.IsValid())
		return;

	const CScreenRect PrevRect = Graphics()->GetScreen();
	const float ScreenW = (float)Graphics()->ScreenWidth();
	const float ScreenH = (float)Graphics()->ScreenHeight();
	const float WorldScale = ScreenH / WorldRect.Height();
	const float UiScale = std::max(0.75f, ScreenH / 1080.0f);
	const float DiscRadius = std::clamp(13.2f * WorldScale, 11.5f * UiScale, 19.0f * UiScale);
	const float QuadSize = DiscRadius / BADGE_DISC_FRACTION;
	const float HalfQuad = QuadSize * 0.5f;

	const float Time = std::max(0.0f, (float)Client()->LocalTime());
	const float BobY = std::sin(Time * 2.0f * pi * 1.15f) * (0.9f * UiScale);
	const float ShadowOffY = std::max(0.8f, 0.9f * UiScale);

	const float Cx = (HintPos.x - WorldRect.m_TopLeft.x) * ScreenW / WorldRect.Width();
	const float Cy = (HintPos.y - WorldRect.m_TopLeft.y) * WorldScale + BobY;

	Graphics()->MapScreen(CScreenRect(0.0f, 0.0f, ScreenW, ScreenH));

	Graphics()->TextureSet(BadgeTex);
	Graphics()->QuadsBegin();
	Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
	Graphics()->QuadsSetSubset(0.0f, 0.0f, 1.0f, 1.0f);
	const IGraphics::CQuadItem BadgeQuad(Cx - HalfQuad, Cy - HalfQuad, QuadSize, QuadSize);
	Graphics()->QuadsDrawTL(&BadgeQuad, 1);
	Graphics()->QuadsEnd();

	Graphics()->TextureSet(m_StackGlyphTexture);
	Graphics()->QuadsBegin();
	Graphics()->QuadsSetSubset(0.0f, 0.0f, 1.0f, 1.0f);
	Graphics()->SetColor(0.0f, 0.0f, 0.0f, 0.22f);
	const IGraphics::CQuadItem ShadowQuad(Cx - HalfQuad, Cy - HalfQuad + ShadowOffY, QuadSize, QuadSize);
	Graphics()->QuadsDrawTL(&ShadowQuad, 1);
	Graphics()->SetColor(IngameGlass ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f) : ColorRGBA(0.204f, 0.827f, 0.369f, 0.98f));
	const IGraphics::CQuadItem GlyphQuad(Cx - HalfQuad, Cy - HalfQuad, QuadSize, QuadSize);
	Graphics()->QuadsDrawTL(&GlyphQuad, 1);
	Graphics()->QuadsEnd();

	Graphics()->TextureClear();
	Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
	Graphics()->MapScreen(PrevRect);
}
