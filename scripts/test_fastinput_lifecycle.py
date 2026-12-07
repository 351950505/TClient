"""Validate fast-input connection lifecycle invariants in production source.

This source guard complements the isolated behavior fixtures. It ensures Cloud PreInput is
accepted before the dummy-message early return, stored per connection, and that disconnects
clear connection-scoped prediction state.
"""
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[1]
CONFIG_H = (ROOT / "src/engine/shared/config_variables_tclient.h").read_text(encoding="utf-8")
GAME_H = (ROOT / "src/game/client/gameclient.h").read_text(encoding="utf-8")
GAME_CPP = (ROOT / "src/game/client/gameclient.cpp").read_text(encoding="utf-8")
CONTROLS_H = (ROOT / "src/game/client/components/controls.h").read_text(encoding="utf-8")
CONTROLS_CPP = (ROOT / "src/game/client/components/controls.cpp").read_text(encoding="utf-8")
MENUS_CPP = (ROOT / "src/game/client/components/tclient/menus_tclient.cpp").read_text(encoding="utf-8")
HELP_CPP = (ROOT / "src/game/client/components/menus_checkbox_help.cpp").read_text(encoding="utf-8")
INPUT_FIXTURE = (ROOT / "tclient_scripts/input_pipeline_fixture.cpp.in").read_text(encoding="utf-8")
LANGUAGE = (ROOT / "data/tclient/languages/simplified_chinese.txt").read_text(encoding="utf-8")


def extract(source: str, signature: str) -> str:
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


checks: list[tuple[str, bool]] = []


def check(name: str, condition: bool) -> None:
    checks.append((name, condition))
    print(("PASS" if condition else "FAIL") + ": " + name)


on_message = extract(GAME_CPP, "void CGameClient::OnMessage(")
early_preinput = on_message.find("if(MsgId == NETMSGTYPE_SV_PREINPUT)")
dummy_return = on_message.find("if(Dummy)")
late_preinput = on_message.find("else if(MsgId == NETMSGTYPE_SV_PREINPUT)")
apply_preinputs = extract(GAME_CPP, "void CGameClient::ApplyPreInputs(")
client_reset = extract(GAME_CPP, "void CGameClient::CClientData::Reset()")
dummy_disconnect = extract(GAME_CPP, "void CGameClient::OnDummyDisconnect()")
controls_reset = extract(CONTROLS_CPP, "void CControls::OnReset()")
fast_input_reset = extract(CONTROLS_CPP, "void CControls::ResetFastInput(int Dummy)")
check_new_input = extract(CONTROLS_CPP, "bool CControls::CheckNewInput()")
fast_input_active = extract(GAME_CPP, "bool CGameClient::FastInputActive(")
prediction_ticks = extract(GAME_CPP, "int CGameClient::GetFastInputPredictionTicks()")
apply_offset = extract(GAME_CPP, "void CGameClient::ApplyFastInputOffset(")
read_fast_input = extract(GAME_CPP, "bool CGameClient::ReadFastInputPos(")
get_smooth_pos = extract(GAME_CPP, "vec2 CGameClient::GetSmoothPos(")
get_fast_input_pos = extract(GAME_CPP, "vec2 CGameClient::GetFastInputPos(")
get_freeze_pos = extract(GAME_CPP, "vec2 CGameClient::GetFreezePos(")
novapilot_tick_offset = extract(GAME_CPP, "float CGameClient::TcNovaPilotTickOffset(")
novapilot_sample_pos = extract(GAME_CPP, "void CGameClient::TcNovaPilotSamplePos(")
on_predict = extract(GAME_CPP, "void CGameClient::OnPredict(")
tater_plus_sample = extract(GAME_CPP, "vec2 CGameClient::TcTaterPlusSamplePos(")
cloud_plus_sample = extract(GAME_CPP, "vec2 CGameClient::TcCloudPlusSamplePos(")
update_rendered = extract(GAME_CPP, "void CGameClient::UpdateRenderedCharacters()")

check(
    "PreInput ring is partitioned by physical connection",
    "m_aaPreInputs[NUM_DUMMIES][200]" in GAME_H,
)
check(
    "PreInput is handled before the dummy early return",
    early_preinput >= 0 and dummy_return >= 0 and early_preinput < dummy_return,
)
early_block = on_message[early_preinput:dummy_return] if early_preinput >= 0 and dummy_return >= 0 else ""
check(
    "early PreInput handling records connection capability",
    "m_aReceivedPreInput[Conn] = true" in early_block,
)
check(
    "early PreInput handling writes the connection-specific ring",
    "m_aaPreInputs[Conn]" in early_block,
)
check(
    "PreInput is not handled again after the dummy early return",
    late_preinput < 0,
)
check(
    "prediction reads PreInput from the active physical connection",
    "m_aaPreInputs[g_Config.m_ClDummy]" in apply_preinputs,
)
check(
    "client reset invalidates every connection-specific PreInput ring",
    "m_aaPreInputs" in client_reset and client_reset.count("for(auto &") >= 2,
)
check(
    "F smoothing state is partitioned by connection",
    all(name in GAME_H for name in ("m_aFInputExtra[NUM_DUMMIES]", "m_aFInputGameTick[NUM_DUMMIES]", "m_aFInputLastTime[NUM_DUMMIES]", "m_aFInputValid[NUM_DUMMIES]")),
)
check(
    "controls expose a per-connection fast-input reset",
    "void ResetFastInput(int Dummy);" in CONTROLS_H and "void CControls::ResetFastInput(int Dummy)" in CONTROLS_CPP,
)
check(
    "fast-input action latches are partitioned by physical connection",
    "m_FastInputHookAction[NUM_DUMMIES]" in CONTROLS_H
    and "m_FastInputFireAction[NUM_DUMMIES]" in CONTROLS_H
    and "m_aModeFastInputHookAction[NUM_FAST_INPUT_MODES][NUM_DUMMIES]" in CONTROLS_H
    and "m_aModeFastInputFireAction[NUM_FAST_INPUT_MODES][NUM_DUMMIES]" in CONTROLS_H,
)
check(
    "per-connection fast-input reset clears only that connection action latches",
    all(token in fast_input_reset for token in (
        "m_FastInputHookAction[Dummy] = false",
        "m_FastInputFireAction[Dummy] = false",
        "aModeHookActions[Dummy] = false",
        "aModeFireActions[Dummy] = false",
    )),
)
check(
    "full controls reset clears every fast-input connection slot",
    "ResetFastInput(0);" in controls_reset and "ResetFastInput(1);" in controls_reset,
)
check(
    "every fast-input mode transition forces one reprediction",
    re.search(r"bool\s+NewInput\s*=\s*Mode\s*!=\s*m_ActiveFastInputMode\s*;", check_new_input) is not None,
)
check(
    "dummy disconnect clears connection capability and ring",
    "m_aReceivedPreInput[1] = false" in dummy_disconnect and "m_aaPreInputs[1]" in dummy_disconnect,
)
check(
    "dummy disconnect releases ordinary and fast input for connection 1",
    "m_Controls.ResetInput(1);" in dummy_disconnect
    and "m_Controls.m_aInputData[1].m_Hook = 0;" in dummy_disconnect
    and "m_Controls.ResetFastInput(1);" in dummy_disconnect,
)
check(
    "dummy disconnect clears fast-input and Ancient connection state",
    "m_Controls.ResetFastInput(1);" in dummy_disconnect
    and "m_aAncientInputState[1] = {}" in dummy_disconnect
    and "m_aLightAncientInputState[1] = {}" in dummy_disconnect,
)
check(
    "dummy disconnect clears F smoothing state for connection 1",
    all(name in dummy_disconnect for name in ("m_aFInputExtra[1]", "m_aFInputGameTick[1]", "m_aFInputLastTime[1]", "m_aFInputValid[1]")),
)
check(
    "dummy disconnect clears every actual dummy send cache",
    all(name in dummy_disconnect for name in ("m_DummyInput = {}", "m_HammerInput = {}", "m_DummyFire = 0")),
)

improved_block_start = GAME_CPP.index("// New antiping smoothing")
improved_block_end = GAME_CPP.index("void CGameClient::UpdateRenderedCharacters()", improved_block_start)
improved_antiping = GAME_CPP[improved_block_start:improved_block_end]
player_loop = improved_antiping[improved_antiping.index("for(int i = 0; i < MAX_CLIENTS; i++)"):]
check(
    "Improved AntiPing computes one loop-invariant game tick without static state",
    "static int s_PrevGameTick" not in improved_antiping
    and player_loop.find("int GameTick =") < 0
    and improved_antiping.find("const int GameTick =") >= 0,
)

check(
    "Meow+ remains mode 18 and its input cache slot is still available",
    "tc_fast_input_mode, 0, 0, 20" in CONFIG_H
    and "static constexpr int NUM_FAST_INPUT_MODES = 21;" in CONTROLS_H
    and all(f"Mode == {mode}" in check_new_input for mode in (1, 18)),
)
check(
    "Meow+ amount and others settings are independent and default off",
    "MACRO_CONFIG_FLOAT(TcMeowPlusInput, tc_meow_plus_input, 0.0f, 0.0f, 5.0f, CFGFLAG_CLIENT | CFGFLAG_SAVE" in CONFIG_H
    and "MACRO_CONFIG_INT(TcMeowPlusInputOthers, tc_meow_plus_input_others, 0, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE" in CONFIG_H,
)
check(
    "Meow+ has its own activation, prediction amount and float-tick offset",
    "case 18:" in fast_input_active and "m_TcMeowPlusInput > 0" in fast_input_active
    and "case 18:" in prediction_ticks and "m_TcMeowPlusInput" in prediction_ticks
    and "case 18:" in apply_offset and "OffsetAbsolute(g_Config.m_TcMeowPlusInput" in apply_offset,
)
check(
    "Meow+ follows Meow DirectAim and uses an independent cached mode slot",
    "Mode == 1 || Mode == 18" in check_new_input
    and "m_aaModeFastInput[NUM_FAST_INPUT_MODES][NUM_DUMMIES]" in CONTROLS_H,
)
check(
    "Meow+ retains Meow normal and freeze smoothing with strict prediction slots",
    "Mode == 18" in get_smooth_pos and "Mode == 18" in get_fast_input_pos
    and "Mode == 18" in get_freeze_pos
    and "Mode == 18" in read_fast_input and "FastInputActive(ClientId, false)" in read_fast_input,
)
check(
    "Meow+ is selectable and its menu edits only Meow+ settings",
    "16, 17, 18" in MENUS_CPP and 'TCLocalize("Meow+")' in MENUS_CPP
    and "case 18:" in MENUS_CPP and "m_TcMeowPlusInput" in MENUS_CPP
    and "m_TcMeowPlusInputOthers" in MENUS_CPP,
)
check(
    "Meow+ others switch has a documented checkbox tooltip",
    '{&g_Config.m_TcMeowPlusInputOthers, "Apply the selected fast-input prediction to other players."}' in HELP_CPP,
)
check(
    "production-function fixture exercises Meow+ and original Meow independently",
    'init(Client, 18)' in INPUT_FIXTURE
    and '"Meow+ displays its own two-tick sample"' in INPUT_FIXTURE
    and '"Meow+ ignores original Meow and Tater amounts"' in INPUT_FIXTURE
    and '"original Meow uses its original amount"' in INPUT_FIXTURE
    and '"Meow+ others switch enables remote display sample"' in INPUT_FIXTURE,
)
check(
    "NovaPilot+ is appended as mode 19 without moving the reserved mode 4",
    "tc_fast_input_mode, 0, 0, 20" in CONFIG_H
    and "NUM_FAST_INPUT_MODES = 21" in CONTROLS_H
    and "4 为历史空位" in CONFIG_H
    and "m_ActiveFastInputMode = Mode" in check_new_input,
)
check(
    "NovaPilot+ follows NovaPilot mode-switch latch reset without changing Tater+ or Meow+",
    "if(((Mode >= 12 && Mode <= 16) || Mode == 19) && Mode != m_ActiveFastInputMode)" in check_new_input
    and check_new_input.index("std::fill(std::begin(m_aModeFastInputHookAction[Mode])") < check_new_input.index("m_ActiveFastInputMode = Mode")
    and check_new_input.index("std::fill(std::begin(m_aModeFastInputFireAction[Mode])") < check_new_input.index("m_ActiveFastInputMode = Mode"),
)
check(
    "NovaPilot+ saves five independent settings with NovaPilot defaults",
    all(fragment in CONFIG_H for fragment in (
        "TcNovapilotPlusInput, tc_novapilot_plus_input, 100, 0, 300",
        "TcNovapilotPlusInputOthers, tc_novapilot_plus_input_others, 0, 0, 1",
        "TcNovapilotPlusJitter, tc_novapilot_plus_jitter, 1, 0, 1",
        "TcNovapilotPlusCurved, tc_novapilot_plus_curved, 1, 0, 1",
        "TcNovapilotPlusClamp, tc_novapilot_plus_clamp, 1, 0, 1",
    )) and all("CFGFLAG_CLIENT | CFGFLAG_SAVE" in CONFIG_H[CONFIG_H.index(fragment):CONFIG_H.index(fragment) + 180]
               for fragment in ("TcNovapilotPlusInput,", "TcNovapilotPlusInputOthers,", "TcNovapilotPlusJitter,", "TcNovapilotPlusCurved,", "TcNovapilotPlusClamp,")),
)
check(
    "NovaPilot+ uses its independent activation, prediction and offset settings",
    "case 19:" in fast_input_active and "m_TcNovapilotPlusInput" in fast_input_active
    and "case 19:" in prediction_ticks and "TcNovaPilotTickOffset()" in prediction_ticks
    and "Mode == 19" in get_fast_input_pos
    and "case 19:" in apply_offset
    and "m_TcNovapilotPlusInput" in novapilot_tick_offset,
)
check(
    "NovaPilot+ uses snapshot horizon, strict slots and both render sampling paths",
    "Mode == 19" in extract(GAME_CPP, "bool CGameClient::IsSnapshotInputMode()")
    and "FastInputMode() == 19" in extract(GAME_CPP, "int CGameClient::SnapshotInputMaxTick(")
    and "Mode == 0 || (Mode >= 8 && Mode <= 17) || Mode == 19" in read_fast_input
    and '"NovaPilot+ rejects stale current slot"' in INPUT_FIXTURE
    and '"NovaPilot+ rejects tick beyond prediction horizon"' in INPUT_FIXTURE
    and '"Meow+ inactive remote keeps tolerant prediction slots"' in INPUT_FIXTURE
    and "Mode == 19" in get_fast_input_pos and "TcNovaPilotSamplePos" in get_fast_input_pos
    and "Mode == 19" in get_freeze_pos and "TcNovaPilotSamplePos" in get_freeze_pos
    and "Plus ? g_Config.m_TcNovapilotPlusCurved" in novapilot_sample_pos
    and "Plus ? g_Config.m_TcNovapilotPlusClamp" in novapilot_sample_pos,
)
check(
    "NovaPilot+ is selectable with independent UI controls and localized labels",
    "19" in MENUS_CPP and 'TCLocalize("NovaPilot+")' in MENUS_CPP
    and "case 19:" in MENUS_CPP and all(name in MENUS_CPP for name in (
        "m_TcNovapilotPlusInput", "m_TcNovapilotPlusJitter", "m_TcNovapilotPlusCurved",
        "m_TcNovapilotPlusClamp", "m_TcNovapilotPlusInputOthers",
    )) and "NovaPilot+\n==" in LANGUAGE,
)
check(
    "NovaPilot+ controls have dedicated tooltip help and production behavior coverage",
    all(f"&g_Config.m_Tc{name}" in HELP_CPP for name in (
        "NovapilotPlusJitter", "NovapilotPlusCurved", "NovapilotPlusClamp", "NovapilotPlusInputOthers",
    )) and 'init(Client, 19)' in INPUT_FIXTURE
    and '"NovaPilot+ uses its own configured amount"' in INPUT_FIXTURE
    and '"NovaPilot+ settings do not alter NovaPilot"' in INPUT_FIXTURE
    and '"NovaPilot+ others switch enables remote sampling"' in INPUT_FIXTURE,
)
check(
    "Cloud+ extends the mode bound and cache capacity without renumbering existing modes",
    "tc_fast_input_mode, 0, 0, 20" in CONFIG_H
    and "NUM_FAST_INPUT_MODES = 21" in CONTROLS_H
    and "19=NovaPilot+ 20=Cloud+" in CONFIG_H
    and "4 为历史空位" in CONFIG_H
    and "Mode >= NUM_FAST_INPUT_MODES" in check_new_input,
)
check(
    "Cloud and Cloud+ save separate zero-default hundredth-tick amounts and others switches",
    all(fragment in CONFIG_H for fragment in (
        "TcCloudInput, tc_cloud_input, 0, 0, 500, CFGFLAG_CLIENT | CFGFLAG_SAVE",
        "TcCloudInputOthers, tc_cloud_input_others, 0, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE",
        "TcCloudPlusInput, tc_cloud_plus_input, 0, 0, 500, CFGFLAG_CLIENT | CFGFLAG_SAVE",
        "TcCloudPlusInputOthers, tc_cloud_plus_input_others, 0, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE",
    )),
)
check(
    "Cloud+ follows Cloud DirectAim on both connections, not NovaPilot switch clearing",
    "Mode == 11 || Mode == 20" in check_new_input
    and "const bool ActiveOnly = Mode == 3 || Mode == 5 || Mode == 9;" in check_new_input
    and "if(((Mode >= 12 && Mode <= 16) || Mode == 19) && Mode != m_ActiveFastInputMode)" in check_new_input
    and "m_aaModeFastInput[NUM_FAST_INPUT_MODES][NUM_DUMMIES]" in CONTROLS_H,
)
mode_values = re.search(r"s_vModeValues = \{([^}]+)\}", MENUS_CPP)
mode_names = re.search(r"s_vModeNames = \{([^}]+)\}", MENUS_CPP)
check(
    "Cloud+ is appended to the selector without changing earlier mode values or labels",
    mode_values is not None
    and [int(value) for value in mode_values[1].split(",")] == [0, 6, 3, 1, 2, 5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20]
    and mode_names is not None
    and re.findall(r'TCLocalize\("([^"]+)"\)', mode_names[1]) == [
        "Tater", "Ancient", "Next", "Meow", "Snow", "Salatik", "F", "Best", "Saiko", "Delta", "Cloud",
        "Light", "Azure", "BestClient-Light Ancient", "Fast (JuKKi)", "NovaPilot", "Tater+", "Meow+", "NovaPilot+", "Cloud+",
    ],
)
check(
    "Cloud+ menu controls only edit its own settings and retain Cloud slider units",
    bool(re.search(r'case 20:[^:]*?DoSliderWithDividedValue\(&g_Config\.m_TcCloudPlusInput, &g_Config\.m_TcCloudPlusInput, &Button, TCLocalize\("Cloud\+ input"\), 0, 500, 100, " ticks"\);', MENUS_CPP))
    and 'case 20: DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_TcCloudPlusInputOthers, TCLocalize("Cloud+ input others"), &g_Config.m_TcCloudPlusInputOthers, &Column, LineSize); break;' in MENUS_CPP,
)
check(
    "Cloud+ labels and its dedicated others tooltip are translated",
    all(label + "\n== " in LANGUAGE for label in ("Cloud+", "Cloud+ input", "Cloud+ input others", "Apply Cloud+ prediction to other players."))
    and '{&g_Config.m_TcCloudPlusInputOthers, "Apply Cloud+ prediction to other players."}' in HELP_CPP,
)
check(
    "snapshot timing diagnostics are session-only and default disabled",
    "MACRO_CONFIG_INT(TcSnapshotTimingDiag, tc_snapshot_timing_diag, 0, 0, 1, CFGFLAG_CLIENT," in CONFIG_H,
)
check(
    "Tater+/Cloud+ prediction timing wiring is opt-in and counts extra tick work",
    "g_Config.m_TcFastInputDiag != 0 && g_Config.m_TcFastInput != 0 && (FastInputMode() == 17 || FastInputMode() == 20)" in on_predict
    and "const int64_t PredictionStart = CollectTaterPlusPerf ? time_get_nanoseconds().count() : 0;" in on_predict
    and "const int64_t ExtraTickStart = MeasureExtraTick ? time_get_nanoseconds().count() : 0;" in on_predict
    and "constexpr int64_t PerfFrequency = 1000000000;" in on_predict
    and "MeasureExtraTick = CollectTaterPlusPerf && Tick > FinalTickRegular" in on_predict
    and "m_PredictedWorld.Tick();" in on_predict
    and "RecordPrediction();" in on_predict,
)
check(
    "Tater+ sampling diagnostics count cache work and fallback reasons only for the local tee",
    "ClientId == m_Snap.m_LocalClientId" in tater_plus_sample
    and "FastInputMode() == 17" in tater_plus_sample
    and "++HazardChecks" in tater_plus_sample
    and "TileReads += 2" in tater_plus_sample
    and "++TileCacheHits" in tater_plus_sample
    and "AddSample(" in tater_plus_sample,
)
check(
    "Tater+ uses the safety sampler on ordinary and freeze-adjusted clocks",
    "Mode == 17" in get_fast_input_pos and "TcTaterPlusSamplePos(ClientId, Tick, Intra, Pos)" in get_fast_input_pos
    and "Mode == 17" in get_freeze_pos and "TcTaterPlusSamplePos(ClientId, Tick, Intra, Regular)" in get_freeze_pos,
)
check(
    "Tater+ emits one-second aggregate diagnostics without player identity",
    '"[DEBUG-TATER-PERF]' in update_rendered
    and "Stats.ReadyToLog(Now, Frequency)" in update_rendered
    and "m_MaxFrameDelta" in update_rendered
    and "m_MaxPredictionDifference" in update_rendered
    and "m_HookState" in update_rendered
    and "BreakFrameSequence();" in update_rendered,
)

check(
    "Tater+ frame diagnostics break continuity even when background rendering is skipped",
    "TcTaterPlusUpdateDiagState();" in extract(GAME_CPP, "void CGameClient::OnUpdate()")
    and "TcTaterPlusUpdateDiagState();" in update_rendered
    and "TcTaterPlusUpdateDiagState();" in extract(GAME_CPP, "void CGameClient::OnNewSnapshot(")
    and "Stats.BreakFrameSequence();" in extract(GAME_CPP, "void CGameClient::OnDummySwap()")
    and "for(auto &Stats : m_aTaterPlusPerfStats)\n\t\tStats = {};" in extract(GAME_CPP, "void CGameClient::OnReset()"),
)
check(
    "Tater+ sample timing reads an uncached clock only while diagnostics are enabled",
    "const int64_t SampleStart = CollectPerf ? time_get_nanoseconds().count() : 0;" in tater_plus_sample
    and "constexpr int64_t PerfFrequency = 1000000000;" in tater_plus_sample
    and "const int64_t End = time_get_nanoseconds().count();" in tater_plus_sample,
)

check(
    "Plus FRAME diagnostics share render IDs and only Tater+/Cloud+ claim measured work",
    "Mode != 17 && Mode != 18 && Mode != 19 && Mode != 20" in extract(GAME_CPP, "bool CGameClient::TcTaterPlusUpdateDiagState()")
    and "Stats.SetMode(Mode);" in extract(GAME_CPP, "bool CGameClient::TcTaterPlusUpdateDiagState()")
    and "mode=%d ahead_ticks=%.3f" in update_rendered
    and "fallback_flags=%d render_id=%llu predict_includes_extra=1" in update_rendered
    and "Client()->RenderFrameId()" in update_rendered
    and "const bool MeasuredWork = FastInputMode() == 17 || FastInputMode() == 20;" in update_rendered
    and all(f"MeasuredWork ? Frame.m_{field} : -1" in update_rendered for field in ("PredictionUs", "ExtraUs", "SampleUs"))
    and "if(TaterPlusPerfEnabled && MeasuredWork)" in update_rendered
    and "FastInput::FinitePos(Pos) && FastInput::FinitePos(RegularPos)" in update_rendered,
)
check(
    "Cloud+ timing wiring measures its own local sampler branches and cache work",
    "ClientId == m_Snap.m_LocalClientId && g_Config.m_TcFastInputDiag != 0 && g_Config.m_TcFastInput != 0 && FastInputMode() == 20" in cloud_plus_sample
    and "const int64_t SampleStart = CollectPerf ? time_get_nanoseconds().count() : 0;" in cloud_plus_sample
    and "SampleDiag(true)" in cloud_plus_sample
    and "AddSample(" in cloud_plus_sample
    and all(counter in cloud_plus_sample for counter in ("++HazardChecks", "TileReads += 2", "++TileCacheHits"))
    and all(f"CTaterPlusSampleDiag::{reason}" in cloud_plus_sample for reason in ("INVALID_SLOTS", "HAZARD", "NONFINITE", "INVALID_PATH"))
    and "hook=%d mode=%d predict_includes_extra=1" in update_rendered,
)
check(
    "Plus sample details are collected only during the current local rendered frame",
    "m_CollectSample = TaterPlusPerfEnabled;" in update_rendered
    and "m_CollectSample = false;" in update_rendered
    and "g_Config.m_TcFastInputDiag != 0 ?" in apply_offset
    and "SampleDiag(ClientId == m_Snap.m_LocalClientId)" in apply_offset
    and "pDiag->RecordOffset(BaseTick, BaseIntra, Tick, Intra);" in apply_offset
    and "CTaterPlusSampleDiag::INVALID_SLOTS" in get_smooth_pos
    and "CTaterPlusSampleDiag::INVALID_SLOTS" in get_freeze_pos,
)
check(
    "Nova diagnostics preserve const sampling and record real fallback branches",
    "FastInput::CTaterPlusSampleDiag *pDiag) const" in novapilot_sample_pos
    and "TcNovaPilotSamplePos(ClientId, Tick, Intra, Pos, pDiag);" in get_fast_input_pos
    and "TcNovaPilotSamplePos(ClientId, Tick, Intra, Pos, pDiag);" in get_freeze_pos
    and "pDiag ? &CurveFallback : nullptr" in novapilot_sample_pos
    and all(f"CTaterPlusSampleDiag::{reason}" in novapilot_sample_pos for reason in ("INVALID_SLOTS", "CURVE_SLOTS", "CURVE_REJECTED", "NONFINITE", "CLAMP", "FREEZE")),
)

failures = [name for name, passed in checks if not passed]
print(f"checks={len(checks)} failures={len(failures)}")
if failures:
    print("FAILED INVARIANTS:")
    for name in failures:
        print(f"- {name}")
    raise SystemExit(1)
raise SystemExit(0)
