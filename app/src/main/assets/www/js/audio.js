// DEAD AIR — procedural analog soundtrack & SFX (WebAudio). No audio files: everything is synthesized,
// then run through a "worn tape" chain (wow/flutter, lowpass, hiss) for the analog feel.
var Sound = (function () {
  var ac = null, master, music, sfxBus, ambBus, tapeIn, reverb, revSend, noiseBuf, brownBuf, mood = null, nextT = 0, step = 0, timer = null, amb = {}, ambWant = {};
  var vol = { music: 0.55, sfx: 0.8 };

  function init() {
    if (ac) { if (ac.state === 'suspended') ac.resume(); return; }
    var AC = window.AudioContext || window.webkitAudioContext; if (!AC) return;
    ac = new AC();
    var lim = ac.createDynamicsCompressor(); lim.threshold.value = -10; lim.knee.value = 6; lim.ratio.value = 12; lim.attack.value = 0.003; lim.release.value = 0.2; lim.connect(ac.destination);
    master = ac.createGain(); master.gain.value = 0.9; master.connect(lim);
    // tape chain: delay modulated by slow LFO (wow) + fast LFO (flutter), then lowpass
    tapeIn = ac.createGain();
    var dl = ac.createDelay(0.1); dl.delayTime.value = 0.012;
    var wow = ac.createOscillator(), wg = ac.createGain(); wow.frequency.value = 0.45; wg.gain.value = 0.0018; wow.connect(wg); wg.connect(dl.delayTime); wow.start();
    var flt = ac.createOscillator(), fg = ac.createGain(); flt.frequency.value = 7.3; fg.gain.value = 0.00025; flt.connect(fg); fg.connect(dl.delayTime); flt.start();
    var lp = ac.createBiquadFilter(); lp.type = 'lowpass'; lp.frequency.value = 5200; lp.Q.value = 0.4;
    var hp = ac.createBiquadFilter(); hp.type = 'highpass'; hp.frequency.value = 35;
    tapeIn.connect(dl); dl.connect(lp); lp.connect(hp); hp.connect(master);
    // reverb
    reverb = ac.createConvolver(); reverb.buffer = impulse(3.2, 2.4);
    revSend = ac.createGain(); revSend.gain.value = 0.55; revSend.connect(reverb); reverb.connect(tapeIn);
    music = ac.createGain(); music.gain.value = vol.music; music.connect(tapeIn); music.connect(revSend);
    sfxBus = ac.createGain(); sfxBus.gain.value = vol.sfx; sfxBus.connect(tapeIn);
    var sfxRev = ac.createGain(); sfxRev.gain.value = 0.3; sfxBus.connect(sfxRev); sfxRev.connect(revSend);
    ambBus = ac.createGain(); ambBus.gain.value = vol.sfx; ambBus.connect(tapeIn);
    // noise buffer
    noiseBuf = ac.createBuffer(1, ac.sampleRate * 2, ac.sampleRate);
    var d = noiseBuf.getChannelData(0); for (var i = 0; i < d.length; i++) d[i] = Math.random() * 2 - 1;
    brownBuf = ac.createBuffer(1, ac.sampleRate * 3, ac.sampleRate); var bd = brownBuf.getChannelData(0), last = 0;
    for (i = 0; i < bd.length; i++) { last = (last + 0.02 * (Math.random() * 2 - 1)) / 1.02; bd[i] = last * 3.5; }
    applyAmbient();
    setTimeout(function () { try { loadReal(); } catch (e) { ensureSteps(); } }, 50);
    // constant tape hiss
    var hiss = ac.createBufferSource(); hiss.buffer = noiseBuf; hiss.loop = true;
    var hf = ac.createBiquadFilter(); hf.type = 'highpass'; hf.frequency.value = 6000;
    var hgain = ac.createGain(); hgain.gain.value = 0.012; hiss.connect(hf); hf.connect(hgain); hgain.connect(master); hiss.start();
    timer = setInterval(sched, 60);
  }
  function impulse(sec, decay) {
    var len = ac.sampleRate * sec, b = ac.createBuffer(2, len, ac.sampleRate);
    for (var c = 0; c < 2; c++) { var d = b.getChannelData(c); for (var i = 0; i < len; i++) d[i] = (Math.random() * 2 - 1) * Math.pow(1 - i / len, decay); }
    return b;
  }
  function mtof(m) { return 440 * Math.pow(2, (m - 69) / 12); }
  function env(g, t, a, peak, dec, sus, rel, dur) {
    g.gain.setValueAtTime(0.0001, t);
    g.gain.linearRampToValueAtTime(peak, t + a);
    g.gain.exponentialRampToValueAtTime(Math.max(peak * sus, 0.0001), t + a + dec);
    g.gain.setValueAtTime(Math.max(peak * sus, 0.0001), t + dur);
    g.gain.exponentialRampToValueAtTime(0.0001, t + dur + rel);
  }
  function osc(type, f, t, dur, peak, dest, a, dec, sus, rel, detune) {
    var o = ac.createOscillator(), g = ac.createGain();
    o.type = type; o.frequency.value = f; if (detune) o.detune.value = detune;
    env(g, t, a || 0.005, peak, dec || 0.2, sus === undefined ? 0.3 : sus, rel || 0.3, dur);
    o.connect(g); g.connect(dest || music); o.start(t); o.stop(t + dur + (rel || 0.3) + 0.05);
    return o;
  }
  function noise(t, dur, peak, ftype, freq, q, dest, a, rel) {
    var s = ac.createBufferSource(), f = ac.createBiquadFilter(), g = ac.createGain();
    s.buffer = noiseBuf; s.loop = true; f.type = ftype || 'lowpass'; f.frequency.value = freq || 800; f.Q.value = q || 1;
    env(g, t, a || 0.005, peak, 0.05, 0.8, rel || 0.1, dur);
    s.connect(f); f.connect(g); g.connect(dest || sfxBus); s.start(t, Math.random()); s.stop(t + dur + (rel || 0.1) + 0.05);
    return f;
  }
  function burst(t, dur, peak, ftype, f0, f1, q, dest, buf) {
    var s = ac.createBufferSource(), f = ac.createBiquadFilter(), g = ac.createGain();
    s.buffer = buf || noiseBuf; f.type = ftype; f.Q.value = q || 1; f.frequency.setValueAtTime(f0, t); if (f1) f.frequency.exponentialRampToValueAtTime(f1, t + dur);
    g.gain.setValueAtTime(0.0001, t); g.gain.linearRampToValueAtTime(peak, t + Math.min(0.004, dur * 0.2)); g.gain.exponentialRampToValueAtTime(0.0001, t + dur);
    s.connect(f); f.connect(g); g.connect(dest || sfxBus); s.start(t, Math.random() * 1.5); s.stop(t + dur + 0.05);
  }
  function knock(t, f, peak, decay, dest) { // short pitched thump with a noisy attack
    var o = ac.createOscillator(), g = ac.createGain(); o.type = 'sine'; o.frequency.setValueAtTime(f * 1.6, t); o.frequency.exponentialRampToValueAtTime(f, t + 0.02);
    g.gain.setValueAtTime(0.0001, t); g.gain.linearRampToValueAtTime(peak, t + 0.002); g.gain.exponentialRampToValueAtTime(0.0001, t + decay);
    o.connect(g); g.connect(dest || sfxBus); o.start(t); o.stop(t + decay + 0.05);
  }
  function creak(t, dur, f, peak) { // wooden creak: sawtooth with jittery pitch through a resonant bandpass
    var o = ac.createOscillator(), bp = ac.createBiquadFilter(), g = ac.createGain(), lfo = ac.createOscillator(), lg = ac.createGain();
    o.type = 'sawtooth'; o.frequency.setValueAtTime(f, t); o.frequency.linearRampToValueAtTime(f * (0.7 + Math.random() * 0.6), t + dur);
    lfo.type = 'square'; lfo.frequency.value = 18 + Math.random() * 20; lg.gain.value = f * 0.25; lfo.connect(lg); lg.connect(o.frequency);
    bp.type = 'bandpass'; bp.frequency.value = 900 + Math.random() * 500; bp.Q.value = 6;
    g.gain.setValueAtTime(0.0001, t); g.gain.linearRampToValueAtTime(peak, t + dur * 0.25); g.gain.linearRampToValueAtTime(peak * 0.6, t + dur * 0.7); g.gain.exponentialRampToValueAtTime(0.0001, t + dur);
    o.connect(bp); bp.connect(g); g.connect(sfxBus); o.start(t); lfo.start(t); o.stop(t + dur + 0.05); lfo.stop(t + dur + 0.05);
  }
  function piano(m, t, v, dest) {
    var f = mtof(m), d = dest || music;
    var lp = ac.createBiquadFilter(); lp.type = 'lowpass'; lp.frequency.setValueAtTime(2400, t); lp.frequency.exponentialRampToValueAtTime(500, t + 2); lp.connect(d);
    osc('triangle', f, t, 0.05, v, lp, 0.003, 1.8, 0.001, 0.8);
    osc('sine', f * 2, t, 0.05, v * 0.3, lp, 0.003, 0.9, 0.001, 0.5);
    osc('sine', f * 1.003, t, 0.05, v * 0.6, lp, 0.003, 2.6, 0.001, 1);
  }
  function musicBox(m, t, v) {
    var f = mtof(m);
    osc('sine', f, t, 0.02, v, music, 0.002, 1.2, 0.001, 0.6, (Math.random() - 0.5) * 18);
    osc('sine', f * 4.2, t, 0.02, v * 0.25, music, 0.001, 0.3, 0.001, 0.2);
  }
  function pad(ms, t, dur, v, type) {
    ms.forEach(function (m) {
      for (var k = -1; k <= 1; k += 2) {
        var o = ac.createOscillator(), g = ac.createGain(), f = ac.createBiquadFilter();
        o.type = type || 'sawtooth'; o.frequency.value = mtof(m); o.detune.value = k * 9 + (Math.random() - 0.5) * 6;
        f.type = 'lowpass'; f.frequency.value = 700; f.Q.value = 0.7;
        g.gain.setValueAtTime(0.0001, t); g.gain.linearRampToValueAtTime(v, t + dur * 0.4); g.gain.linearRampToValueAtTime(0.0001, t + dur);
        o.connect(f); f.connect(g); g.connect(music); o.start(t); o.stop(t + dur + 0.1);
      }
    });
  }

  // ---- Moods (generative score) ----
  var BEAT = 0.25;
  var titleSeq = [57, 60, 64, 60, 57, 60, 65, 64, 55, 59, 62, 59, 56, 59, 64, 63];
  var boxSeq = [76, 74, 72, 71, 72, 69, -1, 69, 71, 72, 74, 72, 71, 68, -1, -1, 76, 77, 76, 74, 72, 71, 72, -1, 69, 68, 69, 71, 69, -1, -1, -1];
  var MOODS = {
    silence: function () {},
    title: function (t, s) {
      if (s % 2 === 0) piano(titleSeq[(s / 2) % 16] + (Math.random() < 0.06 ? 1 : 0), t, 0.11);
      if (s % 32 === 0) pad([45, 52, 57], t, 8, 0.03);
      if (s % 32 === 16) pad([44, 51, 56], t, 8, 0.03);
    },
    drone: function (t, s) {
      if (s % 48 === 0) pad([33, 40, 45 + (Math.random() < 0.5 ? 1 : 0)], t, 12.5, 0.035);
      if (s % 16 === 8 && Math.random() < 0.5) piano(69 + [0, 1, 3, 6, 8][(Math.random() * 5) | 0], t, 0.05);
      if (s % 24 === 0) noise(t, 5, 0.03, 'bandpass', 300 + Math.random() * 400, 3, music, 2, 2);
    },
    rain: function (t, s) {
      if (s % 40 === 0) { var f = noise(t, 10.5, 0.05, 'lowpass', 1800, 0.3, music, 1.5, 1.5); }
      if (s % 32 === 0) pad([38, 45, 50, 53], t, 8.5, 0.025, 'triangle');
      if (s % 6 === 0 && Math.random() < 0.4) piano([62, 65, 69, 72, 74][(Math.random() * 5) | 0], t, 0.04);
    },
    tension: function (t, s) {
      if (s % 4 === 0) { osc('sine', 55, t, 0.05, 0.25, music, 0.002, 0.15, 0.01, 0.1); }
      if (s % 4 === 1) { osc('sine', 50, t, 0.05, 0.16, music, 0.002, 0.12, 0.01, 0.1); }
      if (s % 32 === 0) pad([46, 47, 53, 58], t, 8.5, 0.03);
      if (s % 16 === 12 && Math.random() < 0.5) osc('sine', 1760 + Math.random() * 300, t, 1.5, 0.015, music, 1, 0.5, 0.8, 1);
    },
    chase: function (t, s) {
      var bass = [40, 40, 52, 40, 41, 40, 52, 41];
      osc('sawtooth', mtof(bass[s % 8] - 12), t, 0.08, 0.12, music, 0.003, 0.06, 0.3, 0.05);
      if (s % 2 === 0) noise(t, 0.03, 0.12, 'highpass', 6000, 1, music);
      if (s % 4 === 0) { osc('sine', 60, t, 0.05, 0.45, music, 0.001, 0.12, 0.01, 0.1); }
      if (s % 8 === 6) noise(t, 0.08, 0.2, 'bandpass', 1200, 2, music);
      if (s % 16 === 0) pad([52, 53, 59], t, 4, 0.03);
    },
    musicbox: function (t, s) {
      if (s % 2 === 0) { var n = boxSeq[(s / 2) % 32]; if (n > 0) musicBox(n - (Math.random() < 0.08 ? 1 : 0), t, 0.09); }
      if (s % 64 === 0) pad([45, 52], t, 16, 0.02, 'triangle');
    },
    memory: function (t, s) {
      if (s % 3 === 0) musicBox([69, 72, 76, 79, 76, 72][(s / 3) % 6], t, 0.05);
      if (s % 48 === 0) pad([57, 64, 69], t, 12, 0.025, 'sine');
      if (s % 24 === 10) noise(t, 3, 0.015, 'bandpass', 2400, 4, music, 1, 1);
    },
    finale: function (t, s) {
      if (s % 2 === 0) piano([45, 52, 57, 60, 64, 60, 57, 52][(s / 2) % 8] + (s % 64 >= 32 ? -2 : 0), t, 0.07);
      if (s % 32 === 0) pad(s % 64 < 32 ? [33, 45, 52] : [31, 43, 50], t, 8.5, 0.04);
      if (s % 8 === 4) { osc('sine', 48, t, 0.05, 0.2, music, 0.002, 0.2, 0.01, 0.1); }
    }
  };
  function sched() {
    if (!ac) return;
    var now = ac.currentTime;
    if (nextT < now) nextT = now + 0.05;
    while (nextT < now + 0.35) {
      var bt = mood === 'chase' ? 0.11 : BEAT;
      try { if (mood) MOODS[mood](nextT, step); ambEvents(nextT); } catch (e) {}
      step++; nextT += bt;
    }
  }
  function setMood(m) {
    if (!ac) { mood = m; return; }
    if (m === mood) return;
    mood = m; step = 0;
    music.gain.cancelScheduledValues(ac.currentTime);
    music.gain.setValueAtTime(0.0001, ac.currentTime);
    music.gain.linearRampToValueAtTime(vol.music, ac.currentTime + 1.5);
  }

  // ---- footstep bank: realistic steps rendered sample-by-sample at startup (no tones) ----
  function makeStepBank(sr, rnd, only) {
    rnd = rnd || Math.random;
    function biq(x, type, f, q) { // RBJ biquad, in place
      var w = 2 * Math.PI * f / sr, cs = Math.cos(w), al = Math.sin(w) / (2 * (q || 0.707)), b0, b1, b2, a0 = 1 + al, a1 = -2 * cs, a2 = 1 - al;
      if (type === 'lp') { b0 = (1 - cs) / 2; b1 = 1 - cs; b2 = b0; } else if (type === 'hp') { b0 = (1 + cs) / 2; b1 = -(1 + cs); b2 = b0; } else { b0 = al; b1 = 0; b2 = -al; }
      var x1 = 0, x2 = 0, y1 = 0, y2 = 0; for (var i = 0; i < x.length; i++) { var y = (b0 * x[i] + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2) / a0; x2 = x1; x1 = x[i]; y2 = y1; y1 = y; x[i] = y; } return x;
    }
    function nz(n) { var a = new Float32Array(n); for (var i = 0; i < n; i++) a[i] = rnd() * 2 - 1; return a; }
    function add(out, src, at, gain, att, dec) { // mix src into out at time `at` with an attack/decay envelope (seconds)
      var o = Math.floor(at * sr), A = Math.max(1, att * sr), D = dec * sr;
      for (var i = 0; i < src.length && o + i < out.length; i++) { var e = i < A ? i / A : Math.exp(-(i - A) / D); out[o + i] += src[i] * e * gain; }
    }
    function band(n, type, f, q) { return biq(nz(n), type, f, q); }
    function modes(out, at, list, gain) { var o = Math.floor(at * sr); list.forEach(function (m) { var f = m[0] * (0.92 + rnd() * 0.16), tau = m[2] * sr, ph = rnd() * 6.28; for (var i = 0; i < tau * 6 && o + i < out.length; i++) out[o + i] += Math.sin(ph + 2 * Math.PI * f * i / sr) * Math.exp(-i / tau) * m[1] * gain * Math.min(1, i / (0.0008 * sr)); }); }
    function grains(out, at, span, count, fLo, fHi, gain, durLo, durHi) {
      for (var k = 0; k < count; k++) { var u = Math.pow(rnd(), 1.8), t0 = at + u * span, d = durLo + rnd() * (durHi - durLo), n = Math.floor(d * sr * 4) + 8, g = band(n, 'bp', fLo + rnd() * (fHi - fLo), 1.2 + rnd() * 2);
        add(out, g, t0, gain * (0.3 + rnd() * 0.7) * (1 - u * 0.6), 0.0004, d); }
    }
    function bubble(out, at, gain) { var f0 = 900 + rnd() * 1600, n = Math.floor(0.03 * sr), o = Math.floor(at * sr), ph = 0; for (var i = 0; i < n && o + i < out.length; i++) { var tt = i / sr, f = f0 * (1 + tt * 40); ph += 2 * Math.PI * f / sr; out[o + i] += Math.sin(ph) * Math.exp(-tt / 0.008) * gain * Math.min(1, i / 20); } }
    function normRms(a, target) { // level by loudness of the first 90 ms, not by the peak, so steps sit evenly
      var n = Math.min(a.length, Math.floor(0.09 * sr)), e = 0; for (var i = 0; i < n; i++) e += a[i] * a[i]; var r = Math.sqrt(e / n) || 1, k = target / r, m = 0;
      for (i = 0; i < a.length; i++) { a[i] *= k; m = Math.max(m, Math.abs(a[i])); } if (m > 0.95) for (i = 0; i < a.length; i++) a[i] *= 0.95 / m;
      var fade = Math.floor(0.015 * sr); for (i = 0; i < fade; i++) a[a.length - 1 - i] *= i / fade; return a; }
    function echo(a, taps) { var c = Float32Array.from(a); taps.forEach(function (tp) { var d = Math.floor(tp[0] * sr); for (var i = a.length - 1; i >= d; i--) a[i] += c[i - d] * tp[1]; }); }
    var N = Math.floor(0.3 * sr), B = {};
    // a shoe landing: mostly the low thud of the sole, a little mid "contact", and only a trace of click
    function impact(out, at, gain, bodyF, midF, click, att) {
      add(out, band(Math.floor(0.16 * sr), 'lp', bodyF, 0.9), at, 1.0 * gain, att || 0.003, 0.03);
      add(out, band(Math.floor(0.08 * sr), 'bp', midF, 0.9), at, 0.32 * gain, 0.002, 0.012);
      if (click) add(out, band(Math.floor(0.02 * sr), 'bp', 2400, 1.2), at, click * gain, 0.0006, 0.002);
    }
    function scuff(out, at, gain, f) { add(out, band(Math.floor(0.12 * sr), 'bp', f, 0.7), at, gain, 0.02, 0.035); }
    var gen = {
      wood: function (o) { var toe = 0.045 + rnd() * 0.015; impact(o, 0, 1, 300, 650, 0.06); modes(o, 0.001, [[118, 0.5, 0.028], [205, 0.4, 0.024], [340, 0.25, 0.018]], 0.35); impact(o, toe, 0.38, 380, 800, 0.03); scuff(o, 0.11, 0.05, 900); },
      tile: function (o) { var toe = 0.04 + rnd() * 0.012; impact(o, 0, 0.85, 260, 1100, 0.16, 0.0015); modes(o, 0.001, [[880, 0.12, 0.01], [1700, 0.06, 0.007]], 0.5); impact(o, toe, 0.32, 300, 1300, 0.1, 0.0015); scuff(o, 0.1, 0.04, 1600); },
      concrete: function (o) { var toe = 0.045 + rnd() * 0.015; impact(o, 0, 0.95, 240, 900, 0.09, 0.002); grains(o, 0.005, 0.07, 14, 900, 2600, 0.06, 0.002, 0.005); impact(o, toe, 0.35, 280, 1000, 0.05); scuff(o, 0.1, 0.07, 1300); },
      soft: function (o) { var toe = 0.05 + rnd() * 0.02; impact(o, 0, 1, 230, 420, 0, 0.006); impact(o, toe, 0.35, 260, 480, 0, 0.006); scuff(o, 0.09, 0.025, 1500); },
      grass: function (o) { impact(o, 0, 0.7, 200, 450, 0, 0.008); grains(o, 0.004, 0.19, 55, 1400, 4800, 0.16, 0.003, 0.012); add(o, band(Math.floor(0.25 * sr), 'bp', 2600, 0.5), 0.01, 0.12, 0.04, 0.07); },
      gravel: function (o) { impact(o, 0, 0.8, 220, 600, 0.02, 0.004); grains(o, 0.002, 0.16, 75, 700, 3200, 0.3, 0.003, 0.01); grains(o, 0.06, 0.12, 30, 900, 3500, 0.18, 0.003, 0.008); },
      wet: function (o) { var toe = 0.05 + rnd() * 0.015; impact(o, 0, 0.9, 260, 800, 0.05, 0.003); add(o, band(Math.floor(0.14 * sr), 'bp', 1400 + rnd() * 700, 0.6), 0.004, 0.28, 0.006, 0.05); grains(o, 0.02, 0.14, 16, 1200, 3500, 0.07, 0.003, 0.009);
        for (var k = 0; k < 2; k++) bubble(o, 0.05 + rnd() * 0.12, 0.018); impact(o, toe, 0.3, 300, 900, 0.03); },
      metal: function (o) { var toe = 0.045 + rnd() * 0.015; impact(o, 0, 0.9, 260, 900, 0.1); modes(o, 0.001, [[410, 0.2, 0.09], [690, 0.15, 0.07], [1130, 0.1, 0.05], [1790, 0.05, 0.04]], 0.35); impact(o, toe, 0.3, 300, 1000, 0.06); }
    };
    var LPF = { wood: 2600, tile: 4200, concrete: 3400, soft: 1500, grass: 5000, gravel: 4500, wet: 4000, metal: 4500 };
    var ECHO = { tile: [[0.011, 0.22], [0.019, 0.14], [0.033, 0.08]], concrete: [[0.013, 0.16], [0.027, 0.08]], wood: [[0.012, 0.1]], metal: [[0.015, 0.15], [0.029, 0.08]] };
    (only ? [only] : Object.keys(gen)).forEach(function (k) { B[k] = []; for (var v = 0; v < 5; v++) { var o = new Float32Array(N); gen[k](o); biq(o, 'lp', LPF[k], 0.6); biq(o, 'lp', LPF[k] * 1.3, 0.6); biq(o, 'hp', 50); if (ECHO[k]) echo(o, ECHO[k]); B[k].push(normRms(o, 0.18)); } });
    return B;
  }
  var STEPS = null, STEPG = { wood: 0.22, tile: 0.2, concrete: 0.25, soft: 0.17, grass: 0.27, gravel: 0.2, wet: 0.26, metal: 0.19 }, lastV = {}, stepBus = null, stepRev = null;
  var SPACE = { hard: 0.45, room: 0.25, soft: 0.1, out: 0.04 };
  function stepSpace(sp) { if (stepRev) stepRev.gain.setTargetAtTime(SPACE[sp] === undefined ? 0.2 : SPACE[sp], ac.currentTime, 0.3); }
  var SURFS = ['wood', 'tile', 'concrete', 'soft', 'grass', 'gravel', 'wet', 'metal'];
  // real footstep recordings (js/stepdata.js), decoded once; the synthesised bank is only a fallback
  var REAL = {}, realFailed = false;
  function loadReal() {
    var D = window.STEPDATA; if (!D) { realFailed = true; ensureSteps(); return; }
    SURFS.forEach(function (k) { (D[k] || []).forEach(function (b64) {
      var bin = atob(b64), u = new Uint8Array(bin.length); for (var i = 0; i < bin.length; i++) u[i] = bin.charCodeAt(i);
      var ok = function (buf) { (REAL[k] = REAL[k] || []).push(buf); }, bad = function () { if (!realFailed) { realFailed = true; ensureSteps(); } };
      try { var pr = ac.decodeAudioData(u.buffer, ok, bad); if (pr && pr.catch) pr.catch(bad); } catch (e) { bad(); }
    }); });
  }
  function ensureSurface(k) { STEPS = STEPS || {}; if (STEPS[k]) return; var raw = makeStepBank(ac.sampleRate, null, k); STEPS[k] = raw[k].map(function (a) { var b = ac.createBuffer(1, a.length, ac.sampleRate); b.getChannelData(0).set(a); return b; }); }
  function ensureSteps() { var i = 0; (function next() { if (i >= SURFS.length) return; ensureSurface(SURFS[i++]); setTimeout(next, 120); })(); }
  function playStep(t, surf, run) {
    if (SURFS.indexOf(surf) < 0) surf = 'concrete';
    var list = REAL[surf]; if (!list || list.length < 2) { ensureSurface(surf); list = STEPS[surf]; }
    var v = Math.floor(Math.random() * list.length); if (v === lastV[surf]) v = (v + 1) % list.length; lastV[surf] = v;
    if (!stepBus) { stepBus = ac.createGain(); var lp = ac.createBiquadFilter(); lp.type = 'lowpass'; lp.frequency.value = 7000; lp.Q.value = 0.5; stepBus.connect(lp); lp.connect(sfxBus); stepRev = ac.createGain(); stepRev.gain.value = 0.2; stepBus.connect(stepRev); stepRev.connect(revSend); stepSpace(ambWant.space); }
    var src = ac.createBufferSource(), g = ac.createGain(); src.buffer = list[v]; src.playbackRate.value = (run ? 1.02 : 0.93) + Math.random() * 0.12;
    g.gain.value = (STEPG[surf] || 0.4) * (run ? 1.25 : 1) * (0.85 + Math.random() * 0.25); src.connect(g); g.connect(stepBus); src.start(t);
    if (surf === 'wood' && Math.random() < 0.08) creak(t + 0.04, 0.25 + Math.random() * 0.2, 170 + Math.random() * 100, 0.018);
  }
  // ---- SFX ----
  var SFX = {
    // footsteps by surface: heel then toe, randomised so no two are identical
    step: function (t, surf, run) { playStep(t, surf, run); },
    run: function (t, surf) { SFX.step(t, surf, true); },
    door: function (t) {
      creak(t, 0.55, 140 + Math.random() * 60, 0.05); creak(t + 0.2, 0.4, 210 + Math.random() * 60, 0.03);
      burst(t + 0.62, 0.02, 0.25, 'bandpass', 2600, 0, 4); knock(t + 0.66, 62, 0.45, 0.22); burst(t + 0.66, 0.18, 0.2, 'lowpass', 400, 120, 0.7);
    },
    locked: function (t) { for (var k = 0; k < 3; k++) { var tt = t + k * 0.075 + Math.random() * 0.02; burst(tt, 0.03, 0.22, 'bandpass', 1800 + Math.random() * 900, 0, 7); knock(tt, 150, 0.08, 0.04); } burst(t + 0.25, 0.04, 0.12, 'bandpass', 1200, 0, 5); },
    pickup: function (t) { burst(t, 0.06, 0.12, 'bandpass', 3000, 1500, 1); osc('sine', 660, t + 0.03, 0.04, 0.06, sfxBus, 0.004, 0.1, 0.3, 0.25); osc('sine', 990, t + 0.1, 0.06, 0.05, sfxBus, 0.004, 0.12, 0.3, 0.45); },
    // dialog text: a soft typewriter/tape tick instead of a beep
    blip: function (t) { burst(t, 0.012, 0.045, 'bandpass', 1800 + Math.random() * 1400, 0, 2.5); knock(t, 300 + Math.random() * 80, 0.012, 0.015); },
    select: function (t) { burst(t, 0.015, 0.09, 'bandpass', 2200, 0, 3); knock(t, 420, 0.03, 0.03); },
    confirm: function (t) { burst(t, 0.02, 0.12, 'bandpass', 1600, 0, 2); osc('sine', 440, t, 0.04, 0.05, sfxBus, 0.004, 0.08, 0.3, 0.15); osc('sine', 660, t + 0.06, 0.05, 0.045, sfxBus, 0.004, 0.1, 0.3, 0.25); },
    wrong: function (t) { burst(t, 0.03, 0.2, 'bandpass', 900, 0, 4); osc('triangle', 98, t, 0.22, 0.12, sfxBus, 0.005, 0.1, 0.6, 0.12); osc('triangle', 104, t, 0.22, 0.12, sfxBus, 0.005, 0.1, 0.6, 0.12); },
    solved: function (t) { burst(t, 0.03, 0.2, 'bandpass', 2000, 0, 3); [60, 64, 67, 72].forEach(function (m, i) { piano(m, t + 0.05 + i * 0.1, 0.11, sfxBus); }); },
    stinger: function (t) {
      [36, 37, 43, 48, 49, 54].forEach(function (m) { osc('sawtooth', mtof(m), t, 0.6, 0.05, sfxBus, 0.005, 0.5, 0.4, 1.2, (Math.random() - 0.5) * 30); });
      burst(t, 0.9, 0.3, 'bandpass', 3500, 600, 0.8); knock(t, 38, 0.6, 0.9);
    },
    static: function (t) { burst(t, 0.7, 0.16, 'bandpass', 3200, 2400, 0.6); for (var k = 0; k < 6; k++) burst(t + Math.random() * 0.6, 0.015, 0.12, 'highpass', 5000, 0, 1); },
    tape: function (t) { burst(t, 0.03, 0.35, 'bandpass', 1600, 0, 2); knock(t, 110, 0.2, 0.06); burst(t + 0.13, 0.04, 0.3, 'bandpass', 900, 0, 2); knock(t + 0.13, 80, 0.25, 0.08); burst(t + 0.2, 0.5, 0.05, 'bandpass', 500, 300, 2); },
    heartbeat: function (t) { knock(t, 50, 0.55, 0.16); burst(t, 0.06, 0.08, 'lowpass', 200, 0, 0.7); knock(t + 0.22, 44, 0.4, 0.14); },
    phone: function (t) { // old bell telephone: two bells hammered at 20 Hz
      for (var i = 0; i < 2; i++) { var t0 = t + i * 1.6; [1046, 1318, 2093].forEach(function (f, n) { var o = ac.createOscillator(), g = ac.createGain(), am = ac.createOscillator(), ag = ac.createGain(), trem = ac.createGain(); o.frequency.value = f; am.type = 'square'; am.frequency.value = 20; ag.gain.value = 0.5; trem.gain.value = 0.5; am.connect(ag); ag.connect(trem.gain); o.connect(trem); trem.connect(g); g.gain.setValueAtTime(0.0001, t0); g.gain.linearRampToValueAtTime(n === 2 ? 0.03 : 0.08, t0 + 0.01); g.gain.setValueAtTime(n === 2 ? 0.03 : 0.08, t0 + 1); g.gain.exponentialRampToValueAtTime(0.0001, t0 + 1.25); g.connect(sfxBus); o.start(t0); am.start(t0); o.stop(t0 + 1.3); am.stop(t0 + 1.3); }); }
    },
    thunder: function (t) { burst(t, 0.25, 0.4, 'highpass', 1500, 400, 0.7); burst(t + 0.05, 3.2, 0.45, 'lowpass', 400, 60, 0.8, sfxBus, brownBuf); burst(t + 0.6 + Math.random() * 0.5, 2.2, 0.3, 'lowpass', 200, 50, 0.8, sfxBus, brownBuf); },
    metal: function (t) { burst(t, 0.02, 0.25, 'bandpass', 3000, 0, 2); [210, 377, 512, 811, 1340].forEach(function (f) { osc('sine', f * (0.98 + Math.random() * 0.04), t, 0.02, 0.05, sfxBus, 0.001, 1.4, 0.001, 0.7); }); },
    splash: function (t) {
      burst(t, 0.06, 0.4, 'lowpass', 900, 0, 0.7); knock(t, 70, 0.3, 0.12); burst(t + 0.02, 0.6, 0.3, 'bandpass', 2500, 900, 0.7); burst(t + 0.08, 0.9, 0.12, 'highpass', 5000, 0, 0.6);
      for (var k = 0; k < 7; k++) { var tt = t + 0.15 + Math.random() * 0.8, o = ac.createOscillator(), g = ac.createGain(), f0 = 500 + Math.random() * 900; o.frequency.setValueAtTime(f0, tt); o.frequency.exponentialRampToValueAtTime(f0 * 1.8, tt + 0.04); g.gain.setValueAtTime(0.0001, tt); g.gain.linearRampToValueAtTime(0.04, tt + 0.005); g.gain.exponentialRampToValueAtTime(0.0001, tt + 0.05); o.connect(g); g.connect(sfxBus); o.start(tt); o.stop(tt + 0.08); }
    },
    fire: function (t) { burst(t, 0.3, 0.25, 'lowpass', 1500, 300, 0.6); burst(t, 1.6, 0.14, 'lowpass', 500, 300, 0.5, sfxBus, brownBuf); for (var k = 0; k < 14; k++) burst(t + Math.random() * 1.4, 0.008 + Math.random() * 0.01, 0.12 + Math.random() * 0.15, 'bandpass', 2000 + Math.random() * 3000, 0, 2); },
    hum: function (t) { [60, 120, 180].forEach(function (f, n) { osc('sine', f, t, 1.2, [0.06, 0.04, 0.015][n], sfxBus, 0.15, 0.2, 1, 0.4); }); burst(t, 1.4, 0.02, 'bandpass', 3000, 0, 4); },
    gun: function (t) { burst(t, 0.012, 0.9, 'highpass', 1500, 0, 0.7); burst(t, 0.18, 0.7, 'lowpass', 3000, 300, 0.6); knock(t, 55, 0.8, 0.35); burst(t + 0.05, 1.4, 0.15, 'lowpass', 900, 150, 0.6, sfxBus, brownBuf); },
    tick: function (t) { burst(t, 0.008, 0.25, 'bandpass', 4000, 0, 4); knock(t, 900, 0.03, 0.01); },
    death: function (t) {
      osc('sawtooth', 220, t, 1.5, 0.1, sfxBus, 0.005, 1, 0.5, 1.5).frequency.exponentialRampToValueAtTime(40, t + 2);
      burst(t, 2.2, 0.35, 'bandpass', 2500, 400, 0.5); knock(t, 40, 0.6, 1.2);
    }
  };
  // ---- room ambience: continuous beds + occasional events ----
  function loopBed(buf, ftype, f, q, gain) {
    var s = ac.createBufferSource(), fl = ac.createBiquadFilter(), g = ac.createGain();
    s.buffer = buf; s.loop = true; fl.type = ftype; fl.frequency.value = f; fl.Q.value = q; g.gain.value = 0.0001;
    s.connect(fl); fl.connect(g); g.connect(ambBus); s.start(0, Math.random() * 1.5); return { g: g, f: fl, peak: gain };
  }
  function applyAmbient() {
    if (!ac) return; var now = ac.currentTime;
    if (!amb.rain) {
      amb.rain = loopBed(noiseBuf, 'bandpass', 2600, 0.5, 0.07); amb.rainLow = loopBed(brownBuf, 'lowpass', 700, 0.5, 0.12);
      amb.wind = loopBed(brownBuf, 'bandpass', 380, 0.8, 0.09); amb.water = loopBed(brownBuf, 'lowpass', 500, 0.7, 0.07);
      amb.fire = loopBed(brownBuf, 'lowpass', 600, 0.5, 0.12); amb.hum = loopBed(noiseBuf, 'bandpass', 120, 18, 0.05);
      var lfo = ac.createOscillator(), lg = ac.createGain(); lfo.frequency.value = 0.08; lg.gain.value = 160; lfo.connect(lg); lg.connect(amb.wind.f.frequency); lfo.start();
      var lfo2 = ac.createOscillator(), lg2 = ac.createGain(); lfo2.frequency.value = 0.35; lg2.gain.value = 180; lfo2.connect(lg2); lg2.connect(amb.water.f.frequency); lfo2.start();
    }
    var map = { rain: ambWant.rain, rainLow: ambWant.rain, wind: ambWant.wind, water: ambWant.water, fire: ambWant.fire, hum: ambWant.hum };
    Object.keys(map).forEach(function (k) { var a = amb[k]; a.g.gain.cancelScheduledValues(now); a.g.gain.setValueAtTime(Math.max(0.0001, a.g.gain.value), now); a.g.gain.linearRampToValueAtTime(map[k] ? a.peak * (typeof map[k] === 'number' ? map[k] : 1) : 0.0001, now + 1.2); });
  }
  function ambient(o) { ambWant = o || {}; applyAmbient(); if (stepRev) stepSpace(ambWant.space); }
  function ambEvents(t) { // called from the scheduler every beat
    if (ambWant.fire && Math.random() < 0.7) for (var k = 0; k < 2; k++) burst(t + Math.random() * 0.25, 0.006 + Math.random() * 0.012, 0.05 + Math.random() * 0.1, 'bandpass', 1800 + Math.random() * 3500, 0, 2, ambBus);
    if (ambWant.drip && Math.random() < 0.06) { var o = ac.createOscillator(), g = ac.createGain(), f0 = 900 + Math.random() * 900; o.frequency.setValueAtTime(f0, t); o.frequency.exponentialRampToValueAtTime(f0 * 2.2, t + 0.05); g.gain.setValueAtTime(0.0001, t); g.gain.linearRampToValueAtTime(0.05, t + 0.004); g.gain.exponentialRampToValueAtTime(0.0001, t + 0.08); o.connect(g); g.connect(ambBus); g.connect(revSend); o.start(t); o.stop(t + 0.1); }
    if (ambWant.water && Math.random() < 0.18) burst(t, 0.18 + Math.random() * 0.2, 0.04, 'bandpass', 600 + Math.random() * 500, 300, 1.5, ambBus, brownBuf);
    if (ambWant.rain && Math.random() < 0.25) burst(t + Math.random() * 0.2, 0.02, 0.03 + Math.random() * 0.03, 'highpass', 3000 + Math.random() * 3000, 0, 1, ambBus);
    if (ambWant.wind && Math.random() < 0.015) burst(t, 1.5, 0.03, 'bandpass', 1200, 500, 3, ambBus);
  }
  function sfx(name, a) { if (!ac || !SFX[name]) return; try { SFX[name](ac.currentTime + 0.01, a); } catch (e) {} }
  function setVol(m, s) { vol.music = m; vol.sfx = s; if (music) { music.gain.value = m; sfxBus.gain.value = s; ambBus.gain.value = s; } }
  function suspend(b) { if (!ac) return; if (b) ac.suspend(); else ac.resume(); }
  return { _sfx: function () { return SFX; }, _real: REAL, _bank: makeStepBank, init: init, mood: setMood, sfx: sfx, ambient: ambient, setVol: setVol, vol: vol, suspend: suspend, get mood_() { return mood; } };
})();
