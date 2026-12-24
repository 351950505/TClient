#!/usr/bin/env python3
"""隔离执行实际实体瓦片、RenderTelemap 与 QuadsDrawTLImpl；不启动客户端，不替代 GPU 实机验收。"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BENCHMARK_BASELINE = "511769f17b3558fb85e0c08a6b4b6bc130be836a"
sys.path.insert(0, str(ROOT / "tclient_scripts"))
from test_low_risk_render import extract
from verify_tclient import read_cache, run_command


def fixture(render_source=None, graphics_source=None, baseline_source=None, layer_source=None):
    if render_source is None:
        render_source = (ROOT / "src/game/map/render_map.cpp").read_text(encoding="utf-8")
    if graphics_source is None:
        graphics_source = (ROOT / "src/engine/client/graphics_threaded.h").read_text(encoding="utf-8")
    if layer_source is None:
        layer_source = (ROOT / "src/game/map/render_layer.cpp").read_text(encoding="utf-8")
    tile_method = extract(render_source, "void CRenderMap::RenderTilemap(")
    tele_method = extract(render_source, "void CRenderMap::RenderTelemap(")
    freeze_cache_ensure_method = extract(layer_source, "void CRenderLayerEntityBase::EnsureFreezeCutoutCache(")
    freeze_cache_render_method = extract(layer_source, "void CRenderLayerEntityBase::RenderTilemapWithFreezeCutoutCached(")
    tele_cache_ensure_method = extract(layer_source, "void CRenderLayerEntityTele::EnsureTeleCutoutCache(")
    tele_cache_render_method = extract(layer_source, "void CRenderLayerEntityTele::RenderTelemapWithCutoutCached(")
    quad_method = extract(graphics_source, "void QuadsDrawTLImpl(")
    header = (ROOT / "src/game/map/render_map.h").read_text(encoding="utf-8")
    flags = re.search(r"enum\s*\{\s*LAYERRENDERFLAG_OPAQUE[\s\S]*?\};", header).group(0)
    tile_declaration = tile_method[:tile_method.index("\n{")].replace("CRenderMap::", "") + ";"
    tele_declaration = tele_method[:tele_method.index("\n{")].replace("CRenderMap::", "") + ";"
    quad_method = "template<typename TName, typename TFlush, typename TPostProcess>\n" + quad_method
    pre_fast_method = ""
    benchmark_code = ""
    benchmark_switch = ""
    if baseline_source is not None:
        pre_fast_method = extract(baseline_source, "void QuadsDrawTLImpl(")
        pre_fast_method = pre_fast_method.replace("void QuadsDrawTLImpl(", "void QuadsDrawTLImplBeforeFastPath(", 1)
        if "TName *pVertices" not in pre_fast_method:
            raise RuntimeError("could not adapt pre-fast-path production quad method")
        pre_fast_method = "template<typename TName, typename TFlush, typename TPostProcess>\n" + pre_fast_method
        benchmark_code = r'''
static double Median(std::vector<double> Values)
{
    std::sort(Values.begin(), Values.end());
    return Values[Values.size() / 2];
}

static double s_BenchmarkChecksum = 0;
static double BenchQuadWriter(bool UseCurrent)
{
    constexpr int NUM_CALLS = 500000;
    CGraphicsBatchFixture<CCommandBuffer::SVertex> Renderer;
    Renderer.m_Collect = false;
    IGraphics::CQuadItem Quad(0, 3, 7, 11);
    int Completed = 0;
    double ElapsedNs = 0;
    while(Completed < NUM_CALLS)
    {
        const int BatchCalls = std::min(CCommandBuffer::MAX_VERTICES / 4 - 1, NUM_CALLS - Completed);
        const auto Start = std::chrono::steady_clock::now();
        for(int i = 0; i < BatchCalls; ++i)
        {
            Quad.m_X = (float)((Completed + i) & 255);
            if(UseCurrent)
                Renderer.DrawCurrent(&Quad, 1, false, false, false);
            else
                Renderer.QuadsDrawTLImplBeforeFastPath(Renderer.m_aVertices.data(), &Quad, 1,
                    [&Renderer] { Renderer.FlushVertices(); }, [](CCommandBuffer::SVertex *, int) {});
        }
        const auto End = std::chrono::steady_clock::now();
        ElapsedNs += std::chrono::duration<double, std::nano>(End - Start).count();
        Renderer.FlushVertices();
        Completed += BatchCalls;
    }
    s_BenchmarkChecksum += Renderer.m_Checksum;
    return ElapsedNs / NUM_CALLS;
}

static int RunBenchmark()
{
    std::vector<double> Legacy, Current;
    for(int Sample = 0; Sample < 7; ++Sample)
    {
        if(Sample & 1)
        {
            Current.push_back(BenchQuadWriter(true));
            Legacy.push_back(BenchQuadWriter(false));
        }
        else
        {
            Legacy.push_back(BenchQuadWriter(false));
            Current.push_back(BenchQuadWriter(true));
        }
    }
    const double LegacyNs = Median(Legacy);
    const double CurrentNs = Median(Current);
    std::printf("bench_calls=500000 samples=7 pre_fast_path_ns_per_call=%.2f current_ns_per_call=%.2f ratio=%.3f checksum=%.2f\n",
        LegacyNs, CurrentNs, CurrentNs / LegacyNs, s_BenchmarkChecksum);
    return 0;
}
'''
        benchmark_switch = '    if(argc == 2 && std::strcmp(argv[1], "--benchmark") == 0)\n        return RunBenchmark();\n'
    return r'''
#include <engine/client/graphics_threaded_vertex_buffer.h>
#include <game/map/freeze_outline_geometry.h>
#include <game/mapitems.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <unordered_map>
#include <vector>

@FLAGS@

struct CScreenRect
{
    vec2 m_TopLeft{0, 0};
    vec2 m_BottomRight{96, 96};
    float Width() const { return m_BottomRight.x - m_TopLeft.x; }
};

// 仅替换 GPU 接口；瓦片遍历、裁切分支与矩形坐标均来自生产函数。
struct IGraphics
{
    struct CQuadItem
    {
        float m_X, m_Y, m_Width, m_Height;
        CQuadItem(float X, float Y, float Width, float Height) :
            m_X(X), m_Y(Y), m_Width(Width), m_Height(Height) {}
    };
    struct SRecordedQuad
    {
        CQuadItem m_Quad;
        std::array<float, 8> m_aUv{};
        int m_TextureIndex = -1;
    };
    bool m_TextureArrays = false;
    int m_ArrayDraws = 0, m_AtlasDraws = 0;
    int m_ArrayCalls = 0, m_AtlasCalls = 0;
    std::array<float, 8> m_aCurrentUv{};
    int m_CurrentTextureIndex = -1;
    std::vector<SRecordedQuad> m_vQuads;
    CScreenRect GetScreen() const { return {}; }
    int ScreenWidth() const { return 96; }
    bool HasTextureArraysSupport() const { return m_TextureArrays; }
    void QuadsTex3DBegin() {}
    void QuadsBegin() {}
    void QuadsTex3DEnd() {}
    void QuadsEnd() {}
    void SetColor(ColorRGBA) {}
    void MapScreen(CScreenRect) {}
    template<typename... T> void QuadsSetSubsetFree(T... Values)
    {
        static_assert(sizeof...(Values) == 8 || sizeof...(Values) == 9);
        const std::array<double, sizeof...(Values)> aValues{static_cast<double>(Values)...};
        for(size_t i = 0; i < m_aCurrentUv.size(); ++i)
            m_aCurrentUv[i] = static_cast<float>(aValues[i]);
        m_CurrentTextureIndex = sizeof...(Values) == 9 ? static_cast<int>(aValues[8]) : -1;
    }
    void Record(const CQuadItem *pQuads, int Num)
    {
        for(int i = 0; i < Num; ++i)
            m_vQuads.push_back({pQuads[i], m_aCurrentUv, m_CurrentTextureIndex});
    }
    void QuadsTex3DDrawTL(const CQuadItem *pQuads, int Num)
    {
        ++m_ArrayCalls;
        m_ArrayDraws += Num;
        Record(pQuads, Num);
    }
    void QuadsDrawTL(const CQuadItem *pQuads, int Num)
    {
        ++m_AtlasCalls;
        m_AtlasDraws += Num;
        Record(pQuads, Num);
    }
    bool Covered(float X, float Y) const
    {
        for(const auto &Quad : m_vQuads)
            if(X >= Quad.m_Quad.m_X && X < Quad.m_Quad.m_X + Quad.m_Quad.m_Width &&
                Y >= Quad.m_Quad.m_Y && Y < Quad.m_Quad.m_Y + Quad.m_Quad.m_Height)
                return true;
        return false;
    }
};

struct CRenderMap
{
    IGraphics m_Graphics;
    IGraphics *Graphics() { return &m_Graphics; }
    @TILE_DECLARATION@
    @TELE_DECLARATION@
};

@TILE_METHOD@
@TELE_METHOD@

struct CRenderLayerParams
{
    int m_FreezeOutlineWidth = 0;
    int m_TeleOutlineWidth = 0;
    CFreezeOutlineMapView m_FreezeOutlineMap;
};

struct CRenderLayerEntityBase
{
    struct SFreezeCutoutQuad
    {
        int m_TileX;
        int m_TileY;
        IGraphics::CQuadItem m_Quad;
    };
    struct SFreezeCutoutBucket
    {
        unsigned char m_Index = 0;
        unsigned char m_Flags = 0;
        unsigned char m_SubX = 0;
        unsigned char m_SubY = 0;
        unsigned char m_SubW = 32;
        unsigned char m_SubH = 32;
        int m_MinX = 0;
        int m_MaxX = -1;
        int m_MinY = 0;
        int m_MaxY = -1;
        std::vector<SFreezeCutoutQuad> m_vQuads;
    };

    IGraphics m_Graphics;
    IGraphics *Graphics() { return &m_Graphics; }
    CMapItemLayerTilemap m_LayerTilemap{};
    CMapItemLayerTilemap *m_pLayerTilemap = &m_LayerTilemap;
    CTile *m_pTiles = nullptr;
    bool m_FreezeCutoutCacheValid = false;
    bool m_FreezeCutoutHasCutoutTiles = false;
    const int *m_pFreezeCutoutCacheMap = nullptr;
    int m_FreezeCutoutCacheMapWidth = 0;
    int m_FreezeCutoutCacheMapHeight = 0;
    int m_FreezeCutoutCacheWidth = 0;
    std::vector<SFreezeCutoutBucket> m_vFreezeCutoutBuckets;
    std::vector<IGraphics::CQuadItem> m_vFreezeCutoutScratch;
    void EnsureFreezeCutoutCache(const CRenderLayerParams &Params);
    void RenderTilemapWithFreezeCutoutCached(const ColorRGBA &Color, const CRenderLayerParams &Params);
};

@FREEZE_CACHE_ENSURE_METHOD@
@FREEZE_CACHE_RENDER_METHOD@

struct CRenderLayerEntityTele
{
    struct STeleCutoutQuad
    {
        int m_TileX;
        int m_TileY;
        IGraphics::CQuadItem m_Quad;
    };
    struct STeleCutoutBucket
    {
        unsigned char m_Index = 0;
        unsigned char m_SubX = 0;
        unsigned char m_SubY = 0;
        unsigned char m_SubW = 32;
        unsigned char m_SubH = 32;
        int m_MinX = 0;
        int m_MaxX = -1;
        int m_MinY = 0;
        int m_MaxY = -1;
        std::vector<STeleCutoutQuad> m_vQuads;
    };

    IGraphics m_Graphics;
    IGraphics *Graphics() { return &m_Graphics; }
    CMapItemLayerTilemap m_LayerTilemap{};
    CMapItemLayerTilemap *m_pLayerTilemap = &m_LayerTilemap;
    CTeleTile *m_pTeleTiles = nullptr;
    bool m_TeleCutoutCacheValid = false;
    bool m_TeleCutoutHasCutoutTiles = false;
    const int *m_pTeleCutoutCacheMap = nullptr;
    int m_TeleCutoutCacheMapWidth = 0;
    int m_TeleCutoutCacheMapHeight = 0;
    int m_TeleCutoutCacheWidth = 0;
    std::vector<STeleCutoutBucket> m_vTeleCutoutBuckets;
    std::vector<IGraphics::CQuadItem> m_vTeleCutoutScratch;
    void EnsureTeleCutoutCache(const CRenderLayerParams &Params);
    void RenderTelemapWithCutoutCached(const ColorRGBA &Color, const CRenderLayerParams &Params);
};

@TELE_CACHE_ENSURE_METHOD@
@TELE_CACHE_RENDER_METHOD@

struct CCommandBuffer
{
    static constexpr int MAX_VERTICES = 32 * 1024;
    struct SPoint { float x = 0, y = 0; bool operator==(const SPoint &) const = default; };
    using STexCoord = SPoint;
    struct STexCoord3D
    {
        float u = 0, v = 0, w = 0;
        STexCoord3D &operator=(const STexCoord &Other) { u = Other.x; v = Other.y; return *this; }
        bool operator==(const STexCoord3D &) const = default;
    };
    struct SColor
    {
        unsigned char r = 0, g = 0, b = 0, a = 0;
        bool operator==(const SColor &) const = default;
    };
    struct SVertex
    {
        SPoint m_Pos;
        STexCoord m_Tex;
        SColor m_Color;
        bool operator==(const SVertex &) const = default;
    };
    struct SVertexTex3DStream
    {
        SPoint m_Pos;
        SColor m_Color;
        STexCoord3D m_Tex;
        bool operator==(const SVertexTex3DStream &) const = default;
    };
};

struct SGraphicsConfig { bool m_GfxQuadAsTriangle = false; };
static SGraphicsConfig g_Config;
#define dbg_assert(Condition, ...) assert(Condition)

template<typename TVertex>
class CGraphicsBatchFixture
{
public:
    enum class EDrawing { QUADS };
    using CQuadItem = IGraphics::CQuadItem;
    int m_NumVertices = 0;
    int m_Rotation = 0;
    bool m_GLUseTrianglesAsQuad = false;
    EDrawing m_Drawing = EDrawing::QUADS;
    std::vector<TVertex> m_aVertices = std::vector<TVertex>(CCommandBuffer::MAX_VERTICES);
    std::array<CCommandBuffer::STexCoord, 4> m_aTexture{{{0.1f, 0.2f}, {0.3f, 0.4f}, {0.5f, 0.6f}, {0.7f, 0.8f}}};
    std::array<CCommandBuffer::SColor, 4> m_aColor{{{11, 21, 31, 41}, {12, 22, 32, 42}, {13, 23, 33, 43}, {14, 24, 34, 44}}};
    std::vector<TVertex> m_vRendered;
    TVertex *m_pFlushBase = nullptr;
    int m_LastWrittenIndex = 0;
    bool m_Collect = true;
    int m_FlushCount = 0;
    double m_Checksum = 0;

    void Rotate(CCommandBuffer::SPoint, TVertex *, int) {}
    double ConsumeVertices(const TVertex *pVertices, int NumVertices) const
    {
        double Checksum = 0;
        for(int i = 0; i < NumVertices; ++i)
        {
            Checksum += pVertices[i].m_Pos.x + pVertices[i].m_Pos.y;
            if constexpr (std::is_same_v<TVertex, CCommandBuffer::SVertex>)
                Checksum += pVertices[i].m_Tex.x + pVertices[i].m_Tex.y;
            else
                Checksum += pVertices[i].m_Tex.u + pVertices[i].m_Tex.v + pVertices[i].m_Tex.w;
            Checksum += pVertices[i].m_Color.r + pVertices[i].m_Color.g + pVertices[i].m_Color.b + pVertices[i].m_Color.a;
        }
        return Checksum;
    }
    void FlushVertices()
    {
        if(m_pFlushBase)
        {
            if(m_Collect)
                m_vRendered.insert(m_vRendered.end(), m_pFlushBase, m_pFlushBase + m_NumVertices);
            else
                m_Checksum += ConsumeVertices(m_pFlushBase, m_NumVertices);
        }
        m_NumVertices = 0;
        ++m_FlushCount;
    }
    void AddVertices(int Count, TVertex *pVertices)
    {
        m_pFlushBase = pVertices;
        m_LastWrittenIndex = m_NumVertices + Count - 1;
        m_NumVertices += Count;
        if(m_NumVertices >= CCommandBuffer::MAX_VERTICES)
            FlushVertices();
    }

    @PRE_FAST_QUAD_METHOD@

    @QUAD_METHOD@

    void DrawCurrent(const CQuadItem *pQuads, int Num, bool Triangles, bool Tex3D = false, bool Finish = true)
    {
        g_Config.m_GfxQuadAsTriangle = Triangles;
        m_Drawing = EDrawing::QUADS;
        QuadsDrawTLImpl(m_aVertices.data(), pQuads, Num,
            [this] { FlushVertices(); },
            [Tex3D](TVertex *pVertices, int NumVertices) {
                if constexpr (std::is_same_v<TVertex, CCommandBuffer::SVertexTex3DStream>)
                    if(Tex3D)
                        for(int i = 0; i < NumVertices; ++i)
                            pVertices[i].m_Tex.w = 0.375f;
            });
        if(Finish)
            FlushVertices();
    }

    void DrawLegacy(const CQuadItem *pQuads, int Num, bool Triangles, bool Tex3D = false, bool Finish = true)
    {
        g_Config.m_GfxQuadAsTriangle = Triangles;
        m_Drawing = EDrawing::QUADS;
        const bool UseTriangles = g_Config.m_GfxQuadAsTriangle && !m_GLUseTrianglesAsQuad;
        const int VerticesPerPrimitive = UseTriangles ? 6 : 4;
        if constexpr (std::is_same_v<TVertex, CCommandBuffer::SVertexTex3DStream>)
            if(Tex3D)
                for(int i = 0; i < Num * VerticesPerPrimitive; ++i)
                    m_aVertices[m_NumVertices + i].m_Tex.w = 0.375f;
        for(int i = 0; i < Num; ++i)
        {
            const CQuadItem &Quad = pQuads[i];
            const int Index = m_NumVertices + i * VerticesPerPrimitive;
            auto SetVertex = [this, Index](int Offset, int TextureIndex, float X, float Y) {
                m_aVertices[Index + Offset].m_Pos.x = X;
                m_aVertices[Index + Offset].m_Pos.y = Y;
                m_aVertices[Index + Offset].m_Tex = m_aTexture[TextureIndex];
                m_aVertices[Index + Offset].m_Color = m_aColor[TextureIndex];
            };
            SetVertex(0, 0, Quad.m_X, Quad.m_Y);
            SetVertex(1, 1, Quad.m_X + Quad.m_Width, Quad.m_Y);
            SetVertex(2, 2, Quad.m_X + Quad.m_Width, Quad.m_Y + Quad.m_Height);
            if(UseTriangles)
            {
                SetVertex(3, 0, Quad.m_X, Quad.m_Y);
                SetVertex(4, 2, Quad.m_X + Quad.m_Width, Quad.m_Y + Quad.m_Height);
                SetVertex(5, 3, Quad.m_X, Quad.m_Y + Quad.m_Height);
            }
            else
                SetVertex(3, 3, Quad.m_X, Quad.m_Y + Quad.m_Height);
        }
        AddVertices(Num * VerticesPerPrimitive, m_aVertices.data());
        if(Finish)
            FlushVertices();
    }
};

static int s_Cases = 0, s_Failures = 0;
static void Check(bool Result, const char *pMessage, int CenterType, bool Arrays, int Width)
{
    ++s_Cases;
    if(!Result)
    {
        ++s_Failures;
        std::printf("FAIL: %s center=%d arrays=%d width=%d\n", pMessage, CenterType, Arrays, Width);
    }
}

static void TestTilemap(bool Arrays)
{
    {
        CTile aTiles[9]{};
        aTiles[4] = {TILE_FREEZE, 0, 0, 0};
        CRenderMap Renderer;
        Renderer.m_Graphics.m_TextureArrays = Arrays;
        Renderer.RenderTilemap(aTiles, 3, 3, 32, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_TRANSPARENT, nullptr, 0, false);
        const auto &Gfx = Renderer.m_Graphics;
        Check(Gfx.m_vQuads.size() == 1, "tilemap draws one visible tile", 0, Arrays, 0);
        if(!Gfx.m_vQuads.empty())
        {
            const auto &Quad = Gfx.m_vQuads[0];
            const std::array<float, 8> ExpectedArrayUv{0, 0, 1, 0, 1, 1, 0, 1};
            const std::array<float, 8> ExpectedAtlasUv{
                577.75f / 1024, 1.75f / 1024, 638.25f / 1024, 1.75f / 1024,
                638.25f / 1024, 62.25f / 1024, 577.75f / 1024, 62.25f / 1024};
            bool UvCorrect = true;
            for(size_t i = 0; i < Quad.m_aUv.size(); ++i)
            {
                const float Expected = Arrays ? ExpectedArrayUv[i] : ExpectedAtlasUv[i];
                UvCorrect &= std::fabs(Quad.m_aUv[i] - Expected) < 0.000001f;
            }
            Check(Quad.m_Quad.m_X == 32 && Quad.m_Quad.m_Y == 32 && Quad.m_Quad.m_Width == 32 && Quad.m_Quad.m_Height == 32,
                "tilemap preserves tile draw rectangle", 0, Arrays, 0);
            Check(UvCorrect && Quad.m_TextureIndex == (Arrays ? TILE_FREEZE : -1),
                "tilemap preserves atlas UV or array layer", 0, Arrays, 0);
        }
    }
    {
        CTile aTiles[9]{};
        aTiles[0] = {TILE_FREEZE, 0, 0, 0};
        aTiles[1] = {TILE_FREEZE, 0, 0, 0};
        aTiles[2] = {TILE_FREEZE, 0, 0, 0};
        CRenderMap Renderer;
        Renderer.m_Graphics.m_TextureArrays = Arrays;
        Renderer.RenderTilemap(aTiles, 3, 3, 32, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_TRANSPARENT, nullptr, 0, false);
        Check(!Arrays || Renderer.m_Graphics.m_ArrayCalls == 1, "same array tile run is submitted as one draw call", 0, Arrays, 0);
        Check(Renderer.m_Graphics.m_ArrayDraws == (Arrays ? 3 : 0), "same array tile run preserves draw count", 0, Arrays, 0);
    }
    {
        CTile aTiles[9]{};
        aTiles[4] = {TILE_FREEZE, 0, 0, 0};
        int aTypes[9]{};
        aTypes[4] = FREEZE_OUTLINE_FREEZE;
        aTypes[1] = FREEZE_OUTLINE_SOLID;
        const CFreezeOutlineMapView Map{aTypes, 3, 3};
        CRenderMap Renderer;
        Renderer.m_Graphics.m_TextureArrays = Arrays;
        Renderer.RenderTilemap(aTiles, 3, 3, 32, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_TRANSPARENT, &Map, 13, false);
        const auto &Gfx = Renderer.m_Graphics;
        Check(!Gfx.m_vQuads.empty(), "freeze tile emits production cutout interior", 0, Arrays, 13);
        Check(Gfx.Covered(48.5f, 38.5f), "freeze texture remains on solid-facing edge", 0, Arrays, 13);
        Check(Gfx.Covered(48.5f, 50.5f), "freeze texture remains before exposed band", 0, Arrays, 13);
        Check(!Gfx.Covered(48.5f, 57.5f), "exposed freeze band stays cut out", 0, Arrays, 13);
    }
    {
        CTile aTiles[9]{};
        aTiles[4] = {TILE_FREEZE, 0, 0, 0};
        aTiles[5] = {TILE_FREEZE, 0, 0, 0};
        int aTypes[9];
        std::fill(std::begin(aTypes), std::end(aTypes), FREEZE_OUTLINE_FREEZE);
        const CFreezeOutlineMapView Map{aTypes, 3, 3};
        CRenderMap Renderer;
        Renderer.m_Graphics.m_TextureArrays = Arrays;
        Renderer.RenderTilemap(aTiles, 3, 3, 32, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_TRANSPARENT, &Map, 13, false);
        Check(Renderer.m_Graphics.m_vQuads.size() == 2, "adjacent freeze tiles render once each", 0, Arrays, 13);
        Check(Renderer.m_Graphics.Covered(63.5f, 48.5f) && Renderer.m_Graphics.Covered(64.5f, 48.5f),
            "adjacent freeze tiles keep their shared seam filled", 0, Arrays, 13);
    }
}

template<typename TVertex>
static void TestQuadBatchOutputTyped(bool Triangles, bool Tex3D)
{
    using CQuadItem = IGraphics::CQuadItem;
    const CQuadItem aQuads[] = {CQuadItem(10, 20, 30, 40), CQuadItem(-5, 7, 8, 9)};
    CGraphicsBatchFixture<TVertex> Current;
    CGraphicsBatchFixture<TVertex> Legacy;
    Current.DrawCurrent(aQuads, 2, Triangles, Tex3D);
    Legacy.DrawLegacy(aQuads, 2, Triangles, Tex3D);
    Check(Current.m_vRendered == Legacy.m_vRendered, "production quad batch output matches direct vertex layout reference", Triangles, Tex3D, 0);
}

static void TestQuadBatchOutput(bool Triangles, bool Tex3D)
{
    if(Tex3D)
        TestQuadBatchOutputTyped<CCommandBuffer::SVertexTex3DStream>(Triangles, true);
    else
        TestQuadBatchOutputTyped<CCommandBuffer::SVertex>(Triangles, false);
}

static void TestSingleQuadFlushBoundary(bool Triangles)
{
    using CQuadItem = IGraphics::CQuadItem;
    const int VerticesPerQuad = Triangles ? 6 : 4;
    const CQuadItem Quad(17, 19, 23, 29);
    CGraphicsBatchFixture<CCommandBuffer::SVertex> Renderer;
    Renderer.m_NumVertices = CCommandBuffer::MAX_VERTICES - 2;
    Renderer.m_pFlushBase = Renderer.m_aVertices.data();
    Renderer.DrawCurrent(&Quad, 1, Triangles);
    const size_t ExpectedCount = (size_t)CCommandBuffer::MAX_VERTICES - 2 + VerticesPerQuad;
    bool Correct = Renderer.m_vRendered.size() == ExpectedCount;
    if(Correct)
        Correct &= Renderer.m_vRendered[ExpectedCount - VerticesPerQuad].m_Pos.x == Quad.m_X;
    Check(Correct, "single quad flushes safely when the remaining capacity is too small", Triangles, false, 0);
}

static void TestQuadBatchCapacity(bool Triangles)
{
    using CQuadItem = IGraphics::CQuadItem;
    const int VerticesPerQuad = Triangles ? 6 : 4;
    const int NumQuads = CCommandBuffer::MAX_VERTICES / VerticesPerQuad + 3;
    std::vector<CQuadItem> aQuads;
    aQuads.reserve(NumQuads);
    for(int i = 0; i < NumQuads; ++i)
        aQuads.emplace_back((float)i, (float)(i % 7), 32, 32);
    CGraphicsBatchFixture<CCommandBuffer::SVertex> Current;
    Current.DrawCurrent(aQuads.data(), NumQuads, Triangles);
    bool Ordered = Current.m_vRendered.size() == (size_t)NumQuads * VerticesPerQuad;
    if(Ordered)
        for(int i = 0; i < NumQuads; ++i)
            Ordered &= Current.m_vRendered[(size_t)i * VerticesPerQuad].m_Pos.x == aQuads[i].m_X;
    Check(Ordered, "production quad batch preserves order across capacity flush", Triangles, false, 0);
}

@BENCHMARK_CODE@

int main(int argc, char **argv)
{
@BENCHMARK_SWITCH@    for(bool Triangles : {false, true})
        for(bool Tex3D : {false, true})
            TestQuadBatchOutput(Triangles, Tex3D);
    TestSingleQuadFlushBoundary(false);
    TestSingleQuadFlushBoundary(true);
    TestQuadBatchCapacity(false);
    TestQuadBatchCapacity(true);
    for(bool Arrays : {false, true})
        TestTilemap(Arrays);
    for(bool Arrays : {false, true})
    {
        {
            CTeleTile aTele[9]{};
            aTele[4] = {1, TILE_TELEINHOOK};
            CRenderMap Renderer;
            Renderer.m_Graphics.m_TextureArrays = Arrays;
            Renderer.RenderTelemap(aTele, 3, 3, 32, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_TRANSPARENT, nullptr, 0);
            const auto &Gfx = Renderer.m_Graphics;
            Check(Gfx.m_vQuads.size() == 1, "tele layer renders the numbered tile once without cutout", 1, Arrays, 0);
            bool Full = true;
            for(int Y = 32; Y < 64; ++Y)
                for(int X = 32; X < 64; ++X)
                    Full &= Gfx.Covered(X + 0.5f, Y + 0.5f);
            Check(Full, "tele tile keeps full texture coverage when cutout disabled", 1, Arrays, 0);
            Check(Arrays ? Gfx.m_ArrayDraws == 1 && Gfx.m_AtlasDraws == 0 : Gfx.m_AtlasDraws == 1 && Gfx.m_ArrayDraws == 0,
                "tele tile uses the matching texture backend", 1, Arrays, 0);
        }
        {
            CTeleTile aTele[9]{};
            aTele[0] = {1, TILE_TELEINHOOK};
            aTele[1] = {1, TILE_TELEINHOOK};
            aTele[2] = {1, TILE_TELEINHOOK};
            CRenderMap Renderer;
            Renderer.m_Graphics.m_TextureArrays = Arrays;
            Renderer.RenderTelemap(aTele, 3, 3, 32, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_TRANSPARENT, nullptr, 0);
            Check(!Arrays || Renderer.m_Graphics.m_ArrayCalls == 1, "same tele array tile run submits in one draw call", 1, Arrays, 0);
            Check(Renderer.m_Graphics.m_ArrayDraws == (Arrays ? 3 : 0), "same tele array tile run preserves draw count", 1, Arrays, 0);
        }
        {
            // Isolated numbered tele tile stacked over freeze: cutout must still hollow out the exposed border band.
            CTeleTile aTele[9]{};
            aTele[4] = {1, TILE_TELEINHOOK};
            int aTypes[9]{};
            aTypes[4] = FREEZE_OUTLINE_FREEZE;
            const CFreezeOutlineMapView Map{aTypes, 3, 3};
            CRenderMap Renderer;
            Renderer.m_Graphics.m_TextureArrays = Arrays;
            Renderer.RenderTelemap(aTele, 3, 3, 32, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_TRANSPARENT, &Map, 5);
            const auto &Gfx = Renderer.m_Graphics;
            Check(!Gfx.m_vQuads.empty(), "tele cutout emits interior quad", 1, Arrays, 5);
            Check(Gfx.Covered(48.5f, 48.5f), "tele cutout keeps tile center covered", 1, Arrays, 5);
            Check(!Gfx.Covered(34.5f, 48.5f) && !Gfx.Covered(61.5f, 48.5f) && !Gfx.Covered(48.5f, 34.5f) && !Gfx.Covered(48.5f, 61.5f),
                "tele cutout hollows out all exposed outline bands even when freeze sits underneath", 1, Arrays, 5);

            // Cached bucketed path must match pixel coverage and batch identical cutout sub-tiles.
            CRenderLayerEntityTele CachedLayer;
            CachedLayer.m_Graphics.m_TextureArrays = Arrays;
            CachedLayer.m_LayerTilemap.m_Width = 3;
            CachedLayer.m_LayerTilemap.m_Height = 3;
            CachedLayer.m_pTeleTiles = aTele;
            CRenderLayerParams Params;
            Params.m_TeleOutlineWidth = 5;
            Params.m_FreezeOutlineMap = Map;
            CachedLayer.RenderTelemapWithCutoutCached(ColorRGBA(1, 1, 1, 1), Params);
            const auto &CachedGfx = CachedLayer.m_Graphics;
            Check(CachedGfx.Covered(48.5f, 48.5f) && !CachedGfx.Covered(34.5f, 48.5f) && !CachedGfx.Covered(61.5f, 48.5f),
                "cached tele cutout preserves exact center and exposed-band coverage", 1, Arrays, 5);
            // Changing width invalidates and rebuilds cache with wider cutout band.
            CachedLayer.m_Graphics.m_vQuads.clear();
            Params.m_TeleOutlineWidth = 12;
            CachedLayer.RenderTelemapWithCutoutCached(ColorRGBA(1, 1, 1, 1), Params);
            Check(CachedLayer.m_Graphics.Covered(48.5f, 48.5f) && !CachedLayer.m_Graphics.Covered(40.5f, 48.5f),
                "cached tele cutout rebuilds when outline width changes", 1, Arrays, 12);
        }
        {
            // Horizontally adjacent numbered tele strip at x=1..4, y=1 in a 5x3 map:
            // Visible tiles in [0..4) are x=1 (left+top+bot cut), x=2 & x=3 (top+bot cut -> shared bucket).
            CTeleTile aTele[15]{};
            aTele[6] = {1, TILE_TELEINHOOK};
            aTele[7] = {1, TILE_TELEINHOOK};
            aTele[8] = {1, TILE_TELEINHOOK};
            aTele[9] = {1, TILE_TELEINHOOK};
            int aTypes[15]{};
            const CFreezeOutlineMapView Map{aTypes, 5, 3};
            CRenderLayerEntityTele CachedLayer;
            CachedLayer.m_Graphics.m_TextureArrays = Arrays;
            CachedLayer.m_LayerTilemap.m_Width = 5;
            CachedLayer.m_LayerTilemap.m_Height = 3;
            CachedLayer.m_pTeleTiles = aTele;
            CRenderLayerParams Params;
            Params.m_TeleOutlineWidth = 5;
            Params.m_FreezeOutlineMap = Map;
            CachedLayer.RenderTelemapWithCutoutCached(ColorRGBA(1, 1, 1, 1), Params);
            const auto &Gfx = CachedLayer.m_Graphics;
            Check(Gfx.Covered(63.5f, 48.5f) && Gfx.Covered(64.5f, 48.5f),
                "adjacent tele cutout tiles keep shared seam filled", 1, Arrays, 5);
            Check(!Gfx.Covered(34.5f, 48.5f) && !Gfx.Covered(48.5f, 34.5f) && !Gfx.Covered(48.5f, 61.5f),
                "horizontal tele strip hollows left, top and bottom exposed bands", 1, Arrays, 5);
            const int Calls = Arrays ? Gfx.m_ArrayCalls : Gfx.m_AtlasCalls;
            Check(Gfx.m_vQuads.size() == 3 && Calls == 2,
                "cached tele cutout batches identical sub-tile buckets into a single draw call", 1, Arrays, 5);
        }
        {
            // Non-numbered tele tile keeps full texture even when cutout is active.
            CTeleTile aTele[9]{};
            aTele[4] = {0, TILE_TELECHECKIN};
            int aTypes[9]{};
            const CFreezeOutlineMapView Map{aTypes, 3, 3};
            CRenderLayerEntityTele CachedLayer;
            CachedLayer.m_Graphics.m_TextureArrays = Arrays;
            CachedLayer.m_LayerTilemap.m_Width = 3;
            CachedLayer.m_LayerTilemap.m_Height = 3;
            CachedLayer.m_pTeleTiles = aTele;
            CRenderLayerParams Params;
            Params.m_TeleOutlineWidth = 8;
            Params.m_FreezeOutlineMap = Map;
            CachedLayer.RenderTelemapWithCutoutCached(ColorRGBA(1, 1, 1, 1), Params);
            Check(CachedLayer.m_Graphics.Covered(34.5f, 34.5f) && CachedLayer.m_Graphics.Covered(61.5f, 61.5f) && !CachedLayer.m_TeleCutoutHasCutoutTiles,
                "non-numbered tele tile keeps full texture coverage and fast-paths to GPU tile buffer", 0, Arrays, 8);
        }
        {
            // Cached freeze cutout parity against reference RenderTilemap (including XFLIP/YFLIP/ROTATE and width invalidation).
            CTile aTiles[15]{};
            aTiles[1] = {TILE_SOLID, static_cast<unsigned char>(TILEFLAG_XFLIP | TILEFLAG_ROTATE), 0, 0};
            aTiles[3] = {TILE_NOHOOK, static_cast<unsigned char>(TILEFLAG_YFLIP), 0, 0};
            aTiles[6] = {TILE_FREEZE, static_cast<unsigned char>(TILEFLAG_XFLIP), 0, 0};
            aTiles[7] = {TILE_FREEZE, 0, 0, 0};
            aTiles[8] = {TILE_DFREEZE, static_cast<unsigned char>(TILEFLAG_ROTATE), 0, 0};
            aTiles[9] = {TILE_LFREEZE, static_cast<unsigned char>(TILEFLAG_YFLIP | TILEFLAG_ROTATE), 0, 0};
            int aTypes[15]{};
            aTypes[1] = FREEZE_OUTLINE_SOLID;
            aTypes[6] = FREEZE_OUTLINE_FREEZE;
            aTypes[7] = FREEZE_OUTLINE_FREEZE;
            aTypes[8] = FREEZE_OUTLINE_FREEZE;
            aTypes[9] = FREEZE_OUTLINE_FREEZE;
            const CFreezeOutlineMapView Map{aTypes, 5, 3};

            CRenderMap Reference;
            Reference.m_Graphics.m_TextureArrays = Arrays;
            Reference.RenderTilemap(aTiles, 5, 3, 32.0f, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_OPAQUE, &Map, 5, false);
            Reference.RenderTilemap(aTiles, 5, 3, 32.0f, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_TRANSPARENT, &Map, 5, false);

            CRenderLayerEntityBase CachedFreeze;
            CachedFreeze.m_Graphics.m_TextureArrays = Arrays;
            CachedFreeze.m_LayerTilemap.m_Width = 5;
            CachedFreeze.m_LayerTilemap.m_Height = 3;
            CachedFreeze.m_pTiles = aTiles;
            CRenderLayerParams Params;
            Params.m_FreezeOutlineWidth = 5;
            Params.m_FreezeOutlineMap = Map;
            CachedFreeze.RenderTilemapWithFreezeCutoutCached(ColorRGBA(1, 1, 1, 1), Params);

            auto Canonicalize = [](std::vector<IGraphics::SRecordedQuad> Quads) {
                std::sort(Quads.begin(), Quads.end(), [](const auto &A, const auto &B) {
                    if(A.m_TextureIndex != B.m_TextureIndex) return A.m_TextureIndex < B.m_TextureIndex;
                    if(A.m_Quad.m_Y != B.m_Quad.m_Y) return A.m_Quad.m_Y < B.m_Quad.m_Y;
                    if(A.m_Quad.m_X != B.m_Quad.m_X) return A.m_Quad.m_X < B.m_Quad.m_X;
                    if(A.m_Quad.m_Width != B.m_Quad.m_Width) return A.m_Quad.m_Width < B.m_Quad.m_Width;
                    return A.m_Quad.m_Height < B.m_Quad.m_Height;
                });
                return Quads;
            };
            const auto RefQuads = Canonicalize(Reference.m_Graphics.m_vQuads);
            const auto GotQuads = Canonicalize(CachedFreeze.m_Graphics.m_vQuads);
            bool ExactMatch = CachedFreeze.m_FreezeCutoutHasCutoutTiles && RefQuads.size() == GotQuads.size();
            for(size_t i = 0; ExactMatch && i < RefQuads.size(); ++i)
            {
                ExactMatch = RefQuads[i].m_TextureIndex == GotQuads[i].m_TextureIndex &&
                     std::fabs(RefQuads[i].m_Quad.m_X - GotQuads[i].m_Quad.m_X) < 1e-4f &&
                    std::fabs(RefQuads[i].m_Quad.m_Y - GotQuads[i].m_Quad.m_Y) < 1e-4f &&
                    std::fabs(RefQuads[i].m_Quad.m_Width - GotQuads[i].m_Quad.m_Width) < 1e-4f &&
                    std::fabs(RefQuads[i].m_Quad.m_Height - GotQuads[i].m_Quad.m_Height) < 1e-4f;
                for(size_t u = 0; ExactMatch && u < RefQuads[i].m_aUv.size(); ++u)
                    ExactMatch = std::fabs(RefQuads[i].m_aUv[u] - GotQuads[i].m_aUv[u]) < 1e-4f;
            }
            Check(ExactMatch, "cached freeze cutout matches reference quads and oriented UVs", 1, Arrays, 5);

            // Width change invalidates cached freeze cutout geometry.
            CachedFreeze.m_Graphics.m_vQuads.clear();
            Params.m_FreezeOutlineWidth = 12;
            CachedFreeze.RenderTilemapWithFreezeCutoutCached(ColorRGBA(1, 1, 1, 1), Params);
            Check(CachedFreeze.m_Graphics.Covered(48.5f, 48.5f) && !CachedFreeze.m_Graphics.Covered(40.5f, 48.5f),
                "cached freeze cutout rebuilds when outline width changes", 1, Arrays, 12);

            // Layer with no freeze cutout tiles (e.g. Front layer with only solid/nohook) reports m_FreezeCutoutHasCutoutTiles == false.
            CTile aFrontOnly[9]{};
            aFrontOnly[4] = {TILE_NOHOOK, 0, 0, 0};
            CRenderLayerEntityBase FrontLayer;
            FrontLayer.m_Graphics.m_TextureArrays = Arrays;
            FrontLayer.m_LayerTilemap.m_Width = 3;
            FrontLayer.m_LayerTilemap.m_Height = 3;
            FrontLayer.m_pTiles = aFrontOnly;
            FrontLayer.EnsureFreezeCutoutCache(Params);
            Check(!FrontLayer.m_FreezeCutoutHasCutoutTiles,
                "non-freeze front layer marks m_FreezeCutoutHasCutoutTiles false for GPU tile-layer fast path", 0, Arrays, 12);
        }
    }
    std::printf("cases=%d failures=%d\n", s_Cases, s_Failures);
    return s_Failures ? 1 : 0;
}
'''.replace("@FLAGS@", flags).replace("@TILE_DECLARATION@", tile_declaration).replace("@TELE_DECLARATION@", tele_declaration).replace("@TILE_METHOD@", tile_method).replace("@TELE_METHOD@", tele_method).replace("@FREEZE_CACHE_ENSURE_METHOD@", freeze_cache_ensure_method).replace("@FREEZE_CACHE_RENDER_METHOD@", freeze_cache_render_method).replace("@TELE_CACHE_ENSURE_METHOD@", tele_cache_ensure_method).replace("@TELE_CACHE_RENDER_METHOD@", tele_cache_render_method).replace("@PRE_FAST_QUAD_METHOD@", pre_fast_method).replace("@QUAD_METHOD@", quad_method).replace("@BENCHMARK_CODE@", benchmark_code).replace("@BENCHMARK_SWITCH@", benchmark_switch)


def assert_tele_layer_uses_buffered_path(layer_source=None, outlines_source=None):
    if layer_source is None:
        layer_source = (ROOT / "src/game/map/render_layer.cpp").read_text(encoding="utf-8")
    if outlines_source is None:
        outlines_source = (ROOT / "src/game/client/components/tclient/outlines.cpp").read_text(encoding="utf-8")
    method = extract(layer_source, "void CRenderLayerEntityTele::RenderTileLayerWithTileBuffer(")
    if (
        "RenderTileLayer(Color, Params);" not in method
        or "ShouldCutoutTeleOutlines(Params)" not in method
        or "EnsureTeleCutoutCache(Params);" not in method
        or "m_TeleCutoutHasCutoutTiles" not in method
        or "RenderTelemapWithCutoutCached(Color, Params);" not in method
        or "RenderTelemapWithCutout(" in method
    ):
        raise RuntimeError("tele entity tile-buffer path must use cached batched cutout when enabled and prebuilt tile buffer when disabled")
    for cls_name in ("CRenderLayerEntityGame", "CRenderLayerEntityFront"):
        fmethod = extract(layer_source, f"void {cls_name}::RenderTileLayerWithTileBuffer(")
        if (
            "EnsureFreezeCutoutCache(Params);" not in fmethod
            or "m_FreezeCutoutHasCutoutTiles" not in fmethod
            or "RenderTilemapWithFreezeCutoutCached(Color, Params);" not in fmethod
            or "RenderTileLayer(Color, Params);" not in fmethod
            or "RenderTilemapWithFreezeCutout(" in fmethod
        ):
            raise RuntimeError(f"{cls_name} tile-buffer path must use cached freeze cutout and fall back to GPU RenderTileLayer when layer has no freeze cutouts")
    omethod = extract(outlines_source, "void COutlines::OnRender(")
    if omethod.index("HasActiveOutline") > omethod.index("Graphics()->QuadsBegin()"):
        raise RuntimeError("COutlines::OnRender must early-return before QuadsBegin when no non-skipped outline type is enabled")


def run_fixture(build_dir, work, render_source=None, graphics_source=None, benchmark=False):
    assert_tele_layer_uses_buffered_path()
    print("tele_layer_buffer_path=PASS", flush=True)
    cache = read_cache(build_dir)
    if Path(cache.get("CMAKE_HOME_DIRECTORY", "")).resolve() != ROOT.resolve():
        raise RuntimeError("build directory does not belong to this source tree")
    metadata = list((build_dir / "CMakeFiles").glob("*/CMakeCXXCompiler.cmake"))
    if len(metadata) != 1:
        raise RuntimeError("expected one configured compiler in the existing build")
    compiler = Path(re.search(r'set\(CMAKE_CXX_COMPILER "([^"]+)"\)', metadata[0].read_text(encoding="utf-8")).group(1))
    msvc = compiler.parents[3]
    kits = Path("C:/Program Files (x86)/Windows Kits/10")
    sdk = max((kits / "Include").glob("10.*"), key=lambda path: tuple(map(int, path.name.split(".")))).name
    env = os.environ.copy()
    env.pop("CL", None)
    env.pop("_CL_", None)
    env["INCLUDE"] = os.pathsep.join(map(str, [msvc / "include", kits / "Include" / sdk / "ucrt", kits / "Include" / sdk / "shared", kits / "Include" / sdk / "um"]))
    env["LIB"] = os.pathsep.join(map(str, [msvc / "lib/x64", kits / "Lib" / sdk / "ucrt/x64", kits / "Lib" / sdk / "um/x64"]))
    env["PATH"] = str(compiler.parent) + os.pathsep + env["PATH"]
    baseline_source = None
    if benchmark:
        baseline = subprocess.run(
            ["git", "show", f"{BENCHMARK_BASELINE}:src/engine/client/graphics_threaded.h"],
            cwd=ROOT, capture_output=True, text=True, encoding="utf-8")
        if baseline.returncode != 0:
            print(f"benchmark baseline unavailable: {baseline.stderr.strip()}")
            return 2
        baseline_source = baseline.stdout
    cpp, exe = work / "tele_cutout_fixture.cpp", work / "tele_cutout_fixture.exe"
    cpp.write_text(fixture(render_source, graphics_source, baseline_source), encoding="utf-8")
    optimization = "/O2" if benchmark else "/Od"
    command = [str(compiler), "/nologo", "/std:c++20", "/EHsc", "/utf-8", "/MP1", optimization, "/I" + str(ROOT / "src"), str(cpp), "/Fe:" + str(exe)]
    built = run_command(command, work, work / "compile.log", timeout=60, env=env, allow_msvc_vctip=True)
    print("evidence=" + str(work), flush=True)
    if built["status"] != "PASS":
        print((work / "compile.log").read_text(encoding="utf-8", errors="replace"))
        return 2
    run_argv = [str(exe), "--benchmark"] if benchmark else [str(exe)]
    result = run_command(run_argv, work, work / "runtime.log", timeout=30, env=env)
    print((work / "runtime.log").read_text(encoding="utf-8", errors="replace"), end="")
    print("fixture_status=%s returncode=%s reason=%s" % (result["status"], result["returncode"], result["reason"]))
    print("LIMIT: extracted production map/quad paths with a recorded backend; no GPU, overlays or live client.")
    if benchmark:
        print(f"BENCHMARK: pre-fast-path writer from {BENCHMARK_BASELINE}; timed batches avoid full-buffer flush; full vertex checksum is consumed between timed batches.")
    return 0 if result["status"] == "PASS" else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path)
    parser.add_argument("--benchmark", action="store_true", help="compare production single-quad and pre-fast-path writers")
    args = parser.parse_args()
    work = args.output_dir or Path(tempfile.mkdtemp(prefix="tclient-tele-cutout-"))
    if args.output_dir:
        work.mkdir(parents=True, exist_ok=False)
    return run_fixture(args.build_dir, work, benchmark=args.benchmark)


if __name__ == "__main__":
    raise SystemExit(main())
