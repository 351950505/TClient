/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */

/* Fast practice rendering: Copyright © 2026 BestProject Team.
 * Adapted from BestClient-Light c56daba94b2b0ff7b5590a16ca463d9ff5182b98.
 * MIT license: data/tclient/licenses/BestClient-Light-MIT.txt. */
#include "players.h"

#include <base/color.h>
#include <base/dbg.h>
#include <base/math.h>

#include <engine/client/enums.h>
#include <engine/demo.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>

#include <generated/client_data.h>
#include <generated/client_data7.h>
#include <generated/protocol.h>
#include <generated/protocol7.h>

#include <game/client/animstate.h>
#include <game/client/components/controls.h>
#include <game/client/components/effects.h>
#include <game/client/components/flow.h>
#include <game/client/components/mapimages.h>
#include <game/client/components/skins.h>
#include <game/client/components/sounds.h>
#include <game/client/gameclient.h>
#include <game/collision.h>
#include <game/gamecore.h>
#include <game/mapitems.h>

// TClient
#include <game/client/components/tclient/frozen_entry_highlight.h>
#include <game/client/components/tclient/hook_tile_highlight.h>
#include <game/client/components/tclient/hook_tuning.h>
#include <game/client/components/tclient/rainbow.h>
#include <game/client/prediction/entities/character.h>

static float CalculateHandAngle(vec2 Dir, float AngleOffset)
{
	const float Angle = angle(Dir);
	if(Dir.x < 0.0f)
	{
		return Angle - AngleOffset;
	}
	else
	{
		return Angle + AngleOffset;
	}
}

static vec2 CalculateHandPosition(vec2 CenterPos, vec2 Dir, vec2 PostRotOffset)
{
	vec2 DirY = vec2(-Dir.y, Dir.x);
	if(Dir.x < 0.0f)
	{
		DirY = -DirY;
	}
	return CenterPos + Dir + Dir * PostRotOffset.x + DirY * PostRotOffset.y;
}

void CPlayers::RenderHand(const CTeeRenderInfo *pInfo, vec2 CenterPos, vec2 Dir, float AngleOffset, vec2 PostRotOffset, float Alpha)
{
	const vec2 HandPos = CalculateHandPosition(CenterPos, Dir, PostRotOffset);
	const float HandAngle = CalculateHandAngle(Dir, AngleOffset);
	if(pInfo->m_aSixup[g_Config.m_ClDummy].PartTexture(protocol7::SKINPART_HANDS).IsValid())
	{
		RenderHand7(pInfo, HandPos, HandAngle, Alpha);
	}
	else
	{
		RenderHand6(pInfo, HandPos, HandAngle, Alpha);
	}
}

void CPlayers::RenderHand7(const CTeeRenderInfo *pInfo, vec2 HandPos, float HandAngle, float Alpha)
{
	// in-game hand size is 15 when tee size is 64
	const float BaseSize = 15.0f * (pInfo->m_Size / 64.0f);
	IGraphics::CQuadItem QuadOutline(HandPos.x, HandPos.y, 2 * BaseSize, 2 * BaseSize);
	IGraphics::CQuadItem QuadHand = QuadOutline;

	Graphics()->TextureSet(pInfo->m_aSixup[g_Config.m_ClDummy].PartTexture(protocol7::SKINPART_HANDS));
	Graphics()->QuadsBegin();
	Graphics()->SetColor(pInfo->m_aSixup[g_Config.m_ClDummy].m_aColors[protocol7::SKINPART_HANDS].WithAlpha(Alpha));
	Graphics()->QuadsSetRotation(HandAngle);
	Graphics()->SelectSprite7(client_data7::SPRITE_TEE_HAND_OUTLINE);
	Graphics()->QuadsDraw(&QuadOutline, 1);
	Graphics()->SelectSprite7(client_data7::SPRITE_TEE_HAND);
	Graphics()->QuadsDraw(&QuadHand, 1);
	Graphics()->QuadsEnd();
}

void CPlayers::RenderHand6(const CTeeRenderInfo *pInfo, vec2 HandPos, float HandAngle, float Alpha)
{
	const CSkin::CSkinTextures *pSkinTextures = pInfo->m_CustomColoredSkin ? &pInfo->m_ColorableRenderSkin : &pInfo->m_OriginalRenderSkin;

	if(!g_Config.m_TcRainbowTees) // TClient
		Graphics()->SetColor(pInfo->m_ColorBody.WithAlpha(Alpha));
	Graphics()->QuadsSetRotation(HandAngle);
	Graphics()->TextureSet(pSkinTextures->m_HandsOutline);
	Graphics()->RenderQuadContainerAsSprite(m_WeaponEmoteQuadContainerIndex, NUM_WEAPONS * 2, HandPos.x, HandPos.y);
	Graphics()->TextureSet(pSkinTextures->m_Hands);
	Graphics()->RenderQuadContainerAsSprite(m_WeaponEmoteQuadContainerIndex, NUM_WEAPONS * 2 + 1, HandPos.x, HandPos.y);
}

float CPlayers::GetPlayerTargetAngle(
	const CNetObj_Character *pPrevChar,
	const CNetObj_Character *pPlayerChar,
	int ClientId,
	float Intra)
{
	if(GameClient()->PredictDummy() && GameClient()->m_aLocalIds[!g_Config.m_ClDummy] == ClientId)
	{
		const CNetObj_PlayerInput &Input = g_Config.m_ClDummyHammer ? GameClient()->m_HammerInput : GameClient()->m_DummyInput;
		return angle(vec2(Input.m_TargetX, Input.m_TargetY));
	}

	// with dummy copy, use the same angle as local player
	if((GameClient()->m_Snap.m_LocalClientId == ClientId || (GameClient()->PredictDummy() && g_Config.m_ClDummyCopyMoves && GameClient()->m_aLocalIds[!g_Config.m_ClDummy] == ClientId)) &&
		!GameClient()->m_Snap.m_SpecInfo.m_Active && Client()->State() != IClient::STATE_DEMOPLAYBACK)
	{
		// TClient
		vec2 Direction = GameClient()->m_Controls.m_aMousePos[g_Config.m_ClDummy];
		if(g_Config.m_TcScaleMouseDistance)
		{
			const int MaxDistance = g_Config.m_ClDyncam ? g_Config.m_ClDyncamMaxDistance : g_Config.m_ClMouseMaxDistance;
			if(MaxDistance > 5 && MaxDistance < 1000) // Don't scale if angle bind or reduces precision
				Direction *= 1000.0f / (float)MaxDistance;
		}
		Direction.x = (int)Direction.x;
		Direction.y = (int)Direction.y;

		return angle(Direction);
	}

	// using unpredicted angle when rendering other players in-game
	if(ClientId >= 0)
		Intra = Client()->IntraGameTick(g_Config.m_ClDummy);

	if(ClientId >= 0 && GameClient()->m_Snap.m_aCharacters[ClientId].m_HasExtendedDisplayInfo)
	{
		const CNetObj_DDNetCharacter *pExtendedData = &GameClient()->m_Snap.m_aCharacters[ClientId].m_ExtendedData;
		const CNetObj_DDNetCharacter *pPrevExtendedData = GameClient()->m_Snap.m_aCharacters[ClientId].m_pPrevExtendedData;
		if(pPrevExtendedData)
		{
			float MixX = mix((float)pPrevExtendedData->m_TargetX, (float)pExtendedData->m_TargetX, Intra);
			float MixY = mix((float)pPrevExtendedData->m_TargetY, (float)pExtendedData->m_TargetY, Intra);
			return angle(vec2(MixX, MixY));
		}
		else
		{
			return angle(vec2(pExtendedData->m_TargetX, pExtendedData->m_TargetY));
		}
	}
	else
	{
		// If the player moves their weapon through top, then change
		// the end angle by 2*Pi, so that the mix function will use the
		// short path and not the long one.
		if(pPlayerChar->m_Angle > (256.0f * pi) && pPrevChar->m_Angle < 0)
		{
			return mix((float)pPrevChar->m_Angle, (float)(pPlayerChar->m_Angle - 256.0f * 2 * pi), Intra) / 256.0f;
		}
		else if(pPlayerChar->m_Angle < 0 && pPrevChar->m_Angle > (256.0f * pi))
		{
			return mix((float)pPrevChar->m_Angle, (float)(pPlayerChar->m_Angle + 256.0f * 2 * pi), Intra) / 256.0f;
		}
		else
		{
			return mix((float)pPrevChar->m_Angle, (float)pPlayerChar->m_Angle, Intra) / 256.0f;
		}
	}
}

void CPlayers::RenderHookCollLine(
	const CScreenRect &ScreenRect,
	const CNetObj_Character *pPrevChar,
	const CNetObj_Character *pPlayerChar,
	int ClientId)
{
	// TClient
	if(ClientId >= 0 && GameClient()->m_aClients[ClientId].m_IsVolleyBall)
		return;

	CNetObj_Character Prev;
	CNetObj_Character Player;
	Prev = *pPrevChar;
	Player = *pPlayerChar;

	dbg_assert(in_range(ClientId, MAX_CLIENTS - 1), "invalid client id (%d)", ClientId);

	if(!GameClient()->m_GameInfo.m_AllowHookColl)
		return;

	bool Local = GameClient()->m_Snap.m_LocalClientId == ClientId;

#if defined(CONF_VIDEORECORDER)
	if(IVideo::Current() && !g_Config.m_ClVideoShowHookCollOther && !Local)
		return;
#endif

	bool Aim = (Player.m_PlayerFlags & PLAYERFLAG_AIM);
	if(!Client()->ServerCapAnyPlayerFlag())
	{
		for(int i = 0; i < NUM_DUMMIES; i++)
		{
			if(ClientId == GameClient()->m_aLocalIds[i])
			{
				Aim = GameClient()->m_Controls.m_aShowHookColl[i];
				break;
			}
		}
	}

	if(GameClient()->PredictDummy() && g_Config.m_ClDummyCopyMoves && GameClient()->m_aLocalIds[!g_Config.m_ClDummy] == ClientId)
		Aim = false; // don't use unpredicted with copy moves

	bool AlwaysRenderHookColl = (Local ? g_Config.m_ClShowHookCollOwn : g_Config.m_ClShowHookCollOther) == 2;
	bool RenderHookCollPlayer = Aim && (Local ? g_Config.m_ClShowHookCollOwn : g_Config.m_ClShowHookCollOther) > 0;
	if(Local && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		RenderHookCollPlayer = GameClient()->m_Controls.m_aShowHookColl[g_Config.m_ClDummy] && g_Config.m_ClShowHookCollOwn > 0;

	if(GameClient()->PredictDummy() && g_Config.m_ClDummyCopyMoves &&
		GameClient()->m_aLocalIds[!g_Config.m_ClDummy] == ClientId && GameClient()->m_Controls.m_aShowHookColl[g_Config.m_ClDummy] &&
		Client()->State() != IClient::STATE_DEMOPLAYBACK)
	{
		RenderHookCollPlayer = g_Config.m_ClShowHookCollOther > 0;
	}

	if(!AlwaysRenderHookColl && !RenderHookCollPlayer)
		return;

	float Intra = GameClient()->m_aClients[ClientId].m_IsPredicted ? Client()->PredIntraGameTick(g_Config.m_ClDummy) : Client()->IntraGameTick(g_Config.m_ClDummy);
	float Angle = GetPlayerTargetAngle(&Prev, &Player, ClientId, Intra);

	vec2 Position = GameClient()->m_aClients[ClientId].m_RenderPos;
	vec2 Direction = direction(Angle);

	// When the other player isn't predicted, we don't know their tunes.
	// Use our own tunes instead. This is wrong, but a good heuristic.
	const auto CoreClientId = tclient_hook_tuning::PredictedCoreClientId(ClientId, GameClient()->m_aClients[ClientId].m_IsPredicted, GameClient()->m_aLocalIds[g_Config.m_ClDummy], MAX_CLIENTS);
	if(!CoreClientId)
		return;
	const CCharacterCore &PlayerCore = GameClient()->m_aClients[*CoreClientId].m_Predicted;
	float HookLength = PlayerCore.m_Tuning.m_HookLength;
	float HookFireSpeed = PlayerCore.m_Tuning.m_HookFireSpeed;

	// Check, if the player is outside the screen-rect
	// If the map contains hook teleports, we are out of luck since we don't know if it will enter the screen at any point.
	if(!Collision()->HasHookTeleIns())
	{
		const float MaxHookReach = HookLength + HookFireSpeed;

		if(Position.x < ScreenRect.m_TopLeft.x - (Direction.x >= 0 ? MaxHookReach : 0) ||
			Position.x > ScreenRect.m_BottomRight.x + (Direction.x <= 0 ? MaxHookReach : 0) ||
			Position.y < ScreenRect.m_TopLeft.y - (Direction.y >= 0 ? MaxHookReach : 0) ||
			Position.y > ScreenRect.m_BottomRight.y + (Direction.y <= 0 ? MaxHookReach : 0))
		{
			return;
		}
	}

	static constexpr float HOOK_START_DISTANCE = CCharacterCore::PhysicalSize() * 1.5f;

	// janky physics
	if(HookLength < HOOK_START_DISTANCE || HookFireSpeed <= 0.0f)
		return;

	vec2 QuantizedDirection = Direction;
	vec2 StartOffset = Direction * HOOK_START_DISTANCE;
	vec2 BasePos = Position;
	vec2 LineStartPos = BasePos + StartOffset;
	vec2 SegmentStartPos = LineStartPos;

	ColorRGBA HookCollColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClHookCollColorNoColl));
	std::vector<IGraphics::CLineItem> vLineSegments;

	const int MaxHookTicks = 5 * Client()->GameTickSpeed(); // calculating above 5 seconds is very expensive and unlikely to happen
	// One segment per simulated tick (plus the head/tail fixups); the loop below
	// can run the full MaxHookTicks when nothing is hit, and this vector used to
	// grow from zero with no reserve while the quad list derived from it does
	// reserve. Same capacity, one allocation instead of ~8.
	vLineSegments.reserve(MaxHookTicks + 8);

	auto AddHookPlayerSegment = [&](const vec2 &StartPos, const vec2 &EndPos, const vec2 &HookablePlayerPosition, const vec2 &HitPos) {
		HookCollColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClHookCollColorTeeColl));

		// stop hookline at player circle so it looks better
		vec2 aIntersections[2];
		int NumIntersections = intersect_line_circle(StartPos, EndPos, HookablePlayerPosition, CCharacterCore::PhysicalSize() * 1.45f / 2.0f, aIntersections);
		if(NumIntersections == 2)
		{
			if(distance(Position, aIntersections[0]) < distance(Position, aIntersections[1]))
				vLineSegments.emplace_back(StartPos, aIntersections[0]);
			else
				vLineSegments.emplace_back(StartPos, aIntersections[1]);
		}
		else if(NumIntersections == 1)
		{
			vLineSegments.emplace_back(StartPos, aIntersections[0]);
		}
		else
		{
			vLineSegments.emplace_back(StartPos, HitPos);
		}
	};

	// simulate the hook into the future
	int HookTick;
	bool HookEnteredTelehook = false;
	std::optional<IGraphics::CLineItem> HookTipLineSegment;
	for(HookTick = 0; HookTick < MaxHookTicks; ++HookTick)
	{
		int Tele;
		vec2 HitPos, IntersectedPlayerPosition;
		vec2 SegmentEndPos = SegmentStartPos + QuantizedDirection * HookFireSpeed;

		// check if a hook would enter retracting state in this tick
		if(distance(BasePos, SegmentEndPos) > HookLength)
		{
			// check if the retracting hook hits a player
			if(!HookEnteredTelehook)
			{
				vec2 RetractingHookEndPos = BasePos + normalize(SegmentEndPos - BasePos) * HookLength;
				// you can't hook a player, if the hook is behind solids, however you miss the solids as well
				int Hit = Collision()->IntersectLineTeleHook(SegmentStartPos, RetractingHookEndPos, &HitPos, nullptr, &Tele);

				if(GameClient()->IntersectCharacter(SegmentStartPos, HitPos, RetractingHookEndPos, ClientId, &IntersectedPlayerPosition) != -1)
				{
					AddHookPlayerSegment(LineStartPos, SegmentEndPos, IntersectedPlayerPosition, RetractingHookEndPos);
					break;
				}

				// Retracting hooks don't go through hook teleporters
				if(Hit && Hit != TILE_TELEINHOOK)
				{
					// The hook misses the player, but also misses the solid
					vLineSegments.emplace_back(LineStartPos, SegmentStartPos);

					// The player hook misses due to a solid
					HookTipLineSegment = IGraphics::CLineItem(SegmentStartPos, HitPos);
					break;
				}

				// we are missing the player, the solid hookline stopped already, but we want this extra line segment
				// the player-hooking-hook is only longer, if we didn't go through a tele hook
				HookTipLineSegment = IGraphics::CLineItem(SegmentStartPos, RetractingHookEndPos);
			}

			// the line is too long here, and the hook retracts, use old position
			vLineSegments.emplace_back(LineStartPos, SegmentStartPos);
			break;
		}

		// check for map collisions
		int Hit = Collision()->IntersectLineTeleHook(SegmentStartPos, SegmentEndPos, &HitPos, nullptr, &Tele);

		// check if we intersect a player
		if(GameClient()->IntersectCharacter(SegmentStartPos, HitPos, SegmentEndPos, ClientId, &IntersectedPlayerPosition) != -1)
		{
			AddHookPlayerSegment(LineStartPos, HitPos, IntersectedPlayerPosition, SegmentEndPos);
			break;
		}

		// we hit nothing, continue calculating segments
		if(!Hit)
		{
			SegmentStartPos = SegmentEndPos;
			SegmentStartPos.x = round_to_int(SegmentStartPos.x);
			SegmentStartPos.y = round_to_int(SegmentStartPos.y);

			// direction is always the same after the first tick quantization
			if(HookTick == 0)
			{
				QuantizedDirection.x = round_to_int(QuantizedDirection.x * 256.0f) / 256.0f;
				QuantizedDirection.y = round_to_int(QuantizedDirection.y * 256.0f) / 256.0f;
			}
			continue;
		}

		// we hit a solid / hook stopper
		if(Hit != TILE_TELEINHOOK)
		{
			if(Hit != TILE_NOHOOK)
				HookCollColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClHookCollColorHookableColl));
			vLineSegments.emplace_back(LineStartPos, HitPos);
			break;
		}

		// we are hitting TILE_TELEINHOOK
		vLineSegments.emplace_back(LineStartPos, HitPos);
		HookEnteredTelehook = true;

		// check tele outs
		const std::vector<vec2> &vTeleOuts = Collision()->TeleOuts(Tele - 1);
		if(vTeleOuts.empty())
		{
			// the hook gets stuck, this is a feature or a bug
			HookCollColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClHookCollColorHookableColl));
			break;
		}
		else if(vTeleOuts.size() > 1)
		{
			// we don't know which teleout the hook takes, just invert the color
			HookCollColor = color_invert(color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClHookCollColorTeeColl)));
			break;
		}

		// go through one teleout, update positions and continue
		BasePos = vTeleOuts[0];
		LineStartPos = BasePos; // make the line start in the teleporter to prevent a gap
		SegmentStartPos = BasePos + Direction * HOOK_START_DISTANCE;
		SegmentStartPos.x = round_to_int(SegmentStartPos.x);
		SegmentStartPos.y = round_to_int(SegmentStartPos.y);

		// direction is always the same after the first tick quantization
		if(HookTick == 0)
		{
			QuantizedDirection.x = round_to_int(QuantizedDirection.x * 256.0f) / 256.0f;
			QuantizedDirection.y = round_to_int(QuantizedDirection.y * 256.0f) / 256.0f;
		}
	}

	// The hook line is too expensive to calculate and didn't hit anything before, just set a straight line
	if(HookTick >= MaxHookTicks && vLineSegments.empty())
	{
		// we simply don't know if we hit anything or not
		HookCollColor = color_invert(color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClHookCollColorTeeColl)));
		vLineSegments.emplace_back(LineStartPos, BasePos + QuantizedDirection * HookLength);
	}

	// add a line from the player to the start position to prevent a visual gap
	vLineSegments.emplace_back(Position, Position + StartOffset);

	if(AlwaysRenderHookColl && RenderHookCollPlayer)
	{
		// invert the hook coll colors when using cl_show_hook_coll_always and +showhookcoll is pressed
		HookCollColor = color_invert(HookCollColor);
	}

	// Render hook coll line
	const int HookCollSize = Local ? g_Config.m_ClHookCollSize : g_Config.m_ClHookCollSizeOther;

	float Alpha = GameClient()->IsOtherTeam(ClientId) ? g_Config.m_ClShowOthersAlpha / 100.0f : 1.0f;
	Alpha *= (float)g_Config.m_ClHookCollAlpha / 100;
	if(ClientId >= 0 && GameClient()->m_FastPractice.Enabled() && !GameClient()->m_Snap.m_SpecInfo.m_Active && !GameClient()->m_FastPractice.IsPracticeParticipant(ClientId))
		Alpha = std::min(Alpha, 0.5f);
	if(Alpha <= 0.0f)
		return;
	ColorRGBA HookCollTipColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClHookCollTipColor, true));

	Graphics()->TextureClear();
	if(HookCollSize > 0)
	{
		std::vector<IGraphics::CFreeformItem> vLineQuadSegments;
		vLineQuadSegments.reserve(vLineSegments.size());

		float LineWidth = 0.5f + (float)(HookCollSize - 1) * 0.25f;
		const vec2 PerpToAngle = normalize(vec2(Direction.y, -Direction.x)) * GameClient()->m_Camera.m_Zoom;

		auto ConvertLineSegments = [&](const IGraphics::CLineItem &LineSegment) {
			vec2 DrawInitPos(LineSegment.m_X0, LineSegment.m_Y0);
			vec2 DrawFinishPos(LineSegment.m_X1, LineSegment.m_Y1);
			vec2 Pos0 = DrawFinishPos + PerpToAngle * -LineWidth;
			vec2 Pos1 = DrawFinishPos + PerpToAngle * LineWidth;
			vec2 Pos2 = DrawInitPos + PerpToAngle * -LineWidth;
			vec2 Pos3 = DrawInitPos + PerpToAngle * LineWidth;
			vLineQuadSegments.emplace_back(Pos0.x, Pos0.y, Pos1.x, Pos1.y, Pos2.x, Pos2.y, Pos3.x, Pos3.y);
		};

		for(const auto &LineSegment : vLineSegments)
		{
			ConvertLineSegments(LineSegment);
		}

		vLineSegments.clear();

		Graphics()->QuadsBegin();
		Graphics()->SetColor(HookCollColor.WithAlpha(Alpha));
		Graphics()->QuadsDrawFreeform(vLineQuadSegments.data(), vLineQuadSegments.size());
		if(HookTipLineSegment.has_value() && HookCollTipColor.a > 0.0f && !g_Config.m_TcRevertHookLine /*TClient*/)
		{
			vLineQuadSegments.clear();
			ConvertLineSegments(HookTipLineSegment.value());
			Graphics()->SetColor(HookCollTipColor.WithMultipliedAlpha(Alpha));
			Graphics()->QuadsDrawFreeform(vLineQuadSegments.data(), vLineQuadSegments.size());
		}
		Graphics()->QuadsEnd();
	}
	else
	{
		Graphics()->LinesBegin();
		Graphics()->SetColor(HookCollColor.WithAlpha(Alpha));
		Graphics()->LinesDraw(vLineSegments.data(), vLineSegments.size());
		if(HookTipLineSegment.has_value() && HookCollTipColor.a > 0.0f && !g_Config.m_TcRevertHookLine /*TClient*/)
		{
			Graphics()->SetColor(HookCollTipColor.WithMultipliedAlpha(Alpha));
			Graphics()->LinesDraw(&HookTipLineSegment.value(), 1);
		}
		Graphics()->LinesEnd();
	}
}

void CPlayers::RenderHook(
	const CScreenRect &ScreenRect,
	const CNetObj_Character *pPrevChar,
	const CNetObj_Character *pPlayerChar,
	const CTeeRenderInfo *pRenderInfo,
	int ClientId,
	float Intra)
{
	if(pPlayerChar->m_HookState <= 0)
		return;

	CNetObj_Character Prev;
	CNetObj_Character Player;
	Prev = *pPrevChar;
	Player = *pPlayerChar;

	CTeeRenderInfo RenderInfo = *pRenderInfo;

	// A practice participant can remain active after its real server tee dies.
	if(in_range(pPlayerChar->m_HookedPlayer, MAX_CLIENTS - 1) &&
		!GameClient()->m_Snap.m_aCharacters[pPlayerChar->m_HookedPlayer].m_Active &&
		!(GameClient()->m_FastPractice.Active() && GameClient()->m_FastPractice.IsPracticeParticipant(pPlayerChar->m_HookedPlayer)))
		return;

	// Real server tees must not appear hooked to the independent practice tee.
	if(GameClient()->m_FastPractice.Enabled() && !GameClient()->m_Snap.m_SpecInfo.m_Active &&
		ClientId >= 0 && !GameClient()->m_FastPractice.IsPracticeParticipant(ClientId) &&
		in_range(pPlayerChar->m_HookedPlayer, MAX_CLIENTS - 1) &&
		GameClient()->m_FastPractice.IsPracticeParticipant(pPlayerChar->m_HookedPlayer))
		return;

	if(ClientId >= 0)
		Intra = GameClient()->m_aClients[ClientId].m_IsPredicted ? Client()->PredIntraGameTick(g_Config.m_ClDummy) : Client()->IntraGameTick(g_Config.m_ClDummy);

	bool OtherTeam = GameClient()->IsOtherTeam(ClientId);
	float Alpha = (OtherTeam || ClientId < 0) ? g_Config.m_ClShowOthersAlpha / 100.0f : 1.0f;
	if(ClientId == -2) // ghost
		Alpha = g_Config.m_ClRaceGhostAlpha / 100.0f;
	if(ClientId >= 0 && GameClient()->m_FastPractice.Enabled() && !GameClient()->m_Snap.m_SpecInfo.m_Active && !GameClient()->m_FastPractice.IsPracticeParticipant(ClientId))
		Alpha = std::min(Alpha, 0.5f);

	RenderInfo.m_Size = 64.0f;

	vec2 Position;
	if(in_range(ClientId, MAX_CLIENTS - 1))
		Position = GameClient()->m_aClients[ClientId].m_RenderPos;
	else
		Position = mix(vec2(Prev.m_X, Prev.m_Y), vec2(Player.m_X, Player.m_Y), Intra);

	// draw hook
	Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
	if(ClientId < 0)
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, 0.5f);

	vec2 Pos = Position;
	vec2 HookPos;

	if(in_range(pPlayerChar->m_HookedPlayer, MAX_CLIENTS - 1))
	{
		const bool HookTargetOutsidePractice = GameClient()->m_FastPractice.Enabled() &&
			GameClient()->m_FastPractice.IsPracticeParticipant(ClientId) &&
			!GameClient()->m_FastPractice.IsPracticeParticipant(pPlayerChar->m_HookedPlayer);
		if(HookTargetOutsidePractice)
			HookPos = mix(vec2(Prev.m_HookX, Prev.m_HookY), vec2(Player.m_HookX, Player.m_HookY), Intra);
		else
		{
			HookPos = GameClient()->m_aClients[pPlayerChar->m_HookedPlayer].m_RenderPos;
			if(g_Config.m_TcSwapGhosts && Client()->State() != IClient::STATE_DEMOPLAYBACK && GameClient()->m_Snap.m_LocalClientId == ClientId &&
				!(GameClient()->m_FastPractice.Active() && GameClient()->m_FastPractice.IsPracticeParticipant(ClientId)))
			{
				HookPos = GameClient()->GetSmoothPos(pPlayerChar->m_HookedPlayer);
			}
		}
	}
	else
		HookPos = mix(vec2(Prev.m_HookX, Prev.m_HookY), vec2(Player.m_HookX, Player.m_HookY), Intra);

	if((Pos.x < ScreenRect.m_TopLeft.x && HookPos.x < ScreenRect.m_TopLeft.x) ||
		(Pos.x > ScreenRect.m_BottomRight.x && HookPos.x > ScreenRect.m_BottomRight.x) ||
		(Pos.y < ScreenRect.m_TopLeft.y && HookPos.y < ScreenRect.m_TopLeft.y) ||
		(Pos.y > ScreenRect.m_BottomRight.y && HookPos.y > ScreenRect.m_BottomRight.y))
		return;

	float d = distance(Pos, HookPos);
	vec2 Dir = normalize(Pos - HookPos);

	Graphics()->TextureSet(GameClient()->m_GameSkin.m_SpriteHookHead);
	Graphics()->QuadsSetRotation(angle(Dir) + pi);
	// render head
	int QuadOffset = NUM_WEAPONS * 2 + 2;
	Graphics()->SetColor(1.0f, 1.0f, 1.0f, Alpha);

	// TClient
	bool Local = GameClient()->m_Snap.m_LocalClientId == ClientId;
	bool DontOthers = !g_Config.m_TcRainbowOthers && !Local;
	if(g_Config.m_TcRainbowHook && !DontOthers)
		Graphics()->SetColor(GameClient()->m_Rainbow.m_RainbowColor.WithAlpha(Alpha));

	Graphics()->RenderQuadContainerAsSprite(m_WeaponEmoteQuadContainerIndex, QuadOffset, HookPos.x, HookPos.y);

	// render chain
	++QuadOffset;
	static IGraphics::SRenderSpriteInfo s_aHookChainRenderInfo[1024];
	int HookChainCount = 0;
	for(float f = 24; f < d && HookChainCount < 1024; f += 24, ++HookChainCount)
	{
		vec2 p = HookPos + Dir * f;
		s_aHookChainRenderInfo[HookChainCount].m_Pos[0] = p.x;
		s_aHookChainRenderInfo[HookChainCount].m_Pos[1] = p.y;
		s_aHookChainRenderInfo[HookChainCount].m_Scale = 1;
		s_aHookChainRenderInfo[HookChainCount].m_Rotation = angle(Dir) + pi;
	}
	Graphics()->TextureSet(GameClient()->m_GameSkin.m_SpriteHookChain);
	Graphics()->RenderQuadContainerAsSpriteMultiple(m_WeaponEmoteQuadContainerIndex, QuadOffset, HookChainCount, s_aHookChainRenderInfo);

	Graphics()->QuadsSetRotation(0);
	Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);

	if(g_Config.m_TcRainbowHook && !DontOthers)
		Graphics()->SetColor(GameClient()->m_Rainbow.m_RainbowColor.WithAlpha(Alpha));

	RenderHand(&RenderInfo, Position, normalize(HookPos - Pos), -pi / 2, vec2(20, 0), Alpha);
}

// 预判模式：从玩家当前位置沿当前准星方向模拟一次钩子飞行。命中砖块返回
// 钩点（round_to_int 对齐网络整数钩点）；命中可钩玩家返回玩家 id 与命中
// 位置。飞行与碰撞语义对齐 CCharacterCore::Tick 的 HOOK_FLYING 分支
// （gamecore.cpp）：起跳点 = 玩家位置 + 方向 × 1.5 × PhysicalSize，每 tick
// 前进 m_HookFireSpeed，超长 tick 直接收钩（不会再抓砖），TILE_NOHOOK 收钩，
// TILE_TELEINHOOK 穿送且长度基准重置；同 tick 玩家优先于地面（gamecore 顺序），
// 玩家检查走 IntersectCharacter（团队/自身排除与 DDNet hookline 同款）。
// 段起点每 tick 取整、方向在第一 tick 后量化到 1/256，与 hookline 一致。
// 两个已知近似（与 hookline 相同）：长度基准固定在出钩瞬间位置，不模拟
// 钩住玩家后的拖拽。
std::optional<CPlayers::SHookLandingPrediction> CPlayers::PredictHookLanding(int ClientId)
{
	if(!in_range(ClientId, MAX_CLIENTS - 1))
		return std::nullopt;
	const auto &Data = GameClient()->m_aClients[ClientId];
	const float Intra = Data.m_IsPredicted ? Client()->PredIntraGameTick(g_Config.m_ClDummy) : Client()->IntraGameTick(g_Config.m_ClDummy);
	const vec2 Direction = direction(GetPlayerTargetAngle(&Data.m_RenderPrev, &Data.m_RenderCur, ClientId, Intra));

	// 与 hookline 同源：预测过的玩家用其 tune，未预测的退回本地 tune。
	const auto CoreClientId = tclient_hook_tuning::PredictedCoreClientId(ClientId, Data.m_IsPredicted, GameClient()->m_aLocalIds[g_Config.m_ClDummy], MAX_CLIENTS);
	if(!CoreClientId)
		return std::nullopt;
	const CCharacterCore &Core = GameClient()->m_aClients[*CoreClientId].m_Predicted;
	const float HookLength = Core.m_Tuning.m_HookLength;
	const float HookFireSpeed = Core.m_Tuning.m_HookFireSpeed;
	if(HookLength <= CCharacterCore::PhysicalSize() * 1.5f || HookFireSpeed <= 0.0f)
		return std::nullopt;

	constexpr float HookStartDistance = CCharacterCore::PhysicalSize() * 1.5f;
	CCollision *pCollision = Collision(); // TeleOuts 非 const（首次访问构建缓存）
	// 起点用预测核心位置而非渲染插值位置：渲染值来自上一 snapshot（最长
	// 一拍 20ms），预测核心本帧已更新——消除预判高亮的可感跟随延迟。
	const vec2 BasePos = Data.m_IsPredicted ? Data.m_Predicted.m_Pos : Data.m_RenderPos;
	vec2 SegStart = BasePos + Direction * HookStartDistance;
	vec2 LengthBase = BasePos;
	vec2 Dir = Direction;
	bool AfterTele = false; // 穿送钩后 m_NewHook=true：超长 tick 不再查玩家（对齐 gamecore）
	constexpr int MaxTicks = 64; // 覆盖最大钩长与多级传送链
	for(int Tick = 0; Tick < MaxTicks; ++Tick)
	{
		vec2 SegEnd = SegStart + Dir * HookFireSpeed;
		bool OverLength = false;
		if(distance(LengthBase, SegEnd) > HookLength)
		{
			// gamecore：超长 tick 先把终点钳制到钩长；玩家检查（未穿送时）
			// 仍会命中——钩长边界最后一段的玩家是可以钩到的，不能提前退出。
			OverLength = true;
			SegEnd = LengthBase + normalize(SegEnd - LengthBase) * HookLength;
		}

		vec2 HitPos;
		int Tele = 0;
		const int Hit = pCollision->IntersectLineTeleHook(SegStart, SegEnd, &HitPos, nullptr, &Tele);
		if(!Hit)
			HitPos = SegEnd; // 无砖：整段都可命中玩家（gamecore 的玩家检查在全段）
		// 玩家优先于地面抓取（gamecore：玩家命中直接 HOOK_GRABBED，地面结果
		// 丢弃）。检查条件 (HOOK_FLYING || !m_NewHook)：飞行 tick 恒查；超长
		// tick 状态已非 FLYING，仅在未穿送时仍查。命中未冻结玩家时同样返回
		// 玩家命中——砖块高亮不显示（避免误报玩家身后的砖），冻结染色由
		// 渲染层按配置处理。
		if(!OverLength || !AfterTele)
		{
			vec2 PlayerHitPos;
			const int HookedPlayer = GameClient()->IntersectCharacter(SegStart, HitPos, SegEnd, ClientId, &PlayerHitPos);
			if(HookedPlayer != -1)
				return SHookLandingPrediction{PlayerHitPos, HookedPlayer};
		}
		if(OverLength)
			return std::nullopt; // 超长收钩：砖块不会抓取
		if(!Hit)
		{
			SegStart = SegEnd;
			SegStart.x = round_to_int(SegStart.x);
			SegStart.y = round_to_int(SegStart.y);
			if(Tick == 0)
			{
				Dir.x = round_to_int(Dir.x * 256.0f) / 256.0f;
				Dir.y = round_to_int(Dir.y * 256.0f) / 256.0f;
			}
			continue;
		}
		if(Hit == TILE_NOHOOK)
			return std::nullopt;
		if(Hit == TILE_TELEINHOOK)
		{
			const std::vector<vec2> &vOuts = pCollision->TeleOuts(Tele - 1);
			if(vOuts.size() != 1)
				return std::nullopt; // 无出口钩会卡住；多出口随机，落点不可知
			// 唯一出口：从出口重新起跳，长度基准随之重置（对齐 m_HookTeleBase）。
			SegStart = vOuts[0] + Direction * HookStartDistance;
			LengthBase = SegStart;
			AfterTele = true;
			continue;
		}
		return SHookLandingPrediction{vec2(round_to_int(HitPos.x), round_to_int(HitPos.y)), -1};
	}
	return std::nullopt;
}

// 预判结果帧缓存：砖块高亮（maplayers 渲染时机）与冻结 tee 染色（OnRender
// 时机）都需要同一份预判，同帧只模拟一次；ClientId 变化（切观战对象）即失效。
const CPlayers::SHookLandingPrediction *CPlayers::HookLandingPrediction(int ClientId)
{
	const uint64_t Frame = Client()->RenderFrameId();
	if(tclient_hook_tile::PredictionCacheKeyChanged(m_HookPredictCacheFrame, m_HookPredictCacheClientId, Frame, ClientId))
	{
		m_HookPredictCacheFrame = Frame;
		m_HookPredictCacheClientId = ClientId;
		m_HookPredictCacheValid = false;
		m_HookPredictCache = SHookLandingPrediction{};
		if(g_Config.m_TcHookTileHighlightPredict || g_Config.m_TcHookTileHighlightFreeze)
		{
			const auto Result = PredictHookLanding(ClientId);
			if(Result)
			{
				m_HookPredictCache = *Result;
				m_HookPredictCacheValid = true;
			}
		}
	}
	return m_HookPredictCacheValid ? &m_HookPredictCache : nullptr;
}

// 钩砖高亮动态颜色：容器顶点色已白化（RGB=1），此颜色经 Ex 渲染路径整体
// 乘上去（primex shader: FragClr = vertColor * gVerticesColor），因此颜色
// 每帧连续变化零重建。模式语义：0 固定取色器颜色；1 彩虹循环（色相连续，
// 600/速度 秒每圈，与旧 tc_hook_tile_highlight_rgb 速度语义一致）；2 呼吸
// （取色器颜色明度正弦起伏，60/速度 秒每周期）；3 脉冲（明度快脉冲，
// 30/速度 秒每周期）；4 摆动（取色器颜色与反色间渐变摆动，120/速度 秒
// 每周期）。mode=-1 为迁移值：沿用旧 tc_hook_tile_highlight_rgb 开关
// （1→彩虹，0→固定），下拉选中任意模式后覆盖。
ColorRGBA CPlayers::HookTileHighlightColor(float Time)
{
	int Mode = g_Config.m_TcHookTileHighlightMode;
	if(Mode < 0)
		Mode = g_Config.m_TcHookTileHighlightRgb ? 1 : 0;
	if(Mode == 0)
		return color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcHookTileHighlightColor)).WithAlpha(1.0f);

	const int Speed = std::max(1, g_Config.m_TcHookTileHighlightRgbSpeed);
	if(Mode == 1)
	{
		const float Hue = std::fmod(Time * Speed / 600.0f, 1.0f);
		return color_cast<ColorRGBA>(ColorHSLA(Hue, 0.75f, 0.62f)).WithAlpha(1.0f);
	}
	const ColorRGBA Base = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcHookTileHighlightColor));
	if(Mode == 2)
	{
		const float T = 0.5f + 0.5f * std::sin(Time * 2.0f * pi * Speed / 60.0f);
		return Base.Multiply(0.35f + 0.65f * T).WithAlpha(1.0f);
	}
	if(Mode == 3)
	{
		const float T = 0.5f + 0.5f * std::sin(Time * 2.0f * pi * Speed / 30.0f);
		return Base.Multiply(0.30f + 0.70f * (T * T)).WithAlpha(1.0f);
	}
	// Mode == 4：颜色 ↔ 反色线性摆动（穿过灰）。
	const float T = 0.5f + 0.5f * std::sin(Time * 2.0f * pi * Speed / 120.0f);
	return ColorRGBA(
		Base.r + ((1.0f - Base.r) - Base.r) * T,
		Base.g + ((1.0f - Base.g) - Base.g) * T,
		Base.b + ((1.0f - Base.b) - Base.b) * T,
		1.0f);
}

void CPlayers::HookTileHighlightReset()
{
	if(m_HookTileHighlightContainer != -1)
	{
		if(Graphics())
			Graphics()->DeleteQuadContainer(m_HookTileHighlightContainer);
		m_HookTileHighlightContainer = -1;
	}
	for(int &Container : m_aHookTilePredictContainers)
	{
		if(Container != -1)
		{
			if(Graphics())
				Graphics()->DeleteQuadContainer(Container);
			Container = -1;
		}
	}
	m_HookTileHighlightSpanX = 0;
	m_HookTileHighlightSpanY = 0;
	m_HookTileHighlightOriginX = 0;
	m_HookTileHighlightOriginY = 0;
	m_HookTileHighlightHookX = -1;
	m_HookTileHighlightHookY = -1;
	m_HookTileHighlightKey = 0;
	m_HookTilePredictKey = 0;
	m_HookTileHighlightLastRebuild = -1.0f;
}

void CPlayers::RenderHookTileHighlight(int ClientId)
{
	const bool Predict = g_Config.m_TcHookTileHighlightPredict != 0;
	// 三个开关各自独立：主开关=抓住时的砖块高亮，预测=出钩前的落点高亮，
	// 冻结=钩到冻结玩家时的染色（独立跑模拟，见 HookLandingPrediction）。
	// 砖块视觉参数（颜色/透明度/光晕/渐变方向）为抓住态与预判态共用。
	if((!g_Config.m_TcHookTileHighlight && !Predict) || g_Config.m_TcHookTileHighlightOpacity == 0)
	{
		HookTileHighlightReset();
		return;
	}
	if(!in_range(ClientId, MAX_CLIENTS - 1) || !IsPlayerInfoAvailable(ClientId))
	{
		m_HookTileHighlightLastRebuild = -1.0f;
		return;
	}
	const auto &Data = GameClient()->m_aClients[ClientId];
	const auto &Character = Data.m_RenderCur;

	vec2 HookPos;
	if(Character.m_HookedPlayer != -1)
	{
		m_HookTileHighlightLastRebuild = -1.0f;
		return;
	}
	if(Character.m_HookState == HOOK_GRABBED)
	{
		// 抓住态归主开关：真实钩点（网络整数）。
		if(!g_Config.m_TcHookTileHighlight)
		{
			m_HookTileHighlightLastRebuild = -1.0f;
			return;
		}
		HookPos = vec2(Character.m_HookX, Character.m_HookY);
	}
	else if(Predict)
	{
		// 预判模式：未出钩（空闲/飞行/收钩）时按准星方向模拟出钩落点。
		// 命中玩家（冻结或未冻结）时无砖块高亮——冻结 tee 的染色高亮在
		// OnRender 处理，未冻结玩家钩住也不该报其身后的砖。
		const SHookLandingPrediction *pPredicted = HookLandingPrediction(ClientId);
		if(!pPredicted || pPredicted->m_PlayerId != -1)
		{
			m_HookTileHighlightLastRebuild = -1.0f;
			return;
		}
		HookPos = pPredicted->m_Pos;
	}
	else
	{
		m_HookTileHighlightLastRebuild = -1.0f;
		return;
	}
	const CCollision *pCollision = Collision();
	const auto Selection = tclient_hook_tile::Select(HookPos,
		pCollision->GetWidth(), pCollision->GetHeight(), [&](int X, int Y) {
			return pCollision->GetTile(X * 32 + 16, Y * 32 + 16) == TILE_SOLID;
		});
	if(Selection.m_Count == 0)
	{
		m_HookTileHighlightLastRebuild = -1.0f;
		return;
	}

	const auto Bounds = tclient_hook_tile::SelectionBounds(Selection);
	// 渐变方向决定烘焙到容器的顶点 alpha。动态颜色在绘制时调制，无需重建。
	const bool VerticalGradient = g_Config.m_TcHookTileHighlightGradient != 0;
	const auto Key = tclient_hook_tile::HighlightCacheKey(g_Config.m_TcHookTileHighlightOpacity,
		g_Config.m_TcHookTileHighlightGlow != 0, Predict, VerticalGradient);

	const auto BuildLocalHighlightContainer = [&](int SpanX, int SpanY, vec2 LocalContact) -> int {
		const int Container = Graphics()->CreateQuadContainer(false);
		// 顶点色白化：RGB 固定 1，alpha 承载晕染/光晕/边框的结构；实际颜色在
		// 渲染时整体调制（见 HookTileHighlightColor），构建与颜色完全解耦。
		const float Alpha = g_Config.m_TcHookTileHighlightOpacity / 100.0f;
		const float RegionW = SpanX * 32.0f;
		const float RegionH = SpanY * 32.0f;
		const float FalloffRadius = std::max(RegionW, RegionH) * 0.95f;
		const float GroupHeight = std::max(1.0f, RegionH);
		const auto FalloffAlpha = [&](vec2 Point) {
			if(VerticalGradient)
				return Alpha * (0.28f + 0.72f * std::clamp(Point.y / GroupHeight, 0.0f, 1.0f));
			const float T = std::clamp(distance(Point, LocalContact) / FalloffRadius, 0.0f, 1.0f);
			const float V = T <= 0.55f ? 1.0f - 0.45f * (T / 0.55f) : 0.55f - 0.43f * ((T - 0.55f) / 0.45f);
			return Alpha * V;
		};
		constexpr int SubQuads = 4;
		constexpr float CellSize = 32.0f / SubQuads;
		const auto FillRect = [&](float X, float Y, float W, float H, const ColorRGBA &ColorTL, const ColorRGBA &ColorTR, const ColorRGBA &ColorBR, const ColorRGBA &ColorBL) {
			Graphics()->SetColor4(ColorTL, ColorTR, ColorBR, ColorBL);
			IGraphics::CQuadItem Item(X, Y, W, H);
			Graphics()->QuadContainerAddQuads(Container, &Item, 1);
		};
		// SetColor4 在非绘制状态有断言（graphics_threaded.cpp:850）：包进空批次使其合法。
		Graphics()->QuadsBegin();
		if(g_Config.m_TcHookTileHighlightGlow)
		{
			constexpr float GlowRange = 14.0f;
			constexpr int GlowQuads = 8;
			const float GlowBase = Alpha * 0.4f;
			const float ExpW = RegionW + GlowRange * 2.0f;
			const float ExpH = RegionH + GlowRange * 2.0f;
			const auto GlowAlpha = [&](vec2 Point) {
				const float DX = std::max(std::max(-Point.x, Point.x - RegionW), 0.0f);
				const float DY = std::max(std::max(-Point.y, Point.y - RegionH), 0.0f);
				const float T = std::clamp(std::sqrt(DX * DX + DY * DY) / GlowRange, 0.0f, 1.0f);
				const float Smooth = T * T * (3.0f - 2.0f * T);
				return GlowBase * (1.0f - Smooth);
			};
			for(int SubY = 0; SubY < GlowQuads; ++SubY)
			{
				for(int SubX = 0; SubX < GlowQuads; ++SubX)
				{
					const float CellX = -GlowRange + SubX * ExpW / GlowQuads;
					const float CellY = -GlowRange + SubY * ExpH / GlowQuads;
					const float CellW = ExpW / GlowQuads;
					const float CellH = ExpH / GlowQuads;
					FillRect(CellX, CellY, CellW, CellH,
						ColorRGBA(1, 1, 1, GlowAlpha(vec2(CellX, CellY))),
						ColorRGBA(1, 1, 1, GlowAlpha(vec2(CellX + CellW, CellY))),
						ColorRGBA(1, 1, 1, GlowAlpha(vec2(CellX + CellW, CellY + CellH))),
						ColorRGBA(1, 1, 1, GlowAlpha(vec2(CellX, CellY + CellH))));
				}
			}
		}
		for(int TileY = 0; TileY < SpanY; ++TileY)
		{
			for(int TileX = 0; TileX < SpanX; ++TileX)
			{
				for(int SubY = 0; SubY < SubQuads; ++SubY)
				{
					for(int SubX = 0; SubX < SubQuads; ++SubX)
					{
						const float CellX = TileX * 32.0f + SubX * CellSize;
						const float CellY = TileY * 32.0f + SubY * CellSize;
						FillRect(CellX, CellY, CellSize, CellSize,
							ColorRGBA(1, 1, 1, FalloffAlpha(vec2(CellX, CellY))),
							ColorRGBA(1, 1, 1, FalloffAlpha(vec2(CellX + CellSize, CellY))),
							ColorRGBA(1, 1, 1, FalloffAlpha(vec2(CellX + CellSize, CellY + CellSize))),
							ColorRGBA(1, 1, 1, FalloffAlpha(vec2(CellX, CellY + CellSize))));
					}
				}
			}
		}
		Graphics()->QuadsEnd();
		Graphics()->QuadContainerUpload(Container);
		Graphics()->QuadContainerChangeAutomaticUpload(Container, true);
		Graphics()->SetColor(1, 1, 1, 1);
		return Container;
	};

	int ActiveContainer = -1;
	float DrawOffsetX = Bounds.m_MinX * 32.0f;
	float DrawOffsetY = Bounds.m_MinY * 32.0f;
	if(Predict)
	{
		// 预判焦点恒在所选砖组中心，局部几何仅取决于 (1x1, 2x1, 1x2) 三种形状与 Key，
		// 烘焙到 [0, Span*32] 后由 RenderQuadContainerEx 平移到世界砖坐标，跨砖移动零重建。
		if(m_HookTilePredictKey != Key)
		{
			for(int &Container : m_aHookTilePredictContainers)
			{
				if(Container != -1)
				{
					Graphics()->DeleteQuadContainer(Container);
					Container = -1;
				}
			}
			m_HookTilePredictKey = Key;
		}
		int &ShapeContainer = m_aHookTilePredictContainers[Bounds.m_ShapeIndex];
		if(ShapeContainer == -1)
			ShapeContainer = BuildLocalHighlightContainer(Bounds.m_SpanX, Bounds.m_SpanY, vec2(Bounds.m_SpanX * 16.0f, Bounds.m_SpanY * 16.0f));
		ActiveContainer = ShapeContainer;
	}
	else
	{
		const int LocalHookX = (int)HookPos.x - Bounds.m_MinX * 32;
		const int LocalHookY = (int)HookPos.y - Bounds.m_MinY * 32;
		const bool SameLocal = m_HookTileHighlightContainer != -1 &&
			m_HookTileHighlightSpanX == Bounds.m_SpanX &&
			m_HookTileHighlightSpanY == Bounds.m_SpanY &&
			m_HookTileHighlightHookX == LocalHookX &&
			m_HookTileHighlightHookY == LocalHookY &&
			m_HookTileHighlightKey == Key;
		const bool SameWorld = SameLocal &&
			m_HookTileHighlightOriginX == Bounds.m_MinX &&
			m_HookTileHighlightOriginY == Bounds.m_MinY;
		const float Now = Client()->LocalTime();
		const float ThrottleSec = g_Config.m_TcHookTileHighlightThrottle / 1000.0f;
		if(!SameWorld && m_HookTileHighlightContainer != -1 && ThrottleSec > 0.0f &&
			m_HookTileHighlightLastRebuild >= 0.0f &&
			tclient_hook_tile::CanThrottleRebuild(m_HookTileHighlightKey, Key) &&
			Now - m_HookTileHighlightLastRebuild < ThrottleSec)
		{
			DrawOffsetX = m_HookTileHighlightOriginX * 32.0f;
			DrawOffsetY = m_HookTileHighlightOriginY * 32.0f;
		}
		else if(!SameLocal)
		{
			if(m_HookTileHighlightContainer != -1)
				Graphics()->DeleteQuadContainer(m_HookTileHighlightContainer);
			const vec2 LocalContact(
				std::clamp((float)Character.m_HookX - Bounds.m_MinX * 32.0f, 0.0f, Bounds.m_SpanX * 32.0f),
				std::clamp((float)Character.m_HookY - Bounds.m_MinY * 32.0f, 0.0f, Bounds.m_SpanY * 32.0f));
			m_HookTileHighlightContainer = BuildLocalHighlightContainer(Bounds.m_SpanX, Bounds.m_SpanY, LocalContact);
			m_HookTileHighlightSpanX = Bounds.m_SpanX;
			m_HookTileHighlightSpanY = Bounds.m_SpanY;
			m_HookTileHighlightOriginX = Bounds.m_MinX;
			m_HookTileHighlightOriginY = Bounds.m_MinY;
			m_HookTileHighlightHookX = LocalHookX;
			m_HookTileHighlightHookY = LocalHookY;
			m_HookTileHighlightKey = Key;
			m_HookTileHighlightLastRebuild = Now;
		}
		else
		{
			m_HookTileHighlightOriginX = Bounds.m_MinX;
			m_HookTileHighlightOriginY = Bounds.m_MinY;
			if(!SameWorld)
				m_HookTileHighlightLastRebuild = Now;
		}
		ActiveContainer = m_HookTileHighlightContainer;
	}

	Graphics()->QuadsSetRotation(0.0f);
	Graphics()->SetColor(HookTileHighlightColor(Client()->LocalTime()));
	Graphics()->BlendAdditive();
	Graphics()->TextureClear();
	Graphics()->RenderQuadContainerEx(ActiveContainer, 0, -1, DrawOffsetX, DrawOffsetY);
	Graphics()->BlendNormal();
	Graphics()->SetColor(1, 1, 1, 1);
}

void CPlayers::OnUpdate()
{
	UpdateFreezeEntryTileHighlight();
}

void CPlayers::UpdateFreezeEntryTileHighlight()
{
	const int State = Client()->State();
	const bool InGame = State == IClient::STATE_ONLINE || State == IClient::STATE_DEMOPLAYBACK;
	const CCollision *pCollision = Collision();
	const int Width = pCollision->GetWidth();
	const int Height = pCollision->GetHeight();
	const int PrimaryLocalClientId = GameClient()->m_Snap.m_LocalClientId;
	const bool ActiveLocalView = InGame;
	const bool Spectating = GameClient()->m_Snap.m_SpecInfo.m_Active;
	const bool Enabled = g_Config.m_TcFreezeEntryHighlight != 0;
	const bool Visible = Enabled && !Spectating && Width > 0 && Height > 0;

	for(int Dummy = 0; Dummy < NUM_DUMMIES; ++Dummy)
	{
		const int ClientId = GameClient()->m_aLocalIds[Dummy];
		if(in_range(ClientId, MAX_CLIENTS - 1) && m_aFreezeEntryClientId[Dummy] != ClientId)
		{
			m_aLocalFreezeEntryHighlight[Dummy].Reset();
			m_aFreezeEntryClientId[Dummy] = ClientId;
		}
		const bool PrimaryLocalTee = ActiveLocalView &&
			tclient_frozen_entry::IsPrimaryLocalClient(ClientId, PrimaryLocalClientId) &&
			in_range(ClientId, MAX_CLIENTS - 1) && GameClient()->m_aClients[ClientId].m_Active;
		const bool ActiveLocalTee = PrimaryLocalTee && GameClient()->m_Snap.m_aCharacters[ClientId].m_Active;
		if(!ActiveLocalTee)
		{
			if(PrimaryLocalTee && !Spectating)
				m_aLocalFreezeEntryHighlight[Dummy].Reset(); // Death starts a new character episode, not a thaw.
			else
				m_aLocalFreezeEntryHighlight[Dummy].Update(false, false, false, Enabled, Visible, [] { return -1; });
			continue;
		}

		const auto &Character = GameClient()->m_Snap.m_aCharacters[ClientId];
		const bool HasServerSnapshot = Character.m_HasExtendedData;
		const bool ServerConfirmedFrozen = HasServerSnapshot &&
						   (Character.m_ExtendedData.m_FreezeEnd != 0 || (Character.m_ExtendedData.m_Flags & CHARACTERFLAG_MOVEMENTS_DISABLED) != 0);
		const vec2 Pos(Character.m_Cur.m_X, Character.m_Cur.m_Y);
		m_aLocalFreezeEntryHighlight[Dummy].Update(
			ActiveLocalTee, HasServerSnapshot, ServerConfirmedFrozen, Enabled, Visible, [&] {
				if(!ServerConfirmedFrozen || Pos.x < 0.0f || Pos.y < 0.0f || Pos.x >= Width * 32.0f || Pos.y >= Height * 32.0f)
					return -1;
				const int MapIndex = pCollision->GetMapIndex(Pos);
				const auto IsFreezeTile = [](int Tile) { return Tile == TILE_FREEZE || Tile == TILE_DFREEZE || Tile == TILE_LFREEZE; };
				return MapIndex >= 0 && (IsFreezeTile(pCollision->GetTileIndex(MapIndex)) || IsFreezeTile(pCollision->GetFrontTileIndex(MapIndex))) ? MapIndex : -1;
			},
			Client()->LocalTime());
	}
}

void CPlayers::RenderFreezeEntryTileHighlight()
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;
	if(GameClient()->m_Snap.m_SpecInfo.m_Active)
		return;

	const int Width = Collision()->GetWidth();
	if(Width <= 0)
		return;
	int aTileIndices[NUM_DUMMIES] = {-1, -1};
	float aTileAlphas[NUM_DUMMIES] = {};
	bool HasHighlight = false;
	for(int Dummy = 0; Dummy < NUM_DUMMIES; ++Dummy)
	{
		aTileIndices[Dummy] = m_aLocalFreezeEntryHighlight[Dummy].TileIndex();
		aTileAlphas[Dummy] = m_aLocalFreezeEntryHighlight[Dummy].Alpha();
		if(Dummy > 0 && aTileIndices[Dummy] >= 0 && aTileIndices[Dummy] == aTileIndices[0])
		{
			aTileAlphas[0] = std::max(aTileAlphas[0], aTileAlphas[Dummy]);
			aTileIndices[Dummy] = -1;
		}
		HasHighlight |= aTileIndices[Dummy] >= 0 && aTileAlphas[Dummy] > 0.0f;
	}
	if(!HasHighlight)
		return;

	const ColorRGBA Color = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcFreezeEntryHighlightColor));
	Graphics()->TextureClear();
	Graphics()->QuadsBegin();
	for(int Dummy = 0; Dummy < NUM_DUMMIES; ++Dummy)
	{
		if(aTileIndices[Dummy] < 0 || aTileAlphas[Dummy] <= 0.0f)
			continue;
		const float X = (aTileIndices[Dummy] % Width) * 32.0f;
		const float Y = (aTileIndices[Dummy] / Width) * 32.0f;
		Graphics()->SetColor(Color.WithAlpha(0.42f * aTileAlphas[Dummy]));
		const IGraphics::CQuadItem Fill(X + 1.0f, Y + 1.0f, 30.0f, 30.0f);
		Graphics()->QuadsDrawTL(&Fill, 1);
	}
	Graphics()->QuadsEnd();

	Graphics()->LinesBegin();
	for(int Dummy = 0; Dummy < NUM_DUMMIES; ++Dummy)
	{
		if(aTileIndices[Dummy] < 0 || aTileAlphas[Dummy] <= 0.0f)
			continue;
		const float X = (aTileIndices[Dummy] % Width) * 32.0f;
		const float Y = (aTileIndices[Dummy] / Width) * 32.0f;
		Graphics()->SetColor(Color.WithAlpha(aTileAlphas[Dummy]));
		const IGraphics::CLineItem aEdges[] = {
			{X + 1.0f, Y + 1.0f, X + 31.0f, Y + 1.0f},
			{X + 31.0f, Y + 1.0f, X + 31.0f, Y + 31.0f},
			{X + 31.0f, Y + 31.0f, X + 1.0f, Y + 31.0f},
			{X + 1.0f, Y + 31.0f, X + 1.0f, Y + 1.0f},
		};
		Graphics()->LinesDraw(aEdges, std::size(aEdges));
	}
	Graphics()->LinesEnd();
	Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
}

void CPlayers::RenderPlayer(
	const CScreenRect &ScreenRect,
	const CNetObj_Character *pPrevChar,
	const CNetObj_Character *pPlayerChar,
	const CTeeRenderInfo *pRenderInfo,
	int ClientId,
	float Intra,
	bool RenderGhost)
{
	CNetObj_Character Prev;
	CNetObj_Character Player;
	Prev = *pPrevChar;
	Player = *pPlayerChar;

	const bool Local = GameClient()->m_Snap.m_LocalClientId == ClientId;
	const bool OtherTeam = GameClient()->IsOtherTeam(ClientId);
	const bool Spec = GameClient()->m_Snap.m_SpecInfo.m_Active;
	const bool IsPracticeParticipant = ClientId >= 0 && GameClient()->m_FastPractice.Active() && GameClient()->m_FastPractice.IsPracticeParticipant(ClientId);
	const bool FrozenSwappingHide = ClientId >= 0 && GameClient()->m_aClients[ClientId].m_FreezeEnd > 0 && g_Config.m_TcHideFrozenGhosts && g_Config.m_TcSwapGhosts;

	vec2 Position;
	if(in_range(ClientId, MAX_CLIENTS - 1))
	{
		if(RenderGhost && g_Config.m_TcSwapGhosts)
		{
			Position = GameClient()->GetSmoothPos(ClientId);
		}
		else if(RenderGhost)
		{
			Position = mix(
				vec2(GameClient()->m_Snap.m_aCharacters[ClientId].m_Prev.m_X, GameClient()->m_Snap.m_aCharacters[ClientId].m_Prev.m_Y),
				vec2(GameClient()->m_Snap.m_aCharacters[ClientId].m_Cur.m_X, GameClient()->m_Snap.m_aCharacters[ClientId].m_Cur.m_Y),
				Client()->IntraGameTick(g_Config.m_ClDummy));
		}
		else
		{
			Position = GameClient()->m_aClients[ClientId].m_RenderPos;
		}
	}
	else
		Position = mix(vec2(Prev.m_X, Prev.m_Y), vec2(Player.m_X, Player.m_Y), Intra);

	if(!ScreenRect.Inside(Position))
		return;

	CTeeRenderInfo RenderInfo = *pRenderInfo;

	const bool Paused = GameClient()->IsWorldPaused() || GameClient()->IsDemoPlaybackPaused();
	// float Alpha = (OtherTeam || ClientId < 0) ? g_Config.m_ClShowOthersAlpha / 100.0f : 1.0f;

	float Alpha = 1.0f;
	if(OtherTeam || ClientId < 0)
		Alpha = g_Config.m_ClShowOthersAlpha / 100.0f;
	else if(RenderGhost)
		Alpha = FrozenSwappingHide ? 1.0f : g_Config.m_TcUnpredGhostsAlpha / 100.0f;
	else if(g_Config.m_TcShowOthersGhosts && !Local && !Spec)
		Alpha = g_Config.m_TcPredGhostsAlpha / 100.0f;

	if(!OtherTeam && g_Config.m_TcShowOthersGhosts && !Local && g_Config.m_TcUnpredOthersInFreeze && Client()->m_IsLocalFrozen && !Spec)
		Alpha = 1.0f;

	if(ClientId == -2) // ghost
		Alpha = g_Config.m_ClRaceGhostAlpha / 100.0f;
	if(ClientId >= 0 && GameClient()->m_FastPractice.Enabled() && !Spec && !GameClient()->m_FastPractice.IsPracticeParticipant(ClientId))
		Alpha = std::min(Alpha, 0.5f);
	// TODO: snd_game_volume_others
	const float Volume = 1.0f;

	// set size
	RenderInfo.m_Size = 64.0f;

	if(ClientId >= 0)
		Intra = GameClient()->m_aClients[ClientId].m_IsPredicted ? Client()->PredIntraGameTick(g_Config.m_ClDummy) : Client()->IntraGameTick(g_Config.m_ClDummy);

	static float s_LastGameTickTime = Client()->GameTickTime(g_Config.m_ClDummy);
	static float s_LastPredIntraTick = Client()->PredIntraGameTick(g_Config.m_ClDummy);
	if(!Paused)
	{
		s_LastGameTickTime = Client()->GameTickTime(g_Config.m_ClDummy);
		s_LastPredIntraTick = Client()->PredIntraGameTick(g_Config.m_ClDummy);
	}

	bool PredictLocalWeapons = false;
	float AttackTime = (Client()->PrevGameTick(g_Config.m_ClDummy) - Player.m_AttackTick) / (float)Client()->GameTickSpeed() + Client()->GameTickTime(g_Config.m_ClDummy);
	float LastAttackTime = (Client()->PrevGameTick(g_Config.m_ClDummy) - Player.m_AttackTick) / (float)Client()->GameTickSpeed() + s_LastGameTickTime;
	if(ClientId >= 0 && GameClient()->m_aClients[ClientId].m_IsPredictedLocal && GameClient()->AntiPingGunfire())
	{
		PredictLocalWeapons = true;
		AttackTime = (Client()->PredIntraGameTick(g_Config.m_ClDummy) + (Client()->PredGameTick(g_Config.m_ClDummy) - 1 - Player.m_AttackTick)) / (float)Client()->GameTickSpeed();
		LastAttackTime = (s_LastPredIntraTick + (Client()->PredGameTick(g_Config.m_ClDummy) - 1 - Player.m_AttackTick)) / (float)Client()->GameTickSpeed();
	}
	float AttackTicksPassed = AttackTime * (float)Client()->GameTickSpeed();

	float Angle = GetPlayerTargetAngle(&Prev, &Player, ClientId, Intra);

	vec2 Direction = direction(Angle);
	vec2 Vel = mix(vec2(Prev.m_VelX / 256.0f, Prev.m_VelY / 256.0f), vec2(Player.m_VelX / 256.0f, Player.m_VelY / 256.0f), Intra);

	// TClient: render the ghost as a circle instead of a tee
	if(RenderGhost && g_Config.m_TcRenderGhostAsCircle && !FrozenSwappingHide)
	{
		Graphics()->TextureClear();
		Graphics()->QuadsBegin();
		Graphics()->SetColor(RenderInfo.m_ColorBody.r, RenderInfo.m_ColorBody.g, RenderInfo.m_ColorBody.b, Alpha);
		Graphics()->DrawCircle(Position.x, Position.y, 22.0f, 24);
		Graphics()->QuadsEnd();
		return;
	}

	GameClient()->m_Flow.Add(Position, Vel * 100.0f, 10.0f);

	// TClient
	if(!RenderGhost && ClientId >= 0 && GameClient()->m_aClients[ClientId].m_IsVolleyBall)
	{
		// Update
		const float Delta = Client()->IntraGameTickSincePrev(g_Config.m_ClDummy);
		auto &ClientData = GameClient()->m_aClients[ClientId];
		ClientData.m_VolleyBallAngle += Vel.x * Delta / 64.0f;
		if(ClientData.m_VolleyBallAngle < 0.0f)
			ClientData.m_VolleyBallAngle += 2.0f * pi;
		else if(ClientData.m_VolleyBallAngle > 2.0f * pi)
			ClientData.m_VolleyBallAngle -= 2.0f * pi;
		// Render
		const CSkin *pSkin = GameClient()->m_Skins.Find(g_Config.m_TcVolleyBallBetterBallSkin);
		if(!pSkin)
			return;
		const float Size = pRenderInfo->m_Size * 1.2f;
		Graphics()->TextureSet(pSkin->m_OriginalSkin.m_BodyOutline);
		Graphics()->QuadsBegin();
		Graphics()->SetColor(ColorRGBA(1.0f, 1.0f, 1.0f, Alpha));
		IEngineGraphics::CQuadItem QuadOutline{Position.x, Position.y, Size, Size};
		Graphics()->QuadsSetRotation(ClientData.m_VolleyBallAngle);
		Graphics()->QuadsDraw(&QuadOutline, 1);
		Graphics()->QuadsEnd();
		Graphics()->TextureSet(pSkin->m_OriginalSkin.m_Body);
		Graphics()->QuadsBegin();
		Graphics()->SetColor(ColorRGBA(1.0f, 1.0f, 1.0f, Alpha));
		Graphics()->QuadsSetRotation(ClientData.m_VolleyBallAngle);
		IEngineGraphics::CQuadItem Quad{Position.x, Position.y, Size, Size};
		Graphics()->QuadsDraw(&Quad, 1);
		Graphics()->QuadsEnd();
		return;
	}

	// TClient
	if(!RenderGhost && g_Config.m_TcFakeCtfFlags > 0)
		GameClient()->m_TClient.RenderCtfFlag(Position, Alpha);

	RenderInfo.m_GotAirJump = Player.m_Jumped & 2 ? false : true;

	RenderInfo.m_FeetFlipped = false;

	bool Stationary = Player.m_VelX <= 1 && Player.m_VelX >= -1;
	bool InAir = !Collision()->CheckPoint(Player.m_X, Player.m_Y + 16);
	if(g_Config.m_TcAntiPingImproved && !Local)
		InAir = !Collision()->CheckPoint(Position.x, Position.y + 16);
	bool Running = Player.m_VelX >= 5000 || Player.m_VelX <= -5000;
	bool WantOtherDir = (Player.m_Direction == -1 && Vel.x > 0) || (Player.m_Direction == 1 && Vel.x < 0);
	bool Inactive = ClientId >= 0 && !IsPracticeParticipant && (GameClient()->m_aClients[ClientId].m_Afk || GameClient()->m_aClients[ClientId].m_Paused);

	// evaluate animation
	float WalkTime = std::fmod(Position.x, 100.0f) / 100.0f;
	float RunTime = std::fmod(Position.x, 200.0f) / 200.0f;

	// Don't do a moon walk outside the left border
	if(WalkTime < 0.0f)
		WalkTime += 1.0f;
	if(RunTime < 0.0f)
		RunTime += 1.0f;

	CAnimState State;
	State.Set(&g_pData->m_aAnimations[ANIM_BASE], 0.0f);

	if(InAir)
	{
		State.Add(&g_pData->m_aAnimations[ANIM_INAIR], 0.0f, 1.0f); // TODO: some sort of time here
	}
	else if(Stationary)
	{
		if(Inactive)
		{
			State.Add(Direction.x < 0.0f ? &g_pData->m_aAnimations[ANIM_SIT_LEFT] : &g_pData->m_aAnimations[ANIM_SIT_RIGHT], 0.0f, 1.0f); // TODO: some sort of time here
			RenderInfo.m_FeetFlipped = true;
		}
		else
		{
			State.Add(&g_pData->m_aAnimations[ANIM_IDLE], 0.0f, 1.0f); // TODO: some sort of time here
		}
	}
	else if(!WantOtherDir)
	{
		if(Running)
			State.Add(Player.m_VelX < 0 ? &g_pData->m_aAnimations[ANIM_RUN_LEFT] : &g_pData->m_aAnimations[ANIM_RUN_RIGHT], RunTime, 1.0f);
		else
			State.Add(&g_pData->m_aAnimations[ANIM_WALK], WalkTime, 1.0f);
	}

	const float HammerAnimationTimeScale = 5.0f;
	if(Player.m_Weapon == WEAPON_HAMMER)
		State.Add(&g_pData->m_aAnimations[ANIM_HAMMER_SWING], std::clamp(LastAttackTime * HammerAnimationTimeScale, 0.0f, 1.0f), 1.0f);
	if(Player.m_Weapon == WEAPON_NINJA)
		State.Add(&g_pData->m_aAnimations[ANIM_NINJA_SWING], std::clamp(LastAttackTime * 2.0f, 0.0f, 1.0f), 1.0f);

	// do skidding
	if(!InAir && WantOtherDir && length(Vel * 50) > 500.0f &&
		// TClient 特效裁剪：ClientId < 0 是本地幽灵 tee，按自己算
		((ClientId < 0 || GameClient()->m_aClients[ClientId].m_IsPredictedLocal) ?
				!g_Config.m_TcDisableLocalSkidTrail :
				!g_Config.m_TcDisableOthersSkidTrail))
		GameClient()->m_Effects.SkidTrail(Position, Vel, Player.m_Direction, Alpha, Volume);

	// draw gun
	if(Player.m_Weapon >= 0)
	{
		if(!(RenderInfo.m_TeeRenderFlags & TEE_NO_WEAPON))
		{
			Graphics()->SetColor(1.0f, 1.0f, 1.0f, Alpha);

			// TClient
			const bool DontOthers = !g_Config.m_TcRainbowOthers && !Local;
			if(g_Config.m_TcRainbowWeapon && !DontOthers)
				Graphics()->SetColor(GameClient()->m_Rainbow.m_RainbowColor.WithAlpha(Alpha));

			if(g_Config.m_TcRenderWeaponsAsGun && (Player.m_Weapon == WEAPON_SHOTGUN || Player.m_Weapon == WEAPON_GRENADE || Player.m_Weapon == WEAPON_LASER))
			{
				if(g_Config.m_TcRenderWeaponsAsGun == 1)
				{
					if(Player.m_Weapon == WEAPON_SHOTGUN)
						Graphics()->SetColor(color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClLaserShotgunInnerColor).WithAlpha(Alpha)));
					if(Player.m_Weapon == WEAPON_GRENADE)
						Graphics()->SetColor(ColorRGBA(0.866666f, 0.372549f, 0.372549f).WithAlpha(Alpha));
					if(Player.m_Weapon == WEAPON_LASER)
						Graphics()->SetColor(color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClLaserRifleInnerColor).WithAlpha(Alpha)));
				}
				Player.m_Weapon = WEAPON_GUN;
			}

			// normal weapons
			int CurrentWeapon = std::clamp(Player.m_Weapon, 0, NUM_WEAPONS - 1);
			Graphics()->TextureSet(GameClient()->m_GameSkin.m_aSpriteWeapons[CurrentWeapon]);
			int QuadOffset = CurrentWeapon * 2 + (Direction.x < 0.0f ? 1 : 0);

			float Recoil = 0.0f;
			vec2 WeaponPosition;
			bool IsSit = Inactive && !InAir && Stationary;

			if(Player.m_Weapon == WEAPON_HAMMER)
			{
				// TODO: Make this less intrusive
				switch(g_Config.m_TcHammerRotatesWithCursor)
				{
				case 0:
				{
					// static position for hammer
					WeaponPosition = Position + vec2(State.GetAttach()->m_X, State.GetAttach()->m_Y);
					WeaponPosition.y += g_pData->m_Weapons.m_aId[CurrentWeapon].m_Offsety;
					if(Direction.x < 0.0f)
						WeaponPosition.x -= g_pData->m_Weapons.m_aId[CurrentWeapon].m_Offsetx;
					if(IsSit)
						WeaponPosition.y += 3.0f;

					// if active and attack is under way, bash stuffs
					if(!Inactive || LastAttackTime * HammerAnimationTimeScale < 1.0f)
					{
						if(Direction.x < 0.0f)
							Graphics()->QuadsSetRotation(-pi / 2.0f - State.GetAttach()->m_Angle * pi * 2.0f);
						else
							Graphics()->QuadsSetRotation(-pi / 2.0f + State.GetAttach()->m_Angle * pi * 2.0f);
					}
					else
						Graphics()->QuadsSetRotation(Direction.x < 0.0f ? 100.0f : 500.0f);

					Graphics()->RenderQuadContainerAsSprite(m_WeaponEmoteQuadContainerIndex, QuadOffset, WeaponPosition.x, WeaponPosition.y);
					break;
				}
				case 1:
				{
					WeaponPosition = Position + vec2(State.GetAttach()->m_X, State.GetAttach()->m_Y);
					WeaponPosition.y += g_pData->m_Weapons.m_aId[CurrentWeapon].m_Offsety;
					if(Direction.x < 0.0f)
						WeaponPosition.x -= g_pData->m_Weapons.m_aId[CurrentWeapon].m_Offsetx;
					if(IsSit)
						WeaponPosition.y += 3.0f;

					// set rotation
					float QuadsRotation = -pi / 2.0f;
					QuadsRotation += State.GetAttach()->m_Angle * (Direction.x < 0.0f ? -1.0f : 1.0f) * pi * 2.0f;
					QuadsRotation += Angle;
					if(Direction.x < 0.0f)
						QuadsRotation += pi;

					Graphics()->QuadsSetRotation(QuadsRotation);
					Graphics()->RenderQuadContainerAsSprite(m_WeaponEmoteQuadContainerIndex, QuadOffset, WeaponPosition.x, WeaponPosition.y);
					break;
				}
				case 2:
				{
					// TODO: should be an animation
					Recoil = 0;
					float a = AttackTicksPassed / 5.0f;
					if(a < 1)
						Recoil = std::sin(a * pi);
					WeaponPosition = Position - Direction * (Recoil * 10.0f - 5.0f);
					if(IsSit)
						WeaponPosition.y += 3.0f;

					Graphics()->QuadsSetRotation(Angle + 2 * pi);
					Graphics()->RenderQuadContainerAsSprite(m_WeaponEmoteQuadContainerIndex, QuadOffset, WeaponPosition.x, WeaponPosition.y);
					RenderHand(&RenderInfo,
						Position + Direction * g_pData->m_Weapons.m_aId[WEAPON_GUN].m_Offsetx - Direction * Recoil * 10.0f + vec2(0.0f, g_pData->m_Weapons.m_aId[WEAPON_GUN].m_Offsety),
						Direction, -3 * pi / 4, vec2(-15, 4), Alpha);
					break;
				}
				break;
				}
			}
			else if(Player.m_Weapon == WEAPON_NINJA)
			{
				WeaponPosition = Position;
				WeaponPosition.y += g_pData->m_Weapons.m_aId[CurrentWeapon].m_Offsety;
				if(IsSit)
					WeaponPosition.y += 3.0f;

				if(Direction.x < 0.0f)
				{
					Graphics()->QuadsSetRotation(-pi / 2 - State.GetAttach()->m_Angle * pi * 2.0f);
					WeaponPosition.x -= g_pData->m_Weapons.m_aId[CurrentWeapon].m_Offsetx;
					GameClient()->m_Effects.PowerupShine(WeaponPosition + vec2(32.0f, 0.0f), vec2(32.0f, 12.0f), Alpha);
				}
				else
				{
					Graphics()->QuadsSetRotation(-pi / 2 + State.GetAttach()->m_Angle * pi * 2.0f);
					GameClient()->m_Effects.PowerupShine(WeaponPosition - vec2(32.0f, 0.0f), vec2(32.0f, 12.0f), Alpha);
				}
				Graphics()->RenderQuadContainerAsSprite(m_WeaponEmoteQuadContainerIndex, QuadOffset, WeaponPosition.x, WeaponPosition.y);

				// HADOKEN
				if(AttackTime <= 1.0f / 6.0f && g_pData->m_Weapons.m_aId[CurrentWeapon].m_NumSpriteMuzzles)
				{
					int IteX = rand() % g_pData->m_Weapons.m_aId[CurrentWeapon].m_NumSpriteMuzzles;
					static int s_LastIteX = IteX;
					if(Paused)
					{
						IteX = s_LastIteX;
					}
					else
					{
						s_LastIteX = IteX;
					}
					if(g_pData->m_Weapons.m_aId[CurrentWeapon].m_aSpriteMuzzles[IteX])
					{
						vec2 HadokenDirection;
						if(PredictLocalWeapons || ClientId < 0)
							HadokenDirection = vec2(pPlayerChar->m_X, pPlayerChar->m_Y) - vec2(pPrevChar->m_X, pPrevChar->m_Y);
						else
							HadokenDirection = vec2(GameClient()->m_Snap.m_aCharacters[ClientId].m_Cur.m_X, GameClient()->m_Snap.m_aCharacters[ClientId].m_Cur.m_Y) - vec2(GameClient()->m_Snap.m_aCharacters[ClientId].m_Prev.m_X, GameClient()->m_Snap.m_aCharacters[ClientId].m_Prev.m_Y);
						float HadokenAngle = 0.0f;
						if(absolute(HadokenDirection.x) > 0.0001f || absolute(HadokenDirection.y) > 0.0001f)
						{
							HadokenDirection = normalize(HadokenDirection);
							HadokenAngle = angle(HadokenDirection);
						}
						else
						{
							HadokenDirection = vec2(1.0f, 0.0f);
						}
						Graphics()->QuadsSetRotation(HadokenAngle);
						QuadOffset = IteX * 2;
						WeaponPosition = Position;
						float OffsetX = g_pData->m_Weapons.m_aId[CurrentWeapon].m_Muzzleoffsetx;
						WeaponPosition -= HadokenDirection * OffsetX;
						Graphics()->TextureSet(GameClient()->m_GameSkin.m_aaSpriteWeaponsMuzzles[CurrentWeapon][IteX]);
						Graphics()->RenderQuadContainerAsSprite(m_aWeaponSpriteMuzzleQuadContainerIndex[CurrentWeapon], QuadOffset, WeaponPosition.x, WeaponPosition.y);
					}
				}
			}
			else
			{
				// TODO: should be an animation
				Recoil = 0.0f;
				float a = AttackTicksPassed / 5.0f;
				if(a < 1.0f)
					Recoil = std::sin(a * pi);
				WeaponPosition = Position + Direction * g_pData->m_Weapons.m_aId[CurrentWeapon].m_Offsetx - Direction * Recoil * 10.0f;
				WeaponPosition.y += g_pData->m_Weapons.m_aId[CurrentWeapon].m_Offsety;
				if(IsSit)
					WeaponPosition.y += 3.0f;
				if(Player.m_Weapon == WEAPON_GUN && g_Config.m_ClOldGunPosition)
					WeaponPosition.y -= 8.0f;
				Graphics()->QuadsSetRotation(State.GetAttach()->m_Angle * pi * 2.0f + Angle);
				Graphics()->RenderQuadContainerAsSprite(m_WeaponEmoteQuadContainerIndex, QuadOffset, WeaponPosition.x, WeaponPosition.y);
			}

			if(Player.m_Weapon == WEAPON_GUN || Player.m_Weapon == WEAPON_SHOTGUN)
			{
				// check if we're firing stuff
				if(g_pData->m_Weapons.m_aId[CurrentWeapon].m_NumSpriteMuzzles) // prev.attackticks)
				{
					float AlphaMuzzle = 0.0f;
					if(AttackTicksPassed < g_pData->m_Weapons.m_aId[CurrentWeapon].m_Muzzleduration + 3.0f)
					{
						float t = AttackTicksPassed / g_pData->m_Weapons.m_aId[CurrentWeapon].m_Muzzleduration;
						AlphaMuzzle = mix(2.0f, 0.0f, std::clamp(t, 0.0f, 1.0f));
					}

					int IteX = rand() % g_pData->m_Weapons.m_aId[CurrentWeapon].m_NumSpriteMuzzles;
					static int s_LastIteX = IteX;
					if(Paused)
					{
						IteX = s_LastIteX;
					}
					else
					{
						s_LastIteX = IteX;
					}
					if(AlphaMuzzle > 0.0f && g_pData->m_Weapons.m_aId[CurrentWeapon].m_aSpriteMuzzles[IteX])
					{
						float OffsetY = -g_pData->m_Weapons.m_aId[CurrentWeapon].m_Muzzleoffsety;
						QuadOffset = IteX * 2 + (Direction.x < 0.0f ? 1 : 0);
						if(Direction.x < 0.0f)
							OffsetY = -OffsetY;

						vec2 DirectionY(-Direction.y, Direction.x);
						vec2 MuzzlePos = WeaponPosition + Direction * g_pData->m_Weapons.m_aId[CurrentWeapon].m_Muzzleoffsetx + DirectionY * OffsetY;
						Graphics()->TextureSet(GameClient()->m_GameSkin.m_aaSpriteWeaponsMuzzles[CurrentWeapon][IteX]);
						Graphics()->RenderQuadContainerAsSprite(m_aWeaponSpriteMuzzleQuadContainerIndex[CurrentWeapon], QuadOffset, MuzzlePos.x, MuzzlePos.y);
					}
				}
			}
			Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
			Graphics()->QuadsSetRotation(0.0f);

			switch(Player.m_Weapon)
			{
			case WEAPON_GUN: RenderHand(&RenderInfo, WeaponPosition, Direction, -3.0f * pi / 4.0f, vec2(-15.0f, 4.0f), Alpha); break;
			case WEAPON_SHOTGUN: RenderHand(&RenderInfo, WeaponPosition, Direction, -pi / 2.0f, vec2(-5.0f, 4.0f), Alpha); break;
			case WEAPON_GRENADE: RenderHand(&RenderInfo, WeaponPosition, Direction, -pi / 2.0f, vec2(-4.0f, 7.0f), Alpha); break;
			}
		}
	}

	if(IsPracticeParticipant)
	{
		const CCharacterCore &Core = GameClient()->m_aClients[ClientId].m_Predicted;
		if(Core.m_DeepFrozen)
			Player.m_Emote = EMOTE_PAIN;
		else if(Core.m_FreezeEnd != 0 || Core.m_LiveFrozen)
			Player.m_Emote = EMOTE_BLINK;
		else if(GameClient()->m_Snap.m_aCharacters[ClientId].m_Active)
			Player.m_Emote = GameClient()->m_Snap.m_aCharacters[ClientId].m_Cur.m_Emote;
	}

	// render the "shadow" tee
	if(!IsPracticeParticipant && !RenderGhost && (g_Config.m_ClUnpredictedShadow == 3 || (Local && g_Config.m_ClUnpredictedShadow == 1) || (!Local && g_Config.m_ClUnpredictedShadow == 2)))
	{
		vec2 ShadowPosition = Position;
		if(ClientId >= 0)
			ShadowPosition = mix(
				vec2(GameClient()->m_Snap.m_aCharacters[ClientId].m_Prev.m_X, GameClient()->m_Snap.m_aCharacters[ClientId].m_Prev.m_Y),
				vec2(GameClient()->m_Snap.m_aCharacters[ClientId].m_Cur.m_X, GameClient()->m_Snap.m_aCharacters[ClientId].m_Cur.m_Y),
				Client()->IntraGameTick(g_Config.m_ClDummy));

		RenderTools()->RenderTee(&State, &RenderInfo, Player.m_Emote, Direction, ShadowPosition, g_Config.m_ClUnpredictedShadowAlpha / 100.f, Local); // render ghost
	}

	const float HighlightAlpha = in_range(ClientId, MAX_CLIENTS - 1) ? m_aWaterHammerHighlightAlpha[ClientId] : 0.0f;
	const float HookPredictHighlightAlpha = in_range(ClientId, MAX_CLIENTS - 1) ? m_aHookPredictHighlightAlpha[ClientId] : 0.0f;
	if(HighlightAlpha > 0.001f && HighlightAlpha < 0.999f)
	{
		// 原皮肤与可染色皮肤交叉淡化，避免切换贴图时瞬间变灰。
		RenderTools()->RenderTee(&State, &m_aWaterHammerBaseRenderInfo[ClientId], Player.m_Emote, Direction, Position, Alpha * (1.0f - HighlightAlpha), Local);
		RenderTools()->RenderTee(&State, &RenderInfo, Player.m_Emote, Direction, Position, Alpha * HighlightAlpha, Local);
	}
	else if(HighlightAlpha <= 0.001f && HookPredictHighlightAlpha > 0.001f && HookPredictHighlightAlpha < 0.999f)
	{
		// 预判冻结 tee 染色：同款交叉淡化；卡锤染色优先（与染色层同帧一致）。
		RenderTools()->RenderTee(&State, &m_aHookPredictBaseRenderInfo[ClientId], Player.m_Emote, Direction, Position, Alpha * (1.0f - HookPredictHighlightAlpha), Local);
		RenderTools()->RenderTee(&State, &RenderInfo, Player.m_Emote, Direction, Position, Alpha * HookPredictHighlightAlpha, Local);
	}
	else
		RenderTools()->RenderTee(&State, &RenderInfo, Player.m_Emote, Direction, Position, Alpha, Local);

	float TeeAnimScale, TeeBaseSize;
	CRenderTools::GetRenderTeeAnimScaleAndBaseSize(&RenderInfo, TeeAnimScale, TeeBaseSize);
	vec2 BodyPos = Position + vec2(State.GetBody()->m_X, State.GetBody()->m_Y) * TeeAnimScale;
	if(RenderInfo.m_TeeRenderFlags & TEE_EFFECT_FROZEN)
	{
		// TClient 特效裁剪：ClientId < 0 是本地幽灵 tee，按自己算
		if((ClientId < 0 || GameClient()->m_aClients[ClientId].m_IsPredictedLocal) ?
				!g_Config.m_TcDisableLocalSnowflakes :
				!g_Config.m_TcDisableOthersSnowflakes)
			GameClient()->m_Effects.FreezingFlakes(BodyPos, vec2(32, 32), Alpha);
	}
	if(RenderInfo.m_TeeRenderFlags & TEE_EFFECT_SPARKLE)
	{
		GameClient()->m_Effects.SparkleTrail(BodyPos, Alpha);
	}

	if(ClientId < 0)
		return;

	int QuadOffsetToEmoticon = NUM_WEAPONS * 2 + 2 + 2;
	if((Player.m_PlayerFlags & PLAYERFLAG_CHATTING) && !GameClient()->m_aClients[ClientId].m_Afk)
	{
		int CurEmoticon = (SPRITE_DOTDOT - SPRITE_OOP);
		Graphics()->TextureSet(GameClient()->m_EmoticonsSkin.m_aSpriteEmoticons[CurEmoticon]);
		int QuadOffset = QuadOffsetToEmoticon + CurEmoticon;
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, Alpha);
		Graphics()->RenderQuadContainerAsSprite(m_WeaponEmoteQuadContainerIndex, QuadOffset, Position.x + 24.f, Position.y - 40.f);

		Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
		Graphics()->QuadsSetRotation(0);
	}

	if(!IsPracticeParticipant && g_Config.m_ClAfkEmote && GameClient()->m_aClients[ClientId].m_Afk && ClientId != GameClient()->m_aLocalIds[!g_Config.m_ClDummy])
	{
		int CurEmoticon = (SPRITE_ZZZ - SPRITE_OOP);
		Graphics()->TextureSet(GameClient()->m_EmoticonsSkin.m_aSpriteEmoticons[CurEmoticon]);
		int QuadOffset = QuadOffsetToEmoticon + CurEmoticon;
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, Alpha);
		Graphics()->RenderQuadContainerAsSprite(m_WeaponEmoteQuadContainerIndex, QuadOffset, Position.x + 24.f, Position.y - 40.f);

		Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
		Graphics()->QuadsSetRotation(0);
	}

	if(g_Config.m_ClShowEmotes && !GameClient()->m_aClients[ClientId].m_EmoticonIgnore && GameClient()->m_aClients[ClientId].m_EmoticonStartTick != -1)
	{
		float SinceStart = (Client()->GameTick(g_Config.m_ClDummy) - GameClient()->m_aClients[ClientId].m_EmoticonStartTick) + (Client()->IntraGameTickSincePrev(g_Config.m_ClDummy) - GameClient()->m_aClients[ClientId].m_EmoticonStartFraction);
		float FromEnd = (2 * Client()->GameTickSpeed()) - SinceStart;

		if(0 <= SinceStart && FromEnd > 0)
		{
			float a = 1;

			if(FromEnd < Client()->GameTickSpeed() / 5)
				a = FromEnd / (Client()->GameTickSpeed() / 5.0f);

			float h = 1;
			if(SinceStart < Client()->GameTickSpeed() / 10)
				h = SinceStart / (Client()->GameTickSpeed() / 10.0f);

			float Wiggle = 0;
			if(SinceStart < Client()->GameTickSpeed() / 5)
				Wiggle = SinceStart / (Client()->GameTickSpeed() / 5.0f);

			float WiggleAngle = std::sin(5 * Wiggle);

			Graphics()->QuadsSetRotation(pi / 6 * WiggleAngle);

			Graphics()->SetColor(1.0f, 1.0f, 1.0f, a * Alpha);
			// client_datas::emoticon is an offset from the first emoticon
			int QuadOffset = QuadOffsetToEmoticon + GameClient()->m_aClients[ClientId].m_Emoticon;
			Graphics()->TextureSet(GameClient()->m_EmoticonsSkin.m_aSpriteEmoticons[GameClient()->m_aClients[ClientId].m_Emoticon]);
			Graphics()->RenderQuadContainerAsSprite(m_WeaponEmoteQuadContainerIndex, QuadOffset, Position.x, Position.y - 23.f - 32.f * h, 1.f, (64.f * h) / 64.f);

			Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
			Graphics()->QuadsSetRotation(0);
		}
	}
}

inline bool CPlayers::IsPlayerInfoAvailable(int ClientId) const
{
	if(GameClient()->m_FastPractice.Active() && GameClient()->m_FastPractice.IsPracticeParticipant(ClientId) &&
		GameClient()->m_Snap.m_apPlayerInfos[ClientId] != nullptr)
		return true;
	return GameClient()->m_Snap.m_aCharacters[ClientId].m_Active &&
	       GameClient()->m_Snap.m_apPrevPlayerInfos[ClientId] != nullptr &&
	       GameClient()->m_Snap.m_apPlayerInfos[ClientId] != nullptr;
}

void CPlayers::OnStateChange(int NewState, int)
{
	if(NewState != IClient::STATE_ONLINE && NewState != IClient::STATE_DEMOPLAYBACK)
		HookTileHighlightReset();
	for(int Dummy = 0; Dummy < NUM_DUMMIES; ++Dummy)
	{
		m_aLocalFreezeEntryHighlight[Dummy].Reset();
		m_aFreezeEntryClientId[Dummy] = -1;
	}
}

void CPlayers::OnMapLoad()
{
	HookTileHighlightReset();
	for(int Dummy = 0; Dummy < NUM_DUMMIES; ++Dummy)
	{
		m_aLocalFreezeEntryHighlight[Dummy].Reset();
		m_aFreezeEntryClientId[Dummy] = -1;
	}
}

void CPlayers::OnShutdown()
{
	HookTileHighlightReset();
}

void CPlayers::OnRender()
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;

	// update render info for ninja
	CTeeRenderInfo aRenderInfo[MAX_CLIENTS];
	// TClient: 卡锤高亮需要一份"把武器改成忍者刀"的角色快照。这份快照只在
	// tc_frozen_katana 打开时才存在(默认 0)，否则直接指向 m_RenderCur —— 之前
	// 每帧无条件整结构体拷贝 64 份 CNetObj_Character，纯粹是白做。
	CNetObj_Character aFrozenKatanaCharacters[MAX_CLIENTS];
	const CNetObj_Character *apRenderCharacters[MAX_CLIENTS];
	const bool IsTeamPlay = GameClient()->IsTeamPlay();

	// 预判冻结 tee 高亮目标：视角主人（本地或被观战玩家）的预判命中玩家。
	// 与 RenderHookTileHighlight 共用帧缓存（同帧只模拟一次）；冻结开关
	// 独立生效——即使预测与砖块高亮都关，也会为染色判定跑模拟。
	const int HookPredictViewId = (GameClient()->m_Snap.m_SpecInfo.m_Active && GameClient()->m_Snap.m_SpecInfo.m_SpectatorId != SPEC_FREEVIEW) ? GameClient()->m_Snap.m_SpecInfo.m_SpectatorId : GameClient()->m_Snap.m_LocalClientId;
	const SHookLandingPrediction *pHookPredictLanding = g_Config.m_TcHookTileHighlightFreeze ? HookLandingPrediction(HookPredictViewId) : nullptr;
	const int HookPredictTargetId = pHookPredictLanding ? pHookPredictLanding->m_PlayerId : -1;
	// 实际钩中的目标用于屏蔽预判染色：只提示尚未被钩中的候选目标。
	int HookHeldId = -1;
	bool HookPredictViewFrozen = false;
	if(in_range(HookPredictViewId, MAX_CLIENTS - 1))
	{
		const auto &ViewClient = GameClient()->m_aClients[HookPredictViewId];
		HookPredictViewFrozen = ViewClient.m_FreezeEnd != 0 || ViewClient.m_LiveFrozen;
		const auto &ViewChar = ViewClient.m_RenderCur;
		if(ViewChar.m_HookState == HOOK_GRABBED && in_range(ViewChar.m_HookedPlayer, MAX_CLIENTS - 1))
			HookHeldId = ViewChar.m_HookedPlayer;
	}

	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		aRenderInfo[i] = GameClient()->m_aClients[i].m_RenderInfo;
		aRenderInfo[i].m_TeeRenderFlags = 0;

		// predict freeze skin only for local players
		const bool PracticeParticipant = GameClient()->m_FastPractice.Active() && GameClient()->m_FastPractice.IsPracticeParticipant(i);
		bool Frozen = false;
		if(PracticeParticipant)
		{
			if(GameClient()->m_aClients[i].m_Predicted.m_LiveFrozen)
				aRenderInfo[i].m_TeeRenderFlags |= TEE_EFFECT_FROZEN;
			if(GameClient()->m_aClients[i].m_Predicted.m_Invincible)
				aRenderInfo[i].m_TeeRenderFlags |= TEE_EFFECT_SPARKLE;
			Frozen = GameClient()->m_FastPractice.ShouldShowPracticeFrozenSkin(i);
			if(Frozen)
				aRenderInfo[i].m_TeeRenderFlags |= TEE_EFFECT_FROZEN | TEE_NO_WEAPON;
		}
		else if(i == GameClient()->m_aLocalIds[0] || i == GameClient()->m_aLocalIds[1])
		{
			if(GameClient()->m_aClients[i].m_Predicted.m_FreezeEnd != 0)
				aRenderInfo[i].m_TeeRenderFlags |= TEE_EFFECT_FROZEN | TEE_NO_WEAPON;
			if(GameClient()->m_aClients[i].m_Predicted.m_LiveFrozen)
				aRenderInfo[i].m_TeeRenderFlags |= TEE_EFFECT_FROZEN;
			if(GameClient()->m_aClients[i].m_Predicted.m_Invincible)
				aRenderInfo[i].m_TeeRenderFlags |= TEE_EFFECT_SPARKLE;

			Frozen = GameClient()->m_aClients[i].m_Predicted.m_FreezeEnd != 0;
			// TClient
			if(g_Config.m_TcFastInput)
				Frozen = GameClient()->m_aClients[i].m_RegularPredicted.m_FreezeEnd != 0;
		}
		else
		{
			if(GameClient()->m_aClients[i].m_FreezeEnd != 0)
				aRenderInfo[i].m_TeeRenderFlags |= TEE_EFFECT_FROZEN | TEE_NO_WEAPON;
			if(GameClient()->m_aClients[i].m_LiveFrozen)
				aRenderInfo[i].m_TeeRenderFlags |= TEE_EFFECT_FROZEN;
			if(GameClient()->m_aClients[i].m_Invincible)
				aRenderInfo[i].m_TeeRenderFlags |= TEE_EFFECT_SPARKLE;

			Frozen = GameClient()->m_Snap.m_aCharacters[i].m_HasExtendedData && GameClient()->m_Snap.m_aCharacters[i].m_ExtendedData.m_FreezeEnd != 0;
		}

		// Keep the real weapon intact for prediction and water hammer detection.
		const bool FrozenKatana = g_Config.m_TcFrozenKatana > 0 && Frozen;
		if(FrozenKatana)
			aFrozenKatanaCharacters[i] = TcFrozenKatanaRenderCharacter(GameClient()->m_aClients[i].m_RenderCur, true);
		apRenderCharacters[i] = FrozenKatana ? &aFrozenKatanaCharacters[i] : &GameClient()->m_aClients[i].m_RenderCur;
		if(FrozenKatana)
			aRenderInfo[i].m_TeeRenderFlags &= ~TEE_NO_WEAPON;

		if((apRenderCharacters[i]->m_Weapon == WEAPON_NINJA || (Frozen && !GameClient()->m_GameInfo.m_NoSkinChangeForFrozen)) && g_Config.m_ClShowNinja)
		{
			// change the skin for the player to the ninja
			aRenderInfo[i].m_aSixup[g_Config.m_ClDummy].Reset();
			aRenderInfo[i].ApplySkin(NinjaTeeRenderInfo()->TeeRenderInfo());
			aRenderInfo[i].m_CustomColoredSkin = IsTeamPlay;
			if(!IsTeamPlay)
			{
				aRenderInfo[i].m_ColorBody = ColorRGBA(1, 1, 1);
				aRenderInfo[i].m_ColorFeet = ColorRGBA(1, 1, 1);

				if(g_Config.m_TcColorFreeze)
				{
					bool CustomColor = GameClient()->m_aClients[i].m_RenderInfo.m_CustomColoredSkin;
					aRenderInfo[i].m_CustomColoredSkin = true;

					aRenderInfo[i].m_ColorFeet = g_Config.m_TcColorFreezeFeet ? GameClient()->m_aClients[i].m_RenderInfo.m_ColorFeet : ColorRGBA(1, 1, 1);
					float Darken = (g_Config.m_TcColorFreezeDarken / 100.0f) * 0.5f + 0.5f;

					aRenderInfo[i].m_ColorBody = GameClient()->m_aClients[i].m_RenderInfo.m_ColorBody;
					if(!CustomColor)
						aRenderInfo[i].m_ColorBody = GameClient()->m_aClients[i].m_RenderInfo.m_BloodColor;

					aRenderInfo[i].m_ColorBody = ColorRGBA(aRenderInfo[i].m_ColorBody.r * Darken, aRenderInfo[i].m_ColorBody.g * Darken, aRenderInfo[i].m_ColorBody.b * Darken, 1.0);
				}
			}
		}

		const bool Marked = GameClient()->m_WaterHammerIndicator.IsMarked(i);
		float &Alpha = m_aWaterHammerHighlightAlpha[i];
		Alpha = TcAdvanceWaterHammerHighlight(Alpha, Marked, Client()->RenderFrameTime());
		if(Alpha > 0.001f)
		{
			const auto Colors = TcWaterHammerColors(g_Config.m_TcWaterHammerSeparateColors != 0, GameClient()->m_WaterHammerIndicator.HighlightAction(i),
				{g_Config.m_TcWaterHammerBodyColor, g_Config.m_TcWaterHammerFeetColor},
				{g_Config.m_TcWaterHammerHookBodyColor, g_Config.m_TcWaterHammerHookFeetColor},
				{g_Config.m_TcWaterHammerHammerBodyColor, g_Config.m_TcWaterHammerHammerFeetColor});
			const ColorRGBA BodyColor = color_cast<ColorRGBA>(ColorHSLA(Colors.m_Body));
			const ColorRGBA FeetColor = color_cast<ColorRGBA>(ColorHSLA(Colors.m_Feet));
			m_aWaterHammerBaseRenderInfo[i] = aRenderInfo[i];
			aRenderInfo[i].m_CustomColoredSkin = true;
			aRenderInfo[i].m_ColorBody = BodyColor;
			aRenderInfo[i].m_ColorFeet = FeetColor;
			for(int Part : {protocol7::SKINPART_BODY, protocol7::SKINPART_FEET})
			{
				const ColorRGBA Target = Part == protocol7::SKINPART_BODY ? BodyColor : FeetColor;
				aRenderInfo[i].m_aSixup[g_Config.m_ClDummy].m_aUseCustomColors[Part] = true;
				aRenderInfo[i].m_aSixup[g_Config.m_ClDummy].m_aColors[Part] = Target;
			}
		}
		else
			Alpha = 0.0f;

		// 预判冻结 tee 染色：视角主人未冻结时，未被实际钩中的冻结目标立即亮。
		// 卡锤染色仍优先于预判，避免两个高亮颜色叠在一起。
		const bool HookPredictFrozenMarked = tclient_hook_tile::FreezeHighlightMarked(
			g_Config.m_TcHookTileHighlightFreeze != 0, i == HookPredictTargetId, i == HookHeldId,
			GameClient()->m_aClients[i].m_FreezeEnd != 0 || GameClient()->m_aClients[i].m_LiveFrozen, HookPredictViewFrozen);
		float &HookPredictAlpha = m_aHookPredictHighlightAlpha[i];
		HookPredictAlpha = tclient_hook_tile::FreezeHighlightAlpha(HookPredictFrozenMarked);
		if(Alpha <= 0.001f && HookPredictAlpha > 0.001f)
		{
			const ColorRGBA HookPredictBodyColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcHookTileHighlightFreezeBodyColor));
			const ColorRGBA HookPredictFeetColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcHookTileHighlightFreezeFeetColor));
			m_aHookPredictBaseRenderInfo[i] = aRenderInfo[i];
			aRenderInfo[i].m_CustomColoredSkin = true;
			aRenderInfo[i].m_ColorBody = HookPredictBodyColor;
			aRenderInfo[i].m_ColorFeet = HookPredictFeetColor;
			for(int HookPredictPart : {protocol7::SKINPART_BODY, protocol7::SKINPART_FEET})
			{
				const ColorRGBA HookPredictTarget = HookPredictPart == protocol7::SKINPART_BODY ? HookPredictBodyColor : HookPredictFeetColor;
				aRenderInfo[i].m_aSixup[g_Config.m_ClDummy].m_aUseCustomColors[HookPredictPart] = true;
				aRenderInfo[i].m_aSixup[g_Config.m_ClDummy].m_aColors[HookPredictPart] = HookPredictTarget;
			}
		}
		else if(HookPredictAlpha <= 0.001f)
			HookPredictAlpha = 0.0f;
	}

	// get screen edges to avoid rendering offscreen
	CScreenRect ScreenRect = Graphics()->GetScreen();
	// expand the edges to prevent popping in/out onscreen
	//
	// it is assumed that the tee, all its weapons, and emotes fit into a 200x200 box centered on the tee
	// this may need to be changed or calculated differently in the future
	constexpr float PlayerBorderBuffer = 100.0f;
	ScreenRect.Expand(PlayerBorderBuffer);

	// render everyone else's hook, then our own
	const int LocalClientId = GameClient()->m_Snap.m_LocalClientId;
	const int RenderLastId = (GameClient()->m_Snap.m_SpecInfo.m_SpectatorId != SPEC_FREEVIEW && GameClient()->m_Snap.m_SpecInfo.m_Active) ? GameClient()->m_Snap.m_SpecInfo.m_SpectatorId : LocalClientId;
	for(int ClientId = 0; ClientId < MAX_CLIENTS; ClientId++)
	{
		if(ClientId == LocalClientId || !IsPlayerInfoAvailable(ClientId))
		{
			continue;
		}
		RenderHook(ScreenRect, &GameClient()->m_aClients[ClientId].m_RenderPrev, apRenderCharacters[ClientId], &aRenderInfo[ClientId], ClientId);
	}
	if(LocalClientId != -1 && IsPlayerInfoAvailable(LocalClientId))
	{
		const CGameClient::CClientData *pLocalClientData = &GameClient()->m_aClients[LocalClientId];
		RenderHook(ScreenRect, &pLocalClientData->m_RenderPrev, apRenderCharacters[LocalClientId], &aRenderInfo[LocalClientId], LocalClientId);
	}

	// render spectating players
	for(const auto &Client : GameClient()->m_aClients)
	{
		if(!Client.m_SpecCharPresent)
		{
			continue;
		}

		const int ClientId = Client.ClientId();
		float Alpha = (GameClient()->IsOtherTeam(ClientId) || ClientId < 0) ? g_Config.m_ClShowOthersAlpha / 100.f : 1.f;
		if(ClientId == -2) // ghost
		{
			Alpha = g_Config.m_ClRaceGhostAlpha / 100.f;
		}
		if(ClientId >= 0 && GameClient()->m_FastPractice.Enabled() && !GameClient()->m_Snap.m_SpecInfo.m_Active && !GameClient()->m_FastPractice.IsPracticeParticipant(ClientId))
			Alpha = std::min(Alpha, 0.5f);
		if(!ScreenRect.Inside(Client.m_SpecChar))
			continue;
		RenderTools()->RenderTee(CAnimState::GetIdle(), &SpectatorTeeRenderInfo()->TeeRenderInfo(), EMOTE_BLINK, vec2(1, 0), Client.m_SpecChar, Alpha);
	}

	// render everyone else's tee, then either our own or the tee we are spectating.
	for(int ClientId = 0; ClientId < MAX_CLIENTS; ClientId++)
	{
		if(ClientId == RenderLastId || !IsPlayerInfoAvailable(ClientId))
		{
			continue;
		}

		RenderHookCollLine(ScreenRect, &GameClient()->m_aClients[ClientId].m_RenderPrev, &GameClient()->m_aClients[ClientId].m_RenderCur, ClientId);

		const bool Frozen = GameClient()->m_aClients[ClientId].m_FreezeEnd > 0;
		const bool HideGhost = (g_Config.m_TcHideFrozenGhosts && Frozen && !g_Config.m_TcSwapGhosts) ||
				       (g_Config.m_TcUnpredOthersInFreeze && Client()->m_IsLocalFrozen);
		if(g_Config.m_TcShowOthersGhosts && !HideGhost && !GameClient()->m_Snap.m_SpecInfo.m_Active && Client()->State() != IClient::STATE_DEMOPLAYBACK &&
			!(GameClient()->m_FastPractice.Active() && GameClient()->m_FastPractice.IsPracticeParticipant(ClientId)))
		{
			RenderPlayer(ScreenRect, &GameClient()->m_aClients[ClientId].m_RenderPrev, apRenderCharacters[ClientId], &aRenderInfo[ClientId], ClientId, 0.0f, true);
		}
		RenderPlayer(ScreenRect, &GameClient()->m_aClients[ClientId].m_RenderPrev, apRenderCharacters[ClientId], &aRenderInfo[ClientId], ClientId);
	}
	if(RenderLastId != -1 && IsPlayerInfoAvailable(RenderLastId))
	{
		const CGameClient::CClientData *pClientData = &GameClient()->m_aClients[RenderLastId];
		RenderHookCollLine(ScreenRect, &pClientData->m_RenderPrev, &pClientData->m_RenderCur, RenderLastId);
		RenderPlayer(ScreenRect, &pClientData->m_RenderPrev, apRenderCharacters[RenderLastId], &aRenderInfo[RenderLastId], RenderLastId);
	}
}

void CPlayers::CreateNinjaTeeRenderInfo()
{
	CTeeRenderInfo NinjaTeeRenderInfo;
	NinjaTeeRenderInfo.m_Size = 64.0f;
	CSkinDescriptor NinjaSkinDescriptor;
	NinjaSkinDescriptor.m_Flags |= CSkinDescriptor::FLAG_SIX;
	str_copy(NinjaSkinDescriptor.m_aSkinName, "x_ninja");
	m_pNinjaTeeRenderInfo = GameClient()->CreateManagedTeeRenderInfo(NinjaTeeRenderInfo, NinjaSkinDescriptor);
}

void CPlayers::CreateSpectatorTeeRenderInfo()
{
	CTeeRenderInfo SpectatorTeeRenderInfo;
	SpectatorTeeRenderInfo.m_Size = 64.0f;
	CSkinDescriptor SpectatorSkinDescriptor;
	SpectatorSkinDescriptor.m_Flags |= CSkinDescriptor::FLAG_SIX;
	str_copy(SpectatorSkinDescriptor.m_aSkinName, "x_spec");
	m_pSpectatorTeeRenderInfo = GameClient()->CreateManagedTeeRenderInfo(SpectatorTeeRenderInfo, SpectatorSkinDescriptor);
}

void CPlayers::OnInit()
{
	m_WeaponEmoteQuadContainerIndex = Graphics()->CreateQuadContainer(false);

	Graphics()->SetColor(1.f, 1.f, 1.f, 1.f);

	for(int i = 0; i < NUM_WEAPONS; ++i)
	{
		float ScaleX, ScaleY;
		Graphics()->GetSpriteScale(g_pData->m_Weapons.m_aId[i].m_pSpriteBody, ScaleX, ScaleY);
		Graphics()->QuadsSetSubset(0, 0, 1, 1);
		Graphics()->QuadContainerAddSprite(m_WeaponEmoteQuadContainerIndex, g_pData->m_Weapons.m_aId[i].m_VisualSize * ScaleX, g_pData->m_Weapons.m_aId[i].m_VisualSize * ScaleY);
		Graphics()->QuadsSetSubset(0, 1, 1, 0);
		Graphics()->QuadContainerAddSprite(m_WeaponEmoteQuadContainerIndex, g_pData->m_Weapons.m_aId[i].m_VisualSize * ScaleX, g_pData->m_Weapons.m_aId[i].m_VisualSize * ScaleY);
	}
	float ScaleX, ScaleY;

	// at the end the hand
	Graphics()->QuadsSetSubset(0, 0, 1, 1);
	Graphics()->QuadContainerAddSprite(m_WeaponEmoteQuadContainerIndex, 20.f);
	Graphics()->QuadsSetSubset(0, 0, 1, 1);
	Graphics()->QuadContainerAddSprite(m_WeaponEmoteQuadContainerIndex, 20.f);

	Graphics()->QuadsSetSubset(0, 0, 1, 1);
	Graphics()->QuadContainerAddSprite(m_WeaponEmoteQuadContainerIndex, -12.f, -8.f, 24.f, 16.f);
	Graphics()->QuadsSetSubset(0, 0, 1, 1);
	Graphics()->QuadContainerAddSprite(m_WeaponEmoteQuadContainerIndex, -12.f, -8.f, 24.f, 16.f);

	for(int i = 0; i < NUM_EMOTICONS; ++i)
	{
		Graphics()->QuadsSetSubset(0, 0, 1, 1);
		Graphics()->QuadContainerAddSprite(m_WeaponEmoteQuadContainerIndex, 64.f);
	}
	Graphics()->QuadContainerUpload(m_WeaponEmoteQuadContainerIndex);

	for(int i = 0; i < NUM_WEAPONS; ++i)
	{
		m_aWeaponSpriteMuzzleQuadContainerIndex[i] = Graphics()->CreateQuadContainer(false);
		for(int n = 0; n < g_pData->m_Weapons.m_aId[i].m_NumSpriteMuzzles; ++n)
		{
			if(g_pData->m_Weapons.m_aId[i].m_aSpriteMuzzles[n])
			{
				if(i == WEAPON_GUN || i == WEAPON_SHOTGUN)
				{
					// TODO: hardcoded for now to get the same particle size as before
					Graphics()->GetSpriteScaleImpl(96, 64, ScaleX, ScaleY);
				}
				else
				{
					Graphics()->GetSpriteScale(g_pData->m_Weapons.m_aId[i].m_aSpriteMuzzles[n], ScaleX, ScaleY);
				}
			}

			float SWidth = (g_pData->m_Weapons.m_aId[i].m_VisualSize * ScaleX) * (4.0f / 3.0f);
			float SHeight = g_pData->m_Weapons.m_aId[i].m_VisualSize * ScaleY;

			Graphics()->QuadsSetSubset(0, 0, 1, 1);
			if(WEAPON_NINJA == i)
				Graphics()->QuadContainerAddSprite(m_aWeaponSpriteMuzzleQuadContainerIndex[i], 160.f * ScaleX, 160.f * ScaleY);
			else
				Graphics()->QuadContainerAddSprite(m_aWeaponSpriteMuzzleQuadContainerIndex[i], SWidth, SHeight);

			Graphics()->QuadsSetSubset(0, 1, 1, 0);
			if(WEAPON_NINJA == i)
				Graphics()->QuadContainerAddSprite(m_aWeaponSpriteMuzzleQuadContainerIndex[i], 160.f * ScaleX, 160.f * ScaleY);
			else
				Graphics()->QuadContainerAddSprite(m_aWeaponSpriteMuzzleQuadContainerIndex[i], SWidth, SHeight);
		}
		Graphics()->QuadContainerUpload(m_aWeaponSpriteMuzzleQuadContainerIndex[i]);
	}

	Graphics()->QuadsSetSubset(0.f, 0.f, 1.f, 1.f);
	Graphics()->QuadsSetRotation(0.f);

	CreateNinjaTeeRenderInfo();
	CreateSpectatorTeeRenderInfo();
}
