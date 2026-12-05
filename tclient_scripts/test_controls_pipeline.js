// Runs the actual input collection/reset/accessor bodies with checked array indexing.
// Client/network stubs are limited to mode selection; array sizes come from controls.h.
// Usage: node test_controls_pipeline.js --output <build-dir> [--source-ref <git-ref>]
const fs = require('fs');
const cp = require('child_process');
const path = require('path');
const root = path.resolve(__dirname, '..').replaceAll('\\', '/');
const index = process.argv.indexOf('--output');
if(index < 0 || !process.argv[index + 1]) throw Error('--output is required');
const work = path.resolve(process.argv[index + 1]).replaceAll('\\', '/');
fs.mkdirSync(work, {recursive: true});
const refIndex = process.argv.indexOf('--source-ref');
function readSource(file) {
    if(refIndex < 0) return fs.readFileSync(root + '/' + file, 'utf8');
    const result = cp.spawnSync('git', ['-C', root, 'show', process.argv[refIndex + 1] + ':' + file], {encoding: 'utf8'});
    if(result.status !== 0) throw Error(result.stderr);
    return result.stdout;
}
const header = readSource('src/game/client/components/controls.h');
const source = readSource('src/game/client/components/controls.cpp');
function body(name) {
    const start = source.indexOf('void CControls::' + name + '(') >= 0 ? source.indexOf('void CControls::' + name + '(') : source.indexOf('bool CControls::' + name + '(');
    if(start < 0) throw Error(name);
    const open = source.indexOf('{', start);
    let end = open + 1, depth = 1;
    while(depth && end < source.length) { if(source[end] === '{') ++depth; if(source[end] === '}') --depth; ++end; }
    return source.slice(start, end);
}
let fields = header.slice(header.indexOf('\tCNetObj_PlayerInput m_aFastInput'), header.indexOf('\n\tCControls();'));
fields = fields.replace(/(CNetObj_PlayerInput|bool) (m_\w+)\[([^\]]+)\]\[([^\]]+)\] = \{\};/g, 'Checked<Checked<$1, $4>, $3> $2{};');
fields = fields.replace(/(CNetObj_PlayerInput|bool) (m_\w+)\[([^\]]+)\] = \{\};/g, 'Checked<$1, $3> $2{};');
const accessors = header.split(/\r?\n/).filter(line => line.includes('GetFastInput(int Dummy)')).join('\n');
const bodies = [body('ResetFastInput'), body('CheckNewInput')].join('\n');
const fieldsUsed = [...new Set(bodies.match(/g_Config\.m_\w+/g))].map(s => s.slice(9));
const cpp = `#include <array>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <iterator>
constexpr int NUM_DUMMIES=2;
struct CNetObj_PlayerInput { int m_Direction=0,m_Hook=0,m_Fire=0,m_Jump=0,m_NextWeapon=0,m_PrevWeapon=0,m_WantedWeapon=0,m_TargetX=0,m_TargetY=0; bool operator==(const CNetObj_PlayerInput&)const=default; };
struct vec2 { float x=0,y=0; };
template<class T,size_t N> struct Checked { std::array<T,N> data{}; T&operator[](size_t i){return data.at(i);}const T&operator[](size_t i)const{return data.at(i);}operator T*(){return data.data();}auto begin(){return data.begin();}auto end(){return data.end();} };
struct {${fieldsUsed.map(f => 'int ' + f + '=0;').join('')}} g_Config;
struct FakeGame { int mode=0; bool active=true; struct{int m_LocalClientId=0;}m_Snap; int FastInputMode(){return mode;} bool FastInputActive(int,bool){return active;} };
class CControls { public:
${fields}
FakeGame game; FakeGame*GameClient(){return &game;}
CNetObj_PlayerInput m_aInputData[2]{},m_aLastData[2]{};
int m_aInputDirectionLeft[2]{},m_aInputDirectionRight[2]{};vec2 m_aMousePos[2]{};
void ResetFastInput(int Dummy); bool CheckNewInput();
${accessors}
};
${bodies}
void Require(bool condition, const char *message) { if(!condition) throw std::runtime_error(message); }
int main()
{
    int failed=0,cases=0;
    const auto Run = [&](const char *name, int mode, int dummy, auto test) {
        ++cases;
        try { test(); }
        catch(const std::exception &e) { ++failed; std::cout<<"FAIL "<<name<<" mode="<<mode<<" dummy="<<dummy<<" "<<e.what()<<"\\n"; }
    };
    // Keep every existing mode (4 remains unused) and the independent caches.
    for(int mode : {0,1,2,3,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20}) for(int dummy : {0,1})
        Run("collect/reset/switch", mode, dummy, [&] {
            CControls c; c.game.mode=mode; g_Config={}; g_Config.m_ClDummy=dummy;
            c.m_aInputData[dummy].m_Hook=1; c.m_aInputData[dummy].m_Fire=1;
            c.m_aMousePos[dummy]={32,48}; c.m_aInputDirectionLeft[dummy]=1;
            c.CheckNewInput(); auto &input=c.GetFastInput(dummy);
            Require(input.m_Direction==-1 && input.m_Hook==1, "wrong collected input");
            Require(c.m_ActiveFastInputMode==mode, "valid mode fell back");
            const CControls &read=c; Require(read.GetFastInput(dummy)==input, "const accessor mismatch");
            const auto other=c.GetFastInput(!dummy); c.ResetFastInput(dummy);
            Require(c.GetFastInput(dummy)==CNetObj_PlayerInput{}, "reset left input");
            Require(c.GetFastInput(!dummy)==other, "reset crossed dummy");
            for(int next : {16,15,0,14,16,17,18,19,0,19}) {
                const bool changed=next!=c.m_ActiveFastInputMode;
                c.game.mode=next; const bool repredict=c.CheckNewInput();
                Require(!changed || repredict, "mode transition did not repredict");
                Require(c.m_ActiveFastInputMode==next, "mode transition selected wrong cache");
                (void)c.GetFastInput(dummy);
            }
        });
    for(int mode : {-1,21,999}) for(int dummy : {0,1})
        Run("invalid mode", mode, dummy, [&] {
            CControls c; g_Config={}; g_Config.m_ClDummy=dummy; c.game.mode=mode;
            c.CheckNewInput(); Require(c.m_ActiveFastInputMode==0, "invalid mode not reset");
            c.m_ActiveFastInputMode=mode;
            Require(&c.GetFastInput(dummy)==&c.m_aFastInput[dummy], "invalid accessor did not fall back");
            const CControls &read=c;
            Require(&read.GetFastInput(dummy)==&read.m_aFastInput[dummy], "invalid const accessor did not fall back");
        });
    for(int mode : {11,20}) for(int dummy : {0,1}) for(bool subtick : {false,true}) for(bool fire : {false,true}) for(bool released : {false,true})
        Run("Cloud direct aim/actions", mode, dummy, [&] {
            CControls c; g_Config={}; g_Config.m_ClDummy=dummy; g_Config.m_ClSubTickAiming=subtick; c.game.mode=mode;
            c.m_aInputData[dummy].m_TargetX=16; c.m_aInputData[dummy].m_TargetY=24;
            c.m_aInputData[!dummy].m_TargetX=112; c.m_aInputData[!dummy].m_TargetY=120;
            c.m_aInputData[!dummy].m_Hook=1; c.m_aInputData[!dummy].m_Fire=3;
            if(fire) c.m_aInputData[dummy].m_Fire=1; else c.m_aInputData[dummy].m_Hook=1;
            c.m_aMousePos[dummy]={32,48}; c.CheckNewInput();
            Require(c.GetFastInput(dummy).m_TargetX==(subtick ? 32 : 16) && c.GetFastInput(dummy).m_TargetY==(subtick ? 48 : 24), "Cloud must use DirectAim, not action latches");
            Require(c.GetFastInput(!dummy)==c.m_aInputData[!dummy], "Cloud must collect the inactive connection");
            c.m_aMousePos[dummy]={64,80};
            Require(!c.CheckNewInput(), "Cloud aim-only movement must not repredict");
            Require(c.GetFastInput(dummy).m_TargetX==(subtick ? 64 : 16), "Cloud held action changed DirectAim semantics");
            if(released) { if(fire) c.m_aInputData[dummy].m_Fire=2; else c.m_aInputData[dummy].m_Hook=0; }
            c.m_aInputData[dummy].m_TargetX=96; c.m_aInputData[dummy].m_TargetY=104;
            c.m_aMousePos[dummy]={128,144};
            Require(c.CheckNewInput()==bool(released), "Cloud hold/release reprediction changed");
            Require(c.GetFastInput(dummy).m_Hook==c.m_aInputData[dummy].m_Hook && c.GetFastInput(dummy).m_Fire==c.m_aInputData[dummy].m_Fire, "Cloud held or released action lost");
            Require(c.GetFastInput(dummy).m_TargetX==(subtick ? 128 : 96) && c.GetFastInput(dummy).m_TargetY==(subtick ? 144 : 104), "Cloud release direction latched");
            const auto other=c.GetFastInput(!dummy); c.ResetFastInput(dummy);
            Require(c.GetFastInput(dummy)==CNetObj_PlayerInput{} && c.GetFastInput(!dummy)==other, "Cloud reset crossed connections or left input");
        });
    for(int mode : {11,20}) for(int dummy : {0,1}) for(bool subtick : {false,true}) for(bool released : {false,true})
        Run("Cloud independent switch", mode, dummy, [&] {
            CControls c; g_Config={}; g_Config.m_ClDummy=dummy; g_Config.m_ClSubTickAiming=subtick; c.game.mode=mode;
            c.m_aInputData[dummy].m_Hook=1; c.m_aInputData[dummy].m_Fire=1;
            c.m_aInputData[dummy].m_TargetX=16; c.m_aMousePos[dummy]={32,48}; c.CheckNewInput();
            const auto original=c.GetFastInput(dummy); const int next=mode==11 ? 20 : 11;
            for(int conn : {0,1}) {
                c.m_aModeFastInputHookAction[mode][conn]=true; c.m_aModeFastInputFireAction[mode][conn]=true;
                c.m_aModeFastInputHookAction[next][conn]=true; c.m_aModeFastInputFireAction[next][conn]=true;
            }
            c.game.mode=next; c.m_aInputData[dummy].m_TargetX=64; c.m_aMousePos[dummy]={80,96};
            if(released) { c.m_aInputData[dummy].m_Hook=0; c.m_aInputData[dummy].m_Fire=2; }
            Require(c.CheckNewInput() && c.m_ActiveFastInputMode==next, "Cloud switch did not select independent mode");
            Require(&c.GetFastInput(dummy)==&c.m_aaModeFastInput[next][dummy], "Cloud switch used shared cache");
            Require(c.m_aaModeFastInput[mode][dummy]==original, "Cloud switch overwrote previous cache");
            Require(c.GetFastInput(dummy).m_TargetX==(subtick ? 80 : 64), "Cloud switch lost direct aim");
            Require(c.GetFastInput(dummy).m_Hook==(released ? 0 : 1) && c.GetFastInput(dummy).m_Fire==(released ? 2 : 1), "Cloud switch lost held/released actions");
            const auto other=c.GetFastInput(dummy); c.game.mode=mode;
            Require(c.CheckNewInput() && c.GetFastInput(dummy)==other, "Cloud return reused stale input");
            Require(c.m_aaModeFastInput[next][dummy]==other, "Cloud return overwrote other cache");
            for(int conn : {0,1}) for(int cached : {11,20})
                Require(c.m_aModeFastInputHookAction[cached][conn] && c.m_aModeFastInputFireAction[cached][conn], "Cloud switch must not use NovaPilot clear-lock behavior");
            c.game.active=false;
            Require(c.CheckNewInput() && c.m_ActiveFastInputMode==0, "disabled Cloud did not fall back");
        });
    for(int mode : {0,17}) for(int dummy : {0,1}) for(int subtick : {0,1}) for(int fire : {0,1})
        Run("action latch", mode, dummy, [&] {
            CControls c; g_Config={}; g_Config.m_ClDummy=dummy; g_Config.m_ClSubTickAiming=subtick;
            c.game.mode=mode; c.m_aMousePos[dummy]={32,48};
            c.CheckNewInput();
            Require(c.GetFastInput(dummy).m_TargetX==32, "free aim not collected");
            c.m_aMousePos[dummy]={64,80}; c.CheckNewInput();
            Require(c.GetFastInput(dummy).m_TargetX==64, "free aim not refreshed");
            if(fire) c.m_aInputData[dummy].m_Fire=1; else c.m_aInputData[dummy].m_Hook=1;
            Require(c.CheckNewInput(), "first action did not repredict");
            c.m_aMousePos[dummy]={96,112};
            Require(!c.CheckNewInput(), "latched aim caused reprediction");
            Require(c.GetFastInput(dummy).m_TargetX==64 && c.GetFastInput(dummy).m_TargetY==80, "latched aim refreshed");
            const bool latched=mode==0 ? (fire ? c.m_FastInputFireAction[dummy] : c.m_FastInputHookAction[dummy]) :
                (fire ? c.m_aModeFastInputFireAction[17][dummy] : c.m_aModeFastInputHookAction[17][dummy]);
            Require(latched, "action latch missing");
            Require(!c.m_FastInputHookAction[!dummy] && !c.m_FastInputFireAction[!dummy] &&
                !c.m_aModeFastInputHookAction[17][!dummy] && !c.m_aModeFastInputFireAction[17][!dummy], "latch crossed dummy");
            // A new action edge, unlike a held action, captures the new direction.
            if(fire) c.m_aInputData[dummy].m_Fire=2; else c.m_aInputData[dummy].m_Hook=0;
            c.CheckNewInput();
            if(fire) c.m_aInputData[dummy].m_Fire=3; else c.m_aInputData[dummy].m_Hook=1;
            Require(c.CheckNewInput(), "new action edge did not repredict");
            Require(c.GetFastInput(dummy).m_TargetX==96 && c.GetFastInput(dummy).m_TargetY==112, "new action edge kept stale aim");
        });
    for(int mode : {0,17}) for(int dummy : {0,1}) for(int subtick : {0,1}) for(int own : {0,1}) for(int other : {0,1})
        Run("independent repredict hook", mode, dummy, [&] {
            CControls c; g_Config={}; g_Config.m_ClDummy=dummy; g_Config.m_ClSubTickAiming=subtick;
            g_Config.m_TcFastInputRepredictHook=mode==0 ? own : other;
            g_Config.m_TcTaterPlusRepredictHook=mode==17 ? own : other;
            c.game.mode=mode; c.m_aInputData[dummy].m_Hook=1; c.m_aMousePos[dummy]={32,48}; c.CheckNewInput();
            c.m_aMousePos[dummy]={80,96}; const bool refresh=own && !subtick;
            Require(c.CheckNewInput()==refresh, "repredict switch isolation or subtick gate broken");
            Require(c.GetFastInput(dummy).m_TargetX==(refresh ? 80 : 32), "repredict aim incorrect");
            c.m_aLastData[dummy].m_Hook=1; c.m_aMousePos[dummy]={128,144};
            Require(!c.CheckNewInput(), "sent hook kept repredicting");
            Require(c.GetFastInput(dummy).m_TargetX==(refresh ? 80 : 32), "sent hook aim changed");
        });
    for(int mode : {16,19}) for(int dummy : {0,1}) for(int fire : {0,1}) for(int subtick : {0,1}) for(int released : {0,1})
        Run("NovaPilot mode reentry clears action latches", mode, dummy, [&] {
            CControls c; g_Config={}; g_Config.m_ClDummy=dummy; g_Config.m_ClSubTickAiming=subtick;
            c.game.mode=mode; c.m_aMousePos[dummy]={32,48}; c.CheckNewInput();
            if(fire) c.m_aInputData[dummy].m_Fire=1; else c.m_aInputData[dummy].m_Hook=1;
            Require(c.CheckNewInput(), "initial action did not repredict");
            Require(fire ? c.m_aModeFastInputFireAction[mode][dummy] : c.m_aModeFastInputHookAction[mode][dummy], "initial action not latched");
            c.m_aMousePos[dummy]={64,80}; c.CheckNewInput();
            Require(c.GetFastInput(dummy).m_TargetX==(subtick ? 64 : 32), "same-mode latch changed");
            const auto cached=c.GetFastInput(dummy);
            // 模拟另一个连接此前也留下了动作锁存。
            c.m_aModeFastInputHookAction[mode][!dummy]=true;
            c.m_aModeFastInputFireAction[mode][!dummy]=true;
            const int other=mode==16 ? 19 : 16;
            c.game.mode=other;
            Require(c.CheckNewInput(), "switch away did not repredict");
            Require(c.m_aaModeFastInput[mode][dummy]==cached, "switch away overwrote source cache");
            Require(fire ? c.m_aModeFastInputFireAction[mode][dummy] : c.m_aModeFastInputHookAction[mode][dummy], "switch away cleared source latch");
            if(released) {
                if(fire) c.m_aInputData[dummy].m_Fire=2; else c.m_aInputData[dummy].m_Hook=0;
                c.CheckNewInput();
            }
            const auto otherCached=c.GetFastInput(dummy);
            const bool otherHook=c.m_aModeFastInputHookAction[other][dummy];
            const bool otherFire=c.m_aModeFastInputFireAction[other][dummy];
            c.game.mode=mode; c.m_aMousePos[dummy]={128,144};
            Require(c.CheckNewInput(), "reentry did not repredict");
            Require(!c.m_aModeFastInputHookAction[mode][dummy] && !c.m_aModeFastInputFireAction[mode][dummy], "reentry retained stale active action latch");
            Require(!c.m_aModeFastInputHookAction[mode][!dummy] && !c.m_aModeFastInputFireAction[mode][!dummy], "reentry retained stale inactive action latch");
            Require(c.GetFastInput(dummy).m_TargetX==128 && c.GetFastInput(dummy).m_TargetY==144, "reentry retained stale aim");
            Require(c.m_aaModeFastInput[other][dummy]==otherCached && c.m_aModeFastInputHookAction[other][dummy]==otherHook && c.m_aModeFastInputFireAction[other][dummy]==otherFire, "reentry changed other mode state");
            if(!released) {
                if(fire) c.m_aInputData[dummy].m_Fire=2; else c.m_aInputData[dummy].m_Hook=0;
                c.CheckNewInput();
            }
            c.m_aMousePos[dummy]={160,176};
            if(fire) c.m_aInputData[dummy].m_Fire=3; else c.m_aInputData[dummy].m_Hook=1;
            Require(c.CheckNewInput(), "new action after reentry did not repredict");
            Require(fire ? c.m_aModeFastInputFireAction[mode][dummy] : c.m_aModeFastInputHookAction[mode][dummy], "new action after reentry not latched");
            c.m_aMousePos[dummy]={192,208}; c.CheckNewInput();
            Require(c.GetFastInput(dummy).m_TargetX==(subtick ? 192 : 160), "same-mode new action lost latch semantics");
        });
    for(int dummy : {0,1})
    {
        Run("Tater cache isolation", 17, dummy, [&] {
            CControls c; g_Config={}; g_Config.m_ClDummy=dummy;
            c.m_aInputData[dummy].m_Hook=1; c.m_aInputData[dummy].m_Fire=1;
            c.m_aMousePos[dummy]={32,48}; c.CheckNewInput(); const auto original=c.GetFastInput(dummy);
            c.game.mode=17; c.m_aMousePos[dummy]={64,80};
            Require(c.CheckNewInput(), "enter Tater+ did not repredict");
            Require(&c.GetFastInput(dummy)==&c.m_aaModeFastInput[17][dummy], "Tater+ did not use its own cache");
            Require(c.m_aFastInput[dummy]==original, "Tater+ overwrote Tater cache");
            Require(c.m_FastInputHookAction[dummy] && c.m_FastInputFireAction[dummy], "Tater+ cleared Tater latches");
            const auto plus=c.GetFastInput(dummy);
            c.game.mode=0; c.m_aMousePos[dummy]={96,112};
            Require(c.CheckNewInput(), "return to Tater did not repredict");
            Require(c.GetFastInput(dummy)==original, "return to Tater lost original latch");
            Require(c.m_aaModeFastInput[17][dummy]==plus, "Tater overwrote Tater+ cache");
            Require(c.m_aModeFastInputHookAction[17][dummy] && c.m_aModeFastInputFireAction[17][dummy], "Tater cleared Tater+ latches");
            c.game.mode=17;
            Require(c.CheckNewInput(), "reenter Tater+ did not repredict");
            Require(c.GetFastInput(dummy)==plus, "reenter Tater+ lost its independent action latch");
            Require(c.m_aFastInput[dummy]==original, "reenter Tater+ changed Tater cache");
            c.game.active=false;
            Require(c.CheckNewInput() && c.m_ActiveFastInputMode==0, "disabled Tater+ did not fall back");
        });
        Run("NovaPilot+ cache isolation", 19, dummy, [&] {
            CControls c; g_Config={}; g_Config.m_ClDummy=dummy;
            c.m_aInputData[dummy].m_Hook=1; c.m_aInputData[dummy].m_Fire=1;
            c.m_aMousePos[dummy]={32,48}; c.CheckNewInput(); const auto original=c.GetFastInput(dummy);
            c.game.mode=19; c.m_aMousePos[dummy]={64,80};
            Require(c.CheckNewInput(), "enter NovaPilot+ did not repredict");
            Require(&c.GetFastInput(dummy)==&c.m_aaModeFastInput[19][dummy], "NovaPilot+ did not use its own cache");
            Require(c.m_aFastInput[dummy]==original, "NovaPilot+ overwrote Tater cache");
            const auto plus=c.GetFastInput(dummy);
            c.game.mode=0; c.m_aMousePos[dummy]={96,112};
            Require(c.CheckNewInput(), "return to Tater did not repredict");
            Require(c.GetFastInput(dummy)==original && c.m_aaModeFastInput[19][dummy]==plus, "mode caches were not isolated");
        });
        Run("reset every cache and latch", 17, dummy, [&] {
            CControls c;
            Require(CControls::NUM_FAST_INPUT_MODES==21, "mode capacity must be 21");
            for(int conn : {0,1}) {
                c.m_aFastInput[conn].m_Hook=1; c.m_FastInputHookAction[conn]=true; c.m_FastInputFireAction[conn]=true;
                for(int mode=0; mode<CControls::NUM_FAST_INPUT_MODES; ++mode) {
                    c.m_aaModeFastInput[mode][conn].m_Hook=1;
                    c.m_aModeFastInputHookAction[mode][conn]=true; c.m_aModeFastInputFireAction[mode][conn]=true;
                }
            }
            c.ResetFastInput(dummy);
            Require(c.m_aFastInput[dummy]==CNetObj_PlayerInput{} && !c.m_FastInputHookAction[dummy] && !c.m_FastInputFireAction[dummy], "Tater reset incomplete");
            Require(c.m_aFastInput[!dummy].m_Hook==1 && c.m_FastInputHookAction[!dummy] && c.m_FastInputFireAction[!dummy], "Tater reset crossed dummy");
            for(int mode=0; mode<CControls::NUM_FAST_INPUT_MODES; ++mode) {
                Require(c.m_aaModeFastInput[mode][dummy]==CNetObj_PlayerInput{} && !c.m_aModeFastInputHookAction[mode][dummy] && !c.m_aModeFastInputFireAction[mode][dummy], "mode reset incomplete");
                Require(c.m_aaModeFastInput[mode][!dummy].m_Hook==1 && c.m_aModeFastInputHookAction[mode][!dummy] && c.m_aModeFastInputFireAction[mode][!dummy], "mode reset crossed dummy");
            }
        });
    }
    std::cout<<"controls cases="<<cases<<" failures="<<failed<<"\\n";
    return failed?1:0;
}
`;
fs.writeFileSync(work + '/controls_actual_calls.cpp', cpp);
fs.writeFileSync(work + '/build.cmd', '@echo off\r\ncall "C:\\VS2026\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul\r\nif errorlevel 1 exit /b %errorlevel%\r\ncl /nologo /std:c++20 /EHsc /utf-8 "' + work + '/controls_actual_calls.cpp" /Fo:"' + work + '/controls_actual_calls.obj" /Fe:"' + work + '/controls_actual_calls.exe"\r\nif errorlevel 1 exit /b %errorlevel%\r\n"' + work + '/controls_actual_calls.exe"\r\nexit /b %errorlevel%\r\n');
const fd = fs.openSync(work + '/controls.log', 'w');
const result = cp.spawnSync('cmd.exe', ['/d', '/c', work + '/build.cmd'], {stdio: ['ignore', fd, fd], windowsHide: true});
fs.closeSync(fd);
console.log('exit=' + result.status + '\n' + fs.readFileSync(work + '/controls.log', 'utf8').split('\n').slice(-38).join('\n'));
process.exit(result.status || 0);
