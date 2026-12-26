// Regression for the unexplained lines shown below the red and blue team titles.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const root = path.resolve(__dirname, '..');
const scoreboard = fs.readFileSync(
  path.join(root, 'src/game/client/components/scoreboard.cpp'),
  'utf8',
).replace(/\r\n/g, '\n');

assert(!scoreboard.includes('DrawIosRowSeparator(Graphics(), RedTitle)'),
  'Team scoreboard must not draw an unexplained separator under the red title');
assert(!scoreboard.includes('DrawIosRowSeparator(Graphics(), BlueTitle)'),
  'Team scoreboard must not draw an unexplained separator under the blue title');
assert(scoreboard.includes('DrawRoundedGradient(Graphics(), RedTitle'),
  'Red team title gradient must remain');
assert(scoreboard.includes('DrawRoundedGradient(Graphics(), BlueTitle'),
  'Blue team title gradient must remain');

console.log('PASS: team scoreboard titles do not draw unexplained separator lines.');
