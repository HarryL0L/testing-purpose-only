// Renders the web build's procedural audio (app/src/main/assets/www/js/audio.js) to OGG files
// for the Godot port, using the browser's own WebAudio in an OfflineAudioContext so it sounds the same.
//
//   node godot/tools/audio/render_audio.js            (needs Playwright + Chromium, and ffmpeg)
//
// Output (godot/audio/): music/<mood>.ogg (seamless loops), amb/<bed>.ogg (seamless loops),
// sfx/<name>_<n>.ogg (one-shots, a few random takes each), steps/<surface>_<walk|run>_<n>.ogg.
const fs = require('fs'), path = require('path'), { execFileSync } = require('child_process');
const { chromium } = require('playwright');

const ROOT = path.resolve(__dirname, '../../..');
const WWW = path.join(ROOT, 'app/src/main/assets/www/js');
const OUT = path.join(ROOT, 'godot/audio');
const SR = 44100;

// audio.js builds its own AudioContext and runs a real-time scheduler; these patches let us hand it an
// OfflineAudioContext, drive the scheduler ourselves and reach the pieces we render.
let src = fs.readFileSync(path.join(WWW, 'audio.js'), 'utf8');
const patch = (a, b) => { if (!src.includes(a)) throw new Error('audio.js changed: ' + a); src = src.replace(a, b); };
patch('ac = new AC();', 'ac = window.__mkAC();');
patch('hgain.gain.value = 0.012;', 'hgain.gain.value = window.__HISS;');
patch('timer = setInterval(sched, 60);', '');
patch('return { _sfx:', 'return { _moods: MOODS, _ambEv: ambEvents, _real: REAL, _musicBus: function () { return music; }, _sfx2:');
patch("var AC = window.AudioContext || window.webkitAudioContext; if (!AC) return;", '');

// mood -> [loop seconds, beat]; loop lengths follow each mood's longest pattern
const MUSIC = { title: [32, 0.25], drone: [48, 0.25], rain: [40, 0.25], tension: [32, 0.25], chase: [14.08, 0.11],
  musicbox: [32, 0.25], memory: [48, 0.25], finale: [32, 0.25] };
const AMB = { rain: { rain: 1 }, wind: { wind: true }, water: { water: true }, fire: { fire: 1 }, hum: { hum: 1 }, drip: { drip: true } };
// sfx -> [render seconds, takes]
const SFX = { door: [1.6, 3], locked: [0.8, 2], pickup: [1.2, 1], blip: [0.25, 4], select: [0.4, 3], confirm: [0.8, 2], wrong: [0.8, 2],
  solved: [2.5, 1], stinger: [3.2, 2], static: [1.4, 3], tape: [1.4, 2], heartbeat: [1.0, 2], phone: [3.6, 1], thunder: [5.0, 3],
  metal: [2.6, 2], splash: [2.0, 2], fire: [2.2, 2], hum: [2.0, 1], gun: [2.4, 2], tick: [0.3, 3], death: [4.0, 1] };
const SURFS = ['wood', 'tile', 'concrete', 'soft', 'grass', 'gravel', 'wet', 'metal'];

function wav(file, chans) {
  const n = chans[0].length, nc = chans.length, b = Buffer.alloc(44 + n * nc * 2);
  b.write('RIFF', 0); b.writeUInt32LE(36 + n * nc * 2, 4); b.write('WAVEfmt ', 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20);
  b.writeUInt16LE(nc, 22); b.writeUInt32LE(SR, 24); b.writeUInt32LE(SR * nc * 2, 28); b.writeUInt16LE(nc * 2, 32); b.writeUInt16LE(16, 34);
  b.write('data', 36); b.writeUInt32LE(n * nc * 2, 40);
  for (let i = 0; i < n; i++) for (let c = 0; c < nc; c++) b.writeInt16LE(Math.max(-32767, Math.min(32767, Math.round(chans[c][i] * 32767))), 44 + (i * nc + c) * 2);
  fs.writeFileSync(file, b);
}
function ogg(name, chans, q) {
  const tmp = path.join(OUT, '_tmp.wav'); wav(tmp, chans);
  fs.mkdirSync(path.dirname(path.join(OUT, name)), { recursive: true });
  execFileSync('ffmpeg', ['-y', '-loglevel', 'error', '-i', tmp, '-c:a', 'libvorbis', '-q:a', String(q), path.join(OUT, name + '.ogg')]);
  fs.unlinkSync(tmp);
}
const dec = (b64) => { const u = Buffer.from(b64, 'base64'); return new Float32Array(u.buffer, u.byteOffset, u.length / 4); };
// cut trailing near-silence from a one-shot and fade its last few ms
function trim(ch) {
  let end = ch[0].length; const th = 0.0015;
  while (end > SR * 0.05 && Math.max(...ch.map((c) => Math.abs(c[end - 1]))) < th) end--;
  end = Math.min(ch[0].length, end + Math.floor(SR * 0.02));
  return ch.map((c) => { const o = c.slice(0, end), f = Math.min(end, Math.floor(SR * 0.015)); for (let i = 0; i < f; i++) o[end - 1 - i] *= i / f; return o; });
}

(async () => {
  const br = await chromium.launch(); const pg = await br.newPage();
  await pg.setContent('<html><body></body></html>');
  await pg.addScriptTag({ content: fs.readFileSync(path.join(WWW, 'stepdata.js'), 'utf8') });
  await pg.evaluate((s) => {
    window.__SRC = s;
    // fresh Sound module on a fresh offline context; resolves once the real footstep recordings decode
    window.__fresh = async (sec, hiss) => {
      const ctx = new OfflineAudioContext(2, Math.ceil(sec * 44100), 44100);
      window.__mkAC = () => ctx; window.__HISS = hiss || 0; (0, eval)(window.__SRC); Sound.init();
      await new Promise((r) => setTimeout(r, 120));
      return ctx;
    };
    window.__out = async (ctx, from, to) => {
      const buf = await ctx.startRendering(), a = Math.floor(from * 44100), b = to ? Math.floor(to * 44100) : buf.length;
      return [0, 1].map((c) => { const f = buf.getChannelData(c).slice(a, b), u = new Uint8Array(f.buffer); let s = ''; for (let i = 0; i < u.length; i += 32768) s += String.fromCharCode.apply(null, u.subarray(i, i + 32768)); return btoa(s); });
    };
  }, src);

  for (const [m, [L, beat]] of Object.entries(MUSIC)) {   // two passes; keep the second so the loop starts with the first pass's tails
    const r = await pg.evaluate(async ([m, L, beat]) => {
      const ctx = await __fresh(2 * L + 0.2); let s = 0;
      for (let t = 0.05; t < 2 * L + 0.05; t += beat) Sound._moods[m](t, s++);
      return __out(ctx, L + 0.05, 2 * L + 0.05);
    }, [m, L, beat]);
    ogg('music/' + m, r.map(dec), 4); console.log('music', m);
  }
  for (const [k, want] of Object.entries(AMB)) {
    const r = await pg.evaluate(async ([want]) => {
      const L = 24, ctx = await __fresh(2 * L + 0.2); Sound.ambient(want);
      for (let t = 0.05; t < 2 * L; t += 0.25) Sound._ambEv(t);
      return __out(ctx, L, 2 * L);
    }, [want]);
    ogg('amb/' + k, r.map(dec), 3); console.log('amb', k);
  }
  { const r = await pg.evaluate(async () => __out(await __fresh(12.2, 0.012), 2, 12)); ogg('amb/hiss', r.map(dec), 2); console.log('amb hiss'); }
  for (const [name, [sec, takes]] of Object.entries(SFX)) {
    for (let n = 0; n < takes; n++) {
      const r = await pg.evaluate(async ([name, sec]) => { const ctx = await __fresh(sec); Sound.sfx(name); return __out(ctx, 0.01); }, [name, sec]);
      ogg(`sfx/${name}_${n}`, trim(r.map(dec)), 3);
    }
    console.log('sfx', name);
  }
  for (const surf of SURFS) for (const run of [false, true]) for (let n = 0; n < 6; n++) {
    const r = await pg.evaluate(async ([surf, run]) => {
      const ctx = await __fresh(0.9);
      for (let i = 0; i < 100 && !(Sound._real[surf] && Sound._real[surf].length > 1); i++) await new Promise((r) => setTimeout(r, 30));
      Sound._sfx2().step(0.01, surf, run); return __out(ctx, 0.01);
    }, [surf, run]);
    ogg(`steps/${surf}_${run ? 'run' : 'walk'}_${n}`, trim(r.map(dec)), 3);
    if (n === 5) console.log('steps', surf, run ? 'run' : 'walk');
  }
  await br.close();
})().catch((e) => { console.error(e); process.exit(1); });
