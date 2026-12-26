// node scripts/test_hud_spectator_cursor.js
// Keep both HUD weapon-cursor paths hidden while the in-game menu is active.
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const root = path.resolve(__dirname, '..');
const hud = fs.readFileSync(path.join(root, 'src/game/client/components/hud.cpp'), 'utf8').replace(/\r\n/g, '\n');
const scoreboardHeader = fs.readFileSync(path.join(root, 'src/game/client/components/scoreboard.h'), 'utf8').replace(/\r\n/g, '\n');
assert(scoreboardHeader.includes('bool IsMouseUnlocked() const { return m_MouseUnlocked; }'),
  'Scoreboard must expose whether its mouse cursor is unlocked');

function functionBody(source, signature) {
  const start = source.indexOf(signature);
  assert(start >= 0, `Missing production seam: ${signature}`);
  const open = source.indexOf('{', start + signature.length);
  assert(open >= 0, `Missing function body: ${signature}`);
  let depth = 0;
  for (let i = open; i < source.length; i++) {
    if (source[i] === '{') depth++;
    if (source[i] === '}' && --depth === 0) return source.slice(open + 1, i);
  }
  assert.fail(`Unterminated function body: ${signature}`);
}

const renderTextInfo = functionBody(hud, 'void CHud::RenderTextInfo()');
const mouseCursorPolicyStart = renderTextInfo.indexOf('const bool RenderMouseCursorInFreeview');
assert(mouseCursorPolicyStart >= 0, 'Freeview mouse-cursor visibility must be decided before the legacy center cursor');
const mouseCursorPolicyEnd = renderTextInfo.indexOf(';', mouseCursorPolicyStart);
const mouseCursorPolicy = renderTextInfo.slice(mouseCursorPolicyStart, mouseCursorPolicyEnd);
for (const condition of [
  'm_TcSpecCursorAlways',
  'm_ClSpecCursor',
  'm_SpecInfo.m_Active',
  'm_SpectatorId == SPEC_FREEVIEW',
  'STATE_DEMOPLAYBACK',
  'm_TcCursorScale > 0',
]) {
  assert(mouseCursorPolicy.includes(condition), `Mouse-cursor policy must include ${condition}`);
}

const legacyStart = renderTextInfo.indexOf('if(!GameClient()->m_Menus.IsActive()');
assert(legacyStart >= 0, 'Legacy freeview cursor branch must remain available');
const legacyOpen = renderTextInfo.indexOf('{', legacyStart);
const legacyCondition = renderTextInfo.slice(legacyStart, legacyOpen);
assert(legacyCondition.includes('!GameClient()->m_Menus.IsActive()'),
  'The legacy freeview weapon cursor must stay hidden while the in-game menu is active');
assert.match(legacyCondition, /m_Scoreboard\.IsActive\(\)[\s\S]*?m_Scoreboard\.IsMouseUnlocked\(\)/,
  'The legacy freeview weapon cursor must yield to the unlocked scoreboard mouse pointer');
assert(legacyCondition.includes('g_Config.m_TcRenderCursorSpec'),
  'Legacy freeview weapon cursor must remain available when no UI mouse cursor is active');
assert(legacyCondition.includes('!RenderMouseCursorInFreeview'),
  'Legacy center cursor must be hidden when the mouse cursor is rendered');
assert(renderTextInfo.slice(legacyOpen).includes('m_Width / 2.0f, m_Height / 2.0f'),
  'Legacy cursor must remain centered when it is the selected freeview cursor');

const renderCursor = functionBody(hud, 'void CHud::RenderCursor()');
assert.match(renderCursor, /m_TcSpecCursorAlways[\s\S]*?Ui\(\)->MousePos\(\)/,
  'The new freeview cursor must continue to follow the UI mouse position');
assert.match(renderCursor, /m_Menus\.IsActive\(\)[\s\S]*?m_Scoreboard\.IsActive\(\)[\s\S]*?m_Scoreboard\.IsMouseUnlocked\(\)[\s\S]*?return;/,
  'All gameplay cursors must yield while the menu or unlocked scoreboard mouse pointer is visible');
assert.equal((hud.match(/m_aSpriteWeaponCursors/g) || []).length, 2,
  'Both gameplay weapon cursor draw sites must remain under the checked HUD paths');

console.log('PASS: both HUD weapon cursor paths yield to the in-game menu.');
