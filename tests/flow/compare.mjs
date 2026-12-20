// SPDX-License-Identifier: MPL-2.0
// Compares two JSON-lines files of query results (Strudel's and flowwave's), each pattern's events as a set.
//   node compare.mjs ref.jsonl ours.jsonl
import { readFileSync } from 'node:fs';
const load = (f) => readFileSync(f, 'utf8').trim().split('\n').map((l) => JSON.parse(l));
const [ref, ours] = [load(process.argv[2]), load(process.argv[3])];
let bad = 0;
const key = (h) => JSON.stringify(h);
for (let i = 0; i < ref.length; i++) {
  const r = ref[i], o = ours[i];
  if (!o || o.pattern !== r.pattern) { console.log(`line ${i + 1}: pattern mismatch`); bad++; continue; }
  if (r.error || o.error) {
    if (!(r.error && o.error)) { console.log(`FAIL ${r.pattern}: strudel ${r.error ? 'error ' + r.error : 'ok'}, flowwave ${o.error ? 'error ' + o.error : 'ok'}`); bad++; }
    continue;
  }
  const a = r.haps.map(key).sort(), b = o.haps.map(key).sort();
  const only_r = a.filter((x) => !b.includes(x)), only_o = b.filter((x) => !a.includes(x));
  if (only_r.length || only_o.length) {
    bad++;
    console.log(`FAIL ${r.pattern}`);
    for (const x of only_r.slice(0, 6)) console.log(`   strudel only: ${x}`);
    for (const x of only_o.slice(0, 6)) console.log(`   flowwave only: ${x}`);
  }
}
console.log(`${ref.length - bad}/${ref.length} patterns match`);
process.exit(bad ? 1 : 0);
