// SPDX-License-Identifier: GPL-3.0-only
// A Daisy Seed on USB, played from Andamento's page: the page's end of platform/andamento/and_link.c, which lists the
// messages. No browser objects in here (index.html moves the bytes), so tests/and_link_test.mjs runs it in Node.
const SEED_ID = [0xF0, 0x7D, 0x41, 0x4E];
const seedMsg = (...b) => Uint8Array.from([...SEED_ID, ...b, 0xF7]);
const seedHello = (full) => seedMsg(1, full ? 1 : 0);
const seedBye = () => seedMsg(9);
// the panel's own messages (what the page sends its worklet) as the Seed's; null: not for the Seed (a demo)
function seedEncode(m) {
  const turn = (n) => Math.max(-63, Math.min(63, n | 0)) + 64;
  switch (m.type) {
    case "enc": return seedMsg(2, m.i, turn(m.n));
    case "push": return seedMsg(3, m.i);
    case "data": return seedMsg(4, turn(m.n));
    case "dataPush": return seedMsg(5, m.down ? 1 : 0);
    case "button": return seedMsg(6, m.b, m.down ? 1 : 0);
    case "key": return seedMsg(7, m.k, m.down ? 1 : 0);
    case "volume": return seedMsg(8, (m.value >> 7) & 7, m.value & 127);
    default: return null;
  }
}
// what the Seed shows, kept up to date by feed(bytes, a whole SysEx message): returns "info", "frame" (something on the
// panel changed) or null (not one of the Seed's, or a broken one: then nothing is changed)
function seedPanel() {
  const p = { version: 0, tracks: 0, fb: new Uint8Array(8192), dials: new Uint8Array(8192), buttons: 0,
              keys: new Uint8Array(48), playing: 0, cv: [0, 0, 0, 0], gate: [0, 0, 0, 0], load: 0, peak: 0, voices: 0 };
  function tiles(d) {
    const todo = [];
    let i = 2;
    while (i < d.length) {
      const t = d[i++], px = new Uint8Array(64);
      let n = 0;
      while (n < 64) {
        if (i >= d.length) return null;
        const run = (d[i] >> 4) + 1, lev = d[i++] & 15;
        if (n + run > 64) return null;
        px.fill(lev, n, n += run);
      }
      todo.push([t, px]);
    }
    const fb = d[1] ? p.dials : p.fb;
    for (const [t, px] of todo)
      for (let y = 0; y < 8; y++) fb.set(px.subarray(8 * y, 8 * y + 8), ((t >> 4) * 8 + y) * 128 + (t & 15) * 8);
    return "frame";
  }
  p.feed = (b) => {
    if (b.length < 6 || SEED_ID.some((v, i) => b[i] !== v) || b[b.length - 1] !== 0xF7) return null;
    const d = b.subarray(4, b.length - 1);
    if (d[0] === 65 && d.length >= 3) { p.version = d[1]; p.tracks = d[2]; return "info"; }
    if (d[0] === 66 && d.length > 2) return tiles(d);
    if (d[0] === 67 && d.length === 17) {
      p.playing = d[1]; p.buttons = d[2] | d[3] << 7 | d[4] << 14;
      p.load = d[5]; p.peak = d[6]; p.voices = d[7];
      p.gate = [0, 1, 2, 3].map((i) => (d[8] >> i) & 1);
      p.cv = [0, 1, 2, 3].map((i) => d[9 + 2 * i] << 7 | d[10 + 2 * i]);
      return "frame";
    }
    if (d[0] === 68 && d.length === 49) { for (let i = 0; i < 48; i++) p.keys[i] = d[1 + i] * 2; return "frame"; }
    return null;
  };
  return p;
}
