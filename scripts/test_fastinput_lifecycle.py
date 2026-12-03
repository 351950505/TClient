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
on_predict = extract(GAME_CPP, "void CGameClient::OnPredict(")
tater_plus_sample = extract(GAME_CPP, "vec2 CGameClient::TcTaterPlusSamplePos(")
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
    "Meow+ is appended at mode 18 and preserves the reserved mode 4",
    "tc_fast_input_mode, 0, 0, 18" in CONFIG_H
    and "static constexpr int NUM_FAST_INPUT_MODES = 19;" in CONTROLS_H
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
    "snapshot timing diagnostics are session-only and default disabled",
    "MACRO_CONFIG_INT(TcSnapshotTimingDiag, tc_snapshot_timing_diag, 0, 0, 1, CFGFLAG_CLIENT," in CONFIG_H,
)
check(
    "Tater+ prediction timings are opt-in and count extra tick work",
		"g_Config.m_TcFastInputDiag != 0 && g_Config.m_TcFastInput != 0 && FastInputMode() == 17" in on_predict
    and "const int64_t PredictionStart = CollectTaterPlusPerf ? time_get() : 0;" in on_predict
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

failures = [name for name, passed in checks if not passed]
print(f"checks={len(checks)} failures={len(failures)}")
if failures:
    print("FAILED INVARIANTS:")
    for name in failures:
        print(f"- {name}")
    raise SystemExit(1)
raise SystemExit(0)
