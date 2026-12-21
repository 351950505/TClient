"""Pure test selection: this module never reads files or runs test suites."""


_FEATURES = (
    (("translat", "localiz", "language"), "translation"),
    (("input", "bind", "control", "gamecore", "predict", "collision",
      "physics", "joystick", "touch", "mouse", "keyboard"), "input"),
    (("music", "lyric", "sound", "audio"), "music"),
    (("updat", "download", "http"), "updater"),
)
_FOCUSED_NATIVE_SUITES = (
    "TcConsoleLogFilter",
    "TcPlayerDisplayPrivacy",
    "TClientSpectatorFriends",
    "TcStreamerWordFilter",
)
_FOCUSED_NATIVE_PATHS = {
    "data/tclient/streamer_words.txt": {"TcStreamerWordFilter"},
    "src/game/client/components/tclient/console_log_filter.h": {"TcConsoleLogFilter"},
    "src/game/client/components/tclient/player_display_privacy.h": {"TcPlayerDisplayPrivacy"},
    "src/game/client/components/tclient/spectator_friends.h": {"TClientSpectatorFriends"},
    "src/game/client/components/tclient/streamer_mode.cpp": {"TcStreamerWordFilter"},
    "src/game/client/components/tclient/streamer_word_filter.cpp": {"TcStreamerWordFilter"},
	"src/game/client/components/tclient/streamer_word_filter.h": {"TcStreamerWordFilter"},
	"src/game/client/components/tclient/streamer_word_filter_unicode.h": {"TcStreamerWordFilter"},
	"src/test/tclient_console_filter_test.cpp": {"TcConsoleLogFilter"},
    "src/test/tclient_player_display_privacy_test.cpp": {"TcPlayerDisplayPrivacy"},
    "src/test/tclient_spectator_friends_test.cpp": {"TClientSpectatorFriends"},
    "src/test/tclient_streamer_filter_test.cpp": {"TcStreamerWordFilter"},
    "src/game/client/gameclient.h": {
        "TcConsoleLogFilter", "TcPlayerDisplayPrivacy",
        "TClientSpectatorFriends", "TcStreamerWordFilter",
    },
}
_FOCUSED_NATIVE_GROUP = "focused-native"
_FOCUSED_BUILD_GROUP = "focused-build"
_MANUAL = (
    ("translation", "翻译：检查语言切换、缺失文本、乱码与文字截断。"),
    ("ui", "UI：使用真实配置检查布局、缩放、可见性与交互。"),
    ("input", "输入：实测按键、鼠标、重绑定、焦点切换及长按/松开，确认无卡键。"),
    ("runtime", "网络：实测连接、断线重连、地图下载与进入游戏，检查运行稳定性。"),
    ("music", "音乐：实测播放/暂停、切曲、音量、歌词与断网恢复。"),
    ("updater", "更新：实测下载、断点续传、校验、安装与失败恢复。"),
    ("focused-native", "直播/隐私：定向原生用例不覆盖真实客户端显示、窗口或在线旁观验收。"),
)


def _safe_path(path):
    """Accept unambiguous repository-relative POSIX paths, without normalization."""
    if not isinstance(path, str) or not path or not path.isprintable():
        return False
    if any(char in path for char in '\\:*?"<>|%{}[]'):
        return False
    return all(part and part not in (".", "..") and part == part.strip()
               and not part.endswith(".") for part in path.split("/"))


def _path_impact(path):
    if not _safe_path(path):
        return set(), "异常路径未映射：" + repr(path) + "；仅运行基础相关测试并提示人工核对范围。"
    path = path.lower()
    parts = path.split("/")
    name = parts[-1]
    if (name.endswith(".rs") or name in ("cargo.toml", "cargo.lock", "rust-toolchain", "rust-toolchain.toml")
            or path.startswith((".cargo/", "src/rust-bridge/", "src/masterping/", "src/mastersrv/"))):
        return {"native", "build", "runtime", "rust"}, "Rust 代码/依赖变更：限于相关 Rust、native/build/runtime 测试；正式发布前另跑 full：" + path
    if path.startswith(("src/base/", "src/engine/", "src/game/shared/",
                        "src/game/generated/", "src/game/gamecore",
                        "src/game/client/components/controls")):
        return {"native", "build", "runtime"}, "公共 core/输入变更：限于相关 native/build/runtime 测试；正式发布前另跑 full：" + path
    if (path.startswith(("deps/", ".cargo/")) or parts[0].startswith("cmake")
            or any(part in ("cmake", "toolchain", "toolchains") for part in parts[:-1])
            or name in ("cargo.toml", "cargo.lock", "rust-toolchain", "rust-toolchain.toml")
            or name.startswith(("cmakelists.txt", "cmakepresets.", "cmakeuserpresets."))
            or name.endswith(".cmake")
            or (name.startswith("requirements") and name.endswith(".txt"))):
        return {"native", "build", "runtime"}, "构建/依赖变更：限于相关 native/build/runtime 测试；正式发布前另跑 full：" + path
    if path in ("tclient_scripts/test_input_pipeline.py",
                "tclient_scripts/input_pipeline_fixture.cpp.in"):
        return {"native", "build", "runtime", "input"}, "C++ 输入函数夹具需用当前源码构建目录编译：选择相关 native/build/runtime 测试。"
    if path in ("tclient_scripts/test_map_progress_pipeline.py",
                "tclient_scripts/map_progress_pipeline_fixture.cpp.in"):
        return {"native", "build", "runtime", "ui"}, "C++ 终点进度生命周期夹具需用当前源码构建目录编译：选择相关 native/build/runtime 测试。"
    if path in ("tclient_scripts/test_fast_practice_runtime.py",
                "tclient_scripts/fast_practice_fixture.cpp.in",
                "tclient_scripts/test_fast_practice_teleports.py",
                "tclient_scripts/fast_practice_teleports_fixture.cpp.in"):
        return {"native", "build", "runtime", "input", "ui"}, "本地快速练习生产方法夹具需用同树编译器：选择相关输入、界面与 native/build/runtime 测试。"
    if path in ("src/test/tclient_fast_practice_collision_test.cpp",
                "src/test/tclient_fast_practice_input_test.cpp"):
        return {"native", "build", "runtime", "input"}, "本地快速练习门碰撞与输入生产helper原生回归。"
    if path == "tclient_scripts/test_tele_cutout_runtime.py":
        return {"native", "build", "runtime"}, "实体瓦片/冻结裁切、Tele 静态缓冲兼容与四边形批次生产夹具需用同树编译器：选择相关 native/build/runtime 测试。"
    if path == "tclient_scripts/test_log_retention_runtime.py":
        return {"native", "build", "runtime"}, "日志持久化真实调用链夹具需用同树编译器：选择相关 native/build/runtime 测试。"
    if path in _FOCUSED_NATIVE_PATHS:
        return {_FOCUSED_NATIVE_GROUP, _FOCUSED_BUILD_GROUP}, "相关 TClient 原生回归：当前源码编译 game-client/testrunner，并按受影响的原生 suite 精确过滤。"
    if path.startswith(("scripts/", "tclient_scripts/", ".github/")):
        groups = set()
        for tokens, group in _FEATURES:
            if any(token in path for token in tokens):
                groups.add(group)
        if "tooltip" in path or "language" in path or "localiz" in path:
            groups.update(("translation", "ui"))
        if "settings_search" in path:
            groups.add("ui")
        if "map_progress" in path or "hud" in path:
            groups.update(("ui", "runtime"))
        if any(token in path for token in ("release_orchestrator", "prepare_release_stage",
                                           "make_release_assets", "probe_update_mirrors")):
            groups.add("updater")
        if path.startswith(("tclient_scripts/verification_", "tclient_scripts/test_verification_",
                            "tclient_scripts/verify_tclient.py", "tclient_scripts/test_verify_tclient.py")):
            groups.add("foundation")
        why = "验证工具/测试接线变更：选择基础与匹配的测试组。"
        if not groups:
            why += "人工确认映射范围。"
        return groups, why
    if path.startswith("data/tclient/languages/"):
        return {"translation", "ui"}, ""
    if path == "readme.md" or (path.startswith("docs/") and
                               path.endswith((".md", ".rst", ".txt"))):
        return set(), ""
    if path.startswith(("src/game/", "src/test/")):
        groups = {"native", "build", "runtime"}
        if path.startswith(("src/game/client/", "src/test/")):
            groups.add("ui")
        for tokens, group in _FEATURES:
            if any(token in path for token in tokens):
                groups.update((group, "ui"))
        return groups, ""
    return set(), "未知路径未映射：" + path + "；仅运行基础相关测试并提示人工核对范围。"


def plan_tests(mode, changed_paths, suites, *, trusted_baseline=False,
               baseline_reason='') -> dict:
    """Return a verification plan, not execution results or delivery evidence.

    The caller supplies both old and new paths for renames, and old paths for
    deletions. No file needs to exist. Only an explicit ``full`` mode selects
    the whole catalog; a missing/untrusted baseline adds a warning but never
    widens a plan/affected run. Suites retain catalog order, and only their id,
    groups and quick fields participate in selection. Build targets and the
    native filter are explicit execution-routing metadata, not test results.
    """
    if mode not in ("plan", "quick", "affected", "full"):
        raise ValueError("mode must be plan, quick, affected or full")
    changed_paths = list(changed_paths)
    focused_paths = {path.lower() for path in changed_paths
                     if isinstance(path, str) and path.lower() in _FOCUSED_NATIVE_PATHS}
    focused_suites = set()
    groups, path_reasons = set(), []
    broad_native = False
    focused_build_requires_client = False
    for path in changed_paths:
        normalized = path.lower() if isinstance(path, str) else None
        if normalized == "cmakelists.txt" and focused_paths:
            impact = {_FOCUSED_NATIVE_GROUP, _FOCUSED_BUILD_GROUP}
            why = "相关 CMake 注册变更：仅构建 game-client/testrunner 并运行本次四个原生回归。"
            focused_suites.update(_FOCUSED_NATIVE_SUITES)
            focused_build_requires_client = True
        elif normalized in _FOCUSED_NATIVE_PATHS:
            impact, why = _path_impact(path)
            focused_suites.update(_FOCUSED_NATIVE_PATHS[normalized])
            if not normalized.startswith("src/test/") and normalized != "data/tclient/streamer_words.txt":
                focused_build_requires_client = True
        else:
            impact, why = _path_impact(path)
            if impact & {"native", "build"} or "未映射" in why or "异常路径" in why:
                broad_native = True
                focused_build_requires_client = True
        groups.update(impact)
        if why:
            path_reasons.append(why)
    path_reasons = list(dict.fromkeys(path_reasons))

    full = mode == "full"
    warnings = list(path_reasons)
    if not trusted_baseline and mode not in ("quick", "full"):
        baseline_warning = "无可信 full 基线：按本次可观察到的路径做有限选测，本次结果不构成 full 通过证明。"
        if baseline_reason:
            baseline_warning += " 基线说明：" + baseline_reason
        warnings.insert(0, baseline_warning)
    reason = "full 模式要求全量验证。" if full else "；".join(warnings)
    escalation = reason
    if mode == "quick":
        escalation = "quick 仅提供快速反馈，不作交付证明。" + ("；" + reason if reason else "")
    elif mode == "plan":
        escalation = "plan 仅预览 affected 选测结果，不执行测试。" + ("；" + reason if reason else "")

    selected, not_selected = [], []
    for suite in suites:
        suite_groups = set(suite["groups"])
        matching = groups & suite_groups
        if full:
            destination, why = selected, reason
        elif "foundation" in suite_groups:
            destination, why = selected, "foundation：每次必选。"
        elif (suite_groups & {"native", "build"} and
              not groups & {"native", "build"} and
              not (suite_groups & groups & {_FOCUSED_NATIVE_GROUP, _FOCUSED_BUILD_GROUP})):
            destination, why = not_selected, "native/build 仅在相关代码、构建变更或全量验证时选测。"
        elif mode != "quick" and matching:
            destination, why = selected, "改动涉及：" + "、".join(sorted(matching)) + "。"
        elif mode == "quick" and suite["quick"]:
            destination, why = selected, "quick：受限模式的快速检查，不作交付证明。"
        else:
            destination, why = not_selected, (
                "quick 模式未选此项；未选择不代表已通过。" if mode == "quick" else
                "未命中改动分组，且非 foundation/quick 检查；未选择不代表已通过。")
        destination.append({"id": suite["id"], "reason": why})
    manual = [text for group, text in _MANUAL if full or group in groups]
    if not trusted_baseline and mode not in ("quick", "full"):
        manual.append("测试范围：无可信 full 基线；本次为最小定向测试，不代表完整回归。")
    if any("人工确认" in warning or "未映射" in warning for warning in path_reasons):
        manual.append("测试范围：存在未映射或需特别关注的路径，人工确认以上定向测试覆盖了本次改动。")
    build_targets = []
    if any(item["id"] == "build" for item in selected):
        build_targets = ["testrunner"]
        if full or broad_native or focused_build_requires_client:
            build_targets.insert(0, "game-client")
        selected_ids = {item["id"] for item in selected}
        if "input-pipeline" in selected_ids:
            build_targets.append("tclient-input-pipeline")
        if "map-progress-pipeline" in selected_ids:
            build_targets.append("tclient-map-progress-pipeline")
    native_filter = None
    if any(item["id"] == "native" for item in selected):
        if full or broad_native or not focused_suites:
            native_filter = "*"
        else:
            native_filter = ":".join(
                name + ".*" for name in _FOCUSED_NATIVE_SUITES
                if name in focused_suites)
    return {
        "full": full,
        "selected": selected,
        "not_selected": not_selected,
        "manual": manual,
        "escalation": escalation,
        "build_targets": build_targets,
        "native_filter": native_filter,
    }
