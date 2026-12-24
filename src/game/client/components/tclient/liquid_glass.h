#ifndef GAME_CLIENT_COMPONENTS_TCLIENT_LIQUID_GLASS_H
#define GAME_CLIENT_COMPONENTS_TCLIENT_LIQUID_GLASS_H

#include <base/color.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>

#include <game/client/components/tclient/modern_ui.h>
#include <game/client/ui_rect.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <unordered_map>

namespace TClientLiquidGlass
{
	enum class ESurface
	{
		PANEL,
		PANEL_DEEP,
		DOCK,
		CARD,
		POPOVER,
	};

	inline bool IsActive(int Mode, int ClientState, bool EditorActive = false)
	{
		return Mode != 0 && !EditorActive && (ClientState == IClient::STATE_OFFLINE || ClientState == IClient::STATE_CONNECTING || ClientState == IClient::STATE_LOADING);
	}

	inline bool IsIngameActive(int Mode, int ClientState, bool EditorActive = false)
	{
		return Mode != 0 && !EditorActive && (ClientState == IClient::STATE_ONLINE || ClientState == IClient::STATE_DEMOPLAYBACK);
	}

	inline bool IsAnyActive(int Mode, int ClientState, bool EditorActive = false)
	{
		return IsActive(Mode, ClientState, EditorActive) || IsIngameActive(Mode, ClientState, EditorActive);
	}

	// 设计稿按 720 CSS px 高绘制，1 CSS px = 5/6 虚拟单位。
	// 1.18 倍让 1080p/720p 下既清晰大气，又保留四周天空白云的通透呼吸感；
	// 窄于 16:9 的窗口按逻辑宽高比同步收缩（规范 §1.2）。
	inline constexpr float DESIGN_SCALE = 1.18f;
	inline constexpr float BASE_ASPECT = 16.0f / 9.0f;
	inline constexpr float MIN_ASPECT_SCALE = 0.65f;

	inline constexpr float DesignPx(float CssPixels)
	{
		return CssPixels * (5.0f / 6.0f) * DESIGN_SCALE;
	}

	inline constexpr float AspectScale(float ScreenAspect)
	{
		if(!(ScreenAspect > 0.0f) || ScreenAspect >= BASE_ASPECT)
			return 1.0f;
		return std::clamp(ScreenAspect / BASE_ASPECT, MIN_ASPECT_SCALE, 1.0f);
	}

				struct SFrameRenderState
				{
					bool m_Active = false;
					bool m_ClipEnabled = false;
					bool m_HasMousePos = false;
					float m_AspectScale = 1.0f;
					const void *m_pRowFrameId = nullptr;
					vec2 m_MousePos{0.0f, 0.0f};
					CUIRect m_ClipRect{0.0f, 0.0f, 0.0f, 0.0f};
					bool m_BackdropInitialized = false;
					ColorRGBA m_TargetTop{0.20f, 0.24f, 0.32f, 1.0f};
					ColorRGBA m_TargetBottom{0.14f, 0.18f, 0.25f, 1.0f};
					ColorRGBA m_CurrentTop{0.20f, 0.24f, 0.32f, 1.0f};
					ColorRGBA m_CurrentBottom{0.14f, 0.18f, 0.25f, 1.0f};
					std::chrono::nanoseconds m_LastStepTime{0};
				};

		inline SFrameRenderState &FrameRenderState()
		{
			static SFrameRenderState s_State;
			return s_State;
		}

		inline void UpdateAdaptiveBackdrop(const ColorRGBA &TopAmbient, const ColorRGBA &BottomAmbient)
		{
			SFrameRenderState &State = FrameRenderState();
			State.m_TargetTop = ColorRGBA(std::clamp(TopAmbient.r, 0.0f, 1.0f), std::clamp(TopAmbient.g, 0.0f, 1.0f), std::clamp(TopAmbient.b, 0.0f, 1.0f), 1.0f);
			State.m_TargetBottom = ColorRGBA(std::clamp(BottomAmbient.r, 0.0f, 1.0f), std::clamp(BottomAmbient.g, 0.0f, 1.0f), std::clamp(BottomAmbient.b, 0.0f, 1.0f), 1.0f);
			if(!State.m_BackdropInitialized)
			{
				State.m_CurrentTop = State.m_TargetTop;
				State.m_CurrentBottom = State.m_TargetBottom;
				State.m_LastStepTime = time_get_nanoseconds();
				State.m_BackdropInitialized = true;
			}
		}

		inline void StepAdaptiveBackdrop()
		{
			SFrameRenderState &State = FrameRenderState();
			const auto Now = time_get_nanoseconds();
			if(!State.m_BackdropInitialized)
			{
				State.m_LastStepTime = Now;
				State.m_BackdropInitialized = true;
				return;
			}
			const double DtSec = std::clamp(std::chrono::duration<double>(Now - State.m_LastStepTime).count(), 0.0, 0.25);
			State.m_LastStepTime = Now;
			const float K = static_cast<float>(1.0 - std::exp(-DtSec * 8.5));
			State.m_CurrentTop = ColorRGBA(
				mix(State.m_CurrentTop.r, State.m_TargetTop.r, K),
				mix(State.m_CurrentTop.g, State.m_TargetTop.g, K),
				mix(State.m_CurrentTop.b, State.m_TargetTop.b, K),
				1.0f);
			State.m_CurrentBottom = ColorRGBA(
				mix(State.m_CurrentBottom.r, State.m_TargetBottom.r, K),
				mix(State.m_CurrentBottom.g, State.m_TargetBottom.g, K),
				mix(State.m_CurrentBottom.b, State.m_TargetBottom.b, K),
				1.0f);
		}

			// WCAG 2.1 相对亮度与对比度计算，用于保证高对比文字与自动文字反色。
			inline float SrgbChannelToLinear(float Channel)
			{
				const float C = std::clamp(Channel, 0.0f, 1.0f);
				return C <= 0.04045f ? (C / 12.92f) : std::pow((C + 0.055f) / 1.055f, 2.4f);
			}

			inline float RelativeLuminance(const ColorRGBA &Color)
			{
				return 0.2126f * SrgbChannelToLinear(Color.r) +
				       0.7152f * SrgbChannelToLinear(Color.g) +
				       0.0722f * SrgbChannelToLinear(Color.b);
			}

			inline float ContrastRatio(const ColorRGBA &A, const ColorRGBA &B)
			{
				const float LumA = RelativeLuminance(A);
				const float LumB = RelativeLuminance(B);
				const float Hi = std::max(LumA, LumB);
				const float Lo = std::min(LumA, LumB);
				return (Hi + 0.05f) / (Lo + 0.05f);
			}

			// 将采样到的真实地图/背景环境色合成为柔和护眼（明度钳制在 0.06~0.21）的高不透明自适应底色
			inline ColorRGBA SynthesizeChameleonGlass(const ColorRGBA &Ambient, float LightMin, float LightSpan, float Alpha)
			{
				const float R = std::clamp(Ambient.r, 0.0f, 1.0f);
				const float G = std::clamp(Ambient.g, 0.0f, 1.0f);
				const float B = std::clamp(Ambient.b, 0.0f, 1.0f);
				const float MaxC = std::max({R, G, B});
				const float MinC = std::min({R, G, B});
				const float Chroma = MaxC - MinC;
				const float Lum = 0.2126f * R + 0.7152f * G + 0.0722f * B;

				float Hue6 = 3.72f; // 中性背景默认微冷石板色相（约 223°）
				float Sat = 0.08f;
				if(Chroma >= 0.005f)
				{
					if(MaxC == R)
						Hue6 = std::fmod((G - B) / Chroma + 6.0f, 6.0f);
					else if(MaxC == G)
						Hue6 = (B - R) / Chroma + 2.0f;
					else
						Hue6 = (R - G) / Chroma + 4.0f;
					Sat = Chroma < 0.08f ? std::min(0.18f, Chroma * 1.6f + 0.04f) : std::min(0.36f, Chroma * 0.75f + 0.08f);
				}

				const float L = std::clamp(LightMin + LightSpan * std::pow(std::clamp(Lum, 0.0f, 1.0f), 0.82f), 0.06f, 0.21f);
				const float C = (1.0f - std::abs(2.0f * L - 1.0f)) * Sat;
				const float X = C * (1.0f - std::abs(std::fmod(Hue6, 2.0f) - 1.0f));
				const float M = L - C * 0.5f;
				float OutR = 0.0f, OutG = 0.0f, OutB = 0.0f;
				if(Hue6 < 1.0f) { OutR = C; OutG = X; }
				else if(Hue6 < 2.0f) { OutR = X; OutG = C; }
				else if(Hue6 < 3.0f) { OutG = C; OutB = X; }
				else if(Hue6 < 4.0f) { OutG = X; OutB = C; }
				else if(Hue6 < 5.0f) { OutR = X; OutB = C; }
				else { OutR = C; OutB = X; }
				return ColorRGBA(OutR + M, OutG + M, OutB + M, std::clamp(Alpha, 0.0f, 1.0f));
			}

				inline void SetFrameActive(bool Active)
				{
					SFrameRenderState &State = FrameRenderState();
					State.m_Active = Active;
					State.m_pRowFrameId = nullptr;
					if(!Active)
					{
						State.m_ClipEnabled = false;
						State.m_HasMousePos = false;
						State.m_AspectScale = 1.0f;
					}
				}

				inline void SetLastRowFrameId(const void *pId)
				{
					FrameRenderState().m_pRowFrameId = pId;
				}

				inline bool ConsumeRowFrameId(const void *pId)
				{
					SFrameRenderState &State = FrameRenderState();
					if(pId != nullptr && State.m_pRowFrameId == pId)
					{
						State.m_pRowFrameId = nullptr;
						return true;
					}
					return false;
				}

			inline void SetFrameMousePos(vec2 MousePos)
			{
				SFrameRenderState &State = FrameRenderState();
				State.m_MousePos = MousePos;
				State.m_HasMousePos = true;
			}

			inline bool IsFrameActive()
		{
			return FrameRenderState().m_Active;
		}

		class CFrameScope
		{
			bool m_PrevActive;

		public:
			explicit CFrameScope(bool Active) :
				m_PrevActive(IsFrameActive())
			{
				if(Active)
					FrameRenderState().m_Active = true;
			}
			~CFrameScope()
			{
				FrameRenderState().m_Active = m_PrevActive;
			}
		};

	inline void SetFrameAspect(float ScreenAspect, bool OutOfGameActive = true)
	{
		FrameRenderState().m_AspectScale = OutOfGameActive ? AspectScale(ScreenAspect) : 1.0f;
	}

	inline float CurrentAspectScale()
	{
		return FrameRenderState().m_AspectScale;
	}

	inline float Px(float CssPixels)
	{
		return DesignPx(CssPixels) * CurrentAspectScale();
	}

	// 规范 §4.1 缓动曲线（三次贝塞尔按 t 求 y）
	enum class ECurve
	{
		SPRING, // cubic-bezier(0.32, 1.32, 0.54, 1)
		SPRING_BOUNCY, // cubic-bezier(0.34, 1.48, 0.52, 1)
		SPRING_SMOOTH, // cubic-bezier(0.22, 1, 0.36, 1)
		EASE, // cubic-bezier(0.25, 0.1, 0.25, 1)
	};

	inline float SampleCubicBezier(float X1, float Y1, float X2, float Y2, float Progress)
	{
		const float T = std::clamp(Progress, 0.0f, 1.0f);
		if(T <= 0.0f || T >= 1.0f)
			return T;
		auto Bezier = [](float A, float B, float U) {
			const float Inv = 1.0f - U;
			return 3.0f * Inv * Inv * U * A + 3.0f * Inv * U * U * B + U * U * U;
		};
		auto BezierDeriv = [](float A, float B, float U) {
			const float Inv = 1.0f - U;
			return 3.0f * Inv * Inv * A + 6.0f * Inv * U * (B - A) + 3.0f * U * U * (1.0f - B);
		};
		float U = T;
		for(int Iter = 0; Iter < 6; ++Iter)
		{
			const float Err = Bezier(X1, X2, U) - T;
			if(std::fabs(Err) < 1e-4f)
				break;
			const float Deriv = BezierDeriv(X1, X2, U);
			if(std::fabs(Deriv) < 1e-5f)
				break;
			U = std::clamp(U - Err / Deriv, 0.0f, 1.0f);
		}
		return Bezier(Y1, Y2, U);
	}

	inline float EvaluateCurve(ECurve Curve, float Progress)
	{
		switch(Curve)
		{
		case ECurve::SPRING:
			return SampleCubicBezier(0.32f, 1.32f, 0.54f, 1.0f, Progress);
		case ECurve::SPRING_BOUNCY:
			return SampleCubicBezier(0.34f, 1.48f, 0.52f, 1.0f, Progress);
		case ECurve::SPRING_SMOOTH:
			return SampleCubicBezier(0.22f, 1.0f, 0.36f, 1.0f, Progress);
		case ECurve::EASE:
		default:
			return SampleCubicBezier(0.25f, 0.1f, 0.25f, 1.0f, Progress);
		}
	}

	struct SScalarSpring
	{
		float m_Start = 0.0f;
		float m_Current = 0.0f;
		float m_Target = 0.0f;
		std::chrono::nanoseconds m_StartTime{0};
		bool m_Initialized = false;

		float Sample(float Target, float DurationMs, ECurve Curve = ECurve::SPRING)
		{
			const std::chrono::nanoseconds Now = time_get_nanoseconds();
			if(!m_Initialized)
			{
				m_Initialized = true;
				m_Start = m_Current = m_Target = Target;
				m_StartTime = Now;
				return Target;
			}
			if(std::fabs(m_Target - Target) > 0.001f)
			{
				m_Start = m_Current;
				m_Target = Target;
				m_StartTime = Now;
			}
			const double ElapsedMs = std::chrono::duration<double, std::milli>(Now - m_StartTime).count();
			if(ElapsedMs >= DurationMs || DurationMs <= 0.0f)
			{
				m_Current = m_Target;
				return m_Current;
			}
			const float K = EvaluateCurve(Curve, static_cast<float>(ElapsedMs / DurationMs));
			m_Current = m_Start + (m_Target - m_Start) * K;
			return m_Current;
		}
	};

	struct SLensAnimator
	{
		CUIRect m_Start{};
		CUIRect m_Current{};
		CUIRect m_Target{};
		std::chrono::nanoseconds m_StartTime{0};
		int m_LastKey = -1;
		bool m_Initialized = false;

		CUIRect Sample(int ActiveKey, const CUIRect &TargetRect, bool *pStretching = nullptr)
		{
			const std::chrono::nanoseconds Now = time_get_nanoseconds();
			if(!m_Initialized || TargetRect.w <= 0.0f || TargetRect.h <= 0.0f)
			{
				m_Initialized = TargetRect.w > 0.0f && TargetRect.h > 0.0f;
				m_Start = m_Current = m_Target = TargetRect;
				m_LastKey = ActiveKey;
				m_StartTime = Now;
				if(pStretching)
					*pStretching = false;
				return TargetRect;
			}
			if(ActiveKey != m_LastKey ||
				std::fabs(m_Target.x - TargetRect.x) > 0.5f ||
				std::fabs(m_Target.y - TargetRect.y) > 0.5f ||
				std::fabs(m_Target.w - TargetRect.w) > 0.5f ||
				std::fabs(m_Target.h - TargetRect.h) > 0.5f)
			{
				if(ActiveKey != m_LastKey)
				{
					m_Start = m_Current;
					m_StartTime = Now;
					m_LastKey = ActiveKey;
				}
				else
				{
					// 窗口缩放或布局微调时保持平滑跟手，不从旧位置重放整段动画
					m_Start.x += TargetRect.x - m_Target.x;
					m_Start.y += TargetRect.y - m_Target.y;
					m_Start.w += TargetRect.w - m_Target.w;
					m_Start.h += TargetRect.h - m_Target.h;
					m_Current.x += TargetRect.x - m_Target.x;
					m_Current.y += TargetRect.y - m_Target.y;
					m_Current.w += TargetRect.w - m_Target.w;
					m_Current.h += TargetRect.h - m_Target.h;
				}
				m_Target = TargetRect;
			}

			const double ElapsedMs = std::chrono::duration<double, std::milli>(Now - m_StartTime).count();
			constexpr double DurMs = 360.0;
			if(ElapsedMs >= DurMs)
			{
				m_Current = m_Target;
				if(pStretching)
					*pStretching = false;
				return m_Current;
			}
			const float K = EvaluateCurve(ECurve::SPRING_BOUNCY, static_cast<float>(ElapsedMs / DurMs));
			m_Current.x = m_Start.x + (m_Target.x - m_Start.x) * K;
			m_Current.y = m_Start.y + (m_Target.y - m_Start.y) * K;
			m_Current.w = std::max(0.0f, m_Start.w + (m_Target.w - m_Start.w) * K);
			m_Current.h = std::max(0.0f, m_Start.h + (m_Target.h - m_Start.h) * K);
			if(pStretching)
				*pStretching = ElapsedMs < 240.0;
			return m_Current;
		}
	};

	inline float SamplePressScale(const void *pId, bool Active, bool Hot)
	{
		static std::unordered_map<const void *, SScalarSpring> s_PressSprings;
		SScalarSpring &Spring = s_PressSprings[pId];
		const float Target = Active ? 0.962f : 1.0f;
		if(!Spring.m_Initialized && !Active && !Hot)
			return 1.0f;
		return Spring.Sample(Target, Active ? 180.0f : 240.0f, ECurve::SPRING);
	}

	inline CUIRect ScaleRectCenter(const CUIRect &Rect, float Scale)
	{
		if(std::fabs(Scale - 1.0f) < 0.001f)
			return Rect;
		CUIRect Out;
		Out.w = Rect.w * Scale;
		Out.h = Rect.h * Scale;
		Out.x = Rect.x + (Rect.w - Out.w) * 0.5f;
		Out.y = Rect.y + (Rect.h - Out.h) * 0.5f;
		return Out;
	}

	inline ColorRGBA BlendColor(const ColorRGBA &From, const ColorRGBA &To, float Amount)
	{
		return ColorRGBA(mix(From.r, To.r, Amount), mix(From.g, To.g, Amount), mix(From.b, To.b, Amount), mix(From.a, To.a, Amount));
	}

		inline constexpr int CORNER_SEGMENTS = 24;
		using TRoundedOutline = std::array<vec2, 4 * (CORNER_SEGMENTS + 1)>;

		inline void SetClipRect(const CUIRect *pClipRect)
		{
			SFrameRenderState &State = FrameRenderState();
			if(pClipRect != nullptr)
			{
				State.m_ClipEnabled = true;
				State.m_ClipRect = *pClipRect;
			}
			else
			{
				State.m_ClipEnabled = false;
			}
		}

		inline bool IsRectClipped(const CUIRect &Rect, float Margin = 2.0f)
		{
			const SFrameRenderState &State = FrameRenderState();
			if(!State.m_ClipEnabled)
				return false;
			const CUIRect &C = State.m_ClipRect;
			return (Rect.x + Rect.w + Margin) < C.x ||
			       (Rect.x - Margin) > (C.x + C.w) ||
			       (Rect.y + Rect.h + Margin) < C.y ||
			       (Rect.y - Margin) > (C.y + C.h);
		}

		inline float OnePhysicalPixel(IGraphics *pGraphics)
		{
			const int ScreenW = pGraphics ? pGraphics->ScreenWidth() : 0;
			const int ScreenH = pGraphics ? pGraphics->ScreenHeight() : 0;
			if(ScreenW <= 0 || ScreenH <= 0)
				return Px(0.8f);
			const CScreenRect View = pGraphics->GetScreen();
			const float PxX = View.Width() > 0.0f ? (View.Width() / static_cast<float>(ScreenW)) : Px(0.8f);
			const float PxY = View.Height() > 0.0f ? (View.Height() / static_cast<float>(ScreenH)) : Px(0.8f);
			return std::max(PxX, PxY);
		}

		// iOS .continuous 超椭圆圆角：卡片/面板用平滑超椭圆（G2 连续），胶囊/圆形自然过渡到正圆。
		inline TRoundedOutline RoundedOutline(const CUIRect &Rect, int Corners, float Rounding)
		{
			const float MinHalf = std::max(0.0f, std::min(Rect.w, Rect.h) * 0.5f);
			const float Radius = std::clamp(Rounding, 0.0f, MinHalf);
			const float PillRatio = MinHalf > 0.0f ? (Radius / MinHalf) : 1.0f;
			const float CircleBlend = std::clamp((PillRatio - 0.72f) / 0.28f, 0.0f, 1.0f);
			const float Exponent = mix(0.64f, 1.0f, CircleBlend);
			static const auto s_aUnitCircle = [] {
				TRoundedOutline Directions;
				for(size_t Index = 0; Index < Directions.size(); ++Index)
				{
					const int Corner = Index / (CORNER_SEGMENTS + 1);
					const int Step = Index % (CORNER_SEGMENTS + 1);
					const float Angle = pi + (Corner + Step / static_cast<float>(CORNER_SEGMENTS)) * pi * 0.5f;
					Directions[Index] = vec2(std::cos(Angle), std::sin(Angle));
				}
				return Directions;
			}();
			static constexpr int aCorners[] = {IGraphics::CORNER_TL, IGraphics::CORNER_TR, IGraphics::CORNER_BR, IGraphics::CORNER_BL};
			TRoundedOutline Outline;
			for(size_t Index = 0; Index < Outline.size(); ++Index)
			{
				const int Corner = Index / (CORNER_SEGMENTS + 1);
				const float R = (Corners & aCorners[Corner]) != 0 ? Radius : 0.0f;
				const bool Right = Corner == 1 || Corner == 2;
				const bool Bottom = Corner >= 2;
				const vec2 Center(Rect.x + (Right ? Rect.w - R : R), Rect.y + (Bottom ? Rect.h - R : R));
				const vec2 Unit = s_aUnitCircle[Index];
				vec2 Dir = Unit;
				if(Exponent < 0.999f)
				{
					Dir.x = std::copysign(std::pow(std::abs(Unit.x), Exponent), Unit.x);
					Dir.y = std::copysign(std::pow(std::abs(Unit.y), Exponent), Unit.y);
				}
				Outline[Index] = Center + Dir * R;
			}
			return Outline;
		}

		inline ColorRGBA GradientColor(const CUIRect &Rect, vec2 Point, const ColorRGBA &TopLeft, const ColorRGBA &TopRight, const ColorRGBA &BottomLeft, const ColorRGBA &BottomRight)
		{
			const float X = Rect.w > 0.0f ? std::clamp((Point.x - Rect.x) / Rect.w, 0.0f, 1.0f) : 0.0f;
			const float Y = Rect.h > 0.0f ? std::clamp((Point.y - Rect.y) / Rect.h, 0.0f, 1.0f) : 0.0f;
			return BlendColor(BlendColor(TopLeft, TopRight, X), BlendColor(BottomLeft, BottomRight, X), Y);
		}

		// CFreeformItem(O0, O1, I0, I1) 按 (P0,P1,P3)+(P0,P3,P2) 画两个三角形，
		// 对应 SetColor4(TopLeft=P0, TopRight=P1, BottomLeft=P3, BottomRight=P2)。
		inline void DrawFreeformStrip(IGraphics *pGraphics, vec2 O0, vec2 O1, vec2 I0, vec2 I1, const ColorRGBA &CO0, const ColorRGBA &CO1, const ColorRGBA &CI0, const ColorRGBA &CI1)
		{
			pGraphics->SetColor4(CO0, CO1, CI1, CI0);
			const IGraphics::CFreeformItem Quad(O0, O1, I0, I1);
			pGraphics->QuadsDrawFreeform(&Quad, 1);
		}

			// 各顶点按整个矩形取色，并在外边缘增加 ~1.44 物理像素解析抗锯齿羽化带，
			// 覆盖 45° 斜率像素中心间距（√2 px），即使关闭 MSAA 圆角与圆形也丝滑无折线锯齿。
			inline void DrawRoundedGradient(IGraphics *pGraphics, const CUIRect &Rect, const ColorRGBA &TopLeft, const ColorRGBA &TopRight, const ColorRGBA &BottomLeft, const ColorRGBA &BottomRight, int Corners, float Rounding)
			{
				if(!pGraphics || Rect.w <= 0.0f || Rect.h <= 0.0f)
					return;
				if(TopLeft.a <= 0.001f && TopRight.a <= 0.001f && BottomLeft.a <= 0.001f && BottomRight.a <= 0.001f)
					return;
				if(IsRectClipped(Rect, Px(3.0f)))
					return;
				const float MinHalf = std::min(Rect.w, Rect.h) * 0.5f;
				const float R = std::clamp(Rounding, 0.0f, MinHalf);
				const float HalfAA = std::min(OnePhysicalPixel(pGraphics) * 0.72f, MinHalf * 0.48f);
				CUIRect CoreRect = Rect;
				CUIRect OuterRect = Rect;
				CoreRect.Margin(HalfAA, &CoreRect);
				OuterRect.Margin(-HalfAA, &OuterRect);
				const auto CoreOutline = RoundedOutline(CoreRect, Corners, std::max(0.0f, R - HalfAA));
				const auto OuterOutline = RoundedOutline(OuterRect, Corners, R + HalfAA);
				const vec2 Center = Rect.Center();
				const ColorRGBA CenterColor = GradientColor(Rect, Center, TopLeft, TopRight, BottomLeft, BottomRight);
				pGraphics->TextureClear();
				pGraphics->QuadsBegin();
				for(size_t Index = 0; Index < CoreOutline.size(); ++Index)
				{
					const size_t Next = (Index + 1) % CoreOutline.size();
					const vec2 A = CoreOutline[Index];
					const vec2 B = CoreOutline[Next];
					const ColorRGBA AColor = GradientColor(Rect, A, TopLeft, TopRight, BottomLeft, BottomRight);
					const ColorRGBA BColor = GradientColor(Rect, B, TopLeft, TopRight, BottomLeft, BottomRight);
					pGraphics->SetColor4(CenterColor, AColor, BColor, BColor);
					const IGraphics::CFreeformItem Triangle(Center, A, B, B);
					pGraphics->QuadsDrawFreeform(&Triangle, 1);
					DrawFreeformStrip(pGraphics, OuterOutline[Index], OuterOutline[Next], A, B,
						AColor.WithAlpha(0.0f), BColor.WithAlpha(0.0f), AColor, BColor);
				}
				pGraphics->QuadsEnd();
				pGraphics->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
			}

			// 跟随圆角轮廓的三带平滑细描边：外羽化带 + 实心核平顶 + 内羽化带，
			// 避免过窄三角形在 1080p 无 MSAA 下欠采样产生摩尔纹阶梯。
			inline void DrawRoundedBorder(IGraphics *pGraphics, const CUIRect &Rect, const ColorRGBA &TopBorder, const ColorRGBA &BottomBorder, int Corners, float Rounding, float BorderWidth)
			{
				if(!pGraphics || Rect.w <= 0.0f || Rect.h <= 0.0f || BorderWidth <= 0.0f)
					return;
				if(TopBorder.a <= 0.001f && BottomBorder.a <= 0.001f)
					return;
				if(IsRectClipped(Rect, Px(3.0f)))
					return;
				const float MinHalf = std::min(Rect.w, Rect.h) * 0.5f;
				const float R = std::clamp(Rounding, 0.0f, MinHalf);
				const float OnePx = OnePhysicalPixel(pGraphics);
				const float AA = std::min(OnePx * 1.10f, MinHalf * 0.35f);
				const float Core = std::min(std::max(BorderWidth - AA * 0.55f, OnePx * 0.35f), MinHalf * 0.35f);
				CUIRect OuterFadeRect = Rect;
				CUIRect OuterCoreRect = Rect;
				CUIRect InnerCoreRect = Rect;
				CUIRect InnerFadeRect = Rect;
				OuterFadeRect.Margin(-AA * 0.65f, &OuterFadeRect);
				OuterCoreRect.Margin(AA * 0.35f, &OuterCoreRect);
				const float InnerCoreInset = std::min(AA * 0.35f + Core, MinHalf * 0.78f);
				const float InnerFadeInset = std::min(InnerCoreInset + AA, MinHalf * 0.92f);
				InnerCoreRect.Margin(InnerCoreInset, &InnerCoreRect);
				InnerFadeRect.Margin(InnerFadeInset, &InnerFadeRect);
				const auto OuterFade = RoundedOutline(OuterFadeRect, Corners, R + AA * 0.65f);
				const auto OuterCore = RoundedOutline(OuterCoreRect, Corners, std::max(0.0f, R - AA * 0.35f));
				const auto InnerCore = RoundedOutline(InnerCoreRect, Corners, std::max(0.0f, R - InnerCoreInset));
				const auto InnerFade = RoundedOutline(InnerFadeRect, Corners, std::max(0.0f, R - InnerFadeInset));
				pGraphics->TextureClear();
				pGraphics->QuadsBegin();
				for(size_t Index = 0; Index < OuterCore.size(); ++Index)
				{
					const size_t Next = (Index + 1) % OuterCore.size();
					auto ColorAt = [&](vec2 Point) {
						return BlendColor(TopBorder, BottomBorder, std::clamp((Point.y - Rect.y) / Rect.h, 0.0f, 1.0f));
					};
					const ColorRGBA C0 = ColorAt(OuterCore[Index]);
					const ColorRGBA C1 = ColorAt(OuterCore[Next]);
					DrawFreeformStrip(pGraphics, OuterFade[Index], OuterFade[Next], OuterCore[Index], OuterCore[Next],
						C0.WithAlpha(0.0f), C1.WithAlpha(0.0f), C0, C1);
					DrawFreeformStrip(pGraphics, OuterCore[Index], OuterCore[Next], InnerCore[Index], InnerCore[Next],
						C0, C1, C0, C1);
					DrawFreeformStrip(pGraphics, InnerCore[Index], InnerCore[Next], InnerFade[Index], InnerFade[Next],
						C0, C1, C0.WithAlpha(0.0f), C1.WithAlpha(0.0f));
				}
				pGraphics->QuadsEnd();
				pGraphics->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
			}

			inline void DrawOutlinedPill(IGraphics *pGraphics, const CUIRect &Rect, const ColorRGBA &Fill, const ColorRGBA &Border, int Corners = IGraphics::CORNER_ALL, float Rounding = -1.0f, float BorderWidth = Px(1.0f))
			{
				if(Rect.w <= 0.0f || Rect.h <= 0.0f)
					return;
				const float R = Rounding >= 0.0f ? Rounding : std::min(Rect.w, Rect.h) * 0.5f;
				DrawRoundedGradient(pGraphics, Rect, Fill, Fill, Fill, Fill, Corners, R);
				if(Border.a > 0.001f)
					DrawRoundedBorder(pGraphics, Rect, Border, Border, Corners, R, BorderWidth);
			}

			// 随背景轻微染色的分段胶囊轨道：半透薄片 + 柔和细白边。
			inline void DrawSegPill(IGraphics *pGraphics, const CUIRect &Rect)
			{
				if(Rect.w <= 0.0f || Rect.h <= 0.0f)
					return;
				const float R = std::min(Rect.w, Rect.h) * 0.5f;
				const ColorRGBA &Amb = FrameRenderState().m_CurrentTop;
				const ColorRGBA Fill(
					mix(0.45f, Amb.r, 0.35f),
					mix(0.48f, Amb.g, 0.35f),
					mix(0.55f, Amb.b, 0.35f),
					0.20f);
				DrawRoundedGradient(pGraphics, Rect, Fill, Fill, Fill, Fill, IGraphics::CORNER_ALL, R);
				DrawRoundedBorder(pGraphics, Rect, ColorRGBA(1.0f, 1.0f, 1.0f, 0.14f), ColorRGBA(1.0f, 1.0f, 1.0f, 0.06f), IGraphics::CORNER_ALL, R, OnePhysicalPixel(pGraphics));
			}

			// 温润柔白半透明滑动镜片，不刺眼且选中态清晰。
			inline void DrawSegLens(IGraphics *pGraphics, const CUIRect &LensRect, bool Stretching = false)
			{
				const ColorRGBA Top(1.0f, 1.0f, 1.0f, Stretching ? 0.32f : 0.25f);
				const ColorRGBA Bottom(0.95f, 0.97f, 1.0f, Stretching ? 0.24f : 0.19f);
				DrawRoundedGradient(pGraphics, LensRect, Top, Top, Bottom, Bottom, IGraphics::CORNER_ALL, LensRect.h * 0.5f);
				DrawRoundedBorder(pGraphics, LensRect, ColorRGBA(1.0f, 1.0f, 1.0f, 0.36f), ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f), IGraphics::CORNER_ALL, LensRect.h * 0.5f, OnePhysicalPixel(pGraphics));
			}

				// iOS 分组卡片底板：微融背景环境色相的安静薄片（与悬浮功能层拉开层次，不叠第二层重玻璃）
				inline void DrawIosGroupCard(IGraphics *pGraphics, const CUIRect &Rect)
				{
					if(!pGraphics || Rect.w <= 0.0f || Rect.h <= 0.0f)
						return;
					const ColorRGBA &Amb = FrameRenderState().m_CurrentTop;
					const ColorRGBA Fill(
						mix(0.92f, Amb.r, 0.24f),
						mix(0.94f, Amb.g, 0.24f),
						mix(0.98f, Amb.b, 0.24f),
						0.075f);
					DrawRoundedGradient(pGraphics, Rect, Fill, Fill, Fill, Fill, IGraphics::CORNER_ALL, Px(18.0f));
					DrawRoundedBorder(pGraphics, Rect,
						ColorRGBA(1.0f, 1.0f, 1.0f, 0.105f),
						ColorRGBA(1.0f, 1.0f, 1.0f, 0.045f),
						IGraphics::CORNER_ALL, Px(18.0f), OnePhysicalPixel(pGraphics));
				}

				// 瞬态液态玻璃圆钮（开关/滑块）：平时纯白高对比，按下/拖动时切换为半透折光玻璃态。
				inline void DrawTransientGlassKnob(IGraphics *pGraphics, const CUIRect &Knob, bool Active, float RimWidth = Px(1.35f))
				{
					if(!pGraphics || Knob.w <= 0.0f || Knob.h <= 0.0f)
						return;
					const float R = std::min(Knob.w, Knob.h) * 0.5f;
					if(Active)
					{
						const ColorRGBA Top(1.0f, 1.0f, 1.0f, 0.40f);
						const ColorRGBA Bottom(0.92f, 0.96f, 1.0f, 0.24f);
						DrawRoundedGradient(pGraphics, Knob, Top, Top, Bottom, Bottom, IGraphics::CORNER_ALL, R);
						DrawRoundedBorder(pGraphics, Knob,
							ColorRGBA(1.0f, 1.0f, 1.0f, 0.94f),
							ColorRGBA(1.0f, 1.0f, 1.0f, 0.36f),
							IGraphics::CORNER_ALL, R, RimWidth);
					}
						else
						{
							DrawOutlinedPill(pGraphics, Knob, ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f), ColorRGBA(0.0f, 0.0f, 0.0f, 0.14f), IGraphics::CORNER_ALL, R, Px(0.8f));
						}
				}

				// 桌面端悬停动态折光高光：仅对当前鼠标悬停的单个胶囊/主按钮在顶缘绘制跟随鼠标 X 的柔和亮斑。
				inline void DrawHoverSpecular(IGraphics *pGraphics, const CUIRect &Rect, float Rounding, float Intensity = 1.0f)
				{
					const SFrameRenderState &State = FrameRenderState();
					if(!pGraphics || !State.m_HasMousePos || !Rect.Inside(State.m_MousePos))
						return;
					if(Rect.w <= Px(12.0f) || Rect.h <= Px(4.0f) || Intensity <= 0.01f)
						return;
					const float Margin = std::min(std::max(Rounding * 0.45f, Px(4.0f)), Rect.w * 0.45f);
					const float HalfSpan = std::clamp(Rect.w * 0.21f, Px(14.0f), Px(42.0f));
					const float Cx = std::clamp(State.m_MousePos.x, Rect.x + Margin, Rect.x + Rect.w - Margin);
					const float X0 = std::max(Rect.x + Margin * 0.5f, Cx - HalfSpan);
					const float X1 = std::min(Rect.x + Rect.w - Margin * 0.5f, Cx + HalfSpan);
					if(X1 - X0 <= 1.0f)
						return;
					const float Y = Rect.y + OnePhysicalPixel(pGraphics) * 0.5f;
					const float H = std::min(Px(2.2f), Rect.h * 0.35f);
					const ColorRGBA Peak(1.0f, 1.0f, 1.0f, std::clamp(0.32f * Intensity, 0.0f, 0.55f));
					const ColorRGBA Clear(1.0f, 1.0f, 1.0f, 0.0f);
					if(Cx > X0 + 0.5f)
						pGraphics->DrawRect4(X0, Y, Cx - X0, H, Clear, Peak, Clear, Clear, IGraphics::CORNER_NONE, 0.0f);
					if(X1 > Cx + 0.5f)
						pGraphics->DrawRect4(Cx, Y, X1 - Cx, H, Peak, Clear, Clear, Clear, IGraphics::CORNER_NONE, 0.0f);
				}

			inline void DrawIosRowBadge(const CUIRect &BadgeRect, const ColorRGBA &Color)
			{
				BadgeRect.Draw(Color, IGraphics::CORNER_ALL, Px(6.0f));
				if(BadgeRect.w > Px(10.0f))
				{
					CUIRect Sheen = {BadgeRect.x + Px(3.0f), BadgeRect.y + Px(0.5f), BadgeRect.w - Px(6.0f), Px(0.8f)};
					Sheen.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.35f), IGraphics::CORNER_NONE, 0.0f);
				}
			}

			inline void DrawIosRowSeparator(IGraphics *pGraphics, const CUIRect &RowRect)
			{
				const float Inset = Px(14.0f);
				if(RowRect.w <= 2.0f * Inset)
					return;
				pGraphics->DrawRect(RowRect.x + Inset, RowRect.y + RowRect.h - Px(0.6f), RowRect.w - 2.0f * Inset, Px(0.6f),
					ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f), IGraphics::CORNER_NONE, 0.0f);
			}

			// 主卡/面板宽度：给设计值，同时限制在当前虚拟屏宽的比例内，
			// 这样小窗口和超宽屏都不会把内容挤爆或拉成一整行。
			inline float PanelWidth(float DesignCssWidth, float ScreenWidth)
			{
				return std::min(Px(DesignCssWidth), std::max(0.0f, ScreenWidth * 0.68f));
			}

			enum class EAccentMode
			{
				ORIGINAL_CORAL,
				FOLLOW_INTERFACE_ACCENT,
			};

			inline EAccentMode AccentModeFromConfig(int ConfigMode)
			{
				return ConfigMode == 1 ? EAccentMode::ORIGINAL_CORAL : EAccentMode::FOLLOW_INTERFACE_ACCENT;
			}

				inline ColorRGBA Accent(EAccentMode Mode, float X = 0.0f, float Y = 0.0f)
				{
					if(Mode == EAccentMode::ORIGINAL_CORAL)
						return ColorRGBA(0.7294f, 0.2039f, 0.1490f, 1.0f); // #BA3426（对纯白 5.82:1）
					return TClientModernUi::Accent(X, Y);
				}

				inline ColorRGBA Accent(int ConfigMode, float X = 0.0f, float Y = 0.0f)
				{
					return Accent(AccentModeFromConfig(ConfigMode), X, Y);
				}

				inline ColorRGBA AccentSecondary(EAccentMode Mode)
				{
					if(Mode == EAccentMode::ORIGINAL_CORAL)
						return ColorRGBA(0.8196f, 0.2667f, 0.2078f, 1.0f); // #D14435（对纯白 4.58:1）
					return color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcUiAccent2));
				}

				// 依据强调色双端的最差对比度自动在纯白与深炭间择优，防止浅色自定义强调色上白字不可读。
				inline ColorRGBA TextColorOnAccent(const ColorRGBA &ColorA, const ColorRGBA &ColorB, float Alpha = 1.0f)
				{
					const ColorRGBA White(1.0f, 1.0f, 1.0f, 1.0f);
					const ColorRGBA DarkInk(0.0784f, 0.0824f, 0.0980f, 1.0f); // #141519
					const float WhiteMin = std::min(ContrastRatio(White, ColorA), ContrastRatio(White, ColorB));
					const float DarkMin = std::min(ContrastRatio(DarkInk, ColorA), ContrastRatio(DarkInk, ColorB));
					return (DarkMin > WhiteMin ? DarkInk : White).WithAlpha(Alpha);
				}

				inline ColorRGBA TextColorOnAccent(int ConfigMode, float Alpha = 1.0f)
				{
					const EAccentMode Theme = AccentModeFromConfig(ConfigMode);
					if(Theme == EAccentMode::ORIGINAL_CORAL)
						return TextColorOnAccent(AccentSecondary(Theme), Accent(Theme), Alpha);
					if(g_Config.m_TcUiAccentMode == 0)
					{
						const ColorRGBA First = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcUiAccent));
						return TextColorOnAccent(First, First, Alpha);
					}
					if(g_Config.m_TcUiAccentMode == 3)
					{
						const ColorRGBA Cur = TClientModernUi::Accent(0.0f, 0.0f);
						return TextColorOnAccent(Cur, Cur, Alpha);
					}
					return TextColorOnAccent(
						color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcUiAccent)),
						color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcUiAccent2)),
						Alpha);
				}

				// .pill-btn：随背景环境色微调的柔和薄片胶囊按钮。
				inline void DrawPillButton(IGraphics *pGraphics, const CUIRect &Rect, bool Hot, bool Checked, int ConfigMode, int Corners = IGraphics::CORNER_ALL, float Rounding = -1.0f)
				{
					if(Rect.w <= 0.0f || Rect.h <= 0.0f)
						return;
					const float R = Rounding >= 0.0f ? Rounding : std::min(Rect.w, Rect.h) * 0.5f;
					const ColorRGBA &Amb = FrameRenderState().m_CurrentTop;
					const ColorRGBA BasePill(mix(0.55f, Amb.r, 0.30f), mix(0.58f, Amb.g, 0.30f), mix(0.66f, Amb.b, 0.30f), 0.22f);
					const ColorRGBA Fill = Checked ? Accent(ConfigMode).WithAlpha(0.24f) : (Hot ? ColorRGBA(1.0f, 1.0f, 1.0f, 0.17f) : BasePill);
					DrawRoundedGradient(pGraphics, Rect, Fill, Fill, Fill, Fill, Corners, R);
					if(Checked)
						DrawRoundedBorder(pGraphics, Rect, Accent(ConfigMode).WithAlpha(0.65f), Accent(ConfigMode).WithAlpha(0.35f), Corners, R, OnePhysicalPixel(pGraphics));
					if(Hot)
						DrawHoverSpecular(pGraphics, Rect, R, Checked ? 0.85f : 1.0f);
				}

			struct SSurfaceColors
			{
				ColorRGBA m_Top;
				ColorRGBA m_Bottom;
			};

				// 自适应高不透明材质层级：提取地图轻度环境色相，高不透明实心托底避免无模糊时亮背景透脏。
				inline SSurfaceColors SurfaceColors(ESurface Surface, int Opacity)
				{
					const SFrameRenderState &State = FrameRenderState();
					const float AlphaShift = (std::clamp(Opacity, 0, 100) - 80) * 0.0012f;
					const ColorRGBA AvgAmb(
						(State.m_CurrentTop.r + State.m_CurrentBottom.r) * 0.5f,
						(State.m_CurrentTop.g + State.m_CurrentBottom.g) * 0.5f,
						(State.m_CurrentTop.b + State.m_CurrentBottom.b) * 0.5f,
						1.0f);
					SSurfaceColors Colors;
					switch(Surface)
					{
					case ESurface::PANEL:
						Colors = {
							SynthesizeChameleonGlass(State.m_CurrentTop, 0.115f, 0.085f, std::clamp(0.94f + AlphaShift, 0.88f, 0.98f)),
							SynthesizeChameleonGlass(State.m_CurrentBottom, 0.085f, 0.065f, std::clamp(0.96f + AlphaShift, 0.90f, 0.99f))};
						break;
					case ESurface::PANEL_DEEP:
						Colors = {
							SynthesizeChameleonGlass(State.m_CurrentTop, 0.085f, 0.065f, std::clamp(0.92f + AlphaShift, 0.86f, 0.97f)),
							SynthesizeChameleonGlass(State.m_CurrentBottom, 0.065f, 0.050f, std::clamp(0.95f + AlphaShift, 0.89f, 0.98f))};
						break;
					case ESurface::DOCK:
						Colors = {
							SynthesizeChameleonGlass(State.m_CurrentTop, 0.125f, 0.085f, std::clamp(0.93f + AlphaShift, 0.87f, 0.98f)),
							SynthesizeChameleonGlass(State.m_CurrentBottom, 0.095f, 0.065f, std::clamp(0.96f + AlphaShift, 0.90f, 0.99f))};
						break;
					case ESurface::CARD:
						Colors = {
							SynthesizeChameleonGlass(AvgAmb, 0.140f, 0.080f, std::clamp(0.91f + AlphaShift, 0.85f, 0.97f)),
							SynthesizeChameleonGlass(AvgAmb, 0.105f, 0.065f, std::clamp(0.94f + AlphaShift, 0.88f, 0.98f))};
						break;
					case ESurface::POPOVER:
					default:
						Colors = {
							SynthesizeChameleonGlass(AvgAmb, 0.130f, 0.075f, 0.96f),
							SynthesizeChameleonGlass(AvgAmb, 0.095f, 0.060f, 0.98f)};
						break;
					}
					// 按相对亮度保证顶亮底暗梯度在任意异构天空/地面色下恒成立，等幅抬升 RGB 避免只改蓝通道造成偏色。
					const float BottomLum = RelativeLuminance(Colors.m_Bottom);
					for(int Iter = 0; Iter < 8 && RelativeLuminance(Colors.m_Top) <= BottomLum + 0.002f; ++Iter)
					{
						Colors.m_Top.r = std::min(1.0f, Colors.m_Top.r + 0.015f);
						Colors.m_Top.g = std::min(1.0f, Colors.m_Top.g + 0.015f);
						Colors.m_Top.b = std::min(1.0f, Colors.m_Top.b + 0.015f);
					}
					return Colors;
				}

				// 叠加克制的 150° 左上斜向环境光折射光泽与上缘高光亮边（避免过强白雾冲淡正文对比度）。
				inline void DrawGlassSheenAndRim(IGraphics *pGraphics, const CUIRect &Rect, ESurface Surface, int Corners, float Rounding, float TopRimAlpha, float BottomRimAlpha)
				{
					const ColorRGBA &AmbTop = FrameRenderState().m_CurrentTop;
					if(Surface != ESurface::PANEL_DEEP)
					{
						const float SheenScale = Surface == ESurface::CARD ? 0.55f : 1.0f;
						DrawRoundedGradient(pGraphics, Rect,
							ColorRGBA(mix(1.0f, AmbTop.r, 0.30f), mix(1.0f, AmbTop.g, 0.30f), mix(1.0f, AmbTop.b, 0.30f), 0.045f * SheenScale),
							ColorRGBA(mix(0.92f, AmbTop.r, 0.35f), mix(0.95f, AmbTop.g, 0.35f), mix(1.0f, AmbTop.b, 0.35f), 0.016f * SheenScale),
							ColorRGBA(1.0f, 1.0f, 1.0f, 0.008f * SheenScale),
							ColorRGBA(0.0f, 0.0f, 0.0f, 0.055f * SheenScale),
							Corners, Rounding);
					}
				const float OnePx = OnePhysicalPixel(pGraphics);
				DrawRoundedBorder(pGraphics, Rect,
					ColorRGBA(1.0f, 1.0f, 1.0f, TopRimAlpha),
					ColorRGBA(1.0f, 1.0f, 1.0f, BottomRimAlpha),
					Corners, Rounding, OnePx);
					if((Surface == ESurface::DOCK || Surface == ESurface::POPOVER) && Rect.w > Px(8.0f) && Rect.h > Px(8.0f))
					{
						CUIRect InnerRect = Rect;
						InnerRect.Margin(OnePx, &InnerRect);
						DrawRoundedBorder(pGraphics, InnerRect,
							ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f),
							ColorRGBA(1.0f, 1.0f, 1.0f, 0.015f),
							Corners, std::max(0.0f, Rounding - OnePx), OnePx);
					}
			}

			inline void DrawSurface(IGraphics *pGraphics, const CUIRect &Rect, ESurface Surface, int Corners = IGraphics::CORNER_ALL, float Rounding = Px(15.0f))
			{
				if(Rect.w <= 0.0f || Rect.h <= 0.0f)
					return;
				const auto Colors = SurfaceColors(Surface, g_Config.m_TcUiBackgroundOpacity);
				if(Surface == ESurface::PANEL || Surface == ESurface::DOCK || Surface == ESurface::POPOVER)
				{
					CUIRect Shadow = Rect;
					Shadow.y += Px(3.0f);
					Shadow.Margin(-Px(2.5f), &Shadow);
					const ColorRGBA ShadowColor(0.0f, 0.0f, 0.0f, 0.18f);
					DrawRoundedGradient(pGraphics, Shadow, ShadowColor, ShadowColor, ShadowColor, ShadowColor, Corners, Rounding + Px(2.5f));
				}
				const ColorRGBA TopRight(
					mix(Colors.m_Top.r, Colors.m_Bottom.r, 0.28f),
					mix(Colors.m_Top.g, Colors.m_Bottom.g, 0.28f),
					mix(Colors.m_Top.b, Colors.m_Bottom.b, 0.28f),
					Colors.m_Top.a);
				const ColorRGBA BottomLeft(
					mix(Colors.m_Bottom.r, Colors.m_Top.r, 0.20f),
					mix(Colors.m_Bottom.g, Colors.m_Top.g, 0.20f),
					mix(Colors.m_Bottom.b, Colors.m_Top.b, 0.20f),
					Colors.m_Bottom.a);
				DrawRoundedGradient(pGraphics, Rect, Colors.m_Top, TopRight, BottomLeft, Colors.m_Bottom, Corners, Rounding);
				const float TopRim = Surface == ESurface::PANEL_DEEP ? 0.16f : (Surface == ESurface::DOCK ? 0.38f : 0.32f);
				const float BotRim = Surface == ESurface::PANEL_DEEP ? 0.06f : 0.09f;
				DrawGlassSheenAndRim(pGraphics, Rect, Surface, Corners, Rounding, TopRim, BotRim);
			}

						// 滚动边缘柔化渐隐（Scroll Edge Effect）：在可滚动视口顶部/底部按实际可滚距离平滑淡入对应面板色遮罩。
						inline void DrawScrollEdgeFade(IGraphics *pGraphics, const CUIRect &Rect, float TopStrength, float BottomStrength, float FadeHeight = Px(16.0f), float MaxAlpha = 0.45f, ESurface Surface = ESurface::PANEL)
					{
						if(!pGraphics || Rect.w <= 0.0f || Rect.h <= 0.0f || FadeHeight <= 0.5f)
							return;
						const float H = std::min(FadeHeight, Rect.h * 0.25f);
						if(H <= 0.5f)
							return;
						const auto Colors = SurfaceColors(Surface, g_Config.m_TcUiBackgroundOpacity);
					const float TopA = std::clamp(TopStrength, 0.0f, 1.0f) * MaxAlpha;
					if(TopA > 0.01f)
					{
						const ColorRGBA Solid(Colors.m_Top.r, Colors.m_Top.g, Colors.m_Top.b, TopA);
						const ColorRGBA Clear(Colors.m_Top.r, Colors.m_Top.g, Colors.m_Top.b, 0.0f);
						pGraphics->DrawRect4(Rect.x, Rect.y, Rect.w, H, Solid, Solid, Clear, Clear, IGraphics::CORNER_NONE, 0.0f);
					}
					const float BotA = std::clamp(BottomStrength, 0.0f, 1.0f) * MaxAlpha;
					if(BotA > 0.01f)
					{
						const ColorRGBA Clear(Colors.m_Bottom.r, Colors.m_Bottom.g, Colors.m_Bottom.b, 0.0f);
						const ColorRGBA Solid(Colors.m_Bottom.r, Colors.m_Bottom.g, Colors.m_Bottom.b, BotA);
						pGraphics->DrawRect4(Rect.x, Rect.y + Rect.h - H, Rect.w, H, Clear, Clear, Solid, Solid, IGraphics::CORNER_NONE, 0.0f);
					}
				}

				// 局内轻透 HUD 变色计算 + 极亮背景自动压暗护栏：背景相对亮度 > 0.55 时收紧明度并提高不透明度，守住白字 ≥ 4.5:1。
				inline SSurfaceColors HudGlassColors(const ColorRGBA &TopAmbient, const ColorRGBA &BottomAmbient)
				{
					const float BackdropLum = std::max(RelativeLuminance(TopAmbient), RelativeLuminance(BottomAmbient));
					const float BrightFactor = std::clamp((BackdropLum - 0.55f) / 0.45f, 0.0f, 1.0f);
					const ColorRGBA Top = SynthesizeChameleonGlass(TopAmbient, 0.15f - 0.045f * BrightFactor, 0.16f - 0.095f * BrightFactor, 0.76f + 0.10f * BrightFactor);
					const ColorRGBA Bottom = SynthesizeChameleonGlass(BottomAmbient, 0.11f - 0.035f * BrightFactor, 0.12f - 0.070f * BrightFactor, 0.82f + 0.08f * BrightFactor);
					return {Top, Bottom};
				}

				// 局内 HUD 自适应轻透胶囊：随地图/实体背景柔和变色，绝不刺眼。
				inline void DrawHudGlass(IGraphics *pGraphics, const CUIRect &Rect, int Corners = IGraphics::CORNER_ALL, float Rounding = Px(14.0f))
				{
					if(!pGraphics || Rect.w <= 0.0f || Rect.h <= 0.0f)
						return;
					CUIRect Shadow = Rect;
					Shadow.y += Px(1.8f);
					Shadow.Margin(-Px(1.2f), &Shadow);
					const ColorRGBA ShadowColor(0.0f, 0.0f, 0.0f, 0.18f);
					DrawRoundedGradient(pGraphics, Shadow, ShadowColor, ShadowColor, ShadowColor, ShadowColor, Corners, Rounding + Px(1.2f));

					const SFrameRenderState &State = FrameRenderState();
					const auto Colors = HudGlassColors(State.m_CurrentTop, State.m_CurrentBottom);
					DrawRoundedGradient(pGraphics, Rect, Colors.m_Top, Colors.m_Top, Colors.m_Bottom, Colors.m_Bottom, Corners, Rounding);
					DrawRoundedBorder(pGraphics, Rect,
						ColorRGBA(1.0f, 1.0f, 1.0f, 0.32f),
						ColorRGBA(1.0f, 1.0f, 1.0f, 0.09f),
						Corners, Rounding, OnePhysicalPixel(pGraphics));
				}

			// 局内悬浮面板/控制条（ESC 顶栏、记分板、局内设置抽屉、观战选择器、MOTD）：
			// 根据当前地图与实体背景自动调色，温润通透不刺眼。
			inline void DrawIngameSurface(IGraphics *pGraphics, const CUIRect &Rect, ESurface Surface, int Corners = IGraphics::CORNER_ALL, float Rounding = Px(20.0f))
			{
				if(!pGraphics || Rect.w <= 0.0f || Rect.h <= 0.0f)
					return;
				if(Surface == ESurface::CARD)
				{
					const ColorRGBA &Amb = FrameRenderState().m_CurrentTop;
					const ColorRGBA Top(mix(1.0f, Amb.r, 0.25f), mix(1.0f, Amb.g, 0.25f), mix(1.0f, Amb.b, 0.25f), 0.10f);
					const ColorRGBA Bottom(mix(1.0f, Amb.r, 0.25f), mix(1.0f, Amb.g, 0.25f), mix(1.0f, Amb.b, 0.25f), 0.065f);
					DrawRoundedGradient(pGraphics, Rect, Top, Top, Bottom, Bottom, Corners, Rounding);
					DrawRoundedBorder(pGraphics, Rect,
						ColorRGBA(1.0f, 1.0f, 1.0f, 0.18f),
						ColorRGBA(1.0f, 1.0f, 1.0f, 0.07f),
						Corners, Rounding, OnePhysicalPixel(pGraphics));
					return;
				}
				const auto Colors = SurfaceColors(Surface, g_Config.m_TcUiBackgroundOpacity);
				ColorRGBA Top = Colors.m_Top;
				ColorRGBA Bottom = Colors.m_Bottom;
				if(Surface == ESurface::PANEL_DEEP)
				{
					Top.a *= 0.78f;
					Bottom.a *= 0.80f;
				}
				if(Surface == ESurface::PANEL || Surface == ESurface::DOCK || Surface == ESurface::POPOVER)
				{
					CUIRect Shadow = Rect;
					Shadow.y += Px(3.0f);
					Shadow.Margin(-Px(2.5f), &Shadow);
					const ColorRGBA ShadowColor(0.0f, 0.0f, 0.0f, 0.20f);
					DrawRoundedGradient(pGraphics, Shadow, ShadowColor, ShadowColor, ShadowColor, ShadowColor, Corners, Rounding + Px(2.5f));
				}
				const ColorRGBA TopRight(
					mix(Top.r, Bottom.r, 0.28f),
					mix(Top.g, Bottom.g, 0.28f),
					mix(Top.b, Bottom.b, 0.28f),
					Top.a);
				const ColorRGBA BottomLeft(
					mix(Bottom.r, Top.r, 0.20f),
					mix(Bottom.g, Top.g, 0.20f),
					mix(Bottom.b, Top.b, 0.20f),
					Bottom.a);
				DrawRoundedGradient(pGraphics, Rect, Top, TopRight, BottomLeft, Bottom, Corners, Rounding);
				const float TopRim = Surface == ESurface::PANEL_DEEP ? 0.15f : (Surface == ESurface::DOCK ? 0.38f : 0.34f);
				const float BotRim = Surface == ESurface::PANEL_DEEP ? 0.06f : 0.09f;
				DrawGlassSheenAndRim(pGraphics, Rect, Surface, Corners, Rounding, TopRim, BotRim);
			}

				inline void DrawAccent(IGraphics *pGraphics, const CUIRect &Rect, int ConfigMode, int Corners = IGraphics::CORNER_ALL, float Rounding = Px(10.0f), bool HoverSpecular = true)
				{
					if(Rect.w <= 0.0f || Rect.h <= 0.0f)
						return;
					const EAccentMode Theme = AccentModeFromConfig(ConfigMode);
					// 135° 对角渐变：左上第二强调色 → 右下主强调色，原稿 .cta-primary 无白边。
					const ColorRGBA TopLeft = Theme == EAccentMode::ORIGINAL_CORAL ? AccentSecondary(Theme) : Accent(Theme, Rect.x, Rect.y);
					const ColorRGBA BottomRight = Theme == EAccentMode::ORIGINAL_CORAL ? Accent(Theme) : Accent(Theme, Rect.x + Rect.w, Rect.y + Rect.h);
					const ColorRGBA Middle(
						(TopLeft.r + BottomRight.r) / 2.0f,
						(TopLeft.g + BottomRight.g) / 2.0f,
						(TopLeft.b + BottomRight.b) / 2.0f, 1.0f);
					DrawRoundedGradient(pGraphics, Rect, TopLeft.WithAlpha(1.0f), Middle, Middle, BottomRight.WithAlpha(1.0f), Corners, Rounding);
					if(HoverSpecular)
						DrawHoverSpecular(pGraphics, Rect, Rounding, 0.85f);
				}

			// 局内圆盘轮盘（表情轮盘 / 绑定轮盘 / 标记轮盘）：复用抗锯齿圆角渐变与自适应变色基底。
			inline void DrawWheelDisc(IGraphics *pGraphics, vec2 Center, float Radius, float AlphaScale, float InnerHubRadius = 0.0f)
			{
				if(!pGraphics || Radius <= 1.0f || AlphaScale <= 0.001f)
					return;
				const float A = std::clamp(AlphaScale, 0.0f, 1.0f);
				const CUIRect Disc{Center.x - Radius, Center.y - Radius, Radius * 2.0f, Radius * 2.0f};
				CUIRect Shadow = Disc;
				Shadow.y += Px(2.5f);
				Shadow.Margin(-Px(2.0f), &Shadow);
				const ColorRGBA ShadowCol(0.0f, 0.0f, 0.0f, 0.20f * A);
				DrawRoundedGradient(pGraphics, Shadow, ShadowCol, ShadowCol, ShadowCol, ShadowCol, IGraphics::CORNER_ALL, Shadow.h * 0.5f);

				const SFrameRenderState &State = FrameRenderState();
				const ColorRGBA Top = SynthesizeChameleonGlass(State.m_CurrentTop, 0.17f, 0.17f, 0.78f * A);
				const ColorRGBA Bottom = SynthesizeChameleonGlass(State.m_CurrentBottom, 0.12f, 0.13f, 0.84f * A);
				const ColorRGBA Mid(mix(Top.r, Bottom.r, 0.5f), mix(Top.g, Bottom.g, 0.5f), mix(Top.b, Bottom.b, 0.5f), mix(Top.a, Bottom.a, 0.5f));
				DrawRoundedGradient(pGraphics, Disc, Top, Mid, Mid, Bottom, IGraphics::CORNER_ALL, Radius);
				DrawGlassSheenAndRim(pGraphics, Disc, ESurface::DOCK, IGraphics::CORNER_ALL, Radius, 0.34f * A, 0.10f * A);

				if(InnerHubRadius > 2.0f)
				{
					const CUIRect Hub{Center.x - InnerHubRadius, Center.y - InnerHubRadius, InnerHubRadius * 2.0f, InnerHubRadius * 2.0f};
					const ColorRGBA HubFill(1.0f, 1.0f, 1.0f, 0.085f * A);
					DrawRoundedGradient(pGraphics, Hub, HubFill, HubFill, HubFill, HubFill, IGraphics::CORNER_ALL, InnerHubRadius);
					DrawRoundedBorder(pGraphics, Hub, ColorRGBA(1.0f, 1.0f, 1.0f, 0.22f * A), ColorRGBA(1.0f, 1.0f, 1.0f, 0.08f * A), IGraphics::CORNER_ALL, InnerHubRadius, OnePhysicalPixel(pGraphics));
				}
			}
}

#endif
