// DEAD AIR — procedural analog soundtrack & SFX (WebAudio). No audio files: everything is synthesized,
// then run through a "worn tape" chain (wow/flutter, lowpass, hiss) for the analog feel.
var Sound = (function () {
  var ac = null, master, music, sfxBus, tapeIn, reverb, revSend, noiseBuf, mood = null, nextT = 0, step = 0, timer = null;
  var vol = { music: 0.55, sfx: 0.8 };

  function init() {
    if (ac) { if (ac.state === 'suspended') ac.resume(); return; }
    var AC = window.AudioContext || window.webkitAudioContext; if (!AC) return;
    ac = new AC();
    master = ac.createGain(); master.gain.value = 0.9; master.connect(ac.destination);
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
    // noise buffer
    noiseBuf = ac.createBuffer(1, ac.sampleRate * 2, ac.sampleRate);
    var d = noiseBuf.getChannelData(0); for (var i = 0; i < d.length; i++) d[i] = Math.random() * 2 - 1;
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
    if (!ac || !mood) return;
    var now = ac.currentTime;
    if (nextT < now) nextT = now + 0.05;
    while (nextT < now + 0.35) {
      var bt = mood === 'chase' ? 0.11 : BEAT;
      try { MOODS[mood](nextT, step); } catch (e) {}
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

  // ---- SFX ----
  var SFX = {
    step: function (t) { noise(t, 0.04, 0.12, 'lowpass', 400 + Math.random() * 200, 1); },
    run: function (t) { noise(t, 0.05, 0.16, 'lowpass', 600 + Math.random() * 200, 1); },
    door: function (t) {
      var o = osc('sawtooth', 180, t, 0.5, 0.05, sfxBus, 0.05, 0.3, 0.6, 0.2); o.frequency.linearRampToValueAtTime(260, t + 0.5);
      noise(t + 0.55, 0.1, 0.4, 'lowpass', 200, 1); osc('sine', 60, t + 0.55, 0.05, 0.4, sfxBus, 0.001, 0.2, 0.01, 0.1);
    },
    locked: function (t) { noise(t, 0.05, 0.3, 'bandpass', 900, 3); noise(t + 0.09, 0.05, 0.3, 'bandpass', 800, 3); },
    pickup: function (t) { osc('sine', 880, t, 0.06, 0.12, sfxBus, 0.003, 0.05, 0.4, 0.1); osc('sine', 1320, t + 0.08, 0.1, 0.1, sfxBus, 0.003, 0.08, 0.4, 0.3); },
    blip: function (t) { osc('square', 1400 + Math.random() * 300, t, 0.01, 0.015, sfxBus, 0.001, 0.01, 0.1, 0.01); },
    select: function (t) { osc('square', 660, t, 0.03, 0.04, sfxBus, 0.001, 0.02, 0.3, 0.03); },
    confirm: function (t) { osc('square', 520, t, 0.04, 0.04, sfxBus); osc('square', 780, t + 0.06, 0.06, 0.04, sfxBus); },
    wrong: function (t) { osc('sawtooth', 110, t, 0.25, 0.1, sfxBus, 0.005, 0.1, 0.6, 0.1); osc('sawtooth', 116, t, 0.25, 0.1, sfxBus, 0.005, 0.1, 0.6, 0.1); },
    solved: function (t) { [60, 64, 67, 72].forEach(function (m, i) { piano(m, t + i * 0.09, 0.12, sfxBus); }); },
    stinger: function (t) {
      [36, 37, 43, 48, 49, 54].forEach(function (m) { osc('sawtooth', mtof(m), t, 0.6, 0.06, sfxBus, 0.005, 0.5, 0.4, 1.2, (Math.random() - 0.5) * 30); });
      noise(t, 0.5, 0.35, 'bandpass', 2000, 0.6, sfxBus, 0.002, 1);
      osc('sine', 40, t, 0.4, 0.6, sfxBus, 0.002, 0.4, 0.2, 0.5);
    },
    static: function (t) { noise(t, 0.6, 0.18, 'bandpass', 3000, 0.5, sfxBus, 0.01, 0.2); },
    tape: function (t) { noise(t, 0.03, 0.5, 'lowpass', 1500, 1); noise(t + 0.12, 0.04, 0.4, 'lowpass', 900, 1); osc('sine', 90, t + 0.12, 0.03, 0.3, sfxBus); },
    heartbeat: function (t) { osc('sine', 55, t, 0.05, 0.5, sfxBus, 0.002, 0.12, 0.01, 0.1); osc('sine', 48, t + 0.22, 0.05, 0.35, sfxBus, 0.002, 0.12, 0.01, 0.1); },
    phone: function (t) { for (var i = 0; i < 2; i++) { osc('square', 440, t + i * 0.45, 0.35, 0.03, sfxBus, 0.005, 0.01, 1, 0.02); osc('square', 480, t + i * 0.45, 0.35, 0.03, sfxBus, 0.005, 0.01, 1, 0.02); } },
    thunder: function (t) { noise(t, 2.5, 0.35, 'lowpass', 160, 0.7, sfxBus, 0.05, 2); },
    metal: function (t) { [210, 377, 512, 811].forEach(function (f) { osc('sine', f, t, 0.02, 0.06, sfxBus, 0.001, 1.2, 0.001, 0.6); }); },
    splash: function (t) { noise(t, 0.4, 0.3, 'lowpass', 1200, 0.6, sfxBus, 0.005, 0.4); },
    fire: function (t) { noise(t, 1.2, 0.15, 'lowpass', 500, 0.5, sfxBus, 0.2, 0.5); },
    hum: function (t) { osc('sawtooth', 60, t, 1.2, 0.03, sfxBus, 0.2, 0.2, 1, 0.4); },
    gun: function (t) { noise(t, 0.08, 0.9, 'lowpass', 2500, 0.5, sfxBus, 0.001, 0.5); osc('sine', 70, t, 0.1, 0.8, sfxBus, 0.001, 0.2, 0.1, 0.3); },
    tick: function (t) { noise(t, 0.01, 0.3, 'highpass', 3000, 1); },
    death: function (t) {
      osc('sawtooth', 220, t, 1.5, 0.12, sfxBus, 0.005, 1, 0.5, 1.5).frequency.exponentialRampToValueAtTime(40, t + 2);
      noise(t, 1.8, 0.4, 'bandpass', 1500, 0.5, sfxBus, 0.002, 1.5);
    }
  };
  function sfx(name) { if (!ac || !SFX[name]) return; try { SFX[name](ac.currentTime + 0.01); } catch (e) {} }
  function setVol(m, s) { vol.music = m; vol.sfx = s; if (music) { music.gain.value = m; sfxBus.gain.value = s; } }
  function suspend(b) { if (!ac) return; if (b) ac.suspend(); else ac.resume(); }
  return { init: init, mood: setMood, sfx: sfx, setVol: setVol, vol: vol, suspend: suspend, get mood_() { return mood; } };
})();
