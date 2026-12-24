/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "maplayers.h"

#include <engine/map.h>

#include <game/client/gameclient.h>
#include <game/layers.h>
#include <game/localization.h>
#include <game/mapitems.h>

CMapLayers::CMapLayers(ERenderType Type, bool OnlineOnly)
{
	m_Type = Type;
	m_OnlineOnly = OnlineOnly;

	// static parameters for ingame rendering
	m_Params.m_RenderType = m_Type;
	m_Params.m_RenderInvalidTiles = false;
	m_Params.m_TileAndQuadBuffering = true;
	m_Params.m_RenderTileBorder = true;
}

void CMapLayers::OnInit()
{
	m_pLayers = Layers();
	m_pImages = &GameClient()->m_MapImages;
	m_MapRenderer.Clear();
}

CCamera *CMapLayers::GetCurCamera()
{
	return &GameClient()->m_Camera;
}

void CMapLayers::OnMapLoad()
{
	char aCaption[64 + MAX_MAP_LENGTH];
	str_format(aCaption, sizeof(aCaption), "%s: %s", Localize("Loading map"), m_pLayers->Map()->BaseName());

	FCallbackMapRendererInit ProgressBarCallback = [&](int GroupId, int NumGroups, int LayerId, int NumLayers) {
		GameClient()->m_Menus.RenderLoadingDirect(aCaption, Localize("Initializing layers"), std::make_optional((GroupId + (float)LayerId / NumLayers) / (float)NumGroups));
	};

	// can't do that in CMapLayers::OnInit, because some of this interfaces are not available yet
	m_MapRenderer.OnInit(Graphics(), TextRender(), RenderMap());

	m_EnvEvaluator = CEnvelopeState(m_pLayers->Map(), m_OnlineOnly);
	m_EnvEvaluator.OnInterfacesInit(GameClient());
	m_MapRenderer.Load(m_Type, m_pLayers, m_pImages, &m_EnvEvaluator, ProgressBarCallback);
}

void CMapLayers::OnRender()
{
	if(m_OnlineOnly && Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;

	m_EnvEvaluator.Update();

	// dynamic parameters for ingame rendering
	m_Params.m_EntityOverlayVal = m_Type == RENDERTYPE_FULL_DESIGN ? 0 : g_Config.m_ClOverlayEntities;
	m_Params.m_FreezeOutlineMap = GameClient()->m_Outlines.FreezeOutlineMap();
	m_Params.m_FreezeOutlineWidth = g_Config.m_TcOutlineWidthFreeze;
	m_Params.m_TeleOutlineWidth = g_Config.m_TcOutlineWidthTele;
	m_Params.m_CutoutFreezeOutlines = m_Params.m_EntityOverlayVal > 0 &&
		g_Config.m_TcOutlineTransparent && g_Config.m_TcOutline && g_Config.m_TcOutlineFreeze &&
		m_Params.m_FreezeOutlineMap.m_pTypes != nullptr;
	m_Params.m_CutoutTeleOutlines = m_Params.m_EntityOverlayVal > 0 &&
		g_Config.m_TcOutlineTransparent && g_Config.m_TcOutline && g_Config.m_TcOutlineTele &&
		m_Params.m_FreezeOutlineMap.m_pTypes != nullptr;
	m_Params.m_Center = GetCurCamera()->m_Center;
	m_Params.m_Zoom = GetCurCamera()->m_Zoom;
	m_Params.m_RenderText = g_Config.m_ClTextEntities;
	m_Params.m_DebugRenderGroupClips = g_Config.m_DbgRenderGroupClips;
	m_Params.m_DebugRenderQuadClips = g_Config.m_DbgRenderQuadClips;
	m_Params.m_DebugRenderClusterClips = g_Config.m_DbgRenderClusterClips;
	m_Params.m_DebugRenderTileClips = g_Config.m_DbgRenderTileClips;

	m_MapRenderer.Render(m_Params);
	if(m_Type == RENDERTYPE_FOREGROUND)
	{
		const auto &Snap = GameClient()->m_Snap;
		const int ClientId = Snap.m_SpecInfo.m_Active ? Snap.m_SpecInfo.m_SpectatorId : Snap.m_LocalClientId;
		GameClient()->m_Players.RenderHookTileHighlight(ClientId);
		GameClient()->m_Players.RenderFreezeEntryTileHighlight();
	}
}

bool CMapLayers::SampleBackdropColors(ColorRGBA &OutTop, ColorRGBA &OutBottom) const
{
	if(!m_pLayers || !m_pLayers->Map() || !m_pLayers->Map()->IsLoaded() || m_pLayers->NumGroups() <= 0)
		return false;

	IMap *pMap = m_pLayers->Map();
	ColorRGBA AccTop(0.0f, 0.0f, 0.0f, 0.0f);
	ColorRGBA AccBottom(0.0f, 0.0f, 0.0f, 0.0f);
	bool FoundAny = false;

	auto BlendOver = [](ColorRGBA &Dst, const ColorRGBA &Src) {
		const float A = std::clamp(Src.a, 0.0f, 1.0f);
		if(A <= 0.001f)
			return;
		if(Dst.a <= 0.001f)
		{
			Dst = ColorRGBA(Src.r, Src.g, Src.b, A);
			return;
		}
		const float OutA = A + Dst.a * (1.0f - A);
		if(OutA > 0.0001f)
		{
			Dst.r = (Src.r * A + Dst.r * Dst.a * (1.0f - A)) / OutA;
			Dst.g = (Src.g * A + Dst.g * Dst.a * (1.0f - A)) / OutA;
			Dst.b = (Src.b * A + Dst.b * Dst.a * (1.0f - A)) / OutA;
			Dst.a = OutA;
		}
	};

	const int NumGroups = std::min(m_pLayers->NumGroups(), 12);
	for(int g = 0; g < NumGroups; ++g)
	{
		const CMapItemGroup *pGroup = m_pLayers->GetGroup(g);
		if(!pGroup)
			continue;
		if(pGroup == m_pLayers->GameGroup())
			break;
		const bool IsSkyGroup = std::abs(pGroup->m_ParallaxX) <= 35 && std::abs(pGroup->m_ParallaxY) <= 35;

		for(int l = 0; l < pGroup->m_NumLayers; ++l)
		{
			const CMapItemLayer *pLayer = m_pLayers->GetLayer(pGroup->m_StartLayer + l);
			if(!pLayer)
				continue;

			if(pLayer->m_Type == LAYERTYPE_QUADS)
			{
				const auto *pQuadLayer = reinterpret_cast<const CMapItemLayerQuads *>(pLayer);
				if(pQuadLayer->m_NumQuads <= 0 || pQuadLayer->m_Data < 0)
					continue;
				// 无贴图纯色渐变 Quad 是 Teeworlds/DDNet 地图最核心的天空与氛围底色层
				if(pQuadLayer->m_Image != -1 && FoundAny)
					continue;
				const auto *pQuads = static_cast<const CQuad *>(pMap->GetDataSwapped(pQuadLayer->m_Data));
				if(!pQuads)
					continue;
				const int SampleCount = std::min(pQuadLayer->m_NumQuads, 6);
				const float WeightScale = (pQuadLayer->m_Image == -1 && IsSkyGroup) ? 1.0f : 0.35f;
				for(int q = 0; q < SampleCount; ++q)
				{
					const CQuad &Quad = pQuads[q];
					ColorRGBA Env(1.0f, 1.0f, 1.0f, 1.0f);
					if(Quad.m_ColorEnv >= 0)
						m_EnvEvaluator.EnvelopeEval(Quad.m_ColorEnvOffset, Quad.m_ColorEnv, Env, 4);

					const ColorRGBA TopC(
						((Quad.m_aColors[0].r + Quad.m_aColors[1].r) / 510.0f) * std::clamp(Env.r, 0.0f, 1.0f),
						((Quad.m_aColors[0].g + Quad.m_aColors[1].g) / 510.0f) * std::clamp(Env.g, 0.0f, 1.0f),
						((Quad.m_aColors[0].b + Quad.m_aColors[1].b) / 510.0f) * std::clamp(Env.b, 0.0f, 1.0f),
						((Quad.m_aColors[0].a + Quad.m_aColors[1].a) / 510.0f) * std::clamp(Env.a, 0.0f, 1.0f) * WeightScale);
					const ColorRGBA BotC(
						((Quad.m_aColors[2].r + Quad.m_aColors[3].r) / 510.0f) * std::clamp(Env.r, 0.0f, 1.0f),
						((Quad.m_aColors[2].g + Quad.m_aColors[3].g) / 510.0f) * std::clamp(Env.g, 0.0f, 1.0f),
						((Quad.m_aColors[2].b + Quad.m_aColors[3].b) / 510.0f) * std::clamp(Env.b, 0.0f, 1.0f),
						((Quad.m_aColors[2].a + Quad.m_aColors[3].a) / 510.0f) * std::clamp(Env.a, 0.0f, 1.0f) * WeightScale);
					if(TopC.a > 0.02f || BotC.a > 0.02f)
					{
						BlendOver(AccTop, TopC);
						BlendOver(AccBottom, BotC);
						FoundAny = true;
					}
				}
			}
			else if(pLayer->m_Type == LAYERTYPE_TILES)
			{
				const auto *pTileLayer = reinterpret_cast<const CMapItemLayerTilemap *>(pLayer);
				if(pTileLayer->m_Flags & (TILESLAYERFLAG_GAME | TILESLAYERFLAG_TELE | TILESLAYERFLAG_SPEEDUP | TILESLAYERFLAG_FRONT | TILESLAYERFLAG_SWITCH | TILESLAYERFLAG_TUNE))
					continue;
				ColorRGBA Env(1.0f, 1.0f, 1.0f, 1.0f);
				if(pTileLayer->m_ColorEnv >= 0)
					m_EnvEvaluator.EnvelopeEval(pTileLayer->m_ColorEnvOffset, pTileLayer->m_ColorEnv, Env, 4);
				const ColorRGBA TileTint(
					(pTileLayer->m_Color.r / 255.0f) * std::clamp(Env.r, 0.0f, 1.0f),
					(pTileLayer->m_Color.g / 255.0f) * std::clamp(Env.g, 0.0f, 1.0f),
					(pTileLayer->m_Color.b / 255.0f) * std::clamp(Env.b, 0.0f, 1.0f),
					(pTileLayer->m_Color.a / 255.0f) * std::clamp(Env.a, 0.0f, 1.0f) * 0.22f);
				if(TileTint.a > 0.02f)
				{
					BlendOver(AccTop, TileTint);
					BlendOver(AccBottom, TileTint);
					FoundAny = true;
				}
			}
		}
	}

	if(!FoundAny)
		return false;
	OutTop = ColorRGBA(AccTop.r, AccTop.g, AccTop.b, 1.0f);
	OutBottom = ColorRGBA(AccBottom.r, AccBottom.g, AccBottom.b, 1.0f);
	return true;
}
