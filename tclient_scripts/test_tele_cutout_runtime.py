#!/usr/bin/env python3
"""执行实际 RenderTelemap 函数，记录绘制矩形；不启动客户端，不替代 GPU 实机验收。"""
import argparse
import os
from pathlib import Path
import re
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tclient_scripts"))
from test_low_risk_render import extract
from verify_tclient import read_cache, run_command


def fixture(render_source=None):
    if render_source is None:
        render_source = (ROOT / "src/game/map/render_map.cpp").read_text(encoding="utf-8")
    method = extract(render_source, "void CRenderMap::RenderTelemap(")
    header = (ROOT / "src/game/map/render_map.h").read_text(encoding="utf-8")
    flags = re.search(r"enum\s*\{\s*LAYERRENDERFLAG_OPAQUE[\s\S]*?\};", header).group(0)
    declaration = method[:method.index("\n{")].replace("CRenderMap::", "") + ";"
    return r'''
#include <game/map/freeze_outline_geometry.h>
#include <game/mapitems.h>
#include <cstdio>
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
    bool m_TextureArrays = false;
    int m_ArrayDraws = 0, m_AtlasDraws = 0;
    std::vector<CQuadItem> m_vQuads;
    CScreenRect GetScreen() const { return {}; }
    int ScreenWidth() const { return 96; }
    bool HasTextureArraysSupport() const { return m_TextureArrays; }
    void QuadsTex3DBegin() {}
    void QuadsBegin() {}
    void QuadsTex3DEnd() {}
    void QuadsEnd() {}
    void SetColor(ColorRGBA) {}
    void MapScreen(CScreenRect) {}
    template<typename... T> void QuadsSetSubsetFree(T...) {}
    void QuadsTex3DDrawTL(const CQuadItem *pQuads, int Num)
    {
        m_ArrayDraws += Num;
        m_vQuads.insert(m_vQuads.end(), pQuads, pQuads + Num);
    }
    void QuadsDrawTL(const CQuadItem *pQuads, int Num)
    {
        m_AtlasDraws += Num;
        m_vQuads.insert(m_vQuads.end(), pQuads, pQuads + Num);
    }
    bool Covered(float X, float Y) const
    {
        for(const auto &Quad : m_vQuads)
            if(X >= Quad.m_X && X < Quad.m_X + Quad.m_Width &&
                Y >= Quad.m_Y && Y < Quad.m_Y + Quad.m_Height)
                return true;
        return false;
    }
};

struct CRenderMap
{
    IGraphics m_Graphics;
    IGraphics *Graphics() { return &m_Graphics; }
    @DECLARATION@
};

@METHOD@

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

int main()
{
    for(bool Arrays : {false, true})
    {
        for(int Center : {FREEZE_OUTLINE_TELE, FREEZE_OUTLINE_FREEZE, FREEZE_OUTLINE_SOLID})
        {
            for(int Width : {1, 9, 16})
            {
                CTeleTile aTele[9]{};
                aTele[4] = {1, TILE_TELEINHOOK};
                int aTypes[9] = {
                    FREEZE_OUTLINE_TELE, FREEZE_OUTLINE_TELE, FREEZE_OUTLINE_TELE,
                    FREEZE_OUTLINE_SOLID, Center, FREEZE_OUTLINE_NONE,
                    FREEZE_OUTLINE_TELE, FREEZE_OUTLINE_TELE, FREEZE_OUTLINE_TELE};
                const CFreezeOutlineMapView Map{aTypes, 3, 3};
                CRenderMap Renderer;
                Renderer.m_Graphics.m_TextureArrays = Arrays;
                Renderer.RenderTelemap(aTele, 3, 3, 32, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_TRANSPARENT, &Map, Width);
                const auto &Gfx = Renderer.m_Graphics;
                Check(!Gfx.Covered(63.5f, 48.5f), "exposed tele edge must be empty even over freeze", Center, Arrays, Width);
                Check(Gfx.Covered(63.5f - Width, 48.5f), "interior before configured band must remain", Center, Arrays, Width);
                Check(!Gfx.Covered(64.5f - Width, 48.5f), "configured width must be cut", Center, Arrays, Width);
                Check(Gfx.Covered(32.5f, 48.5f), "solid-facing side must retain existing coverage", Center, Arrays, Width);
                Check(Arrays ? Gfx.m_ArrayDraws > 0 && Gfx.m_AtlasDraws == 0 : Gfx.m_AtlasDraws > 0 && Gfx.m_ArrayDraws == 0,
                    "use matching texture backend", Center, Arrays, Width);
            }
        }
        // CTF_Gores：中心(187,3)，三格编号1传送叠冻结，上方实心、下方空气。
        {
            CTeleTile aTele[9]{};
            for(int X = 0; X < 3; ++X)
                aTele[3 + X] = {1, TILE_TELEINEVIL};
            int aTypes[9] = {
                FREEZE_OUTLINE_SOLID, FREEZE_OUTLINE_SOLID, FREEZE_OUTLINE_SOLID,
                FREEZE_OUTLINE_FREEZE, FREEZE_OUTLINE_FREEZE, FREEZE_OUTLINE_FREEZE,
                FREEZE_OUTLINE_NONE, FREEZE_OUTLINE_NONE, FREEZE_OUTLINE_NONE};
            const CFreezeOutlineMapView Map{aTypes, 3, 3};
            CRenderMap Renderer;
            Renderer.m_Graphics.m_TextureArrays = Arrays;
            Renderer.RenderTelemap(aTele, 3, 3, 32, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_TRANSPARENT, &Map, 9);
            const auto &Gfx = Renderer.m_Graphics;
            Check(!Gfx.Covered(48.5f, 63.5f), "map fixture exposed bottom must be empty", 2, Arrays, 9);
            Check(Gfx.Covered(32.5f, 48.5f), "adjacent tele over freeze must not create a left seam", 2, Arrays, 9);
            Check(Gfx.Covered(63.5f, 48.5f), "adjacent tele over freeze must not create a right seam", 2, Arrays, 9);
            Check(Gfx.Covered(48.5f, 32.5f), "map fixture solid-facing top remains filled", 2, Arrays, 9);
            Check(Gfx.Covered(48.5f, 54.5f), "map fixture interior remains filled", 2, Arrays, 9);
        }
        // 截图红框中心(186,19)：纵向传送叠冻结，左侧墙体、右侧空气。
        {
            CTeleTile aTele[9]{};
            for(int Y = 0; Y < 3; ++Y)
                aTele[Y * 3 + 1] = {1, TILE_TELEINEVIL};
            int aTypes[9] = {
                FREEZE_OUTLINE_SOLID, FREEZE_OUTLINE_FREEZE, FREEZE_OUTLINE_NONE,
                FREEZE_OUTLINE_SOLID, FREEZE_OUTLINE_FREEZE, FREEZE_OUTLINE_NONE,
                FREEZE_OUTLINE_SOLID, FREEZE_OUTLINE_FREEZE, FREEZE_OUTLINE_NONE};
            const CFreezeOutlineMapView Map{aTypes, 3, 3};
            CRenderMap Renderer;
            Renderer.m_Graphics.m_TextureArrays = Arrays;
            Renderer.RenderTelemap(aTele, 3, 3, 32, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_TRANSPARENT, &Map, 9);
            const auto &Gfx = Renderer.m_Graphics;
            Check(!Gfx.Covered(63.5f, 48.5f), "screenshot exposed right edge must be empty", 2, Arrays, 9);
            Check(Gfx.Covered(48.5f, 32.5f), "screenshot vertical strip must not have a top seam", 2, Arrays, 9);
            Check(Gfx.Covered(48.5f, 63.5f), "screenshot vertical strip must not have a bottom seam", 2, Arrays, 9);
            Check(Gfx.Covered(32.5f, 48.5f), "screenshot wall-facing left remains filled", 2, Arrays, 9);
            Check(Gfx.Covered(54.5f, 48.5f), "screenshot band uses width nine", 2, Arrays, 9);
        }
        {
            CTeleTile aTele[9]{};
            aTele[4] = {0, TILE_TELEINHOOK};
            int aTypes[9]{};
            const CFreezeOutlineMapView Map{aTypes, 3, 3};
            CRenderMap Renderer;
            Renderer.m_Graphics.m_TextureArrays = Arrays;
            Renderer.RenderTelemap(aTele, 3, 3, 32, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_TRANSPARENT, &Map, 9);
            Check(Renderer.m_Graphics.Covered(63.5f, 48.5f), "unnumbered tele must keep existing no-outline behavior", 0, Arrays, 9);
        }
        for(int Mode = 0; Mode < 3; ++Mode)
        {
            CTeleTile aTele[9]{};
            aTele[4] = {1, TILE_TELEINHOOK};
            int aTypes[9] = {
                FREEZE_OUTLINE_TELE, FREEZE_OUTLINE_TELE, FREEZE_OUTLINE_TELE,
                FREEZE_OUTLINE_TELE, FREEZE_OUTLINE_TELE, FREEZE_OUTLINE_TELE,
                FREEZE_OUTLINE_TELE, FREEZE_OUTLINE_TELE, FREEZE_OUTLINE_TELE};
            const CFreezeOutlineMapView Map{aTypes, 3, 3};
            CRenderMap Renderer;
            Renderer.m_Graphics.m_TextureArrays = Arrays;
            Renderer.RenderTelemap(aTele, 3, 3, 32, ColorRGBA(1, 1, 1, 1), LAYERRENDERFLAG_TRANSPARENT,
                Mode == 0 ? nullptr : &Map, Mode == 1 ? 0 : 9);
            bool Full = true;
            for(int Y = 32; Y < 64; ++Y)
                for(int X = 32; X < 64; ++X)
                    Full &= Renderer.m_Graphics.Covered(X + 0.5f, Y + 0.5f);
            Check(Full, "disabled, zero width or covered neighbors must keep full tile", Mode, Arrays, 9);
        }
    }
    std::printf("cases=%d failures=%d\n", s_Cases, s_Failures);
    return s_Failures ? 1 : 0;
}
'''.replace("@FLAGS@", flags).replace("@DECLARATION@", declaration).replace("@METHOD@", method)


def run_fixture(build_dir, work, render_source=None):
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
    cpp, exe = work / "tele_cutout_fixture.cpp", work / "tele_cutout_fixture.exe"
    cpp.write_text(fixture(render_source), encoding="utf-8")
    command = [str(compiler), "/nologo", "/std:c++20", "/EHsc", "/utf-8", "/MP1", "/Od", "/I" + str(ROOT / "src"), str(cpp), "/Fe:" + str(exe)]
    built = run_command(command, work, work / "compile.log", timeout=60, env=env, allow_msvc_vctip=True)
    print("evidence=" + str(work), flush=True)
    if built["status"] != "PASS":
        print((work / "compile.log").read_text(encoding="utf-8", errors="replace"))
        return 2
    result = run_command([str(exe)], work, work / "runtime.log", timeout=30, env=env)
    print((work / "runtime.log").read_text(encoding="utf-8", errors="replace"), end="")
    print("LIMIT: actual RenderTelemap with recorded draw rectangles; no GPU, overlays or live client.")
    return 0 if result["status"] == "PASS" else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    work = args.output_dir or Path(tempfile.mkdtemp(prefix="tclient-tele-cutout-"))
    if args.output_dir:
        work.mkdir(parents=True, exist_ok=False)
    return run_fixture(args.build_dir, work)


if __name__ == "__main__":
    raise SystemExit(main())
