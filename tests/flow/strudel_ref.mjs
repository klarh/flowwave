// SPDX-License-Identifier: MPL-2.0
// The reference side of flowwave's differential test: each line of stdin (a mini-notation pattern) queried by Strudel itself
// (the version pinned in package.json) over [0, cycles), printed as tools/flow/flq.c prints it.
//   node strudel_ref.mjs [--cycles N] [--drums] < corpus.txt
import { mini } from '@strudel/mini';
import { noteToMidi } from '@strudel/core';
import { createInterface } from 'node:readline';

const args = process.argv.slice(2);
let cycles = 4;
const drums = args.includes('--drums');
const ci = args.indexOf('--cycles');
if (ci >= 0) cycles = Number(args[ci + 1]);
const DRUMS = ['bd', 'sd', 'hh', 'oh', 'cp', 'lt', 'mt', 'ht', 'rim', 'cr', 'rd', 'cb'];

const frac = (f) => {
  // fraction.js: s (sign), n, d; (numbers or BigInts depending on its version)
  const s = Number(f.s), n = Number(f.n), d = Number(f.d);
  return `${s < 0 && n !== 0 ? -n : n}/${d}`;
};
const value = (v) => {
  if (typeof v === 'number') return v;
  if (drums && DRUMS.includes(v)) return v;
  if (typeof v === 'string' && /^-?\d+$/.test(v)) return Number(v);
  return noteToMidi(v);
};

const rl = createInterface({ input: process.stdin });
for await (const line of rl) {
  const pat = line.trim();
  if (!pat || pat.startsWith('#')) continue;
  try {
    const haps = mini(pat).queryArc(0, cycles).map((h) => [
      h.whole ? frac(h.whole.begin) : null, h.whole ? frac(h.whole.end) : null,
      frac(h.part.begin), frac(h.part.end), value(h.value),
    ]);
    console.log(JSON.stringify({ pattern: pat, haps }));
  } catch (e) {
    console.log(JSON.stringify({ pattern: pat, error: String(e.message || e) }));
  }
}
