// SPDX-License-Identifier: AGPL-3.0-or-later
// (it reads Strudel's ireal.mjs, AGPL-3.0-or-later, and writes its data: see src/flow/fl_voicing.c)
// prints the C table of flowwave's chord qualities from Strudel's default ('ireal') voicing dictionary
import { simple } from '../../tests/flow/node_modules/@strudel/tonal/ireal.mjs';
import { step2semitones } from '../../tests/flow/node_modules/@strudel/tonal/tonleiter.mjs';
// [shown name, strudel symbol written in chord(), dictionary key]
const Q = [['', '', '^'], ['m', 'm', '-'], ['7', '7', '7'], ['m7', 'm7', '-7'], ['M7', 'M7', '^7'], ['9', '9', '9'], ['m9', 'm9', '-9'],
  ['M9', 'M9', '^9'], ['6', '6', '6'], ['m6', 'm6', '-6'], ['o', 'o', 'o'], ['o7', 'o7', 'o7'], ['aug', 'aug', '+'], ['2', '2', '2'],
  ['sus', 'sus', 'sus'], ['add9', 'add9', 'add9'], ['h7', 'h7', 'h7']];
let maxv = 0, maxn = 0;
const rows = Q.map(([shown, sym, key]) => {
  const vs = simple[key].map((v) => v.split(' ').map(step2semitones));
  maxv = Math.max(maxv, vs.length); vs.forEach((v) => (maxn = Math.max(maxn, v.length)));
  return { sym, key, vs };
});
let data = [], q = [];
for (const r of rows) { q.push(`{"${r.sym}", ${data.length}, ${r.vs.length}}`); r.vs.forEach((v) => data.push(v.length, ...v)); }
console.log(`/* SPDX-License-Identifier: AGPL-3.0-or-later (Strudel's data: see fl_voicing.c)`);
console.log(` * generated from @strudel/tonal 1.3.0 ireal.mjs (simple: voicing()'s default dictionary) by tools/flow/gen_voicings.mjs:`);
console.log(` * each quality's voicings, semitones from the root, as n, then n notes */`);
console.log(`_Static_assert(FL_VOICE_NOTES >= ${maxn}, "fl_pat.h: FL_VOICE_NOTES");`);
console.log(`static const uint8_t VDATA[${data.length}] = {${data.join(',')}};`);
console.log(`static const struct { const char *sym; uint16_t at; uint8_t nv; } QUAL[${q.length}] = {\n    ${q.join(',\n    ')}};`);
