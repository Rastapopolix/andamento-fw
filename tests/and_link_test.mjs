// SPDX-License-Identifier: GPL-3.0-only
// The page's end of the panel over USB (web/andamento/seed.js), fed what the firmware's end sent in tests/and_link_test.c
// (its file): the same two screens, lights and status must come out. And what the page sends, byte for byte.
//   node tests/and_link_test.mjs FILE        (tests/and_tests.sh and_link runs both)
import { readFileSync } from "node:fs";
const src = readFileSync(new URL("../web/andamento/seed.js", import.meta.url), "utf8");
const { seedPanel, seedEncode, seedHello, seedBye } = new Function(src + "; return { seedPanel, seedEncode, seedHello, seedBye };")();
let bad = 0;
const ok = (c, what) => { if (!c) { bad++; console.log("FAIL: " + what); } };
const f = readFileSync(process.argv[2]);
const p = seedPanel(), LEN = { 4: 3, 5: 1, 6: 2, 7: 3 };
let i = 0, msg = [], n = 0, info = 0;
for (; f.readUInt32LE(i) !== 0xFFFFFFFF; i += 4) {
  msg.push(...f.subarray(i + 1, i + 1 + LEN[f[i]]));
  if (f[i] !== 4) { const r = p.feed(Uint8Array.from(msg)); ok(r, "message " + n + " not taken"); info += r === "info"; n++; msg = []; }
}
i += 4;
const eq = (a, off) => a.every((v, k) => v === f[off + k]);
ok(info > 0 && p.version === 1 && p.tracks === 8, "INFO");
ok(eq(p.fb, i), "the page screen"); ok(eq(p.dials, i + 8192), "the dial screen");
ok(p.keys.every((v, k) => v === f[i + 16384 + k] * 2), "the keys' lights");
const st = f.subarray(i + 16384 + 48);
ok(p.playing === st[0] && p.load === 33 && p.peak === 127 && p.voices === st[6], "the status");
ok(p.cv.every((v, k) => v === (st[8 + 2 * k] << 7 | st[9 + 2 * k])), "the CVs");
const fb = p.fb.slice();
ok(p.feed(Uint8Array.from([0xF0, 0x7D, 0x41, 0x4E, 66, 0, 5, 0x7F, 0x7F, 0xF7])) === null && p.feed(Uint8Array.from([0xF0, 0x43, 1, 2, 3, 0xF7])) === null && p.fb.every((v, k) => v === fb[k]), "a broken or foreign message changes nothing");
const hex = (b) => b && [...b].map((x) => x.toString(16).padStart(2, "0")).join(" ");
const same = (m, h) => ok(hex(seedEncode(m)) === "f0 7d 41 4e " + h + " f7", m.type + ": " + hex(seedEncode(m)));
same({ type: "enc", i: 8, n: -7 }, "02 08 39"); same({ type: "enc", i: 0, n: 500 }, "02 00 7f"); same({ type: "push", i: 3 }, "03 03");
same({ type: "data", n: 2 }, "04 42"); same({ type: "dataPush", down: 1 }, "05 01"); same({ type: "button", b: 14, down: 1 }, "06 0e 01");
same({ type: "key", k: 15, down: 0 }, "07 0f 00"); same({ type: "volume", value: 1023 }, "08 07 7f");
ok(seedEncode({ type: "demo", slot: 0 }) === null, "a demo isn't the Seed's");
ok(hex(seedHello(1)) === "f0 7d 41 4e 01 01 f7" && hex(seedBye()) === "f0 7d 41 4e 09 f7", "HELLO, BYE");
console.log(`and_link (page): ${n} messages, ${bad ? "FAILED" : "ok"}`);
process.exit(bad ? 1 : 0);
