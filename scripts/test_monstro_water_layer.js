const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');

const root = path.resolve(__dirname, '..');
const renderer = fs.readFileSync(path.join(root, 'src/game/map/render_layer.cpp'), 'utf8').replace(/\r\n/g, '\n');
const mapRenderer = fs.readFileSync(path.join(root, 'src/game/map/map_renderer.cpp'), 'utf8').replace(/\r\n/g, '\n');

function functionBody(source, signature) {
  const start = source.indexOf(signature);
  assert(start >= 0, 'Missing production seam: ' + signature);
  const open = source.indexOf('{', start + signature.length);
  assert(open >= 0, 'Missing function body: ' + signature);
  let depth = 0;
  for (let i = open; i < source.length; i++) {
    if (source[i] === '{') depth++;
    if (source[i] === '}' && --depth === 0) return source.slice(open + 1, i);
  }
  assert.fail('Unterminated function body: ' + signature);
}

const doRender = functionBody(renderer, 'bool CRenderLayerQuads::DoRender(');
const suppressionStart = doRender.indexOf('const bool HideMonstroWaterLayer');
assert(suppressionStart >= 0, 'Monstro water visibility must be decided in the quad layer render path');
const suppressionEnd = doRender.indexOf(';', suppressionStart);
const suppression = doRender.slice(suppressionStart, suppressionEnd);
for (const condition of [
  'm_pMap->BaseName()',
  '"Monstro"',
  'm_GroupId == 4',
  'm_LayerId == 1',
  'm_pLayerQuads->m_Image == 15',
  'RENDERTYPE_FULL_DESIGN',
]) {
  assert(suppression.includes(condition), 'Monstro water suppression must require ' + condition);
}

const hideStart = doRender.indexOf('if(HideMonstroWaterLayer)');
const overlayStart = doRender.indexOf('if(Params.m_EntityOverlayVal == 100');
assert(hideStart >= 0 && overlayStart > hideStart,
  'The map-specific layer must be skipped before general entity-overlay rendering rules');
const hideBlock = doRender.slice(hideStart, overlayStart);
assert.match(hideBlock, /return false;/,
  'The Monstro water layer must not reach quad drawing at any entity-overlay value');
assert.match(mapRenderer, /for\(int LayerId = 0; LayerId < pGroup->m_NumLayers; LayerId\+\+\)/,
  'The quad layer index must be interpreted as a group-local index');
assert.match(mapRenderer, /CRenderLayerQuads>\(\s*GroupId,\s*LayerId,/,
  'The water filter must use the same group-local ID passed into the quad layer renderer');

console.log('PASS: only the identified Monstro water quad is hidden before rendering.');
