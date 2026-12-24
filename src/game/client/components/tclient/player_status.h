/* TClient: 玩家状态标记——设置菜单齿轮与叠 Tee 向下提示。 */
#ifndef GAME_CLIENT_COMPONENTS_TCLIENT_PLAYER_STATUS_H
#define GAME_CLIENT_COMPONENTS_TCLIENT_PLAYER_STATUS_H

#include <engine/graphics.h>

#include <game/client/component.h>
#include <game/client/components/tclient/stack_tee_hint.h>

#include <vector>

class CPlayerStatus : public CComponent
{
public:
	int Sizeof() const override { return sizeof(*this); }
	void OnRender() override;
	void OnShutdown() override;

	// 该玩家是否打开了设置菜单（读服务器广播的 PLAYERFLAG_IN_MENU）
	bool SettingsOpen(int ClientId) const;
	// 收集当前本地玩家下方 X 轴 ±1 格以内可叠的冻结 Tee（按是否正对齐、水平距离、垂直距离排序）
	bool CollectStackTeeTargets(std::vector<tclient_stack_tee::SStackTeeTarget> &vOutTargets, bool &HasAlignedTarget) const;

private:
	IGraphics::CTextureHandle m_DarkBadgeTexture;
	IGraphics::CTextureHandle m_GreenBadgeTexture;
	IGraphics::CTextureHandle m_GearGlyphTexture;
	IGraphics::CTextureHandle m_StackGlyphTexture;

	void EnsureBadgeTextures();
	void RenderGears();
	void RenderBlacklistSkulls();
	void RenderStackTeeHint();
};

#endif
