// DEAD AIR — engine: rendering, lighting, VHS post-fx, input, scripting, puzzles, menus.
var CHAPTERS = [];
var G = (function () {
  var G = {
    mode: 'boot', t: 0, gen: 0, flags: {}, inv: [], obj: '', objT: 0,
    pl: { x: 60, dir: 1, frame: 0, ft: 0, moving: false, hidden: false, run: false },
    cam: 0, room: null, roomId: null, ch: null, chIdx: 0, killer: null,
    shot: null, shotP: null, dlg: null, choice: null, puz: null, card: null, paper: null,
    fade: 0, fadeTo: 0, fadeRes: null, flick: 0, shake: 0, glitch: 0, running: 0, chase: null,
    timers: [], roomTitle: 0, darkOv: null, save: { unlocked: 1, music: true, fx: true }, menu: null, toast: null, toastT: 0
  };
  var cv, D, buf, g, lc, lg, noiseC, scanC, s = 1, ox = 0, oy = 0, dpr = 1;
  var ABORT = { abort: true };

  // ---------------- save ----------------
  function loadSave() { try { var d = JSON.parse(localStorage.getItem('deadair_save') || '{}'); Object.assign(G.save, d); } catch (e) {} }
  function writeSave() { try { localStorage.setItem('deadair_save', JSON.stringify(G.save)); } catch (e) {} }

  // ---------------- input ----------------
  var IN = { l: 0, r: 0, u: 0, d: 0, a: 0, b: 0, p: 0 }, PREV = {}, KEYS = {}, TOUCH = {}, rep = {};
  function pressed(k) { return IN[k] && !PREV[k]; }
  function repeat(k, dt) { // key repeat for menus/puzzles
    if (!IN[k]) { rep[k] = 0; return false; }
    if (!PREV[k]) { rep[k] = 0.35; return true; }
    rep[k] -= dt; if (rep[k] <= 0) { rep[k] = 0.07; return true; } return false;
  }
  var KM = { ArrowLeft: 'l', a: 'l', A: 'l', ArrowRight: 'r', d: 'r', D: 'r', ArrowUp: 'u', w: 'u', W: 'u', ArrowDown: 'd', s: 'd', S: 'd',
    z: 'a', Z: 'a', Enter: 'a', ' ': 'a', e: 'a', x: 'b', X: 'b', Shift: 'b', Escape: 'p', p: 'p', P: 'p' };
  function initInput() {
    window.addEventListener('keydown', function (e) { var k = KM[e.key]; if (k) { KEYS[k] = 1; e.preventDefault(); } Sound.init(); });
    window.addEventListener('keyup', function (e) { var k = KM[e.key]; if (k) KEYS[k] = 0; });
    var dp = document.getElementById('dpad'), ptr = {};
    function dpUpdate() {
      TOUCH.l = TOUCH.r = TOUCH.u = TOUCH.d = 0;
      var r = dp.getBoundingClientRect(), cx = r.left + r.width / 2, cy = r.top + r.height / 2;
      for (var id in ptr) {
        var dx = ptr[id].x - cx, dy = ptr[id].y - cy;
        if (Math.abs(dx) < 10 && Math.abs(dy) < 10) continue;
        if (Math.abs(dx) > Math.abs(dy) * 0.6) TOUCH[dx < 0 ? 'l' : 'r'] = 1;
        if (Math.abs(dy) > Math.abs(dx) * 0.6) TOUCH[dy < 0 ? 'u' : 'd'] = 1;
      }
      ['up', 'down', 'left', 'right'].forEach(function (n) { dp.querySelector('.' + n).classList.toggle('on', !!TOUCH[n[0] === 'u' ? 'u' : n[0] === 'd' ? 'd' : n[0]]); });
    }
    dp.addEventListener('pointerdown', function (e) { Sound.init(); dp.setPointerCapture(e.pointerId); ptr[e.pointerId] = { x: e.clientX, y: e.clientY }; dpUpdate(); e.preventDefault(); });
    dp.addEventListener('pointermove', function (e) { if (ptr[e.pointerId]) { ptr[e.pointerId] = { x: e.clientX, y: e.clientY }; dpUpdate(); } });
    ['pointerup', 'pointercancel', 'lostpointercapture'].forEach(function (ev) { dp.addEventListener(ev, function (e) { delete ptr[e.pointerId]; dpUpdate(); }); });
    [['btnA', 'a'], ['btnB', 'b'], ['btnP', 'p']].forEach(function (b) {
      var el = document.getElementById(b[0]);
      el.addEventListener('pointerdown', function (e) { Sound.init(); el.setPointerCapture(e.pointerId); TOUCH[b[1]] = 1; el.classList.add('on'); e.preventDefault(); });
      ['pointerup', 'pointercancel', 'lostpointercapture'].forEach(function (ev) { el.addEventListener(ev, function () { TOUCH[b[1]] = 0; el.classList.remove('on'); }); });
    });
    cv.addEventListener('pointerdown', function (e) { Sound.init(); if (G.mode === 'title' || G.dlg || G.paper || G.card) TOUCH.tap = 1; });
    cv.addEventListener('pointerup', function () { TOUCH.tap = 0; });
    document.addEventListener('contextmenu', function (e) { e.preventDefault(); });
    document.addEventListener('visibilitychange', function () { if (document.hidden) { Sound.suspend(true); if (G.mode === 'game' && !G.menu) openMenu(); } else Sound.suspend(false); });
  }
  function pollInput() {
    for (var k in IN) PREV[k] = IN[k];
    for (k in IN) IN[k] = (KEYS[k] || TOUCH[k]) ? 1 : 0;
    if (TOUCH.tap) IN.a = 1;
  }

  // ---------------- display ----------------
  function resize() {
    // the backing canvas is capped at ~3x the 320x180 game image: full phone resolution
    // (often 2400x1080) made every post-effect pass several times more expensive for no visible gain
    dpr = Math.min(window.devicePixelRatio || 1, 2);
    var pw = innerWidth * dpr, ph = innerHeight * dpr, sf = Math.min(pw / W, ph / H), q = Math.min(1, MAXS / sf);
    cv.width = Math.floor(pw * q); cv.height = Math.floor(ph * q);
    s = Math.min(cv.width / W, cv.height / H); ox = Math.floor((cv.width - W * s) / 2); oy = Math.floor((cv.height - H * s) / 2);
    scanC = document.createElement('canvas'); scanC.width = 4; scanC.height = Math.max(3, Math.round(s));
    var sg = scanC.getContext('2d'); sg.fillStyle = 'rgba(0,0,0,0.28)'; sg.fillRect(0, 0, 4, Math.max(1, Math.round(s / 3)));
    wrapCache = {};
    // scanlines + vignette never change between frames: draw them once here
    ovC = document.createElement('canvas'); ovC.width = Math.ceil(W * s); ovC.height = Math.ceil(H * s); var og = ovC.getContext('2d');
    og.fillStyle = og.createPattern(scanC, 'repeat'); og.fillRect(0, 0, ovC.width, ovC.height);
    var vg = og.createRadialGradient(ovC.width / 2, ovC.height / 2, H * s * 0.35, ovC.width / 2, ovC.height / 2, W * s * 0.62);
    vg.addColorStop(0, 'rgba(0,0,0,0)'); vg.addColorStop(1, 'rgba(0,0,0,0.65)'); og.fillStyle = vg; og.fillRect(0, 0, ovC.width, ovC.height);
  }
  var MAXS = 3, ovC;
  function initDisplay() {
    cv = document.getElementById('screen'); D = cv.getContext('2d');
    buf = document.createElement('canvas'); buf.width = W; buf.height = H; g = buf.getContext('2d');
    lc = document.createElement('canvas'); lc.width = W; lc.height = H; lg = lc.getContext('2d');
    noiseC = document.createElement('canvas'); noiseC.width = 160; noiseC.height = 90;
    window.addEventListener('resize', resize); resize();
  }
  function genNoise() {
    var ng = noiseC.getContext('2d'), id = ng.createImageData(160, 90), d = id.data;
    for (var i = 0; i < d.length; i += 4) { var v = Math.random() * 255; d[i] = d[i + 1] = d[i + 2] = v; d[i + 3] = 255; }
    ng.putImageData(id, 0, 0);
  }
  // UI text in game coordinates, rendered crisp at display resolution
  function font(sz, bold) { D.font = (bold ? 'bold ' : '') + Math.round(sz * s) + 'px "Courier New", Courier, monospace'; }
  function T(str, x, y, sz, col, align, bold) {
    font(sz, bold); D.textAlign = align || 'left'; D.textBaseline = 'top';
    D.fillStyle = 'rgba(0,0,0,0.8)'; D.fillText(str, ox + x * s + s * 0.5, oy + y * s + s * 0.5);
    D.fillStyle = col || '#ddd'; D.fillText(str, ox + x * s, oy + y * s);
  }
  function box(x, y, w, h, fill, stroke) { D.fillStyle = fill; D.fillRect(ox + x * s, oy + y * s, w * s, h * s); if (stroke) { D.strokeStyle = stroke; D.lineWidth = Math.max(1, s * 0.5); D.strokeRect(ox + x * s, oy + y * s, w * s, h * s); } }
  var wrapCache = {};
  function wrap(str, maxW, sz) {
    var key = str + '|' + maxW + '|' + sz; if (wrapCache[key]) return wrapCache[key];
    font(sz); var out = [];
    str.split('\n').forEach(function (para) {
      var words = para.split(' '), line = '';
      words.forEach(function (w) { var test = line ? line + ' ' + w : w; if (D.measureText(test).width > maxW * s && line) { out.push(line); line = w; } else line = test; });
      out.push(line);
    });
    wrapCache[key] = out; return out;
  }

  // ---------------- scripting ----------------
  function sleep(sec) { var gen = G.gen; return new Promise(function (res) { G.timers.push({ t: sec, res: res, gen: gen }); }); }
  function check(gen) { if (gen !== G.gen) throw ABORT; }
  function has(f) {
    if (!f) return true; if (Array.isArray(f)) return f.every(has);
    if (f[0] === '!') return !has(f.slice(1));
    return !!G.flags[f] || G.inv.some(function (i) { return i.id === f; });
  }
  function say(who, text) { return new Promise(function (res) { G.dlg = { who: who, text: text, shown: 0, res: res }; }); }
  function fadeTo(v, dur) { return new Promise(function (res) { G.fadeTo = v; G.fadeSpd = 1 / (dur || 0.6); G.fadeRes = res; }); }
  async function run(cmds) {
    if (!cmds) return; var gen = G.gen; G.running++;
    try { for (var i = 0; i < cmds.length; i++) { check(gen); await exec(cmds[i], gen); check(gen); } }
    catch (e) { if (e !== ABORT) { console.error(e); } else { throw e; } }
    finally { if (gen === G.gen) G.running = Math.max(0, G.running - 1); }
  }
  async function runSafe(cmds) { try { await run(cmds); } catch (e) { if (e !== ABORT) console.error(e); } }
  G.runSafe = runSafe;
  async function exec(c, gen) {
    if (typeof c === 'string') return say(null, c);
    if (Array.isArray(c)) return say(c[0], c[1]);
    if (typeof c === 'function') return c(G);
    if (c.say !== undefined) return say(c.say, c.m);
    if (c.wait) return sleep(c.wait);
    if (c.fade) return fadeTo(c.fade === 'out' ? 1 : 0, c.dur);
    if (c.shot !== undefined) { G.shot = c.shot; G.shotP = c; G.shotT = 0; return; }
    if (c.card) { G.card = { lines: c.card, t: 0, dur: c.dur || 3.2 }; Sound.sfx('static'); await sleep(c.dur || 3.2); G.card = null; return; }
    if (c.note || c.tape) {
      Sound.sfx(c.tape ? 'tape' : 'pickup');
      return new Promise(function (res) { G.paper = { kind: c.tape ? 'tape' : 'note', text: c.note || c.tape, title: c.title || (c.tape ? 'TAPE' : ''), t: 0, res: res }; });
    }
    if (c.item) { G.inv.push(c.item); Sound.sfx('pickup'); toast('Obtained: ' + c.item.name); return; }
    if (c.take) { G.inv = G.inv.filter(function (i) { return i.id !== c.take; }); return; }
    if (c.set) { [].concat(c.set).forEach(function (f) { G.flags[f] = true; }); return; }
    if (c.unset) { [].concat(c.unset).forEach(function (f) { delete G.flags[f]; }); return; }
    if (c.if !== undefined) return run(has(c.if) ? c.then : c.else);
    if (c.obj) { G.obj = c.obj; G.objT = 5; return; }
    if (c.music !== undefined) { Sound.mood(c.music); return; }
    if (c.sfx) { Sound.sfx(c.sfx); return; }
    if (c.shake) { G.shake = c.shake; return; }
    if (c.flicker) { G.flick = c.flicker; return; }
    if (c.glitch) { G.glitch = c.glitch; Sound.sfx('static'); return; }
    if (c.lightning) { Art.lightning = 0.25; Sound.sfx('thunder'); return; }
    if (c.dark !== undefined) { G.darkOv = c.dark; return; }
    if (c.pl) { if (c.pl.x !== undefined) G.pl.x = c.pl.x; if (c.pl.dir) G.pl.dir = c.pl.dir; return; }
    if (c.walk !== undefined) {
      var tx = c.walk; G.pl.dir = tx > G.pl.x ? 1 : -1;
      while (Math.abs(G.pl.x - tx) > 1) { check(gen); var st = Math.min(Math.abs(tx - G.pl.x), 40 / 60); G.pl.x += G.pl.dir * st; G.pl.moving = true; animPlayer(1 / 60); await sleep(1 / 60); }
      G.pl.moving = false; return;
    }
    if (c.prop) { findThing(c.prop.id, function (o) { Object.assign(o, c.prop); }); return; }
    if (c.goto) return gotoRoom(c.goto, c.x, c.dir);
    if (c.killer !== undefined) { G.killer = c.killer ? Object.assign({ dir: -1, speed: 40, mode: 'stand' }, c.killer) : null; return; }
    if (c.chase) return startChase(c.chase);
    if (c.puzzle) { var r = await openPuzzle(c.puzzle); return run(r === true ? c.ok : (r === 'timeout' ? (c.timeout || c.fail) : c.fail)); }
    if (c.choice) { var idx = await new Promise(function (res) { G.choice = { opts: c.choice, idx: 0, res: res, q: c.q }; }); return run(c.then[idx]); }
    if (c.run) return run(G.ch.scripts[c.run]);
    if (c.end) { await endChapter(); return; }
    if (c.credits) { await rollCredits(c.credits); return; }
    if (c.die) { die(c.die); throw ABORT; }
  }
  function findThing(id, fn) {
    if (!G.ch || !G.ch.rooms) return;
    for (var rid in G.ch.rooms) (G.ch.rooms[rid].props || []).concat(G.ch.rooms[rid].objs || []).forEach(function (o) { if (o.id === id) fn(o); });
  }
  function toast(t) { G.toast = t; G.toastT = 3; }

  // ---------------- rooms & chapters ----------------
  function snapshot(roomId, x, dir) { return { roomId: roomId, x: x, dir: dir || 1, flags: JSON.parse(JSON.stringify(G.flags)), inv: JSON.parse(JSON.stringify(G.inv)), obj: G.obj, props: propState() }; }
  function propState() { var st = {}; for (var rid in G.ch.rooms) { (G.ch.rooms[rid].props || []).concat(G.ch.rooms[rid].objs || []).forEach(function (o, i) { if (o.id) st[rid + ':' + o.id] = JSON.stringify(o); }); } return st; }
  function restoreProps(st) { for (var rid in G.ch.rooms) { (G.ch.rooms[rid].props || []).concat(G.ch.rooms[rid].objs || []).forEach(function (o) { var k = rid + ':' + o.id; if (o.id && st[k]) { var v = JSON.parse(st[k]); for (var p in o) if (typeof o[p] !== 'object' || o[p] === null) delete o[p]; Object.assign(o, v); } }); } }
  async function gotoRoom(id, x, dir, nofade) {
    var room = G.ch.rooms[id]; if (!room) { console.error('no room', id); return; }
    var gen = G.gen;
    if (!nofade) { Sound.sfx('door'); await fadeTo(1, 0.35); check(gen); }
    if (G.chase) { var ch = G.chase; G.chase = null; G.killer = null; ch.res('escaped'); }
    if (G.room && G.room.id !== id) { G.killer = null; G.darkOv = null; }
    G.room = room; room.id = id; G.roomId = id; G.pl.x = x !== undefined ? x : 40; if (dir) G.pl.dir = dir; G.pl.hidden = false;
    G.cam = clampCam(G.pl.x - W / 2); G.roomTitle = 3;
    G.cp = snapshot(id, G.pl.x, G.pl.dir);
    if (room.music) Sound.mood(room.music);
    Sound.ambient(roomAmbience(room));
    if (!nofade) await fadeTo(0, 0.35);
    var fk = G.chIdx + ':first:' + id;
    if (room.first && !G.flags[fk]) { G.flags[fk] = true; await run(room.first); }
    if (room.enter) await run(room.enter);
  }
  var SURF = { apartment: 'wood', tower: 'wood', memory: 'wood', office: 'soft', radio: 'soft', cinema: 'soft', bath: 'tile', freezer: 'tile', clinic: 'tile', asylum: 'tile', mirror: 'tile', void: 'tile',
    warehouse: 'concrete', archive: 'concrete', water: 'concrete', street: 'wet', forest: 'grass', lake: 'grass', lakeside: 'grass', dawn: 'grass', fair: 'gravel' };
  function surfaceAt(room, x) {
    var docks = (room.props || []).filter(function (p) { return p.k === 'dock'; });
    for (var i = 0; i < docks.length; i++) if (x >= docks[i].x && x <= docks[i].x + (docks[i].w || 80)) return 'wood';
    if (room.shore !== undefined && x > room.shore) return 'wood';
    var s = SURF[room.theme] || 'concrete';
    if (room.rain && s === 'concrete') s = 'wet';
    return s;
  }
  function roomAmbience(room) {
    var th = Art.TH[room.theme] || {}, props = (room.props || []).concat(room.objs || []), has2 = function (k) { return props.some(function (p) { return p.k === k; }); };
    return {
      rain: !!room.rain && (th.out ? 1 : 0.45), wind: !!th.out, water: ['lake', 'lakeside', 'dawn'].indexOf(room.theme) >= 0 || has2('dock') || has2('tank'),
      fire: has2('fire'), hum: has2('monitors') || room.theme === 'freezer' || has2('tv') ? 1 : false, drip: ['bath', 'water', 'freezer'].indexOf(room.theme) >= 0,
      space: th.out ? 'out' : ({ tile: 'hard', concrete: 'hard', wood: 'room', soft: 'soft' })[SURF[room.theme]] || 'room'
    };
  }
  G.surfaceAt = surfaceAt;
  function clampCam(c) { return Math.max(0, Math.min((G.room.w || W) - W, c)); }
  G.startChapter = async function (i) {
    G.gen++; var gen = G.gen; resetOverlays();
    G.chIdx = i; G.ch = CHAPTERS[i]; G.mode = 'game'; G.flags = {}; G.inv = (G.ch.inv || []).slice(); G.obj = ''; G.killer = null; G.room = null; G.running = 0;
    G.ch.rooms = JSON.parse(JSON.stringify(G.ch.roomsDef || G.ch.rooms)); if (!G.ch.roomsDef) G.ch.roomsDef = JSON.parse(JSON.stringify(G.ch.rooms));
    // functions are lost by JSON; story uses only data so this is fine
    G.save.unlocked = Math.max(G.save.unlocked, i + 1); G.save.last = i; writeSave();
    G.fade = 0; G.fadeTo = 0; Sound.mood(G.ch.music || 'drone'); Sound.ambient(null);
    try {
      G.running++;
      await run([{ card: ['CHAPTER ' + (i + 1), G.ch.title.toUpperCase()], dur: 3 }]);
      await run(G.ch.intro);
      if (G.ch.intro && G.ch.intro.length) await fadeTo(1, 0.6);
      G.fade = 1; G.shot = null;
      await gotoRoom(G.ch.start.room, G.ch.start.x, G.ch.start.dir || 1, true);
      await fadeTo(0, 0.8);
      if (G.ch.obj) { G.obj = G.ch.obj; G.objT = 6; }
      G.running = Math.max(0, G.running - 1);
    } catch (e) { if (e !== ABORT) console.error(e); }
  };
  async function endChapter() {
    var gen = G.gen;
    await fadeTo(1, 1); check(gen);
    G.shot = null;
    if (G.chIdx + 1 < CHAPTERS.length) { G.save.unlocked = Math.max(G.save.unlocked, G.chIdx + 2); writeSave(); G.startChapter(G.chIdx + 1); }
    else rollCredits('');
    throw ABORT;
  }
  function resetOverlays() { G.dlg = G.choice = G.puz = G.card = G.paper = G.chase = null; G.timers = []; G.shot = null; G.flick = G.shake = G.glitch = 0; G.darkOv = null; G.menu = null; }
  function restoreCheckpoint() {
    var cp = G.cp; G.gen++; resetOverlays(); G.running = 0; G.killer = null;
    G.flags = cp.flags; G.inv = cp.inv; G.obj = cp.obj; restoreProps(cp.props); G.mode = 'game'; G.fade = 1;
    Sound.mood(G.ch.rooms[cp.roomId].music || G.ch.music || 'drone');
    runSafe([function () { return gotoRoom(cp.roomId, cp.x, cp.dir, true); }, { fade: 'in' }]);
  }
  function die(msg) { G.gen++; resetOverlays(); G.mode = 'dead'; G.deadT = 0; G.deadMsg = msg || 'THE ARCHIVIST FOUND YOU'; Sound.mood('silence'); Sound.ambient(null); Sound.sfx('death'); }
  async function rollCredits(ending) {
    G.gen++; resetOverlays(); G.mode = 'credits'; G.credT = 0; G.credEnding = ending; Sound.mood('finale'); Sound.ambient(null);
    G.save.done = true; G.save.unlocked = CHAPTERS.length; writeSave();
  }
  function startChase(c) {
    return new Promise(function (res) {
      G.killer = Object.assign({ x: c.x, dir: c.x < G.pl.x ? 1 : -1, speed: c.speed || 50, mode: 'chase', passing: false }, c);
      G.chase = { res: res, t: 0 }; Sound.mood('chase'); Sound.sfx('stinger'); G.shake = 0.4;
    }).then(function (r) { Sound.mood(G.room && G.room.music || G.ch.music || 'drone'); return r; });
  }

  // ---------------- puzzles ----------------
  function openPuzzle(p) { return new Promise(function (res) { G.puz = Object.assign({ res: res, t: 0, cur: 0, input: '', seq: [], msgT: 0, msg: '' }, JSON.parse(JSON.stringify(p))); initPuzzle(G.puz); }); }
  function initPuzzle(p) {
    if (p.type === 'tuner') { p.f = p.start || 88.0; p.lockT = 0; }
    if (p.type === 'switches') { p.st = (p.init || []).slice(); while (p.st.length < p.n) p.st.push(0); }
    if (p.type === 'dial') { p.v = 0; p.got = []; }
    if (p.type === 'keypad') { p.cur = 4; }
    if (p.type === 'sequence') { p.cur = 0; }
  }
  function closePuzzle(r) { var p = G.puz; G.puz = null; if (r === true) Sound.sfx('solved'); p.res(r); }
  function updatePuzzle(dt) {
    var p = G.puz; p.t += dt; if (p.msgT > 0) p.msgT -= dt;
    if (p.solvedT !== undefined) { p.solvedT -= dt; if (p.solvedT <= 0) closePuzzle(true); return; }
    if (p.time) { p.time -= dt; if (p.time <= 0) { Sound.sfx('wrong'); var pp = G.puz; G.puz = null; pp.res('timeout'); return; } if (Math.floor(p.time) !== Math.floor(p.time + dt)) Sound.sfx('tick'); }
    if (pressed('b')) { Sound.sfx('select'); closePuzzle(false); return; }
    function solved() { p.solvedT = 0.9; Sound.sfx('confirm'); }
    if (p.type === 'keypad') {
      var cols = 3; if (repeat('l', dt)) { p.cur = (p.cur + 11) % 12; Sound.sfx('select'); } if (repeat('r', dt)) { p.cur = (p.cur + 1) % 12; Sound.sfx('select'); }
      if (repeat('u', dt)) { p.cur = (p.cur + 9) % 12; Sound.sfx('select'); } if (repeat('d', dt)) { p.cur = (p.cur + 3) % 12; Sound.sfx('select'); }
      if (pressed('a')) {
        var keys = ['1', '2', '3', '4', '5', '6', '7', '8', '9', 'C', '0', '<'], k = keys[p.cur]; Sound.sfx('blip');
        if (k === 'C') p.input = ''; else if (k === '<') p.input = p.input.slice(0, -1); else p.input += k;
        if (p.input.length >= p.code.length) { if (p.input === p.code) solved(); else { Sound.sfx('wrong'); p.msg = 'ACCESS DENIED'; p.msgT = 1.2; p.input = ''; } }
      }
    }
    if (p.type === 'tuner') {
      var sp = IN.b ? 0.3 : 0.05; var spd = (IN.l || IN.r) ? (p.hold = (p.hold || 0) + dt) : (p.hold = 0);
      var stp = spd > 0.8 ? 0.3 : 0.1;
      if (repeat('l', dt)) p.f = Math.max(p.min || 88, p.f - stp); if (repeat('r', dt)) p.f = Math.min(p.max || 108, p.f + stp);
      p.f = Math.round(p.f * 10) / 10;
      var dist = Math.abs(p.f - p.target); p.sig = Math.max(0, 1 - dist / 2.5);
      if (Math.random() < (1 - p.sig) * 0.2) Sound.sfx('static');
      if (dist < 0.05) { p.lockT += dt; if (p.lockT > 1.2) solved(); } else p.lockT = 0;
    }
    if (p.type === 'switches') {
      if (repeat('l', dt)) { p.cur = (p.cur + p.n - 1) % p.n; Sound.sfx('select'); } if (repeat('r', dt)) { p.cur = (p.cur + 1) % p.n; Sound.sfx('select'); }
      if (pressed('a')) {
        Sound.sfx('metal'); var tg = function (i) { if (i >= 0 && i < p.n) p.st[i] = p.st[i] ? 0 : 1; };
        tg(p.cur); if (p.mode === 'lights') { tg(p.cur - 1); tg(p.cur + 1); }
        var target = p.target || p.st.map(function () { return 1; });
        if (p.st.every(function (v, i) { return v === target[i]; })) solved();
      }
    }
    if (p.type === 'sequence') {
      var n = p.symbols.length, rc = Math.ceil(n / 2) <= 4 ? Math.ceil(n / 2) : 4, cw = n <= 4 ? n : Math.ceil(n / 2);
      if (repeat('l', dt)) { p.cur = (p.cur + n - 1) % n; Sound.sfx('select'); } if (repeat('r', dt)) { p.cur = (p.cur + 1) % n; Sound.sfx('select'); }
      if (repeat('u', dt) && n > 4) { p.cur = (p.cur + n - cw) % n; Sound.sfx('select'); } if (repeat('d', dt) && n > 4) { p.cur = (p.cur + cw) % n; Sound.sfx('select'); }
      if (pressed('a')) {
        p.seq.push(p.cur); Sound.sfx('blip');
        var ok = p.seq.every(function (v, i) { return p.answer[i] === v; });
        if (!ok) { Sound.sfx('wrong'); p.seq = []; p.msg = p.wrongMsg || 'NOTHING HAPPENS'; p.msgT = 1.2; }
        else if (p.seq.length === p.answer.length) solved();
      }
    }
    if (p.type === 'dial') {
      var mx = p.max || 40;
      if (repeat('l', dt)) { p.v = (p.v + mx - 1) % mx; Sound.sfx('tick'); } if (repeat('r', dt)) { p.v = (p.v + 1) % mx; Sound.sfx('tick'); }
      if (pressed('a')) {
        p.got.push(p.v); Sound.sfx('metal');
        if (p.got.length === p.combo.length) { if (p.got.every(function (v, i) { return v === p.combo[i]; })) solved(); else { Sound.sfx('wrong'); p.got = []; p.msg = 'THE HANDLE WON\'T TURN'; p.msgT = 1.4; } }
      }
    }
  }
  function drawPuzzle() {
    var p = G.puz; box(0, 0, W, H, 'rgba(0,0,0,0.72)');
    box(40, 14, 240, 152, '#0d0b0b', '#3a2a2a'); box(42, 16, 236, 148, '#141011');
    T(p.title || 'PUZZLE', 160, 20, 7, '#b8a898', 'center', true);
    if (p.hint) wrap(p.hint, 220, 5).forEach(function (l, i) { T(l, 160, 30 + i * 7, 5, '#7a6a62', 'center'); });
    var Y = 50;
    if (p.type === 'keypad') {
      box(110, Y - 4, 100, 16, '#081008', '#2a3a2a');
      var disp = ''; for (var i = 0; i < p.code.length; i++) disp += (p.input[i] || '_') + ' ';
      T(p.msgT > 0 ? p.msg : disp, 160, Y - 1, 8, p.msgT > 0 ? '#e03030' : '#60e060', 'center', true);
      var keys = ['1', '2', '3', '4', '5', '6', '7', '8', '9', 'C', '0', '<'];
      keys.forEach(function (k, i) { var x = 124 + (i % 3) * 26, y = Y + 18 + Math.floor(i / 3) * 18; box(x, y, 22, 15, i === p.cur ? '#5a2020' : '#262022', i === p.cur ? '#c04040' : '#3a3032'); T(k, x + 11, y + 3, 8, '#ddd', 'center', true); });
    }
    if (p.type === 'tuner') {
      box(56, Y, 208, 28, '#1c140a', '#4a3a20');
      for (var f = 88; f <= 108; f++) { var x = 60 + (f - 88) * 10; box(x, Y + 4, 0.6, f % 2 ? 4 : 8, '#a08a60'); if (f % 4 === 0) T('' + f, x, Y + 14, 5, '#a08a60', 'center'); }
      var nx = 60 + (p.f - 88) * 10; box(nx - 0.5, Y + 2, 1.2, 24, '#e03030');
      T(p.f.toFixed(1) + ' MHz', 160, Y + 32, 7, '#d8b878', 'center', true);
      box(100, Y + 42, 120, 5, '#111'); box(100, Y + 42, 120 * p.sig, 5, p.sig > 0.97 ? '#50e050' : '#c08030');
      var msg = p.msg0 || p.message || '', out = '';
      for (i = 0; i < msg.length; i++) out += (msg[i] === ' ' || Art.hash(i + Math.floor(G.t * 12)) < p.sig * p.sig) ? msg[i] : '#%&@*/\\|'[(Math.random() * 8) | 0];
      wrap(out, 210, 6).forEach(function (l, i) { T(l, 160, Y + 54 + i * 8, 6, '#c8c0b0', 'center'); });
    }
    if (p.type === 'switches') {
      var tw = Math.min(30, 200 / p.n);
      for (i = 0; i < p.n; i++) {
        var x2 = 160 - p.n * tw / 2 + i * tw;
        box(x2 + 3, Y + 6, tw - 6, 46, '#1a1a1a', i === p.cur ? '#c04040' : '#333');
        box(x2 + tw / 2 - 4, p.st[i] ? Y + 10 : Y + 34, 8, 14, p.st[i] ? '#c8c0a0' : '#4a4440');
        box(x2 + tw / 2 - 2, Y + 56, 4, 4, p.st[i] ? (p.mode === 'lights' ? '#f0e060' : '#e04040') : '#2a1a1a');
        if (p.labels) T(p.labels[i], x2 + tw / 2, Y + 64, 5, '#8a7a70', 'center');
      }
    }
    if (p.type === 'sequence') {
      var n = p.symbols.length, cw = n <= 4 ? n : Math.ceil(n / 2), tw2 = 46;
      p.symbols.forEach(function (sym, i) {
        var col = i % cw, row = Math.floor(i / cw), x = 160 - cw * tw2 / 2 + col * tw2, y = Y + 6 + row * 34;
        var used = p.seq.indexOf(i) >= 0;
        box(x + 2, y, tw2 - 4, 28, used ? '#3a1a1a' : '#201a1a', i === p.cur ? '#c04040' : '#3a3032');
        T(sym, x + tw2 / 2, y + 10, 6, used ? '#e06060' : '#ccc', 'center', true);
      });
      T(p.msgT > 0 ? p.msg : ('' + p.seq.length + ' / ' + p.answer.length), 160, Y + 76, 6, p.msgT > 0 ? '#e03030' : '#8a7a70', 'center');
    }
    if (p.type === 'dial') {
      var cx = 160, cy = Y + 36, r = 30, mx = p.max || 40;
      D.fillStyle = '#2a2a2c'; D.beginPath(); D.arc(ox + cx * s, oy + cy * s, r * s, 0, 6.283); D.fill();
      for (i = 0; i < mx; i++) { var an = (i - p.v) / mx * 6.283 - 1.5708; box(cx + Math.cos(an) * (r - 4) - 0.5, cy + Math.sin(an) * (r - 4) - 0.5, 1, 1, i % 5 ? '#666' : '#ddd'); if (i % 5 === 0) T('' + i, cx + Math.cos(an) * (r - 11), cy + Math.sin(an) * (r - 11) - 2, 4, '#aaa', 'center'); }
      box(cx - 1, cy - r - 6, 2, 6, '#e03030');
      T('' + p.v, cx, cy - 3, 8, '#fff', 'center', true);
      T(p.msgT > 0 ? p.msg : p.got.map(function () { return '*'; }).join(' ') + '  ' + (p.combo.length - p.got.length) + ' LEFT', 160, Y + 72, 6, p.msgT > 0 ? '#e03030' : '#8a7a70', 'center');
    }
    if (p.time) T('TIME ' + Math.ceil(p.time), 270, 20, 6, '#e03030', 'right', true);
    if (p.solvedT !== undefined) { box(42, 74, 236, 24, 'rgba(0,0,0,0.8)'); T(p.okMsg || 'SOLVED', 160, 81, 9, '#60e060', 'center', true); }
    T(p.type === 'tuner' ? '◀ ▶ TUNE      B: BACK' : p.type === 'dial' ? '◀ ▶ TURN   A: SET   B: BACK' : 'D-PAD: MOVE   A: PRESS   B: BACK', 160, 154, 5, '#6a5a52', 'center');
  }

  // ---------------- menu ----------------
  function openMenu() { G.menu = { idx: 0, page: 'main' }; Sound.sfx('select'); }
  function updateMenu(dt) {
    var m = G.menu;
    if (m.page === 'main') {
      var opts = ['RESUME', 'EVIDENCE', 'OBJECTIVE', 'MUSIC: ' + (G.save.music ? 'ON' : 'OFF'), 'RESTART ROOM', 'QUIT TO TITLE'];
      m.opts = opts;
      if (repeat('u', dt)) { m.idx = (m.idx + opts.length - 1) % opts.length; Sound.sfx('select'); }
      if (repeat('d', dt)) { m.idx = (m.idx + 1) % opts.length; Sound.sfx('select'); }
      if (pressed('b') || pressed('p')) { G.menu = null; return; }
      if (pressed('a')) {
        Sound.sfx('confirm');
        if (m.idx === 0) G.menu = null;
        if (m.idx === 1) { m.page = 'inv'; m.sel = 0; }
        if (m.idx === 2) m.page = 'obj';
        if (m.idx === 3) { G.save.music = !G.save.music; Sound.setVol(G.save.music ? 0.55 : 0, Sound.vol.sfx); writeSave(); }
        if (m.idx === 4) { G.menu = null; restoreCheckpoint(); }
        if (m.idx === 5) { G.gen++; resetOverlays(); toTitle(); }
      }
    } else {
      if (m.page === 'inv' && G.inv.length) { if (repeat('u', dt)) m.sel = (m.sel + G.inv.length - 1) % G.inv.length; if (repeat('d', dt)) m.sel = (m.sel + 1) % G.inv.length; }
      if (pressed('b') || pressed('a') || pressed('p')) { m.page = 'main'; Sound.sfx('select'); }
    }
  }
  function drawMenu() {
    var m = G.menu; box(0, 0, W, H, 'rgba(0,0,0,0.78)');
    T('|| PAUSE', 20, 14, 9, '#b03030', 'left', true);
    T('CH.' + (G.chIdx + 1) + '  ' + G.ch.title.toUpperCase(), 300, 16, 6, '#7a6a62', 'right');
    if (m.page === 'main') (m.opts || []).forEach(function (o, i) { T((i === m.idx ? '> ' : '  ') + o, 40, 44 + i * 16, 8, i === m.idx ? '#e0d0c0' : '#7a6a62', 'left', i === m.idx); });
    if (m.page === 'inv') {
      T('EVIDENCE', 30, 36, 8, '#c8b8a8', 'left', true);
      if (!G.inv.length) T('Nothing collected yet.', 30, 56, 6, '#7a6a62');
      G.inv.forEach(function (it, i) { T((i === m.sel ? '> ' : '  ') + it.name, 30, 52 + i * 11, 6, i === m.sel ? '#e0d0c0' : '#8a7a70'); });
      var it = G.inv[m.sel]; if (it && it.desc) { box(160, 50, 140, 100, '#151011', '#3a2a2a'); wrap(it.desc, 130, 5.5).forEach(function (l, i) { T(l, 166, 56 + i * 8, 5.5, '#b8a898'); }); }
    }
    if (m.page === 'obj') { T('OBJECTIVE', 30, 36, 8, '#c8b8a8', 'left', true); wrap(G.obj || 'Look around.', 260, 7).forEach(function (l, i) { T(l, 30, 56 + i * 11, 7, '#d8c8b8'); }); }
  }

  // ---------------- title ----------------
  function toTitle() { Sound.ambient(null); G.mode = 'title'; G.ti = { idx: 0, page: 'main', sel: 0 }; G.fade = 0; G.fadeTo = 0; Sound.mood('title'); G.shot = null; G.killer = null; }
  G.toTitle = toTitle;
  function updateTitle(dt) {
    var ti = G.ti;
    if (ti.page === 'main') {
      var opts = []; if (G.save.last !== undefined) opts.push('CONTINUE'); opts.push('NEW GAME'); opts.push('CHAPTERS'); opts.push('HOW TO PLAY');
      ti.opts = opts;
      if (repeat('u', dt)) { ti.idx = (ti.idx + opts.length - 1) % opts.length; Sound.sfx('select'); }
      if (repeat('d', dt)) { ti.idx = (ti.idx + 1) % opts.length; Sound.sfx('select'); }
      if (pressed('a')) {
        Sound.init(); Sound.sfx('confirm'); var o = opts[ti.idx];
        if (o === 'CONTINUE') G.startChapter(Math.min(G.save.last, CHAPTERS.length - 1));
        if (o === 'NEW GAME') G.startChapter(0);
        if (o === 'CHAPTERS') { ti.page = 'chap'; ti.sel = 0; }
        if (o === 'HOW TO PLAY') ti.page = 'help';
      }
    } else if (ti.page === 'chap') {
      var n = Math.min(G.save.unlocked, CHAPTERS.length);
      if (repeat('u', dt)) { ti.sel = (ti.sel + n - 1) % n; Sound.sfx('select'); }
      if (repeat('d', dt)) { ti.sel = (ti.sel + 1) % n; Sound.sfx('select'); }
      if (pressed('a')) { Sound.sfx('confirm'); G.startChapter(ti.sel); }
      if (pressed('b')) ti.page = 'main';
    } else if (pressed('b') || pressed('a')) { ti.page = 'main'; Sound.sfx('select'); }
  }
  function drawTitle() {
    var ti = G.ti, t = G.t;
    Art.drawShot(g, 'rain_city', t); g.fillStyle = 'rgba(0,0,0,0.55)'; g.fillRect(0, 0, W, H);
    if (Math.sin(t * 0.37) > 0.97) Art.killer(g, 250, 150, t, { jitter: true, dir: -1, glow: true });
    present();
    var fl = Math.random() < 0.04 ? 0.3 : 1;
    T('DEAD AIR', 160 + (Math.random() < 0.05 ? 3 : 0), 24, 26, 'rgba(200,30,30,' + fl + ')', 'center', true);
    T('THE GREYWATER TAPES', 160, 56, 7, '#a89888', 'center');
    if (ti.page === 'main') (ti.opts || []).forEach(function (o, i) { T((i === ti.idx ? '▶ ' : '  ') + o, 120, 84 + i * 14, 8, i === ti.idx ? '#e8d8c8' : '#6a5a52', 'left', i === ti.idx); });
    if (ti.page === 'chap') {
      box(50, 72, 220, 100, 'rgba(0,0,0,0.75)', '#3a2a2a');
      var n = Math.min(G.save.unlocked, CHAPTERS.length), st = Math.max(0, Math.min(ti.sel - 3, n - 7));
      for (var i = st; i < Math.min(n, st + 7); i++) T((i === ti.sel ? '▶ ' : '  ') + (i + 1 < 10 ? '0' : '') + (i + 1) + '  ' + CHAPTERS[i].title.toUpperCase(), 60, 78 + (i - st) * 13, 7, i === ti.sel ? '#e8d8c8' : '#7a6a62');
    }
    if (ti.page === 'help') {
      box(30, 68, 260, 106, 'rgba(0,0,0,0.85)', '#3a2a2a');
      ['D-PAD ◀ ▶ : walk      ▲ : enter doors / hide', 'A : examine, talk, use, advance text', 'B : hold to run  /  back out of puzzles', 'II : pause, evidence, objective',
        'When HE comes: run for a door, or hide', 'in a wardrobe before he sees you.', 'Read everything. The tapes remember.'].forEach(function (l, i) { T(l, 40, 76 + i * 13, 6, '#c8b8a8'); });
    }
    T('2026 · NO VOICES. ONLY STATIC.', 160, 170, 5, '#4a3a32', 'center');
  }

  // ---------------- update ----------------
  function animPlayer(dt) { var p = G.pl; if (p.moving) { p.ft += dt * (p.run ? 10 : 6); if (Math.floor(p.ft) !== p.frame) { p.frame = Math.floor(p.ft) % 4; if (p.frame % 2 === 0 && G.room) Sound.sfx(p.run ? 'run' : 'step', surfaceAt(G.room, p.x)); } } else { p.frame = 0; } }
  function nearObj() {
    if (!G.room || !G.room.objs) return null; var best = null, bd = 1e9, px = G.pl.x;
    G.room.objs.forEach(function (o, i) {
      o._i = i; if (!visible(o) || !o.label) return; var w = o.w || 16;
      if (px >= o.x - 6 && px <= o.x + w + 6) { var d = Math.abs(px - (o.x + w / 2)); if (d < bd) { bd = d; best = o; } }
    });
    return best;
  }
  function visible(o) { if (o.if && !has(o.if)) return false; if (o.ifnot && has(o.ifnot)) return false; if (o.once && G.flags[onceKey(o)]) return false; return true; }
  function onceKey(o) { return 'o:' + G.roomId + ':' + o._i; }
  async function interact(o) {
    var gen = G.gen;
    try {
      if (o.hide) { G.pl.hidden = true; G.pl.x = o.x + (o.w || 22) / 2; Sound.sfx('door'); return; }
      if (o.lock && !has(o.lock)) { Sound.sfx('locked'); await run(o.lockMsg ? [].concat(typeof o.lockMsg === 'string' ? [o.lockMsg] : o.lockMsg) : ['It won\'t open.']); return; }
      if (o.to) { if (o.use) await run(o.use); check(gen); await run([{ goto: o.to, x: o.tx, dir: o.tdir }]); return; }
      if (o.once) G.flags[onceKey(o)] = true;
      if (o.set) [].concat(o.set).forEach(function (f) { G.flags[f] = true; });
      await run(o.use || ['Nothing of interest.']);
    } catch (e) { if (e !== ABORT) console.error(e); }
  }
  function update(dt) {
    G.t += dt; pollInput();
    if (Art.lightning > 0) Art.lightning -= dt;
    if (G.fade !== G.fadeTo) { var sp = (G.fadeSpd || 2) * dt; G.fade = G.fade < G.fadeTo ? Math.min(G.fadeTo, G.fade + sp) : Math.max(G.fadeTo, G.fade - sp); if (G.fade === G.fadeTo && G.fadeRes) { var fr = G.fadeRes; G.fadeRes = null; fr(); } }
    if (G.mode === 'title') { updateTitle(dt); return; }
    if (G.mode === 'dead') { G.deadT += dt; if (G.deadT > 1.5 && pressed('a')) restoreCheckpoint(); return; }
    if (G.mode === 'credits') { G.credT += dt; if (G.credT > 8 && pressed('a')) toTitle(); return; }
    if (G.mode !== 'game') return;
    if (G.menu) { updateMenu(dt); return; }
    if (pressed('p') && !G.puz) { openMenu(); return; }
    // timers
    for (var i = G.timers.length - 1; i >= 0; i--) { var tm = G.timers[i]; tm.t -= dt; if (tm.t <= 0) { G.timers.splice(i, 1); if (tm.gen === G.gen) tm.res(); } }
    if (G.flick > 0) G.flick -= dt; if (G.shake > 0) G.shake -= dt; if (G.glitch > 0) G.glitch -= dt;
    if (G.objT > 0) G.objT -= dt; if (G.toastT > 0) G.toastT -= dt; if (G.roomTitle > 0) G.roomTitle -= dt;
    G.shotT = (G.shotT || 0) + dt;
    if (G.puz) { updatePuzzle(dt); return; }
    if (G.paper) { G.paper.t += dt; if (G.paper.t > 0.4 && pressed('a')) { var pr = G.paper; G.paper = null; Sound.sfx('select'); pr.res(); } return; }
    if (G.choice) {
      var c = G.choice; if (repeat('u', dt) || repeat('l', dt)) { c.idx = (c.idx + c.opts.length - 1) % c.opts.length; Sound.sfx('select'); }
      if (repeat('d', dt) || repeat('r', dt)) { c.idx = (c.idx + 1) % c.opts.length; Sound.sfx('select'); }
      if (pressed('a')) { G.choice = null; Sound.sfx('confirm'); c.res(c.idx); } return;
    }
    if (G.dlg) {
      var d = G.dlg, before = Math.floor(d.shown); d.shown += dt * (IN.b ? 120 : 48);
      if (Math.floor(d.shown) !== before && Math.floor(d.shown) % 3 === 0 && d.shown < d.text.length) Sound.sfx('blip');
      if (pressed('a')) { if (d.shown < d.text.length) d.shown = d.text.length; else { G.dlg = null; d.res(); } }
      return;
    }
    if (G.card) { G.card.t += dt; return; }
    var locked = (G.running > 0 && !G.chase) || G.fade > 0.5 || G.shot;
    var p = G.pl, room = G.room;
    if (!room) return;
    p.moving = false; p.run = false;
    if (!locked) {
      if (p.hidden) {
        if (pressed('l') || pressed('r') || pressed('u') || pressed('a')) { p.hidden = false; Sound.sfx('door'); }
      } else {
        var mv = (IN.r ? 1 : 0) - (IN.l ? 1 : 0);
        if (mv) { p.dir = mv; p.run = !!IN.b; p.moving = true; p.x += mv * (p.run ? 74 : 42) * dt; p.x = Math.max(8, Math.min((room.w || W) - 8, p.x)); }
        var o = nearObj();
        if (o && (pressed('a') || (pressed('u') && (o.to || o.hide)))) { interact(o); }
        // triggers
        (room.trig || []).forEach(function (tr, i) {
          var key = 't:' + G.roomId + ':' + i;
          if (G.flags[key] && tr.once !== false) return; if (tr.if && !has(tr.if)) return; if (tr.ifnot && has(tr.ifnot)) return;
          if (p.x >= tr.x && p.x <= tr.x + (tr.w || 10)) { G.flags[key] = true; runSafe(tr.run); }
        });
      }
    }
    animPlayer(dt);
    // killer AI
    var k = G.killer;
    if (k) {
      if (k.mode === 'chase' && G.chase) {
        G.chase.t += dt; var dx = p.x - k.x;
        if (p.hidden) {
          if (!k.passing) { if (Math.abs(dx) < 16) { die('HE SAW YOU HIDE'); return; } k.passing = true; }
          k.x += k.dir * k.speed * 0.7 * dt; k.moving = true;
          if (k.x < -40 || k.x > (room.w || W) + 40) { var cr = G.chase; G.chase = null; G.killer = null; cr.res('hid'); }
        } else {
          k.passing = false; k.dir = dx > 0 ? 1 : -1; k.x += k.dir * k.speed * dt; k.moving = true;
          if (Math.abs(dx) < 7) { die(); return; }
          if (Math.abs(dx) < 50 && Math.random() < dt * 2) G.glitch = 0.2;
        }
        if (Math.floor(G.t * 1.6) !== Math.floor((G.t - dt) * 1.6)) Sound.sfx('heartbeat');
      } else if (k.mode === 'patrol') {
        k.x += k.dir * k.speed * dt; k.moving = true; if (k.x < k.a) { k.x = k.a; k.dir = 1; } if (k.x > k.b) { k.x = k.b; k.dir = -1; }
        var ddx = p.x - k.x; if (!p.hidden && Math.sign(ddx) === k.dir && Math.abs(ddx) < (k.sight || 70)) { die(k.guard ? 'THE GUARD SPOTTED YOU' : 'HE SAW YOU'); return; }
        if (!p.hidden && Math.abs(ddx) < 8) { die(k.guard ? 'THE GUARD CAUGHT YOU' : undefined); return; }
      } else if (k.mode === 'walk') { k.x += k.dir * k.speed * dt; k.moving = true; if (k.x < -60 || k.x > (room.w || W) + 60) G.killer = null; }
      else k.moving = false;
    }
    G.cam += (clampCam(p.x - W / 2) - G.cam) * Math.min(1, dt * 5);
  }

  // ---------------- render ----------------
  var LCOL = { warm: '255,190,110', cool: '140,170,220', red: '255,40,30', green: '120,220,150', fire: '255,120,40', sodium: '255,170,70' };
  function renderWorld() {
    var room = G.room, t = G.t, cam = Math.round(G.cam), p = G.pl;
    Art.player = p;
    var sx = G.shake > 0 ? (Math.random() * 4 - 2) | 0 : 0;
    Art.drawRoomBG(g, room, cam, t);
    g.save(); g.translate(-cam + sx, 0);
    var lights = [];
    var fstyle = Art.FACADE[room.theme];
    if (fstyle) (room.objs || []).forEach(function (o, i) { o._i = i; if (o.k === 'door' && o.facade !== false && visible(o)) { Art.facade(g, o, o.facade || fstyle, t); lights.push(Art.facadeLight(o)); } });
    (room.props || []).forEach(function (pr) { if (pr.if && !has(pr.if)) return; if (pr.ifnot && has(pr.ifnot)) return; if (!pr.fg) { Art.propShadow(g, pr); Art.drawProp(g, pr, t); } var l = Art.propLight(pr, t); if (l) lights.push(l); });
    (room.objs || []).forEach(function (o, i) {
      o._i = i; if (!visible(o)) return;
      if (o.k) { Art.propShadow(g, o); Art.drawProp(g, o, t); var l = Art.propLight(o, t); if (l) lights.push(l); }
      if (o.npc) {
        var nx = o.x + (o.w || 16) / 2;
        if (o.npc === 'CLARA') Art.child(g, nx, FLOOR, { drip: true }, t);
        else if (o.npc === 'KILLER') Art.killer(g, nx, FLOOR, t, { dir: o.dir || -1, jitter: true });
        else Art.person(g, nx, FLOOR, Object.assign({}, Art[o.npc], { dir: o.dir || -1, lying: o.lying }), t);
      }
    });
    if (G.killer) {
      var k = G.killer;
      if (k.guard) { Art.person(g, k.x, FLOOR, Object.assign({}, Art.COP, { dir: k.dir, moving: k.moving, frame: Math.floor(t * 8) % 4, light: true }), t); lights.push({ x: k.x + k.dir * 30, y: 128, r: 46, a: 0.9, c: 'warm' }); }
      else Art.killer(g, k.x, FLOOR, t, { dir: k.dir, moving: k.moving, jitter: true, weapon: k.mode === 'chase', glow: k.mode === 'chase' });
    }
    var showPl = !p.hidden && !room.noPlayer;
    if (showPl) Art.person(g, p.x, FLOOR, Object.assign({}, Art.ELIAS, { dir: p.dir, frame: p.frame, moving: p.moving, light: (room.dark || 0) > 0.3 }), t);
    (room.props || []).forEach(function (pr) { if (pr.fg && (!pr.if || has(pr.if))) Art.drawProp(g, pr, t); });
    g.restore();
    if (!Art.TH[room.theme].out) { // dust motes, only visible where light falls
      for (var m = 0; m < 40; m++) {
        var mx = (Art.hash(m) * (W + 40) + Math.sin(t * 0.3 + m) * 12 - (cam * 0.6) % (W + 40) + W + 40) % (W + 40) - 20, my = 22 + ((Art.hash(m + 7) * 120 + t * (2 + Art.hash(m) * 3)) % 120);
        g.fillStyle = 'rgba(230,220,200,' + (0.25 + Art.hash(m * 3) * 0.35) + ')'; g.fillRect(mx | 0, my | 0, 1, 1);
      }
    }
    // lighting
    var dark = G.darkOv !== null && G.darkOv !== undefined ? G.darkOv * 0.84 : Math.min(0.6, (room.dark || 0) * 0.84);
    if (G.flick > 0 && Math.random() < 0.5) dark = Math.min(0.97, dark + 0.5);
    if (dark > 0) {
      lg.globalCompositeOperation = 'source-over'; lg.clearRect(0, 0, W, H); lg.fillStyle = 'rgba(3,4,12,' + dark + ')'; lg.fillRect(0, 0, W, H);
      lg.globalCompositeOperation = 'destination-out';
      var flickOff = G.flick > 0 && Math.random() < 0.4;
      lights.forEach(function (l) {
        if (flickOff) return; var a = l.a * (l.flick ? (0.7 + Math.random() * 0.3) : 1);
        var lx = l.x - cam + sx, gr = lg.createRadialGradient(lx, l.y, 0, lx, l.y, l.r);
        gr.addColorStop(0, 'rgba(0,0,0,' + a + ')'); gr.addColorStop(1, 'rgba(0,0,0,0)'); lg.fillStyle = gr; lg.fillRect(lx - l.r, l.y - l.r, l.r * 2, l.r * 2);
      });
      if (showPl && dark > 0.3) { // flashlight cone
        var fx = p.x - cam + sx + p.dir * 10, fy = FLOOR - 19, gr2 = lg.createRadialGradient(fx, fy, 2, fx, fy, 120);
        gr2.addColorStop(0, 'rgba(0,0,0,0.95)'); gr2.addColorStop(0.7, 'rgba(0,0,0,0.5)'); gr2.addColorStop(1, 'rgba(0,0,0,0)');
        lg.fillStyle = gr2; lg.beginPath(); lg.moveTo(fx, fy); lg.lineTo(fx + p.dir * 130, fy - 46); lg.lineTo(fx + p.dir * 130, fy + 40); lg.closePath(); lg.fill();
        var gr3 = lg.createRadialGradient(p.x - cam, FLOOR - 16, 0, p.x - cam, FLOOR - 16, 36); gr3.addColorStop(0, 'rgba(0,0,0,0.65)'); gr3.addColorStop(1, 'rgba(0,0,0,0)'); lg.fillStyle = gr3; lg.fillRect(p.x - cam - 36, FLOOR - 52, 72, 72);
      }
      g.drawImage(lc, 0, 0);
      g.globalCompositeOperation = 'lighter';
      if (showPl && dark > 0.3) { // warm flashlight tint
        var wfx = p.x - cam + sx + p.dir * 10, wfy = FLOOR - 19, wg = g.createRadialGradient(wfx, wfy, 2, wfx, wfy, 125);
        wg.addColorStop(0, 'rgba(255,235,190,0.16)'); wg.addColorStop(1, 'rgba(255,235,190,0)'); g.fillStyle = wg;
        g.beginPath(); g.moveTo(wfx, wfy); g.lineTo(wfx + p.dir * 130, wfy - 46); g.lineTo(wfx + p.dir * 130, wfy + 40); g.closePath(); g.fill();
      }
      lights.forEach(function (l) {
        if (flickOff) return; var lx = l.x - cam + sx, gr = g.createRadialGradient(lx, l.y, 0, lx, l.y, l.r);
        gr.addColorStop(0, 'rgba(' + (LCOL[l.c] || LCOL.warm) + ',0.10)'); gr.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = gr; g.fillRect(lx - l.r, l.y - l.r, l.r * 2, l.r * 2);
        var col = LCOL[l.c] || LCOL.warm, la = Math.min(1, l.a);
        // halo / bloom at the source
        if (l.nohalo) return;
        var hr = 6 + l.r * 0.14, hg = g.createRadialGradient(lx, l.y, 0, lx, l.y, hr); hg.addColorStop(0, 'rgba(' + col + ',' + (0.55 * la) + ')'); hg.addColorStop(1, 'rgba(' + col + ',0)'); g.fillStyle = hg; g.fillRect(lx - hr, l.y - hr, hr * 2, hr * 2);
        if (G.save.fx !== false && la > 0.5) { var sw = 10 + l.r * 0.7, sg2 = g.createLinearGradient(lx - sw, 0, lx + sw, 0); sg2.addColorStop(0, 'rgba(120,150,255,0)'); sg2.addColorStop(0.5, 'rgba(' + col + ',' + (0.22 * la) + ')'); sg2.addColorStop(1, 'rgba(120,150,255,0)'); g.fillStyle = sg2; g.fillRect(lx - sw, l.y - 0.5, sw * 2, 1); }
        // volumetric beam
        if (l.shaft === 'down') {
          var bw = l.r * 0.55, bg = g.createLinearGradient(0, l.y, 0, FLOOR); bg.addColorStop(0, 'rgba(' + col + ',' + (0.13 * la) + ')'); bg.addColorStop(1, 'rgba(' + col + ',0.01)');
          g.fillStyle = bg; g.beginPath(); g.moveTo(lx - 2, l.y); g.lineTo(lx + 2, l.y); g.lineTo(lx + bw, FLOOR); g.lineTo(lx - bw, FLOOR); g.closePath(); g.fill();
        } else if (l.shaft === 'window') {
          var wx = l.x - cam + sx - l.w / 2, sk = 46, bg2 = g.createLinearGradient(0, l.top, 0, FLOOR + 6); bg2.addColorStop(0, 'rgba(' + col + ',' + (0.09 * la) + ')'); bg2.addColorStop(1, 'rgba(' + col + ',0)');
          g.fillStyle = bg2; g.beginPath(); g.moveTo(wx, l.top); g.lineTo(wx + l.w, l.top); g.lineTo(wx + l.w + sk, FLOOR + 6); g.lineTo(wx + sk, FLOOR + 6); g.closePath(); g.fill();
        }
        // reflection on the floor
        if (l.y < 132 && l.shaft) {
          var pr = l.r * 0.55, pg = g.createRadialGradient(lx, FLOOR - 2, 0, lx, FLOOR - 2, pr); pg.addColorStop(0, 'rgba(' + col + ',' + (0.2 * la) + ')'); pg.addColorStop(1, 'rgba(' + col + ',0)');
          g.save(); g.translate(lx, FLOOR - 2); g.scale(1, 0.16); g.translate(-lx, -(FLOOR - 2)); g.fillStyle = pg; g.fillRect(lx - pr, FLOOR - 2 - pr, pr * 2, pr * 2); g.restore();
          if (room.rain || Art.TH[room.theme].out) for (var ri = 0; ri < 4; ri++) { var rw = 4 + ri * 2 + Math.sin(t * 3 + ri * 1.7) * 2; g.fillStyle = 'rgba(' + col + ',' + (0.07 * la * (1 - ri / 4)) + ')'; g.fillRect(lx - rw + Math.sin(t * 2 + ri) * 2, FLOOR + 3 + ri * 5, rw * 2, 1); }
        }
      });
      g.globalCompositeOperation = 'source-over';
    }
    reflectFloor(room, t, lights, cam, sx, dark);
    if (room.rain) {
      Art.rain(g, t, 90, 0.22); Art.rain(g, t * 1.7 + 50, 40, 0.12);
      g.fillStyle = 'rgba(170,180,210,0.45)';
      for (var rs = 0; rs < 14; rs++) { var ph = (t * 3 + Art.hash(rs) * 7) % 1, rx = ((Art.hash(rs + Math.floor(t * 3 + Art.hash(rs) * 7)) * W) | 0), ry = 144 + ((Art.hash(rs * 5) * 32) | 0); if (ph < 0.3) { g.fillRect(rx - 1, ry - 1, 1, 1); g.fillRect(rx + 1, ry - 1, 1, 1); g.fillRect(rx, ry, 1, 1); } }
    }
    if (room.fog) { g.fillStyle = 'rgba(120,130,140,' + (0.05 + Math.sin(t * 0.3) * 0.02) + ')'; g.fillRect(0, 100, W, 80); }
    if (room.tint) { g.fillStyle = room.tint; g.fillRect(0, 0, W, H); }
  }
  // ---- mirror reflections on the floor (wet streets, tiles, polished boards) ----
  var REFL = { lakeside: [0.42, 1.6], street: [0.5, 1.4], forest: [0.18, 1.0], fair: [0.38, 1.2], lake: [0.5, 1.6], dawn: [0.45, 1.4],
    bath: [0.42, 0], freezer: [0.4, 0], asylum: [0.3, 0], mirror: [0.6, 0], clinic: [0.26, 0], water: [0.4, 1.0], void: [0.45, 0.5],
    apartment: [0.16, 0], office: [0.2, 0], tower: [0.12, 0], radio: [0.12, 0], cinema: [0.16, 0], warehouse: [0.16, 0], archive: [0.12, 0], memory: [0.16, 0] };
  var rc, rcg, RSRC = 58, RDST = H - FLOOR;
  function reflectFloor(room, t, lights, cam, sx, dark) {
    if (G.save.fx === false) return;
    var r = REFL[room.theme] || [0.08, 0], base = r[0], amp = r[1], wet = !!room.rain || !!Art.TH[room.theme].out;
    if (room.rain) { base += 0.12; amp = Math.max(amp, 1.2); }
    if (room.reflect !== undefined) base = room.reflect;
    if (base <= 0) return;
    if (!rc) { rc = document.createElement('canvas'); rc.width = W; rc.height = RSRC; rcg = rc.getContext('2d'); }
    rcg.clearRect(0, 0, W, RSRC); rcg.drawImage(buf, 0, FLOOR - RSRC, W, RSRC, 0, 0, W, RSRC);
    var step = RSRC / RDST, rx0 = room.shore !== undefined ? Math.max(0, Math.min(W, Math.round(room.shore - cam))) : 0;
    if (rx0 >= W) return;
    for (var i = 0; i < RDST; i++) {
      var k = i / RDST, sy = RSRC - 1 - i * step, a = Math.min(0.75, base * (1 - k * 0.85));
      var dx = amp ? Math.sin(t * 1.7 + i * 0.85) * amp * (0.3 + k) + (room.rain ? Math.sin(t * 9 + i * 2.3) * 0.6 : 0) : 0;
      g.globalAlpha = a; g.drawImage(rc, rx0, Math.max(0, sy - step + 1), W - rx0, step, rx0 + Math.round(dx), FLOOR + i, W - rx0, 1);
    }
    g.globalAlpha = 1;
    // long broken light streaks on wet ground
    if (wet && dark > 0) {
      g.globalCompositeOperation = 'lighter';
      lights.forEach(function (l) {
        if (l.y > 140 || l.a < 0.4 || l.nohalo || l.x - cam + sx < rx0) return;
        var col = LCOL[l.c] || LCOL.warm, lx = l.x - cam + sx, w0 = 1.5 + l.r * 0.05;
        for (var j = 0; j < RDST; j++) {
          var kk = j / RDST, aa = 0.26 * Math.min(1, l.a) * (1 - kk) * (0.75 + 0.25 * Math.sin(j * 0.7 + t * 3 + l.x));
          if (aa <= 0.02) continue;
          var ww = w0 * (1 + kk * 1.5) + Math.sin(t * 3 + j) * 0.8, ox2 = Math.sin(t * 1.7 + j * 0.85) * amp * (0.3 + kk);
          g.fillStyle = 'rgba(' + col + ',' + aa + ')'; g.fillRect(Math.round(lx - ww + ox2), FLOOR + j, Math.max(1, Math.round(ww * 2)), 1);
        }
      });
      g.globalCompositeOperation = 'source-over';
    }
    // a thin specular line where floor meets wall
    g.fillStyle = 'rgba(200,210,230,' + (0.05 + base * 0.12) + ')'; g.fillRect(rx0, FLOOR, W - rx0, 1);
    // ground mist outdoors
    if (Art.TH[room.theme].out || room.fog) {
      for (var m = 0; m < 6; m++) {
        var mw = 70 + Art.hash(m * 11) * 60, mx = ((Art.hash(m) * (W + mw * 2) + t * (3 + m) - cam * 0.3) % (W + mw * 2) + W + mw * 2) % (W + mw * 2) - mw, my = 140 + Art.hash(m + 3) * 18;
        var mg = g.createRadialGradient(mx, my, 0, mx, my, mw);
        mg.addColorStop(0, 'rgba(140,150,170,' + (0.06 + 0.03 * Math.sin(t * 0.5 + m)) + ')'); mg.addColorStop(1, 'rgba(140,150,170,0)');
        g.save(); g.translate(mx, my); g.scale(1, 0.18); g.translate(-mx, -my); g.fillStyle = mg; g.fillRect(mx - mw, my - mw, mw * 2, mw * 2); g.restore();
      }
    }
  }
  // ---- cheap bloom: square the image (keeps brights), blur by down/up-scaling ----
  // all of this runs on the 320x180 game image (57k pixels) rather than the phone screen (~650k+):
  // same look for pixel art, a fraction of the fill cost
  var bc, bcg, gc, gcg;
  function bloom() {
    if (!bc) { bc = document.createElement('canvas'); bc.width = 80; bc.height = 45; bcg = bc.getContext('2d'); gc = document.createElement('canvas'); gc.width = W; gc.height = H; gcg = gc.getContext('2d'); }
    bcg.imageSmoothingEnabled = true; bcg.globalCompositeOperation = 'source-over'; bcg.globalAlpha = 1;
    bcg.drawImage(buf, 0, 0, 80, 45);
    bcg.globalCompositeOperation = 'multiply'; bcg.drawImage(bc, 0, 0); bcg.drawImage(bc, 0, 0);
    bcg.globalCompositeOperation = 'source-over';
    gcg.clearRect(0, 0, W, H); gcg.drawImage(buf, 0, 0);
    g.save(); g.globalCompositeOperation = 'lighter';
    g.globalAlpha = 0.12; g.drawImage(gc, 1, 0); // chroma ghost
    g.imageSmoothingEnabled = true; g.globalAlpha = 0.55; g.drawImage(bc, -2, -2, W + 4, H + 4);
    g.globalAlpha = 0.3; g.drawImage(bc, -8, -6, W + 16, H + 12);
    g.globalCompositeOperation = 'source-over'; g.imageSmoothingEnabled = false;
    if (Math.random() < 0.5) genNoise();
    g.globalAlpha = 0.05 + (G.glitch > 0 ? 0.12 : 0); g.drawImage(noiseC, 0, 0, W, H);
    g.restore();
  }
  function present() {
    D.fillStyle = '#000'; D.fillRect(0, 0, cv.width, cv.height);
    D.imageSmoothingEnabled = false;
    var gl = G.glitch > 0 || Math.random() < 0.004;
    if (G.save.fx !== false) bloom();
    D.drawImage(buf, ox, oy, W * s, H * s);
    if (G.save.fx !== false) {
      if (gl) { // tracking slices
        for (var i = 0; i < 4; i++) { var sy = Math.random() * H | 0, sh = 2 + Math.random() * 10 | 0, dx = (Math.random() * 16 - 8) * s; D.drawImage(buf, 0, sy, W, sh, ox + dx, oy + sy * s, W * s, sh * s); }
        D.fillStyle = 'rgba(255,255,255,0.06)'; D.fillRect(ox, oy + ((G.t * 90) % H) * s, W * s, 6 * s);
      }
    }
  }
  function postFx() {
    if (G.save.fx === false) return;
    D.drawImage(ovC, ox, oy);
    // tracking line at bottom
    D.fillStyle = 'rgba(255,255,255,0.03)'; D.fillRect(ox, oy + (H - 3 - Math.sin(G.t * 0.7) * 2) * s, W * s, s);
  }
  function timecode() { var tt = Math.floor(G.t * 30), f = tt % 30, sec = Math.floor(tt / 30) % 60, m = Math.floor(tt / 1800) % 60; return '00:' + (m < 10 ? '0' : '') + m + ':' + (sec < 10 ? '0' : '') + sec + ':' + (f < 10 ? '0' : '') + f; }
  function drawUI() {
    var t = G.t;
    if (G.shot) {
      box(0, 0, W, 14, '#000'); box(0, H - 14, W, 14, '#000');
      if (Math.floor(t * 1.5) % 2) T('PLAY ▶', 10, 18, 7, '#e8e8e8', 'left', true);
      T(timecode(), 310, 18, 6, '#e8e8e8', 'right');
    }
    if (G.mode === 'game' && G.room && !G.shot) {
      if (G.roomTitle > 0 && G.room.name && !G.dlg) { var a = Math.min(1, G.roomTitle); T(G.room.name.toUpperCase(), 160, 22, 7, 'rgba(200,180,170,' + a + ')', 'center', true); }
      if (G.objT > 0 && G.obj && !G.dlg) { box(6, 6, Math.min(260, G.obj.length * 3.7 + 14), 11, 'rgba(0,0,0,0.6)'); T('» ' + G.obj, 10, 8, 5.5, '#c8a888'); }
      if (G.toastT > 0) { box(80, 34, 160, 13, 'rgba(10,6,6,0.85)', '#5a3a2a'); T(G.toast, 160, 37, 6, '#e0c890', 'center'); }
      var o = (!G.dlg && !G.puz && !G.paper && G.running === 0 && !G.pl.hidden) || (G.chase && !G.pl.hidden) ? nearObj() : null;
      if (o && G.fade < 0.3) {
        var lx = o.x + (o.w || 16) / 2 - G.cam, verb = o.to ? '▲ ' : o.hide ? '▲ HIDE: ' : 'A: ';
        var lbl = verb + o.label; T(lbl, Math.max(40, Math.min(280, lx)), 78, 6, '#e8dcc8', 'center', true);
      }
      if (G.pl.hidden) T('HIDING — press any direction to leave', 160, 168, 5.5, '#a89888', 'center');
      if (G.chase && !G.pl.hidden) T('RUN  (hold B)', 160, 168, 6, Math.floor(t * 4) % 2 ? '#e03030' : '#801010', 'center', true);
    }
    if (G.card) {
      box(0, 0, W, H, '#000'); var ca = Math.min(1, G.card.t * 1.5, (G.card.dur - G.card.t) * 2);
      G.card.lines.forEach(function (l, i) { T(l, 160 + (Math.random() < 0.03 ? 2 : 0), 70 + i * 18 - (G.card.lines.length - 1) * 6, i === 0 ? 7 : 12, i === 0 ? 'rgba(160,140,130,' + ca + ')' : 'rgba(200,40,40,' + ca + ')', 'center', i > 0); });
    }
    if (G.dlg) {
      var d = G.dlg, nar = !d.who, cut = !!G.shot, y0 = cut ? 124 : 12, bx = cut ? 34 : 6, bw = cut ? 252 : 308, bh = cut ? 42 : 50;
      box(bx, y0, bw, bh, cut ? 'rgba(0,0,0,0.6)' : nar ? 'rgba(0,0,0,0.82)' : 'rgba(8,5,6,0.9)', nar ? '#2a2a2a' : '#4a2a2a');
      if (d.who) { var ny = cut ? y0 - 8 : y0 + 49; box(bx + 4, ny, d.who.length * 4.6 + 10, 10, '#2a0e0e', '#5a2a2a'); T(d.who, bx + 9, ny + 1.5, 6, '#e8b8a0', 'left', true); }
      var lines = wrap(d.text, bw - 16, 6.5), shown = Math.floor(d.shown), cnt = 0;
      lines.forEach(function (l, i) { var vis = l.slice(0, Math.max(0, shown - cnt)); cnt += l.length + 1; T(vis, bx + 8, y0 + 5 + i * 8.6, 6.5, nar ? '#b8b0c0' : '#e8e0d8'); });
      if (d.shown >= d.text.length && Math.floor(t * 3) % 2) T('▼', bx + bw - 8, y0 + bh - 10, 6, '#a05050', 'center');
    }
    if (G.choice) {
      var c = G.choice; box(40, 60, 240, 20 + c.opts.length * 16, 'rgba(6,4,4,0.92)', '#6a2a2a');
      if (c.q) T(c.q, 160, 64, 6, '#a89888', 'center');
      c.opts.forEach(function (op, i) { T((i === c.idx ? '▶ ' : '  ') + op, 56, 74 + i * 16, 7, i === c.idx ? '#f0d0c0' : '#7a6a62', 'left', i === c.idx); });
    }
    if (G.paper) {
      var pp = G.paper;
      if (pp.kind === 'note') {
        box(50, 14, 220, 152, '#cfc6b0', '#6a5a40'); box(50, 14, 220, 3, '#b8ae98');
        if (pp.title) T(pp.title, 160, 20, 7, '#3a2a1a', 'center', true);
        wrap(pp.text, 200, 6).forEach(function (l, i) { T(l, 60, 32 + i * 8.5, 6, '#2a2018'); });
      } else {
        box(30, 14, 260, 152, '#050505', '#3a0a0a');
        T('▶ PLAY   ' + (pp.title || ''), 38, 19, 6, '#e03030', 'left', true); T(timecode(), 282, 19, 5, '#888', 'right');
        var tl = wrap(pp.text, 240, 6), rev = Math.floor(pp.t * 60), cc = 0;
        tl.forEach(function (l, i) { var v = l.slice(0, Math.max(0, rev - cc)); cc += l.length + 1; T(v, 40, 32 + i * 8.5, 6, i % 2 ? '#d8d0c8' : '#e8e0d8'); });
        if (Math.random() < 0.1) box(30, 14 + Math.random() * 150, 260, 2, 'rgba(255,255,255,0.1)');
      }
      if (pp.t > 0.4 && Math.floor(t * 3) % 2) T('A ▶', 262, 156, 6, pp.kind === 'note' ? '#5a3a2a' : '#a03030', 'center', true);
    }
    if (G.puz) drawPuzzle();
    if (G.menu) drawMenu();
  }
  function render() {
    if (G.mode === 'title') { drawTitle(); postFx(); return; }
    if (G.mode === 'dead') {
      g.fillStyle = '#000'; g.fillRect(0, 0, W, H); Art.staticNoise(g, Math.max(0, 0.9 - G.deadT * 0.3));
      if (G.deadT > 0.6) Art.drawShot(g, 'killer_close', G.t); g.fillStyle = 'rgba(0,0,0,' + Math.min(0.75, G.deadT * 0.3) + ')'; g.fillRect(0, 0, W, H);
      present(); T('SIGNAL LOST', 160, 50, 18, '#c02020', 'center', true); T(G.deadMsg, 160, 80, 7, '#a89888', 'center');
      if (G.deadT > 1.5) T('A: REWIND TAPE', 160, 140, 7, Math.floor(G.t * 2) % 2 ? '#e8d8c8' : '#7a6a62', 'center', true);
      postFx(); return;
    }
    if (G.mode === 'credits') { drawCredits(); postFx(); return; }
    if (G.mode !== 'game') { D.fillStyle = '#000'; D.fillRect(0, 0, cv.width, cv.height); return; }
    if (G.shot) Art.drawShot(g, G.shot, G.shotT, G.shotP);
    else if (G.room) renderWorld();
    else { g.fillStyle = '#000'; g.fillRect(0, 0, W, H); }
    if (G.fade > 0) { g.fillStyle = 'rgba(0,0,0,' + G.fade + ')'; g.fillRect(0, 0, W, H); }
    present(); drawUI(); postFx();
  }
  var CREDITS = ['DEAD AIR', 'THE GREYWATER TAPES', '', 'A psychological horror in twenty chapters', '', 'STORY · ART · CODE · MUSIC', 'procedurally generated, frame by frame', '', 'DETECTIVE ELIAS MARR', 'DET. DANA REYES', 'DR. VICTOR HALLOWAY', 'CAPTAIN ROY HOLLIS', 'DR. MIRIAM AMES', 'LOU PENNER, WGRY 1340 AM', '', 'IN MEMORY OF', 'CLARA MARR · 1964 – 1971', '', 'No voices were recorded.', 'Only static.', '', 'THANK YOU FOR LISTENING'];
  function drawCredits() {
    Art.drawShot(g, G.credEnding === 'B' ? 'static' : 'dawn', G.t); g.fillStyle = 'rgba(0,0,0,0.6)'; g.fillRect(0, 0, W, H); present();
    var y0 = H + 10 - G.credT * 14;
    if (G.credEnding) { T(G.credEnding === 'A' ? 'ENDING A — STOP' : 'ENDING B — PLAY', 160, Math.max(10, y0 - 30), 7, '#c03030', 'center', true); }
    CREDITS.forEach(function (l, i) { var y = y0 + i * 14; if (y > -10 && y < H) T(l, 160, y, i < 2 ? 9 : 6.5, i < 2 ? '#d83030' : '#c8b8a8', 'center', i < 2); });
    if (G.credT > 8) T('A: RETURN TO TITLE', 160, 168, 6, Math.floor(G.t * 2) % 2 ? '#e8d8c8' : '#6a5a52', 'center');
  }

  // ---------------- loop ----------------
  var last = 0;
  function loop(ts) {
    var dt = Math.min(0.05, (ts - last) / 1000 || 0.016); last = ts;
    try { update(dt); render(); } catch (e) { console.error(e); }
    requestAnimationFrame(loop);
  }
  G.boot = function () {
    loadSave(); initDisplay(); initInput(); if (window.applyControlTextures) applyControlTextures();
    Sound.setVol(G.save.music ? 0.55 : 0, 0.8);
    toTitle(); requestAnimationFrame(loop);
  };
  G.has = has; G.run = run; G.restoreCheckpoint = restoreCheckpoint; G.IN = IN; G._debug = { gotoRoom: gotoRoom };
  return G;
})();
