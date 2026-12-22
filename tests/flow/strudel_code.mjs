// SPDX-License-Identifier: MPL-2.0
// The reference side of flowwave's line test: each line of stdin is a line's code (fl_line_code, FL_CODE_TEST: cat, mini and
// Strudel's own methods), evaluated by Strudel itself and queried over [0, cycles), printed as tools/flow/flproj.c prints it.
//   node strudel_code.mjs [--cycles N] < codes.txt
import { mini } from '@strudel/mini';
import { cat, arrange, silence, chord, n, noteToMidi } from '@strudel/core';
import '@strudel/tonal';   // voicing(): chord lines, and Pads following them
import { createInterface } from 'node:readline';

const args = process.argv.slice(2);
const ci = args.indexOf('--cycles');
const cycles = ci >= 0 ? Number(args[ci + 1]) : 8;
const DRUMS = ['bd', 'sd', 'hh', 'oh', 'cp', 'lt', 'ht', 'rim', 'cr', 'rd', 'cb', 'mt'];
const frac = (f) => { const s = Number(f.s), n = Number(f.n), d = Number(f.d); return `${s < 0 && n !== 0 ? -n : n}/${d}`; };
const value = (v) =>
  typeof v === 'string' && DRUMS.includes(v) ? v : v && typeof v === 'object' && 'note' in v ? (typeof v.note === 'number' ? v.note : noteToMidi(v.note)) : Number(v);

const rl = createInterface({ input: process.stdin });
for await (const line of rl) {
  const code = line.trim();
  if (!code) continue;
  try {
    const pat = new Function('cat', 'mini', 'arrange', 'silence', 'chord', 'n', `return ${code};`)(cat, mini, arrange, silence, chord, n);
    const haps = pat.queryArc(0, cycles).map((h) => [
      h.whole ? frac(h.whole.begin) : null, h.whole ? frac(h.whole.end) : null, frac(h.part.begin), frac(h.part.end), value(h.value),
    ]);
    console.log(JSON.stringify({ pattern: code, haps }));
  } catch (e) {
    console.log(JSON.stringify({ pattern: code, error: String(e.message || e) }));
  }
}
