// SPDX-License-Identifier: MPL-2.0
// flexport's Strudel program evaluated by Strudel itself (core + mini; .scale is tonal's, not installed here: it is let
// through unchanged, so degrees stay degrees): each line's onsets over [0, bars), printed as "LINE COUNT" to compare with
// `flexport count`. The REPL's double-quoted strings are mini-notation: wrapped in mini() here, as the REPL's transpiler does.
//   node strudel_export.mjs BARS < export.js
import { mini } from '@strudel/mini';
import * as core from '@strudel/core';
import '@strudel/tonal';   // voicing(): CHORD lines and Pads following them

const bars = Number(process.argv[2] || 4);
core.Pattern.prototype.scale = function () { return this; };
const text = await new Promise((res) => { let d = ''; process.stdin.on('data', (c) => (d += c)); process.stdin.on('end', () => res(d)); });
const lines = text.split('\n');
let line = 0;
for (const l of lines) {
  const m = l.match(/^\s*\/\/ line (\d+):/);
  if (m) { line = Number(m[1]); continue; }
  const t = l.trim();
  if (!line || !t || t.startsWith('//') || t === ')' || t.startsWith('stack(')) continue;
  const code = t.replace(/,$/, '').replace(/"([^"]*)"/g, (_, s) => `mini(${JSON.stringify(s)})`);
  try {
    const names = ['mini', ...Object.keys(core)];
    const pat = new Function(...names, `return ${code};`)(mini, ...Object.values(core));
    const n = pat.queryArc(0, bars).filter((h) => h.hasOnset()).length;
    console.log(`${line} ${n}`);
  } catch (e) {
    console.log(`${line} error ${e.message}`);
  }
  line = 0;
}
