// Verify production prediction world-copy wiring; the C++ policy is exercised by testrunner.
'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const ROOT = path.resolve(__dirname, '..');
const GAME_H = fs.readFileSync(path.join(ROOT, 'src/game/client/gameclient.h'), 'utf8');
const GAME_CPP = fs.readFileSync(path.join(ROOT, 'src/game/client/gameclient.cpp'), 'utf8');
const WORLD_COPY_H = fs.readFileSync(path.join(ROOT, 'src/game/client/prediction/world_copy.h'), 'utf8');

function extractFunction(source, signature) {
  const start = source.indexOf(signature);
  assert.notEqual(start, -1, `missing production function: ${signature}`);
  const opening = source.indexOf('{', start);
  assert.notEqual(opening, -1, `missing function body: ${signature}`);
  let depth = 1;
  let end = opening + 1;
  while (depth > 0 && end < source.length) {
    if (source[end] === '{') depth++;
    else if (source[end] === '}') depth--;
    end++;
  }
  assert.equal(depth, 0, `unterminated function: ${signature}`);
  return source.slice(start, end);
}

const OnPredict = extractFunction(GAME_CPP, 'void CGameClient::OnPredict()');
assert.match(GAME_CPP, /#include "prediction\/world_copy\.h"/,
  'the client must include the tested production policy');
assert.match(WORLD_COPY_H,
  /inline bool ShouldCopyRegularPredictedWorld\(int FastInputTicks, bool AntiPingImproved\)\s*\{\s*return FastInputTicks > 0 \|\| AntiPingImproved;/,
  'the tested policy must match the two regular-world consumers');
assert.equal(GAME_H.includes('m_PrevRegularPredictedWorld'), false,
  'the unread previous regular world must be removed');
assert.equal(GAME_CPP.includes('m_PrevRegularPredictedWorld'), false,
  'no production code may copy or reference the unread previous regular world');
assert.match(OnPredict,
  /if\s*\(Tick\s*==\s*FinalTickRegular\s*&&\s*TClientPrediction::ShouldCopyRegularPredictedWorld\(FastInputTicks,\s*g_Config\.m_TcAntiPingImproved\)\s*\)\s*m_RegularPredictedWorld\.CopyWorldClean\(&m_PredictedWorld\);/,
  'the regular world copy must be guarded at its production capture point');
assert.equal((OnPredict.match(/m_RegularPredictedWorld\.CopyWorldClean\(&m_PredictedWorld\)/g) || []).length, 1,
  'OnPredict must have one guarded regular-world capture');
assert.match(OnPredict, /if\s*\(FastInputTicks\s*>\s*0\)\s*\{\s*m_PredictedWorld\.CopyWorld\(&m_RegularPredictedWorld\);/,
  'fast-input rollback must keep using the regular prediction');
assert.match(OnPredict, /if\s*\(m_NewPredictedTick\s*&&\s*g_Config\.m_TcAntiPingImproved\)\s*m_PredSmoothingWorld\.CopyWorldClean\(&m_RegularPredictedWorld\);/,
  'improved antiping smoothing must keep receiving the regular prediction');
assert.match(OnPredict,
  /m_aClients\[i\]\.m_PrevRegularPredicted\s*=\s*pChar->GetCore\(\);/,
  'per-character previous regular prediction remains in use');
assert.match(OnPredict, /if\s*\(Tick\s*<=\s*FinalTickRegular\)\s*HandlePredictedEvents\(Tick\);/,
  'authoritative-range predicted events must remain processed');
console.log('OK: production prediction world-copy wiring verified');
