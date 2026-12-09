// DEAD AIR — procedural pixel art. Everything is drawn into a 320x180 buffer with plain rectangles.
var W = 320, H = 180, FLOOR = 150, WALLB = 140;
var Art = (function () {
  var A = { lightning: 0, player: null };
  function R(g, x, y, w, h, c) { g.fillStyle = c; g.fillRect(Math.round(x), Math.round(y), Math.round(w), Math.round(h)); }
  function hash(n) { n = Math.sin(n * 127.1 + 311.7) * 43758.5453; return n - Math.floor(n); }
  function E(g, cx, cy, rx, ry, c) { g.fillStyle = c; g.beginPath(); g.ellipse(Math.round(cx), Math.round(cy), rx, ry, 0, 0, 6.2832); g.fill(); }
  function Q(g, c, pts) { g.fillStyle = c; g.beginPath(); g.moveTo(pts[0], pts[1]); for (var i = 2; i < pts.length; i += 2) g.lineTo(pts[i], pts[i + 1]); g.closePath(); g.fill(); }
  A.R = R; A.hash = hash; A.E = E;

  // ---------------- room themes ----------------
  var TH = {
    apartment: { wall: '#2b2230', pat: 'stripes', pc: '#33283a', trim: '#18111a', floor: '#21180f', fl: '#2b2015', ceil: '#100b10' },
    office: { wall: '#2c2920', pat: 'panels', pc: '#24211a', trim: '#18150f', floor: '#1e1c19', fl: '#282521', ceil: '#100f0d' },
    bath: { wall: '#1f2c2c', pat: 'tiles', pc: '#283838', trim: '#132020', floor: '#162020', fl: '#203030', ceil: '#0b1212' },
    tower: { wall: '#2a241e', pat: 'bricks', pc: '#211b16', trim: '#16120f', floor: '#1d1814', fl: '#2a221b', ceil: '#0e0b09' },
    radio: { wall: '#22232e', pat: 'foam', pc: '#1a1b24', trim: '#121219', floor: '#1b1b20', fl: '#24242b', ceil: '#0c0c10' },
    freezer: { wall: '#34414a', pat: 'tiles', pc: '#3e4c56', trim: '#202a30', floor: '#262f35', fl: '#303b42', ceil: '#141a1e' },
    clinic: { wall: '#2e2b29', pat: 'stripes', pc: '#34302d', trim: '#1b1918', floor: '#221f1d', fl: '#2c2926', ceil: '#121110' },
    asylum: { wall: '#28302a', pat: 'tiles', pc: '#2f3830', trim: '#161c17', floor: '#1d211d', fl: '#262c26', ceil: '#0d100d' },
    cinema: { wall: '#2c1214', pat: 'curtain', pc: '#3a1619', trim: '#160809', floor: '#1a0f10', fl: '#241416', ceil: '#0c0506' },
    warehouse: { wall: '#23201c', pat: 'bricks', pc: '#1b1916', trim: '#121110', floor: '#1b1a18', fl: '#252320', ceil: '#0c0b0a' },
    water: { wall: '#1b2523', pat: 'bricks', pc: '#16201e', trim: '#0f1514', floor: '#151c1b', fl: '#1d2625', ceil: '#0a0e0d' },
    archive: { wall: '#1c1715', pat: 'panels', pc: '#161210', trim: '#0e0b0a', floor: '#171311', fl: '#211b18', ceil: '#080605' },
    mirror: { wall: '#14141c', pat: 'none', pc: '#1a1a24', trim: '#0b0b10', floor: '#111118', fl: '#1b1b24', ceil: '#060609' },
    void: { wall: '#060606', pat: 'none', pc: '#0a0a0a', trim: '#030303', floor: '#080808', fl: '#0e0e0e', ceil: '#020202' },
    memory: { wall: '#4a3d2c', pat: 'panels', pc: '#433727', trim: '#2c2418', floor: '#3a2f22', fl: '#44382a', ceil: '#231c13' },
    street: { out: 'city', sky1: '#05060b', sky2: '#151726', ground: '#16161a', gl: '#1f1f25' },
    forest: { out: 'trees', sky1: '#030504', sky2: '#0e1612', ground: '#131611', gl: '#1a1e17' },
    fair: { out: 'fair', sky1: '#07050a', sky2: '#1c1220', ground: '#17141a', gl: '#201c23' },
    lake: { out: 'lake', sky1: '#04050a', sky2: '#121a26', ground: '#141512', gl: '#1c1d19' },
    lakeside: { out: 'lakeside', sky1: '#070912', sky2: '#1c2438', ground: '#0e160e', gl: '#18241a' },
    dawn: { out: 'lake', sky1: '#2a3046', sky2: '#9a6a5a', ground: '#2a2a24', gl: '#33332c' }
  };
  A.TH = TH;

  function sky(g, c1, c2, y0, y1) {
    var gr = g.createLinearGradient(0, y0, 0, y1); gr.addColorStop(0, c1); gr.addColorStop(1, c2);
    g.fillStyle = gr; g.fillRect(0, y0, W, y1 - y0);
  }
  A.sky = sky;
  var MOONC = {};
  function moonSprite(r) {
    if (MOONC[r]) return MOONC[r];
    var n = r * 2 + 2, c = document.createElement('canvas'); c.width = c.height = n; var cg = c.getContext('2d'), id = cg.createImageData(n, n), d = id.data;
    var cr = [[-0.35, -0.2, 0.32], [0.3, 0.25, 0.22], [0.1, -0.45, 0.16], [-0.15, 0.4, 0.2], [0.45, -0.2, 0.12]];
    for (var py = 0; py < n; py++) for (var px = 0; px < n; px++) {
      var u = (px + 0.5 - n / 2) / r, v = (py + 0.5 - n / 2) / r, dd = u * u + v * v; if (dd > 1) continue;
      var b = 0.92 - dd * 0.28 + (u * -0.06) + (v * -0.04);
      var mare = Math.sin(u * 3.1 + 1.3) * Math.cos(v * 2.7 - 0.4) + Math.sin(u * 5.3 - v * 4.1) * 0.4; if (mare > 0.45) b -= 0.16; else if (mare > 0.25) b -= 0.07;
      for (var k = 0; k < cr.length; k++) { var dx = u - cr[k][0], dy = v - cr[k][1], q = Math.sqrt(dx * dx + dy * dy) / cr[k][2]; if (q < 0.75) b -= 0.1; else if (q < 1 && dx + dy < 0) b += 0.06; }
      b += (hash(px * 13 + py * 7) - 0.5) * 0.05; var a = dd > 0.86 ? 200 : 255;
      var o = (py * n + px) * 4; d[o] = 215 * b; d[o + 1] = 210 * b; d[o + 2] = 188 * b; d[o + 3] = a;
    }
    cg.putImageData(id, 0, 0); return (MOONC[r] = c);
  }
  function moon(g, x, y, r) {
    var gr = g.createRadialGradient(x, y, r * 0.8, x, y, r * 6); gr.addColorStop(0, 'rgba(200,200,180,0.22)'); gr.addColorStop(0.4, 'rgba(150,160,170,0.07)'); gr.addColorStop(1, 'rgba(0,0,0,0)');
    g.fillStyle = gr; g.fillRect(x - r * 6, y - r * 6, r * 12, r * 12);
    var sp = moonSprite(r); g.drawImage(sp, Math.round(x - sp.width / 2), Math.round(y - sp.height / 2));
  }
  A.moon = moon;
  function city(g, off, base, col, seed, lights, t) {
    var hi = shade(col, 0.035), lo = shade(col, -0.3);
    for (var i = -1; i < 14; i++) {
      var bx = i * 30 - (off % 30), id = i + Math.floor(off / 30) + seed;
      var bh = 30 + hash(id) * 60, bw = 22 + hash(id + 9) * 12, top = base - bh, rt = Math.floor(hash(id + 17) * 6);
      R(g, bx, top, bw, bh + 2, col); R(g, bx + bw - 2, top, 2, bh + 2, lo); R(g, bx, top, 1, bh + 2, hi);
      for (var ly = top + 14; ly < base - 6; ly += 16 + Math.floor(hash(id + 3) * 8)) R(g, bx, ly, bw, 1, hi);
      if (rt === 0) { R(g, bx - 1, top - 2, bw + 2, 2, hi); }
      else if (rt === 1) { var wx0 = bx + bw * 0.3; R(g, wx0, top - 4, 1, 4, col); R(g, wx0 + 7, top - 4, 1, 4, col); R(g, wx0 - 1, top - 12, 10, 8, col); g.fillStyle = col; g.beginPath(); g.moveTo(wx0 - 2, top - 12); g.lineTo(wx0 + 4, top - 17); g.lineTo(wx0 + 10, top - 12); g.fill(); R(g, wx0 - 1, top - 9, 10, 1, hi); }
      else if (rt === 2) { var ax = bx + bw * 0.6; R(g, ax, top - 18, 1, 18, col); R(g, ax - 2, top - 12, 5, 1, col); R(g, ax - 3, top - 7, 7, 1, col); if (lights && Math.sin(t * 2 + id) > 0.6) R(g, ax, top - 19, 1, 1, '#c02020'); }
      else if (rt === 3) { R(g, bx + 4, top - 8, bw - 8, 8, col); R(g, bx + 8, top - 13, bw - 16, 5, col); R(g, bx + 4, top - 8, bw - 8, 1, hi); }
      else if (rt === 4) { g.fillStyle = col; g.beginPath(); g.moveTo(bx, top); g.lineTo(bx + bw / 2, top - 10); g.lineTo(bx + bw, top); g.fill(); }
      else { R(g, bx + 3, top - 5, 4, 5, col); R(g, bx + bw - 9, top - 3, 6, 3, col); }
      if (lights) for (var wy = top + 5; wy < base - 4; wy += 7) for (var wx = bx + 3; wx < bx + bw - 3; wx += 5) {
        var hv = hash(wx * 3.1 + wy * 7.7 + id);
        if (hv > 0.86) { R(g, wx, wy, 2, 3, hv > 0.93 ? '#7a6a32' : '#3a4250'); R(g, wx, wy + 2, 2, 1, hv > 0.93 ? '#5a4a22' : '#2a3040'); }
        else if (hv < 0.3) R(g, wx, wy, 2, 3, lo);
      }
    }
  }
  A.city = city;
  var TREEC = {};
  function limb(g, x, y, a, len, d, v) {
    var ex = x + Math.cos(a) * len, ey = y + Math.sin(a) * len, st = Math.max(1, Math.ceil(len)), th = Math.max(1, d * 0.7);
    for (var i = 0; i <= st; i++) g.fillRect(Math.round(x + (ex - x) * i / st - th / 2), Math.round(y + (ey - y) * i / st), Math.round(th), 1 + (d > 2 ? 1 : 0));
    if (d > 1) { limb(g, ex, ey, a - 0.35 - hash(v + d * 3.1 + len) * 0.4, len * 0.72, d - 1, v + 1.7); limb(g, ex, ey, a + 0.3 + hash(v * 2 + d + len) * 0.45, len * 0.68, d - 1, v + 3.1); if (hash(v + d) > 0.5) limb(g, ex, ey, a + (hash(v * 5) - 0.5) * 0.3, len * 0.6, d - 1, v + 5.3); }
  }
  function treeSprite(col, scale, v) {
    var key = col + '|' + scale + '|' + v; if (TREEC[key]) return TREEC[key];
    var h = Math.round((52 + hash(v * 3.3 + 1) * 48) * scale), w = Math.round(h * 0.6) + 8, c = document.createElement('canvas'); c.width = w; c.height = h + 2;
    var g = c.getContext('2d'), rim = shade(col, 0.07), dk = shade(col, -0.35), cx = Math.floor(w / 2);
    if (v % 7 === 6) { // dead, leafless tree
      g.fillStyle = col; var tw = Math.max(2, Math.round(3 * scale)); g.fillRect(cx - tw / 2, Math.round(h * 0.45), tw, Math.round(h * 0.55) + 2);
      limb(g, cx, h * 0.5, -1.57 + (hash(v) - 0.5) * 0.3, h * 0.22, 4, v); limb(g, cx, h * 0.62, -2.3, h * 0.16, 3, v + 9); limb(g, cx, h * 0.58, -0.8, h * 0.17, 3, v + 4);
    } else {
      var tiers = 4 + (v % 3), trunkH = Math.max(3, Math.round(h * 0.1)), ch = h - trunkH, lean = (hash(v * 9) - 0.5) * 3;
      g.fillStyle = dk; g.fillRect(cx - Math.max(1, Math.round(scale * 1.5)), ch - 2, Math.max(2, Math.round(scale * 3)), trunkH + 4);
      for (var y = 0; y < ch; y++) {
        var k = y / ch, tier = (k * tiers + 0.15) % 1, hw = (1 + k * (w / 2 - 3)) * (0.42 + 0.58 * Math.pow(tier, 0.8));
        var mid = cx + lean * (1 - k), jl = (hash(v * 13 + y * 1.7) - 0.5) * 2.6 * k, jr = (hash(v * 7 + y * 2.3) - 0.5) * 2.6 * k;
        var xl = Math.round(mid - hw + jl), xr = Math.round(mid + hw + jr);
        g.fillStyle = col; g.fillRect(xl, y, Math.max(1, xr - xl), 1);
        if (tier > 0.82 && k > 0.12) { g.fillRect(xl - 1, y + 1, 2, 1); g.fillRect(xr - 1, y + 1, 2, 1); if (hash(v + y) > 0.5) { g.fillRect(xl - 2, y + 2, 1, 1); g.fillRect(xr + 1, y + 2, 1, 1); } }
        if (tier < 0.22 && k > 0.1) { g.fillStyle = dk; g.fillRect(xl + 2, y, Math.max(0, xr - xl - 4), 1); }
        if (tier > 0.4) { g.fillStyle = rim; g.fillRect(xr - 2, y, 2, 1); }
      }
    }
    return (TREEC[key] = c);
  }
  function trees(g, off, base, col, seed, scale) {
    for (var i = -2; i < 17; i++) {
      var id = i + Math.floor(off / 24) + seed, tx = i * 24 - (off % 24) + hash(id) * 10, sp = treeSprite(col, scale, Math.floor(hash(id + 5) * 14));
      g.drawImage(sp, Math.round(tx + 5 - sp.width / 2), Math.round(base - sp.height + 2));
    }
  }
  A.trees = trees;
  function rain(g, t, n, a) {
    g.fillStyle = 'rgba(150,160,190,' + (a || 0.25) + ')';
    for (var i = 0; i < (n || 80); i++) {
      var x = (hash(i) * W + t * 40) % W, y = (hash(i + 99) * H + t * (260 + hash(i + 7) * 80)) % H;
      g.fillRect(x | 0, y | 0, 1, 4);
    }
  }
  A.rain = rain;
  var NZ = null;
  function makeNoise() {
    NZ = [];
    for (var k = 0; k < 4; k++) {
      var c = document.createElement('canvas'); c.width = W; c.height = H;
      var cg = c.getContext('2d'), id = cg.createImageData(W, H), d = id.data;
      for (var i = 0; i < d.length; i += 4) { var v = Math.random() * 255; if (((i / 4) % W) % 2) v = d[i - 4]; d[i] = d[i + 1] = d[i + 2] = v; d[i + 3] = 255; }
      cg.putImageData(id, 0, 0); NZ.push(c);
    }
  }
  function staticNoise(g, a, x, y, w, h) {
    if (!NZ) makeNoise();
    x = x || 0; y = y || 0; w = w || W; h = h || H;
    var c = NZ[(Math.random() * 4) | 0], sx = (Math.random() * (W - w)) | 0, sy = (Math.random() * (H - h)) | 0;
    var pa = g.globalAlpha; g.globalAlpha = Math.min(1, a); g.drawImage(c, sx, sy, w, h, x | 0, y | 0, w | 0, h | 0); g.globalAlpha = pa;
  }
  A.staticNoise = staticNoise;
  A.tentSil = function (g, x, by, w, h, col, t) {
    var top = by - h, ry = top + h * 0.38;
    g.fillStyle = col; g.beginPath(); g.moveTo(x, by); g.lineTo(x + 2, ry); g.quadraticCurveTo(x + w * 0.3, ry - 2, x + w / 2, top); g.quadraticCurveTo(x + w * 0.7, ry - 2, x + w - 2, ry); g.lineTo(x + w, by); g.closePath(); g.fill();
    for (var i = 0; i < 6; i++) { g.beginPath(); g.arc(x + 2 + (i + 0.5) * (w - 4) / 6, ry, (w - 4) / 12, 0, Math.PI); g.fill(); }
    R(g, x + w / 2, top - 6, 1, 6, col); g.beginPath(); g.moveTo(x + w / 2 + 1, top - 6); g.lineTo(x + w / 2 + 6 + Math.sin(t * 3) * 1.5, top - 4.5); g.lineTo(x + w / 2 + 1, top - 3); g.fill();
    g.fillStyle = shade(col, 0.25); for (i = 1; i < 4; i++) g.fillRect(Math.round(x + w * i / 4), Math.round(ry + 3), 1, Math.round(by - ry - 3));
  };

  // ---------------- moonlit lakeside ----------------
  var HMOON = {}, CLOUDS = null, LSKY = null, LSG = null, LHZ = 98;
  function halfMoonSprite(r) {
    if (HMOON[r]) return HMOON[r];
    var n = r * 2 + 2, c = document.createElement('canvas'); c.width = c.height = n; var cg = c.getContext('2d'), id = cg.createImageData(n, n), d = id.data;
    var cr = [[0.35, -0.25, 0.26], [0.5, 0.3, 0.18], [0.15, 0.45, 0.15], [0.2, -0.55, 0.12], [-0.3, 0.1, 0.25]];
    for (var py = 0; py < n; py++) for (var px = 0; px < n; px++) {
      var u = (px + 0.5 - n / 2) / r, v = (py + 0.5 - n / 2) / r, dd = u * u + v * v; if (dd > 1) continue;
      var lit = Math.max(0, Math.min(1, (u + 0.06) / 0.14)), b = 0.95 - dd * 0.3;
      var mare = Math.sin(u * 3.4 + 0.6) * Math.cos(v * 2.6 - 0.8) + Math.sin(u * 6.1 - v * 3.3) * 0.35; if (mare > 0.4) b -= 0.17; else if (mare > 0.2) b -= 0.07;
      for (var k = 0; k < cr.length; k++) { var dx = u - cr[k][0], dy = v - cr[k][1], q = Math.sqrt(dx * dx + dy * dy) / cr[k][2]; if (q < 0.7) b -= 0.12; else if (q < 1 && dx - dy > 0) b += 0.06; }
      b = b * lit + 0.07 * (1 - lit); var o = (py * n + px) * 4;
      d[o] = 222 * b; d[o + 1] = 218 * b; d[o + 2] = 196 * b + 6 * (1 - lit); d[o + 3] = lit > 0 ? 255 : 150;
    }
    cg.putImageData(id, 0, 0); return (HMOON[r] = c);
  }
  function makeClouds() {
    CLOUDS = [];
    for (var ci = 0; ci < 5; ci++) {
      var w = 80 + ci * 14, h = 26 + (ci % 3) * 4, c = document.createElement('canvas'); c.width = w; c.height = h; var cg = c.getContext('2d'), id = cg.createImageData(w, h), d = id.data;
      var blobs = []; for (var b = 0; b < 14; b++) { var bx = 10 + hash(ci * 31 + b) * (w - 20), r = 5 + hash(ci * 17 + b * 3) * 9 * (1 - Math.abs(bx / w - 0.5)); blobs.push([bx, h - 6 - r * 0.7 - hash(b + ci) * 4, r]); }
      function dens(x, y) { var s2 = 0; for (var j = 0; j < blobs.length; j++) { var dx = x - blobs[j][0], dy = (y - blobs[j][1]) * 1.3, q = 1 - Math.sqrt(dx * dx + dy * dy) / blobs[j][2]; if (q > 0) s2 += q; } return s2 * (y > h - 5 ? (h - y) / 5 : 1); }
      for (var y = 0; y < h; y++) for (var x = 0; x < w; x++) {
        var de = dens(x, y); if (de <= 0.02) continue;
        var lit = Math.max(0, Math.min(1, (de - dens(x + 2, y - 3)) * 2.2)), base = 0.45 + 0.25 * (1 - y / h), o = (y * w + x) * 4;
        d[o] = 30 * base + 110 * lit; d[o + 1] = 36 * base + 112 * lit; d[o + 2] = 52 * base + 120 * lit; d[o + 3] = Math.min(1, de * 1.3) * 225;
      }
      cg.putImageData(id, 0, 0); CLOUDS.push(c);
    }
  }
  function lakeSky(g, cam, t) {
    sky(g, '#070912', '#1c2438', 0, LHZ);
    for (var i = 0; i < 40; i++) { var sx = (hash(i * 3.7) * W * 1.3 - cam * 0.02) % W, sy = hash(i * 5.1) * (LHZ - 30); if (Math.sin(t * (1 + hash(i)) + i) > -0.3) R(g, sx, sy, 1, 1, 'rgba(210,215,230,' + (0.25 + hash(i) * 0.5) + ')'); }
    var mx = 236 - cam * 0.03, my = 30;
    var gr = g.createRadialGradient(mx + 3, my, 6, mx, my, 70); gr.addColorStop(0, 'rgba(190,200,220,0.28)'); gr.addColorStop(0.3, 'rgba(120,140,170,0.1)'); gr.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = gr; g.fillRect(mx - 70, my - 70, 140, 140);
    var sp = halfMoonSprite(10); g.drawImage(sp, Math.round(mx - sp.width / 2), Math.round(my - sp.height / 2));
    if (!CLOUDS) makeClouds();
    for (i = 0; i < 6; i++) { var cl = CLOUDS[i % 5], span = W + cl.width * 2, cx = ((hash(i * 9) * span + t * (1.5 + i * 0.5) - cam * (0.05 + i * 0.01)) % span + span) % span - cl.width, cy = 8 + hash(i * 4) * 40; g.globalAlpha = 0.75 + 0.2 * hash(i); g.drawImage(cl, Math.round(cx), Math.round(cy)); }
    g.globalAlpha = 1;
    // far shore: hills and treeline
    g.fillStyle = '#0a0d14'; g.beginPath(); g.moveTo(0, LHZ); for (var x = 0; x <= W; x += 6) g.lineTo(x, LHZ - 10 - Math.sin((x + cam * 0.06) * 0.018) * 7 - Math.sin((x + cam * 0.06) * 0.051) * 3); g.lineTo(W, LHZ); g.fill();
    trees(g, cam * 0.1, LHZ + 1, '#06080c', 91, 0.36);
    R(g, 0, LHZ - 1, W, 2, '#05070a');
  }
  function lakeside(g, room, cam, t) {
    if (!LSKY) { LSKY = document.createElement('canvas'); LSKY.width = W; LSKY.height = LHZ; LSG = LSKY.getContext('2d'); }
    lakeSky(LSG, cam, t); g.drawImage(LSKY, 0, 0);
    // water down to the bank
    var wg = g.createLinearGradient(0, LHZ, 0, H); wg.addColorStop(0, '#0e1626'); wg.addColorStop(1, '#04070c'); g.fillStyle = wg; g.fillRect(0, LHZ, W, H - LHZ);
    // mirrored sky: moon, clouds and treeline, broken up by ripples and rain
    var depth = H - LHZ;
    for (var y = LHZ + 1; y < H; y++) {
      var k = (y - LHZ) / depth, sy = LHZ - 2 - (y - LHZ) * 2.6; if (sy < 0) break;
      var dx = Math.sin(t * 1.4 + y * 0.55) * (0.4 + k * 2.6) + Math.sin(t * 7 + y * 2.1) * 0.5 * k;
      g.globalAlpha = 0.6 * (1 - k * 0.5); g.drawImage(LSKY, 0, Math.floor(sy), W, 1, Math.round(dx), y, W, 1);
    }
    g.globalAlpha = 1; g.fillStyle = 'rgba(8,16,32,0.32)'; g.fillRect(0, LHZ, W, H - LHZ);
    // the reflected half moon, stretched and torn by ripples
    var mx = 236 - cam * 0.03, msp = halfMoonSprite(10), mry = LHZ + (LHZ - 2 - 30) / 2.6;
    g.globalCompositeOperation = 'lighter';
    for (var r2 = -9; r2 <= 9; r2++) {
      var srow = 11 - r2, yy = Math.round(mry + r2 * 0.75 * 1.6), wob = Math.sin(t * 2.2 + r2 * 1.3) * 1.6 + Math.sin(t * 6 + r2 * 3.1) * 0.7;
      if (Math.sin(t * 4 + r2 * 2.7) < -0.75) continue;
      g.globalAlpha = 0.55 - Math.abs(r2) * 0.025; g.drawImage(msp, 0, srow, msp.width, 1, Math.round(mx - msp.width / 2 + wob), yy, msp.width + 1, 1);
    }
    g.globalAlpha = 1; g.globalCompositeOperation = 'source-over';
    var rg2 = g.createRadialGradient(mx, mry, 2, mx, mry, 30); rg2.addColorStop(0, 'rgba(170,185,210,0.14)'); rg2.addColorStop(1, 'rgba(0,0,0,0)'); g.save(); g.translate(mx, mry); g.scale(1.6, 0.4); g.translate(-mx, -mry); g.fillStyle = rg2; g.fillRect(mx - 30, mry - 30, 60, 60); g.restore();
    for (var j = 0; j < 60; j++) { var tf = Math.floor(t * 6 + hash(j) * 6), gy = LHZ + 2 + Math.floor(hash(j * 3.1) * (H - LHZ - 2)), kk = (gy - LHZ) / (H - LHZ), gw = 1 + hash(j * 7 + tf) * (2 + kk * 8), ga = (0.55 - kk * 0.4) * hash(j * 11 + tf);
      if (ga > 0.08) { g.fillStyle = 'rgba(225,228,210,' + ga + ')'; g.fillRect(Math.round(mx + (hash(j * 5 + tf) - 0.5) * (4 + kk * 26) + Math.sin(t * 1.4 + gy * 0.55) * 2), gy, Math.max(1, Math.round(gw)), 1); } }
    // rain rings on the water
    for (j = 0; j < 26; j++) {
      var cyc = t * 0.8 + hash(j * 7), ph = cyc % 1, gen = Math.floor(cyc), rx = hash(j * 13 + gen * 3.3) * W, ry = LHZ + 3 + hash(j * 5 + gen * 1.7) * (H - LHZ - 4), rr = 1 + ph * (3 + (ry - LHZ) * 0.09);
      g.strokeStyle = 'rgba(170,185,210,' + ((1 - ph) * 0.45) + ')'; g.lineWidth = 1; g.beginPath(); g.ellipse(rx, ry, rr, rr * 0.28, 0, 0, 6.2832); g.stroke();
      if (ph < 0.12) R(g, rx, ry - 2, 1, 2, 'rgba(200,210,230,0.6)');
    }
    // grassy bank (only up to room.shore), world space
    var shore = room.shore === undefined ? 1e9 : room.shore;
    g.save(); g.translate(-Math.round(cam), 0);
    var bx1 = Math.min(cam + W + 10, shore);
    if (bx1 > cam - 10) {
      g.fillStyle = '#121a10'; g.beginPath(); g.moveTo(cam - 10, 141); for (var x = cam - 10; x <= bx1; x += 4) g.lineTo(x, 140 + Math.sin(x * 0.11) * 1.2); g.lineTo(bx1 + 6, 150); g.lineTo(bx1 + 10, H); g.lineTo(cam - 10, H); g.closePath(); g.fill();
      var bg2 = g.createLinearGradient(0, 140, 0, H); bg2.addColorStop(0, 'rgba(30,44,28,0.6)'); bg2.addColorStop(1, 'rgba(0,0,0,0.5)'); g.fillStyle = bg2; g.fillRect(cam - 10, 140, bx1 - cam + 20, H - 140);
      R(g, cam - 10, 141, bx1 - cam + 10, 1, '#1e2a1c');
      var x0 = Math.floor((cam - 10) / 3) * 3;
      for (x = x0; x < bx1; x += 3) {
        var hh = hash(x * 0.37), n2 = 1 + (hh > 0.5 ? 1 : 0);
        for (var b = 0; b < n2; b++) {
          var gx = x + hash(x + b * 7) * 3, gyb = 141 + hash(x * 1.9 + b) * 37, gh = 3 + hash(x * 2.3 + b) * (gyb < 150 ? 9 : 6), sw = Math.sin(t * 1.6 + gx * 0.2) * 1.2 + Math.sin(t * 4 + gx) * 0.3, lit = hash(x + b * 3) > 0.6;
          g.strokeStyle = lit ? '#3a4c36' : (hash(gx) > 0.5 ? '#1c2a1a' : '#24321e'); g.lineWidth = 1; g.beginPath(); g.moveTo(gx, gyb); g.quadraticCurveTo(gx + sw * 0.3, gyb - gh * 0.6, gx + sw, gyb - gh); g.stroke();
        }
      }
      // cattails / reeds at the water's edge
      for (x = Math.floor((cam - 20) / 37) * 37; x < bx1 - 6; x += 37) {
        if (hash(x * 0.7) < 0.35) continue;
        for (b = 0; b < 4; b++) { var rxx = x + b * 3 + hash(x + b) * 2, rh = 16 + hash(x * 3 + b) * 12, rs = Math.sin(t * 1.2 + rxx * 0.15) * 2.2;
          g.strokeStyle = '#1a2416'; g.beginPath(); g.moveTo(rxx, 145); g.quadraticCurveTo(rxx + rs * 0.4, 145 - rh * 0.6, rxx + rs, 145 - rh); g.stroke();
          if (b % 2 === 0) { g.fillStyle = '#2a1c12'; g.save(); g.translate(rxx + rs * 0.92, 145 - rh * 0.92); g.rotate(rs * 0.06); g.fillRect(-1, -3, 2.5, 6); g.restore(); }
          g.strokeStyle = '#223020'; g.beginPath(); g.moveTo(rxx, 145); g.quadraticCurveTo(rxx - 3, 140, rxx - 5 + rs * 0.5, 132 + b); g.stroke(); }
      }
    }
    g.restore();
  }
  A.drawRoomBG = function (g, room, cam, t) {
    var th = TH[room.theme] || TH.apartment; A.cam = cam;
    if (th.out === 'lakeside') { lakeside(g, room, cam, t); return; }
    if (th.out) {
      sky(g, th.sky1, th.sky2, 0, WALLB);
      if (room.theme === 'dawn') { var gr = g.createRadialGradient(240, 135, 2, 240, 135, 90); gr.addColorStop(0, 'rgba(255,200,140,0.6)'); gr.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = gr; g.fillRect(0, 0, W, WALLB); }
      else moon(g, 250 - cam * 0.02, 16, 6);
      if (th.out === 'city') { city(g, cam * 0.15, 112, '#0b0c12', 3, true, t); city(g, cam * 0.35, 132, '#08080c', 11, false, t); }
      if (th.out === 'trees') { trees(g, cam * 0.2, 120, '#08100c', 5, 0.7); trees(g, cam * 0.5, 140, '#040805', 17, 1); }
      if (th.out === 'fair') {
        var fx = 200 - cam * 0.2; g.strokeStyle = '#1a1020'; g.lineWidth = 2; g.beginPath(); g.arc(fx, 70, 42, 0, 6.28); g.stroke();
        for (var s = 0; s < 8; s++) { var an = s * 0.785 + t * 0.05; g.beginPath(); g.moveTo(fx, 70); g.lineTo(fx + Math.cos(an) * 42, 70 + Math.sin(an) * 42); g.stroke(); R(g, fx + Math.cos(an) * 42 - 3, 70 + Math.sin(an) * 42, 6, 5, '#140c18'); }
        R(g, fx - 2, 70, 4, 70, '#140c18');
        for (var k = -1; k < 5; k++) { var tx = k * 90 - (cam * 0.4) % 90; A.tentSil(g, tx, 140, 44, 36, '#120c14', t + k); }
        trees(g, cam * 0.15, 130, '#0a070c', 8, 0.6);
      }
      if (th.out === 'lake') {
        trees(g, cam * 0.15, 108, room.theme === 'dawn' ? '#2a2830' : '#070a0c', 21, 0.5);
        R(g, 0, 108, W, 32, room.theme === 'dawn' ? '#5a5060' : '#0a0f16');
        for (var w2 = 0; w2 < 24; w2++) R(g, (hash(w2) * W + Math.sin(t + w2) * 4) | 0, 110 + (hash(w2 + 4) * 28) | 0, 6 + hash(w2 + 2) * 10, 1, room.theme === 'dawn' ? '#8a7a80' : '#1a2430');
      }
      var hz = g.createLinearGradient(0, WALLB - 30, 0, WALLB); hz.addColorStop(0, 'rgba(60,70,90,0)'); hz.addColorStop(1, 'rgba(60,70,90,0.18)'); g.fillStyle = hz; g.fillRect(0, WALLB - 30, W, 30);
      var gg = g.createLinearGradient(0, WALLB, 0, H); gg.addColorStop(0, shade(th.ground, -0.3)); gg.addColorStop(1, shade(th.ground, 0.12)); g.fillStyle = gg; g.fillRect(0, WALLB, W, H - WALLB);
      R(g, 0, WALLB, W, 1, shade(th.ground, 0.1));
      g.save(); g.translate(-Math.round(cam), 0);
      var px0 = Math.floor(cam / 40) * 40 - 40;
      for (var px = px0; px < cam + W + 40; px += 40) {
        var hh = hash(px * 0.71); if (hh > 0.45) { E(g, px + hh * 20, 150 + hash(px) * 18, 8 + hh * 10, 1.5 + hash(px + 3) * 1.5, room.theme === 'dawn' ? 'rgba(200,160,150,0.25)' : 'rgba(120,140,170,0.10)'); }
        for (var gk = 0; gk < 3; gk++) R(g, px + hash(px + gk) * 40, 142 + hash(px * 3 + gk) * 36, 2 + hash(gk + px) * 4, 1, th.gl);
      }
      g.restore();
      return;
    }
    R(g, 0, 0, W, H, th.wall);
    // pattern in world space
    g.save(); g.translate(-Math.round(cam), 0);
    var x0 = Math.floor(cam / 16) * 16 - 16, x1 = cam + W + 16;
    if (th.pat === 'stripes') for (var x = x0; x < x1; x += 12) R(g, x, 18, 4, WALLB - 18, th.pc);
    if (th.pat === 'panels') { for (x = x0; x < x1; x += 32) { R(g, x, 18, 1, WALLB - 18, th.pc); R(g, x + 4, 30, 24, 50, th.pc); R(g, x + 5, 31, 22, 48, th.wall); } R(g, x0, 96, x1 - x0, 2, th.trim); }
    if (th.pat === 'tiles') for (x = x0; x < x1; x += 10) { R(g, x, 18, 1, WALLB - 18, th.pc); for (var y = 18; y < WALLB; y += 10) R(g, x, y, 10, 1, th.pc); }
    if (th.pat === 'bricks') for (y = 18; y < WALLB; y += 8) for (x = x0 + ((y / 8) % 2) * 8; x < x1; x += 16) { R(g, x, y, 15, 7, th.pc); if (hash(x * 1.3 + y) > 0.9) R(g, x + 2, y + 2, 4, 3, '#0e0c0a'); }
    if (th.pat === 'foam') for (x = x0; x < x1; x += 8) for (y = 20; y < WALLB - 10; y += 8) R(g, x + ((y / 8) % 2) * 4, y, 4, 4, th.pc);
    if (th.pat === 'curtain') for (x = x0; x < x1; x += 10) { R(g, x, 18, 5, WALLB - 18, th.pc); R(g, x + 5, 18, 1, WALLB - 18, '#1e0a0b'); }
    // water stains / grime
    for (x = x0; x < x1; x += 16) if (hash(x * 0.37 + 5) > 0.82) { g.fillStyle = 'rgba(0,0,0,0.25)'; g.fillRect(x, 18, 6 + hash(x) * 8, 20 + hash(x + 1) * 60); }
    g.restore();
    R(g, 0, 0, W, 18, th.ceil); R(g, 0, 17, W, 2, th.trim);
    R(g, 0, WALLB - 8, W, 8, th.trim);
    R(g, 0, WALLB, W, H - WALLB, th.floor);
    g.save(); g.translate(-Math.round(cam), 0);
    for (x = x0; x < x1; x += 20) { g.fillStyle = th.fl; g.beginPath(); g.moveTo(x, WALLB); g.lineTo(x + 1, WALLB); g.lineTo(x + 1 + (x - cam - 160) * 0.35, H); g.lineTo(x + (x - cam - 160) * 0.35, H); g.fill(); }
    g.restore();
    A.roomDetail(g, room, cam, t, th);
  };
  var GRAIN = null;
  function grain() {
    var c = document.createElement('canvas'); c.width = c.height = 64; var cg = c.getContext('2d');
    for (var i = 0; i < 700; i++) { var v = hash(i * 1.7) > 0.5; cg.fillStyle = v ? 'rgba(255,255,255,0.045)' : 'rgba(0,0,0,0.12)'; cg.fillRect((hash(i) * 64) | 0, (hash(i + 0.3) * 64) | 0, 1 + (hash(i * 9) > 0.8), 1); }
    for (i = 0; i < 6; i++) { cg.fillStyle = 'rgba(0,0,0,0.06)'; cg.fillRect((hash(i * 4) * 64) | 0, 0, 1, 64); }
    return c;
  }
  A.roomDetail = function (g, room, cam, t, th) {
    if (!GRAIN) GRAIN = g.createPattern(grain(), 'repeat');
    var c = Math.round(cam);
    // wall grain (world-anchored)
    g.save(); g.translate(-c, 0); g.fillStyle = GRAIN; g.fillRect(c, 18, W, WALLB - 18); g.restore();
    g.save(); g.translate(-c, 0);
    var x0 = Math.floor(cam / 48) * 48 - 48;
    for (var x = x0; x < cam + W + 48; x += 48) {
      var h1 = hash(x * 0.13 + 2);
      if (h1 > 0.7) { g.strokeStyle = 'rgba(0,0,0,0.45)'; g.beginPath(); var cx = x + h1 * 30, cy = 20; g.moveTo(cx, cy); for (var k = 0; k < 5; k++) { cx += hash(x + k) * 6 - 3; cy += 4 + hash(k * 7 + x) * 5; g.lineTo(cx, cy); } g.stroke(); }
      if (h1 < 0.12) { R(g, x + 20, 120, 4, 6, shade(th.wall, 0.25)); R(g, x + 21, 122, 1, 2, '#111'); R(g, x + 22, 122, 1, 2, '#111'); }
      if (h1 > 0.4 && h1 < 0.5 && th.pat === 'stripes') { R(g, x + 10, 40, 10, 14, shade(th.wall, -0.25)); R(g, x + 11, 54, 6, 3, shade(th.wall, -0.25)); R(g, x + 10, 40, 10, 1, shade(th.pc, 0.2)); }
    }
    g.restore();
    // crown molding + baseboard highlights
    R(g, 0, 19, W, 1, 'rgba(255,240,220,0.06)'); R(g, 0, 20, W, 2, 'rgba(0,0,0,0.25)');
    R(g, 0, WALLB - 8, W, 1, 'rgba(255,240,220,0.07)'); R(g, 0, WALLB - 1, W, 1, shade(th.trim, -0.4));
    // ambient occlusion top / bottom of wall
    var ao = g.createLinearGradient(0, 18, 0, 60); ao.addColorStop(0, 'rgba(0,0,0,0.5)'); ao.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = ao; g.fillRect(0, 18, W, 42);
    ao = g.createLinearGradient(0, 100, 0, WALLB - 8); ao.addColorStop(0, 'rgba(0,0,0,0)'); ao.addColorStop(1, 'rgba(0,0,0,0.35)'); g.fillStyle = ao; g.fillRect(0, 100, W, WALLB - 108);
    // floorboards: depth rows + staggered seams + sheen
    var rows = [WALLB + 4, WALLB + 9, WALLB + 15, WALLB + 23, WALLB + 32];
    rows.forEach(function (ry, i) {
      R(g, 0, ry, W, 1, shade(th.floor, -0.35));
      var seg = 26 + i * 10, off = (c * (1 + i * 0.12)) % seg;
      for (var sx = -off + (i % 2) * seg / 2; sx < W; sx += seg) R(g, sx, ry - (i ? (rows[i] - rows[i - 1]) : 4) + 1, 1, (i ? rows[i] - rows[i - 1] : 4) - 1, shade(th.floor, -0.3));
    });
    var fg = g.createLinearGradient(0, WALLB, 0, H); fg.addColorStop(0, 'rgba(0,0,0,0.45)'); fg.addColorStop(0.35, 'rgba(0,0,0,0)'); fg.addColorStop(1, 'rgba(255,255,255,0.03)'); g.fillStyle = fg; g.fillRect(0, WALLB, W, H - WALLB);
    R(g, 0, WALLB, W, 1, 'rgba(0,0,0,0.6)');
  };

  // ---------------- characters ----------------
  // color helpers (cached)
  var SC = {};
  function shade(hex, k) {
    var key = hex + k; if (SC[key]) return SC[key];
    var n = parseInt(hex.slice(1), 16), r = n >> 16, gg = (n >> 8) & 255, b = n & 255;
    function f(v) { return Math.max(0, Math.min(255, Math.round(k > 0 ? v + (255 - v) * k : v * (1 + k)))); }
    return (SC[key] = 'rgb(' + f(r) + ',' + f(gg) + ',' + f(b) + ')');
  }
  A.shade = shade;
  function shadow(g, x, y, rx) { g.fillStyle = 'rgba(0,0,0,0.45)'; g.beginPath(); g.ellipse(x, y - 0.5, rx, 1.6, 0, 0, 6.2832); g.fill(); g.fillStyle = 'rgba(0,0,0,0.25)'; g.beginPath(); g.ellipse(x, y - 0.5, rx + 3, 2.4, 0, 0, 6.2832); g.fill(); }
  A.shadow = shadow;
  A.person = function (g, x, y, o, t) {
    o = o || {}; var d = o.dir || 1, f = o.frame || 0;
    var coat = o.coat || '#544636', cD = o.coat2 || shade(coat, -0.3), cL = shade(coat, 0.22), cDD = shade(coat, -0.55);
    var pants = o.pants || '#1e1c1c', skin = o.skin || '#c49c84', sD = shade(skin, -0.28), sL = shade(skin, 0.2), hair = o.white ? '#bdb8b0' : (o.hair || '#1b1410');
    x = Math.round(x); y = Math.round(y);
    if (o.lying) {
      shadow(g, x, y + 1, 16);
      R(g, x - 13, y - 5, 20, 5, coat); R(g, x - 13, y - 5, 20, 1, cL); R(g, x - 13, y - 1, 20, 1, cD);
      R(g, x + 7, y - 5, 6, 5, skin); R(g, x + 7, y - 5, 6, 1, sL); R(g, x + 10, y - 6, 4, 2, hair); R(g, x + 9, y - 3, 1, 1, '#2a1a1a');
      R(g, x - 18, y - 4, 5, 3, pants); R(g, x - 20, y - 4, 2, 4, '#0c0a0a'); R(g, x - 4, y - 6, 5, 2, cD);
      return;
    }
    var mv = o.moving, st = mv ? [0, 2, 0, -2][f % 4] : 0, bob = mv && (f % 2) ? 1 : 0, yy = y - bob;
    var F = function (dx, w) { return d > 0 ? x + dx : x - dx - (w || 1); }; // mirror helper: dx measured toward facing side
    shadow(g, x, y, 6);
    // legs (back leg darker)
    R(g, F(-2, 2) - st * d, y - 10, 2, 9, shade(pants, -0.3));
    R(g, F(0, 2) + st * d, y - 10, 2, 9, pants);
    R(g, F(-3, 3) - st * d, y - 2, 3, 2, '#070606'); R(g, F(0, 4) + st * d, y - 2, 4, 2, '#0c0a0a'); R(g, F(2, 1) + st * d, y - 2, 1, 1, '#2a2622');
    // back arm
    var as = mv ? -st : 0;
    R(g, F(-5, 2) + as * d * 0.5, yy - 21, 2, 9, cDD); R(g, F(-5, 2) + as * d * 0.5, yy - 12, 2, 2, sD);
    // coat body: rows widen toward hem
    for (var r = 0; r < 15; r++) {
      var w = r < 2 ? 9 : (r > 9 && o.long !== false ? 10 : 9), x0 = x - 4 - (w > 9 ? 1 : 0);
      R(g, x0, yy - 23 + r, w, 1, coat);
      R(g, d > 0 ? x0 : x0 + w - 2, yy - 23 + r, 2, 1, cD);           // back shadow
      R(g, d > 0 ? x0 + w - 1 : x0, yy - 23 + r, 1, 1, cL);           // rim light front
    }
    if (o.long !== false) { R(g, x - 5, yy - 9, 10, 2, coat); R(g, x - 5, yy - 8, 10, 1, cD); R(g, F(1, 1), yy - 12, 1, 4, cDD); }
    R(g, x - 4, yy - 15, 9, 1, cDD);                                    // belt
    R(g, F(2, 1), yy - 15, 1, 1, '#8a7a4a');                                // buckle
    R(g, F(0, 1), yy - 22, 1, 7, cDD); R(g, F(1, 1), yy - 21, 1, 3, cD);       // lapel
    if (o.tie) { R(g, F(1, 1), yy - 22, 1, 6, o.tie); }
    else R(g, F(1, 2), yy - 22, 2, 2, o.long === false ? '#d8d0c0' : sD);   // collar / shirt
    if (o.long !== false) { R(g, F(-4, 3), yy - 25, 3, 3, coat); R(g, F(-4, 1), yy - 25, 1, 3, cL); } // raised collar
    // head
    R(g, x - 3, yy - 30, 7, 7, skin); R(g, F(3, 1), yy - 29, 1, 5, sL); R(g, F(-3, 1), yy - 29, 1, 6, sD);
    R(g, F(-1, 4), yy - 24, 4, 1, sD);                                       // jaw shadow
    R(g, F(4, 1), yy - 27, 1, 1, skin);                                      // nose
    R(g, F(2, 1), yy - 28, 1, 1, '#140c0c'); R(g, F(1, 2), yy - 29, 2, 1, shade(hair, -0.2)); // eye + brow
    R(g, F(-1, 1), yy - 27, 1, 2, sD);                                       // ear
    if (o.glasses) { R(g, F(1, 3), yy - 28, 3, 1, 'rgba(180,200,210,0.9)'); R(g, F(-1, 2), yy - 28, 2, 1, '#555'); }
    R(g, x - 3, yy - 31, 7, 2, hair); R(g, F(-3, 1), yy - 30, 1, 3, hair);
    if (o.female) { R(g, F(-4, 2), yy - 30, 2, 8, hair); R(g, F(-5, 1), yy - 27, 1, 6, hair); R(g, x - 3, yy - 31, 7, 1, shade(hair, 0.15)); }
    if (o.white) { R(g, x - 3, yy - 31, 7, 1, '#d8d4cc'); }
    if (o.hat) {
      R(g, x - 5, yy - 32, 11, 1, '#141110'); R(g, F(4, 2), yy - 32, 2, 1, '#141110');
      R(g, x - 3, yy - 36, 7, 4, '#221e1c'); R(g, x - 2, yy - 37, 5, 1, '#221e1c'); R(g, F(-3, 1), yy - 36, 1, 4, '#161312');
      R(g, x - 3, yy - 33, 7, 1, '#4a2a22'); R(g, F(2, 1), yy - 36, 1, 2, '#3a3430');
    }
    // front arm
    if (o.light || o.gun) {
      R(g, F(1, 2), yy - 21, 2, 3, coat); R(g, F(3, 4), yy - 20, 4, 2, coat); R(g, F(3, 4), yy - 20, 4, 1, cL); R(g, F(7, 2), yy - 20, 2, 2, skin);
      if (o.light) { R(g, F(8, 3), yy - 21, 3, 3, '#2a2a2a'); R(g, F(8, 3), yy - 21, 3, 1, '#4a4a4a'); R(g, F(11, 1), yy - 21, 1, 3, '#fff6c8'); }
      else { R(g, F(8, 4), yy - 21, 4, 2, '#1a1a1a'); R(g, F(9, 1), yy - 19, 1, 2, '#1a1a1a'); }
    } else {
      var fa = mv ? st : 0;
      R(g, F(1, 2) + fa * d * 0.5, yy - 21, 2, 9, coat); R(g, F(2, 1) + fa * d * 0.5, yy - 21, 1, 9, cL); R(g, F(1, 2) + fa * d * 0.5, yy - 12, 2, 2, skin);
    }
  };
  A.ELIAS = { coat: '#5a4a38', coat2: '#433729', hat: true, skin: '#c49c84' };
  A.REYES = { coat: '#2c3448', coat2: '#212739', female: true, hair: '#140d0a', skin: '#a77a5c' };
  A.HALLOWAY = { coat: '#4a4a4c', coat2: '#38383a', white: true, glasses: true, tie: '#5a1c1c', skin: '#cfae98', long: false };
  A.CAPTAIN = { coat: '#2b2b2e', coat2: '#1f1f22', hair: '#3a3a3a', tie: '#203050', skin: '#b08a74', long: false };
  A.AMES = { coat: '#c8c8c0', coat2: '#a0a098', hair: '#5a4030', glasses: true, skin: '#d4b098' };
  A.LOU = { coat: '#5a3a2a', coat2: '#442c20', hair: '#6a5030', skin: '#c8a088', long: false, tie: '#a08020' };
  A.COP = { coat: '#1a2238', coat2: '#121828', hat: true, skin: '#b8907a', long: false };
  A.CLARA = { coat: '#7a2020', coat2: '#5a1616', female: true, hair: '#3a2414', skin: '#e0c0a8', long: false, small: true };
  A.child = function (g, x, y, o, t) {
    o = o || {}; x = Math.round(x); y = Math.round(y);
    R(g, x - 2, y - 7, 1, 6, '#2a2020'); R(g, x + 1, y - 7, 1, 6, '#2a2020');
    R(g, x - 3, y - 15, 6, 9, o.coat || '#7a2020'); R(g, x - 2, y - 20, 5, 5, o.skin || '#e0c0a8'); R(g, x - 3, y - 21, 6, 2, o.hair || '#3a2414'); R(g, x - 4, y - 20, 2, 6, o.hair || '#3a2414');
    R(g, x + 2, y - 21, 3, 2, '#c01818');
    if (o.drip) for (var i = 0; i < 3; i++) R(g, x - 3 + i * 3, y - 6 + ((t * 20 + i * 7) % 6), 1, 1, '#4a6a8a');
  };

  A.killer = function (g, x, y, t, o) {
    o = o || {}; x = Math.round(x); y = Math.round(y); var d = o.dir || 1;
    var j = o.jitter ? (Math.random() < 0.25 ? (Math.random() * 4 - 2) | 0 : 0) : 0; x += j;
    var F = function (dx, w) { return d > 0 ? x + dx : x - dx - (w || 1); };
    var sw = o.moving ? Math.round(Math.sin(t * 8) * 2) : 0, flap = Math.sin(t * (o.moving ? 9 : 2)) * (o.moving ? 2 : 0.6);
    shadow(g, x, y, 8);
    R(g, x - 3 + sw, y - 13, 2, 12, '#040404'); R(g, x + 1 - sw, y - 13, 2, 12, '#060606'); R(g, x - 4 + sw, y - 2, 3, 2, '#000'); R(g, x + 1 - sw, y - 2, 4, 2, '#000');
    // long coat with flapping tails
    for (var r = 0; r < 26; r++) {
      var w = 10 + Math.floor(r / 6), x0 = x - Math.floor(w / 2) - (r > 16 ? Math.round(flap * (r - 16) / 10) * d : 0);
      R(g, x0, y - 36 + r, w, 1, '#070707'); R(g, d > 0 ? x0 + w - 1 : x0, y - 36 + r, 1, 1, '#1c1a1a');
    }
    R(g, F(-1, 1), y - 34, 1, 22, '#121010'); R(g, x - 5, y - 24, 11, 1, '#0f0d0d');
    // hunched shoulders and long arms
    R(g, x - 6, y - 37, 13, 3, '#080808'); R(g, F(-7, 3), y - 35, 3, 18, '#050505'); R(g, F(5, 3), y - 34, 3, 17, '#0a0a0a'); R(g, F(6, 1), y - 34, 1, 17, '#1a1818');
    R(g, F(5, 3), y - 17, 3, 3, '#5a4e46'); R(g, F(8, 1), y - 16, 1, 3, '#5a4e46');            // pale long fingers
    if (o.weapon) { R(g, F(7, 1), y - 26, 1, 12, '#9a9aa2'); R(g, F(7, 1), y - 27, 1, 1, '#d8d8e0'); R(g, F(6, 3), y - 15, 3, 1, '#3a2a1a'); }
    // hood + mask
    R(g, x - 4, y - 46, 9, 10, '#060606'); R(g, x - 3, y - 47, 7, 1, '#060606');
    R(g, F(-1, 5), y - 45, 5, 8, '#d8d2c2'); R(g, F(-1, 5), y - 45, 5, 1, '#efe9da'); R(g, F(-1, 5), y - 38, 5, 1, '#a8a292');
    R(g, F(0, 1), y - 43, 1, 2, '#000'); R(g, F(2, 1), y - 43, 1, 2, '#000'); R(g, F(1, 1), y - 40, 1, 1, '#8a8478');
    R(g, F(0, 3), y - 39, 3, 1, '#2a1a1a'); R(g, F(3, 1), y - 45, 1, 3, '#8a8070');               // stitched mouth, crack
    if (o.glow) { R(g, F(0, 1), y - 42, 1, 1, '#ff2020'); R(g, F(2, 1), y - 42, 1, 1, '#ff2020'); g.fillStyle = 'rgba(255,30,30,0.15)'; g.fillRect(F(-1, 5), y - 44, 5, 4); }
  };

  // ---------------- props ----------------
  var P = {}, L = {};
  P.window = function (g, p, t) {
    var x = p.x, y = p.y || 34, w = p.w || 34, h = p.h || 46;
    R(g, x - 2, y - 2, w + 4, h + 4, '#0b0909');
    var lit = A.lightning > 0;
    R(g, x, y, w, h, lit ? '#8a90a8' : '#0c1220');
    if (!lit) { g.fillStyle = 'rgba(60,70,100,0.25)'; g.fillRect(x, y, w, h / 2); }
    if (p.city !== false && !lit) for (var i = 0; i < 4; i++) R(g, x + i * 9, y + h - 10 - hash(i + x) * 14, 7, 30, '#070a12');
    g.save(); g.beginPath(); g.rect(x, y, w, h); g.clip();
    g.fillStyle = 'rgba(160,170,200,0.35)';
    for (i = 0; i < 10; i++) { var rx = x + hash(i + x) * w, ry = y + ((hash(i * 3) * h + t * 90) % h); g.fillRect(rx | 0, ry | 0, 1, 3); }
    g.restore();
    R(g, x + w / 2 - 1, y, 2, h, '#0b0909'); R(g, x, y + h / 2 - 1, w, 2, '#0b0909');
    R(g, x - 3, y + h + 2, w + 6, 3, '#1a1414');
    if (p.curtain) { R(g, x - 4, y - 4, 6, h + 8, '#3a1a1c'); R(g, x + w - 2, y - 4, 6, h + 8, '#3a1a1c'); }
  };
  L.window = function (p) { return { x: p.x + (p.w || 34) / 2, y: (p.y || 34) + 20, r: 38, a: 0.35 + (A.lightning > 0 ? 0.6 : 0), c: 'cool', shaft: 'window', w: p.w || 34, h: p.h || 46, top: p.y || 34 }; };
  P.door = function (g, p) {
    var x = p.x, c = p.color || '#2a1c14';
    R(g, x - 2, 92, 26, 48, '#0d0a09'); R(g, x, 94, 22, 46, p.open ? '#000' : c);
    if (!p.open) { R(g, x + 2, 97, 18, 16, 'rgba(0,0,0,0.25)'); R(g, x + 2, 117, 18, 20, 'rgba(0,0,0,0.25)'); R(g, x + 17, 118, 2, 2, '#9a8a50'); }
    if (p.exitSign) R(g, x + 5, 85, 12, 5, '#3a0c0c');
    if (p.metal) { R(g, x, 94, 22, 46, '#2c3034'); R(g, x + 2, 100, 18, 1, '#3c4246'); R(g, x + 2, 130, 18, 1, '#3c4246'); R(g, x + 17, 118, 3, 3, '#5a5a5a'); }
  };
  P.arch = function (g, p) { R(g, p.x - 2, 90, 28, 50, '#0d0a09'); R(g, p.x, 92, 24, 48, '#020202'); };
  P.stairs = function (g, p) {
    var up = p.down ? -1 : 1;
    for (var i = 0; i < 8; i++) R(g, p.x + i * 4, p.down ? 100 + i * 5 : 135 - i * 5, 8, 5, '#1c1612');
    R(g, p.x, 90, 1, 50, '#0a0808');
  };
  P.desk = function (g, p) {
    var x = p.x; R(g, x, 122, 44, 4, '#3a2a1c'); R(g, x + 1, 126, 3, 18, '#2a1e14'); R(g, x + 40, 126, 3, 18, '#2a1e14'); R(g, x + 26, 126, 15, 16, '#30241a'); R(g, x + 28, 130, 11, 1, '#1a120c');
    if (p.papers !== false) { R(g, x + 5, 120, 10, 2, '#a8a090'); R(g, x + 7, 119, 9, 1, '#c0b8a8'); }
    if (p.phone) { R(g, x + 30, 118, 8, 4, '#141414'); R(g, x + 31, 117, 6, 1, '#222'); }
    if (p.typewriter) { R(g, x + 16, 115, 14, 7, '#1c1e1c'); R(g, x + 18, 112, 10, 3, '#ccc6b8'); }
  };
  P.chair = function (g, p) { R(g, p.x, 130, 10, 2, '#2a1e14'); R(g, p.x + 8, 114, 2, 30, '#2a1e14'); R(g, p.x, 132, 2, 12, '#2a1e14'); };
  P.bed = function (g, p) { R(g, p.x, 126, 52, 10, '#4a3e3a'); R(g, p.x, 124, 52, 3, '#6a6058'); R(g, p.x + 40, 121, 10, 5, '#8a8278'); R(g, p.x - 2, 112, 3, 32, '#2a1c14'); R(g, p.x + 51, 120, 3, 24, '#2a1c14'); R(g, p.x, 136, 52, 2, '#1a1210'); };
  P.hbed = function (g, p) { R(g, p.x, 126, 46, 6, '#8a8a84'); R(g, p.x, 132, 46, 2, '#4a4a4a'); R(g, p.x + 2, 134, 2, 10, '#4a4a4a'); R(g, p.x + 42, 134, 2, 10, '#4a4a4a'); R(g, p.x - 1, 114, 2, 20, '#5a5a5a'); if (p.stain) R(g, p.x + 14, 126, 12, 3, '#3a0e0e'); if (p.strap) { R(g, p.x + 10, 125, 2, 8, '#2a2016'); R(g, p.x + 30, 125, 2, 8, '#2a2016'); } };
  P.tv = function (g, p, t) {
    var x = p.x; R(g, x + 2, 132, 18, 12, '#1a1410'); R(g, x, 114, 22, 18, '#202020'); R(g, x + 2, 116, 15, 13, p.on ? '#555' : '#0e1210');
    if (p.on) { staticNoise(g, 0.9, x + 2, 116, 15, 13); if (p.eye && Math.sin(t * 1.3) > 0.6) { R(g, x + 6, 121, 7, 3, '#ddd'); R(g, x + 9, 121, 2, 3, '#100'); } }
    R(g, x + 18, 118, 2, 2, '#5a3a20'); R(g, x + 18, 122, 2, 2, '#5a3a20'); R(g, x + 6, 110, 1, 4, '#333'); R(g, x + 14, 108, 1, 6, '#333');
    if (p.vcr) { R(g, x + 3, 135, 16, 4, '#141414'); R(g, x + 16, 136, 1, 1, Math.sin(t * 4) > 0 ? '#f22' : '#400'); }
  };
  L.tv = function (p) { return p.on ? { x: p.x + 10, y: 122, r: 34, a: 0.6, c: 'cool', flick: true } : null; };
  P.lamp = function (g, p) { R(g, p.x + 4, 106, 2, 38, '#2a2620'); R(g, p.x + 1, 143, 8, 2, '#2a2620'); g.fillStyle = p.off ? '#3a3020' : '#c9a660'; g.beginPath(); g.moveTo(p.x + 1, 106); g.lineTo(p.x + 9, 106); g.lineTo(p.x + 7, 98); g.lineTo(p.x + 3, 98); g.fill(); };
  L.lamp = function (p) { return p.off ? null : { x: p.x + 5, y: 104, r: 48, a: 0.9, c: 'warm', shaft: 'down' }; };
  P.bulb = function (g, p, t) {
    var sw = Math.sin(t * 1.2 + p.x) * (p.swing || 1.5), y = p.y || 54; g.strokeStyle = '#111'; g.beginPath(); g.moveTo(p.x, 18); g.lineTo(p.x + sw, y); g.stroke();
    R(g, p.x + sw - 1, y, 3, 2, '#333'); R(g, p.x + sw - 1, y + 2, 3, 3, p.off ? '#444' : '#ffe9a8');
  };
  L.bulb = function (p, t) { return p.off ? null : { x: p.x + Math.sin(t * 1.2 + p.x) * (p.swing || 1.5), y: (p.y || 54) + 4, r: p.r || 64, a: 1, c: p.red ? 'red' : 'warm', flick: p.flick, shaft: 'down' }; };
  P.flamp = function (g, p) { R(g, p.x - 8, 18, 16, 3, '#2a2a2a'); R(g, p.x - 7, 21, 14, 1, p.off ? '#333' : '#d8e8e0'); };
  L.flamp = function (p) { return p.off ? null : { x: p.x, y: 30, r: p.r || 70, a: 0.9, c: p.green ? 'green' : 'cool', flick: p.flick, shaft: 'down' }; };
  P.shelf = function (g, p) {
    var x = p.x; R(g, x, 92, 30, 52, '#2a1e14');
    for (var s = 0; s < 4; s++) { R(g, x + 2, 96 + s * 12, 26, 10, '#140e0a'); for (var b = 0; b < 8; b++) { var h = 6 + hash(x + s * 9 + b) * 4; R(g, x + 3 + b * 3, 106 + s * 12 - h, 2, h, ['#4a2020', '#203a2a', '#3a3420', '#2a2a3a', '#5a4a3a'][(hash(b + s + x) * 5) | 0]); } }
  };
  P.tapeshelf = function (g, p) {
    var x = p.x, w = p.w || 34; R(g, x, 70, w, 74, '#1c1612');
    for (var s = 0; s < 7; s++) { R(g, x + 2, 73 + s * 10, w - 4, 8, '#0a0807'); for (var b = 0; b < (w - 4) / 3; b++) R(g, x + 3 + b * 3, 74 + s * 10, 2, 7, hash(x + s * 31 + b) > 0.93 ? '#8a1a1a' : (hash(b * 7 + s + x) > 0.5 ? '#2a2826' : '#3a3632')); }
  };
  P.cabinet = function (g, p) { R(g, p.x, 112, 16, 32, '#3a3e3c'); for (var i = 0; i < 3; i++) { R(g, p.x + 1, 114 + i * 10, 14, 9, '#444a48'); R(g, p.x + 6, 117 + i * 10, 4, 1, '#222'); } if (p.open) R(g, p.x - 4, 124, 20, 9, '#4a504e'); };
  P.sofa = function (g, p) { R(g, p.x, 124, 50, 14, '#3a2424'); R(g, p.x, 118, 50, 8, '#442a2a'); R(g, p.x - 3, 122, 5, 16, '#301c1c'); R(g, p.x + 48, 122, 5, 16, '#301c1c'); R(g, p.x + 2, 138, 2, 6, '#111'); R(g, p.x + 46, 138, 2, 6, '#111'); };
  P.fridge = function (g, p) { R(g, p.x, 102, 18, 42, '#8a8a80'); R(g, p.x, 116, 18, 1, '#5a5a54'); R(g, p.x + 14, 106, 1, 8, '#444'); R(g, p.x + 14, 120, 1, 10, '#444'); };
  P.sink = function (g, p) { R(g, p.x, 124, 20, 6, '#8a8a84'); R(g, p.x + 8, 130, 4, 14, '#6a6a64'); R(g, p.x + 9, 118, 2, 6, '#777'); R(g, p.x + 2, 96, 16, 18, '#1a2228'); R(g, p.x + 1, 95, 18, 1, '#555'); };
  P.tub = function (g, p) { R(g, p.x, 124, 44, 14, '#9a9890'); R(g, p.x + 2, 124, 40, 3, p.blood ? '#4a1010' : '#2a3a40'); R(g, p.x + 2, 138, 3, 4, '#777'); R(g, p.x + 39, 138, 3, 4, '#777'); if (p.radio) { R(g, p.x + 30, 120, 8, 6, '#3a2a1c'); g.strokeStyle = '#222'; g.beginPath(); g.moveTo(p.x + 38, 122); g.lineTo(p.x + 54, 136); g.stroke(); } };
  P.pool = function (g, p, t) {
    R(g, p.x, 143, p.w, 12, '#0c1e22');
    for (var i = 0; i < p.w / 6; i++) R(g, p.x + i * 6 + Math.sin(t * 2 + i) * 2, 145 + (i % 3) * 3, 3, 1, '#1c3a40');
    if (p.live && Math.random() < 0.3) { g.strokeStyle = '#cfe8ff'; g.beginPath(); var sx = p.x + Math.random() * p.w; g.moveTo(sx, 144); g.lineTo(sx + 3, 148); g.lineTo(sx - 2, 151); g.lineTo(sx + 2, 155); g.stroke(); }
  };
  L.pool = function (p) { return p.live ? { x: p.x + p.w / 2, y: 148, r: 40, a: Math.random() < 0.4 ? 0.8 : 0.2, c: 'cool' } : null; };
  P.body = function (g, p) {
    var x = p.x;
    if (p.blood !== false) E(g, x + 14, 152, 22, 4, '#3a0808');
    if (p.uncovered) { A.person(g, x + 14, 152, { lying: true, coat: p.coat || '#4a4040', skin: '#9a9a8a' }); return; }
    g.fillStyle = '#a8a49c'; g.beginPath(); g.moveTo(x, 152); g.quadraticCurveTo(x + 2, 145, x + 8, 146); g.quadraticCurveTo(x + 14, 143, x + 20, 146); g.quadraticCurveTo(x + 27, 144, x + 29, 152); g.fill();
    R(g, x + 6, 147, 4, 2, '#7a3030'); R(g, x + 16, 149, 6, 2, '#6a2020');
    if (p.hand) R(g, x + 26, 150, 4, 2, '#9a9a8a');
  };
  P.blood = function (g, p) { E(g, p.x, p.y || 152, p.w || 10, (p.w || 10) / 4, '#3a0808'); if (p.wall) { for (var i = 0; i < 6; i++) R(g, p.x - 8 + hash(p.x + i) * 16, 90 + hash(i * 3 + p.x) * 30, 2, 4 + hash(i) * 14, '#3a0a0a'); } };
  P.writing = function (g, p) { g.fillStyle = '#5a0c0c'; g.font = '8px monospace'; g.fillText(p.text || '', p.x, p.y || 80); };
  P.chalk = function (g, p) { g.strokeStyle = '#8a8a80'; g.beginPath(); g.ellipse(p.x + 26, 151, 4, 2, 0, 0, 6.28); g.moveTo(p.x + 22, 151); g.lineTo(p.x + 4, 150); g.lineTo(p.x, 153); g.moveTo(p.x + 14, 150); g.lineTo(p.x + 18, 155); g.moveTo(p.x + 14, 152); g.lineTo(p.x + 10, 146); g.stroke(); };
  P.ptape = function (g, p) { for (var i = 0; i < (p.w || 40); i += 6) R(g, p.x + i, 120 + Math.sin(i * 0.1) * 2, 4, 2, '#b8a020'); R(g, p.x - 1, 116, 2, 30, '#2a2a2a'); R(g, p.x + (p.w || 40), 116, 2, 30, '#2a2a2a'); };
  P.crate = function (g, p) { var s = p.s || 16; R(g, p.x, 144 - s, s, s, '#3a2c1c'); R(g, p.x, 144 - s, s, 1, '#4a3a26'); R(g, p.x + 1, 144 - s + 1, 1, s - 2, '#2a1e12'); g.strokeStyle = '#2a1e12'; g.beginPath(); g.moveTo(p.x, 144 - s); g.lineTo(p.x + s, 144); g.stroke(); };
  P.barrel = function (g, p) { R(g, p.x, 124, 14, 20, '#2a3020'); R(g, p.x, 128, 14, 1, '#1a1e14'); R(g, p.x, 138, 14, 1, '#1a1e14'); };
  P.pipes = function (g, p) { for (var i = 0; i < (p.n || 3); i++) { R(g, p.x + i * 7, 18, 4, 122, '#2a2e2c'); R(g, p.x + i * 7, 60 + i * 13, 6, 3, '#3a403c'); } if (p.drip) R(g, p.x + 2, 40 + (performance.now() / 8) % 100, 1, 2, '#5a7a8a'); };
  P.gear = function (g, p, t) {
    var cx = p.x, cy = p.y || 70, r = p.r || 26, a = t * (p.spd || 0.4) * (p.rev ? -1 : 1);
    g.fillStyle = '#2e2618'; for (var i = 0; i < 12; i++) { var an = a + i * 0.5236; g.save(); g.translate(cx, cy); g.rotate(an); g.fillRect(-3, -r - 4, 6, 6); g.restore(); }
    E(g, cx, cy, r, r, '#2e2618'); E(g, cx, cy, r - 6, r - 6, '#1c170f'); E(g, cx, cy, 4, 4, '#3e3424');
    for (i = 0; i < 4; i++) { g.save(); g.translate(cx, cy); g.rotate(a + i * 1.57); g.fillStyle = '#2e2618'; g.fillRect(-2, 0, 4, r - 6); g.restore(); }
    if (p.blood) { E(g, cx - r * 0.5, cy + r * 0.6, 5, 3, '#4a0a0a'); }
  };
  function hand(g, cx, cy, a, len, w, col) { var ca = Math.cos(a), sa = Math.sin(a); g.fillStyle = col; g.beginPath(); g.moveTo(cx - ca * len * 0.18, cy - sa * len * 0.18); g.lineTo(cx - sa * w, cy + ca * w); g.lineTo(cx + ca * len, cy + sa * len); g.lineTo(cx + sa * w, cy - ca * w); g.closePath(); g.fill(); }
  P.clockface = function (g, p, t) {
    var cx = p.x, cy = p.y || 66, r = p.r || 34, lit = A.lightning > 0;
    E(g, cx, cy, r + 4, r + 4, '#120e0a'); E(g, cx, cy, r + 2.5, r + 2.5, '#4a3e2c'); E(g, cx - 0.6, cy - 0.6, r + 1, r + 1, '#2a2218');
    var fg = g.createRadialGradient(cx - r * 0.3, cy - r * 0.3, 1, cx, cy, r); fg.addColorStop(0, lit ? '#f0ead0' : '#a8a088'); fg.addColorStop(0.75, lit ? '#c8c0a0' : '#7a7260'); fg.addColorStop(1, lit ? '#8a8268' : '#4a4436');
    g.fillStyle = fg; g.beginPath(); g.arc(cx, cy, r, 0, 6.2832); g.fill();
    g.strokeStyle = 'rgba(30,24,16,0.6)'; g.lineWidth = 0.8; g.beginPath(); g.arc(cx, cy, r * 0.82, 0, 6.2832); g.stroke();
    for (var i = 0; i < 60; i++) { var an = i * 0.10472, q = i % 15 === 0, h5 = i % 5 === 0, r0 = r * (q ? 0.62 : h5 ? 0.7 : 0.86), r1 = r * 0.95;
      g.strokeStyle = '#1a1610'; g.lineWidth = q ? 2 : h5 ? 1.3 : 0.6; g.beginPath(); g.moveTo(cx + Math.cos(an) * r0, cy + Math.sin(an) * r0); g.lineTo(cx + Math.cos(an) * r1, cy + Math.sin(an) * r1); g.stroke(); }
    g.strokeStyle = 'rgba(20,16,10,0.7)'; g.lineWidth = 0.7; g.beginPath(); g.moveTo(cx + r * 0.3, cy - r * 0.95); g.lineTo(cx + r * 0.22, cy - r * 0.6); g.lineTo(cx + r * 0.36, cy - r * 0.35); g.moveTo(cx + r * 0.22, cy - r * 0.6); g.lineTo(cx + r * 0.05, cy - r * 0.5); g.stroke();
    var a1 = -t * 0.3, a2 = -t * 3.6;
    hand(g, cx + 0.8, cy + 0.8, a1, r * 0.52, Math.max(1.2, r * 0.07), 'rgba(0,0,0,0.3)'); hand(g, cx + 0.8, cy + 0.8, a2, r * 0.8, Math.max(0.8, r * 0.045), 'rgba(0,0,0,0.3)');
    hand(g, cx, cy, a1, r * 0.52, Math.max(1.2, r * 0.07), '#100c08'); hand(g, cx, cy, a2, r * 0.8, Math.max(0.8, r * 0.045), '#100c08');
    E(g, cx, cy, Math.max(1.5, r * 0.07), Math.max(1.5, r * 0.07), '#3a2e1e');
    g.fillStyle = 'rgba(255,255,255,0.07)'; g.beginPath(); g.ellipse(cx - r * 0.3, cy - r * 0.4, r * 0.5, r * 0.25, -0.5, 0, 6.2832); g.fill();
  };
  L.clockface = function (p) { return { x: p.x, y: p.y || 66, r: 50, a: 0.4, c: 'cool' }; };
  P.console = function (g, p, t) {
    var x = p.x; R(g, x, 118, 50, 8, '#2a2a30'); R(g, x + 2, 126, 46, 18, '#1c1c22');
    for (var i = 0; i < 8; i++) { R(g, x + 3 + i * 6, 119, 2, 5, '#111'); R(g, x + 3 + i * 6, 120 + ((Math.sin(t * 3 + i) + 1) * 1.5) | 0, 2, 1, '#aaa'); }
    R(g, x + 6, 106, 12, 9, '#141414'); var v = (Math.sin(t * 7) + 1) * 4; R(g, x + 7, 107, 10, 7, '#3a3010'); g.strokeStyle = '#111'; g.beginPath(); g.moveTo(x + 12, 114); g.lineTo(x + 8 + v, 108); g.stroke();
    R(g, x + 28, 106, 12, 9, '#141414'); R(g, x + 29, 107, 10, 7, '#3a3010');
    R(g, x + 44, 120, 2, 2, Math.sin(t * 5) > 0 ? '#f33' : '#400');
  };
  L.console = function (p) { return { x: p.x + 20, y: 110, r: 30, a: 0.5, c: 'warm' }; };
  P.mic = function (g, p) { R(g, p.x, 108, 1, 12, '#333'); R(g, p.x - 2, 103, 5, 6, '#222'); R(g, p.x - 1, 104, 3, 4, '#444'); };
  P.onair = function (g, p, t) { R(g, p.x, 70, 24, 9, '#1a0a0a'); R(g, p.x + 1, 71, 22, 7, p.on ? (Math.sin(t * 2) > -0.6 ? '#c01818' : '#600') : '#300a0a'); g.fillStyle = '#ffd0d0'; g.font = '6px monospace'; if (p.on) g.fillText('ON AIR', p.x + 2, 77); };
  L.onair = function (p) { return p.on ? { x: p.x + 12, y: 74, r: 30, a: 0.6, c: 'red' } : null; };
  P.hook = function (g, p, t) {
    var sw = Math.sin(t * 0.8 + p.x) * 2; R(g, p.x - 20, 24, 50, 2, '#333');
    g.strokeStyle = '#555'; g.beginPath(); g.moveTo(p.x, 26); g.lineTo(p.x + sw, 50); g.stroke();
    g.fillStyle = p.human ? '#5a4848' : '#5a2222'; g.beginPath(); g.ellipse(p.x + sw, 72, 6, 20, sw * 0.02, 0, 6.28); g.fill();
    R(g, p.x + sw - 3, 66, 6, 2, p.human ? '#3a2a2a' : '#7a3a3a'); if (p.frost) { R(g, p.x + sw - 5, 60, 3, 2, '#c8d8e0'); R(g, p.x + sw + 2, 80, 3, 2, '#c8d8e0'); }
  };
  P.icicles = function (g, p) { for (var i = 0; i < (p.w || 80); i += 5) R(g, p.x + i, 19, 1, 2 + hash(i + p.x) * 7, '#9ab0c0'); };
  P.cabin = function (g, p) { R(g, p.x, 96, 60, 46, '#1c1612'); g.fillStyle = '#140f0c'; g.beginPath(); g.moveTo(p.x - 6, 98); g.lineTo(p.x + 30, 74); g.lineTo(p.x + 66, 98); g.fill(); for (var i = 0; i < 6; i++) R(g, p.x, 100 + i * 7, 60, 1, '#120e0b'); R(g, p.x + 8, 108, 12, 10, p.lit ? '#5a4a20' : '#08080a'); if (p.sign) R(g, p.x + 30, 86, 20, 6, '#3a2a1a'); };
  L.cabin = function (p) { return p.lit ? { x: p.x + 14, y: 112, r: 26, a: 0.6, c: 'warm' } : null; };
  P.dock = function (g, p, t) {
    var x = p.x, w = p.w || 80, y = p.y || 140, deep = y + 40;
    if (p.water) { R(g, x - 6, y + 3, w + 12, H - y - 3, '#0a1118'); for (var k = 0; k < w / 6; k++) R(g, x + hash(k) * w + Math.sin((t || 0) + k) * 3, y + 6 + hash(k + 9) * (H - y - 8), 3 + hash(k) * 6, 1, '#1a2836'); }
    for (var i = 4; i < w; i += 22) { R(g, x + i, y + 2, 3, deep - y, '#140f0a'); R(g, x + i, y + 2, 1, deep - y, '#241a12'); }
    R(g, x, y - 1, w, 4, '#3a2c1e'); R(g, x, y - 1, w, 1, '#5a4630'); R(g, x, y + 3, w, 1, '#120c08');
    for (i = 0; i < w; i += 9) R(g, x + i, y - 1, 1, 4, '#2a2016');
    R(g, x + w - 3, y - 12, 3, 12, '#2a2016'); R(g, x + w - 3, y - 12, 1, 12, '#4a3a28');
  };
  P.water = function (g, p, t) { R(g, p.x, 141, p.w || 200, 39, '#0a1218'); for (var i = 0; i < (p.w || 200) / 8; i++) R(g, p.x + i * 8 + Math.sin(t + i) * 3, 146 + (i % 5) * 6, 5, 1, '#16222c'); };
  P.boat = function (g, p) {
    var x = p.x, y = p.y || 140;
    g.fillStyle = '#1e140e'; g.beginPath(); g.moveTo(x - 2, y - 7); g.lineTo(x + 44, y - 7); g.quadraticCurveTo(x + 40, y + 3, x + 32, y + 3); g.lineTo(x + 8, y + 3); g.quadraticCurveTo(x + 1, y + 2, x - 2, y - 7); g.fill();
    R(g, x - 2, y - 8, 46, 2, '#4a3624'); R(g, x + 2, y - 4, 38, 1, '#2e2016'); R(g, x + 6, y - 1, 30, 1, '#2a1c12');
    R(g, x + 18, y - 10, 10, 2, '#3a2a1c'); R(g, x + 10, y - 16, 1, 14, '#5a4a38'); R(g, x + 9, y - 3, 3, 4, '#4a3a28');
  };
  P.ribbon = function (g, p, t) { R(g, p.x, 149, 5, 2, '#b01010'); R(g, p.x + 1, 151, 1, 3, '#b01010'); R(g, p.x + 3, 151, 1, 2, '#b01010'); if (Math.sin(t * 3) > 0.7) R(g, p.x + 2, 148, 1, 1, '#ff8080'); };
  P.tree = function (g, p) { R(g, p.x + 5, 70, 5, 74, '#0c0c0a'); for (var k = 0; k < 7; k++) R(g, p.x + 7 - (4 + k * 4), 40 + k * 10, 8 + k * 8, 10, '#0a100c'); };
  P.carousel = function (g, p, t) {
    var x = p.x, w = 100, s = (p.spd || 0) * t;
    g.fillStyle = '#2a1220'; g.beginPath(); g.moveTo(x - 6, 74); g.lineTo(x + w / 2, 52); g.lineTo(x + w + 6, 74); g.fill();
    for (var i = 0; i < 12; i++) R(g, x - 6 + i * 9.5, 74, 5, 4, i % 2 ? '#6a1a2a' : '#c0a050');
    R(g, x, 130, w, 8, '#2a1a1a'); R(g, x + w / 2 - 3, 74, 6, 56, '#5a4a30');
    for (i = 0; i < 6; i++) {
      var ph = (i / 6 + s * 0.12) % 1, px = x + 8 + ph * (w - 16), bob = Math.sin(t * 3 * (p.spd ? 1 : 0) + i) * 4;
      R(g, px, 78, 1, 52, '#9a8a50'); R(g, px - 6, 104 + bob, 12, 6, i === 2 && p.victim ? '#3a2a2a' : '#b8b0a0'); R(g, px + 4, 100 + bob, 3, 6, '#b8b0a0'); R(g, px - 5, 110 + bob, 1, 5, '#b8b0a0'); R(g, px + 4, 110 + bob, 1, 5, '#b8b0a0');
      if (i === 2 && p.victim) { R(g, px - 2, 94 + bob, 4, 10, '#5a2a3a'); R(g, px - 2, 90 + bob, 4, 4, '#a09080'); }
    }
  };
  L.carousel = function (p, t) { return { x: p.x + 50, y: 74, r: 70, a: p.spd ? 0.7 + Math.sin(t * 9) * 0.2 : 0.3, c: 'warm' }; };
  P.mirror = function (g, p, t) {
    var x = p.x; R(g, x - 2, 90, 24, 54, '#3a3020'); R(g, x, 92, 20, 50, '#141822');
    g.save(); g.beginPath(); g.rect(x, 92, 20, 50); g.clip();
    var pl = A.player;
    if (p.wrong) { A.person(g, x + 10, 150, Object.assign({}, A.ELIAS, { dir: -1 }), t); R(g, x + 7, 124, 1, 1, '#f00'); R(g, x + 11, 124, 1, 1, '#f00'); }
    else if (pl && Math.abs(pl.x - (x + 10)) < 40) A.person(g, x + 10 + (x + 10 - pl.x) * 0.3, 150, Object.assign({}, A.ELIAS, { dir: -pl.dir, frame: pl.frame, moving: pl.moving }), t);
    g.fillStyle = 'rgba(150,170,200,0.12)'; g.fillRect(x, 92, 20, 50); R(g, x + 3, 94, 2, 30, 'rgba(255,255,255,0.08)');
    if (p.crack) { g.strokeStyle = 'rgba(200,200,220,0.5)'; g.beginPath(); g.moveTo(x + 4, 96); g.lineTo(x + 12, 112); g.lineTo(x + 8, 124); g.moveTo(x + 12, 112); g.lineTo(x + 18, 118); g.stroke(); }
    g.restore();
  };
  P.wheelchair = function (g, p) { g.strokeStyle = '#4a4a4a'; g.beginPath(); g.arc(p.x + 6, 138, 6, 0, 6.28); g.stroke(); R(g, p.x, 126, 14, 2, '#3a3a3a'); R(g, p.x + 12, 112, 2, 16, '#3a3a3a'); };
  P.projector = function (g, p, t) { R(g, p.x, 112, 22, 14, '#222'); E(g, p.x + 5, 108, 6, 6, '#2a2a2a'); E(g, p.x + 16, 108, 6, 6, '#2a2a2a'); R(g, p.x + 22, 116, 5, 5, '#444'); R(g, p.x + 6, 126, 10, 18, '#1a1a1a'); };
  L.projector = function (p, t) { return p.on ? { x: p.x + 27, y: 118, r: 40, a: 0.7 + Math.random() * 0.2, c: 'warm' } : null; };
  P.screen = function (g, p, t) {
    R(g, p.x, 30, p.w || 120, 70, '#0e0c0c'); R(g, p.x + 2, 32, (p.w || 120) - 4, 66, p.on ? '#5a5650' : '#1a1818');
    if (p.on) { staticNoise(g, 0.35, p.x + 2, 32, (p.w || 120) - 4, 66); if (Math.sin(t * 0.7) > 0.3) { R(g, p.x + 20, 70, 80, 2, '#2a2620'); A.child(g, p.x + 60, 72, {}, t); R(g, p.x + 70, 52, 3, 20, '#1a1610'); } }
  };
  L.screen = function (p) { return p.on ? { x: p.x + (p.w || 120) / 2, y: 64, r: 80, a: 0.5, c: 'cool', flick: true } : null; };
  P.seats = function (g, p) { for (var i = 0; i < (p.n || 6); i++) { R(g, p.x + i * 14, 150, 12, 10, '#3a1416'); R(g, p.x + i * 14, 146, 12, 4, '#4a1a1c'); } };
  function tongue(g, cx, by, w, h, sw, c) { g.fillStyle = c; g.beginPath(); g.moveTo(cx - w / 2, by); g.quadraticCurveTo(cx - w / 2, by - h * 0.55, cx + sw, by - h); g.quadraticCurveTo(cx + w / 2, by - h * 0.55, cx + w / 2, by); g.closePath(); g.fill(); }
  P.fire = function (g, p, t) {
    var w = p.w || 30, hm = p.h || 30, by = p.base || 151, n = Math.max(3, Math.round(w / 7)), cw = w / n;
    var gr = g.createRadialGradient(p.x + w / 2, by - 4, 0, p.x + w / 2, by - 4, w * 0.6 + 14); gr.addColorStop(0, 'rgba(255,110,30,0.35)'); gr.addColorStop(1, 'rgba(255,60,10,0)');
    g.fillStyle = gr; g.fillRect(p.x - w * 0.1 - 14, by - w * 0.6 - 18, w * 1.2 + 28, w * 0.6 + 22);
    var LAY = [['#7a1606', 1, 1.25], ['#c83a0c', 0.82, 1.0], ['#ee8a1c', 0.58, 0.72], ['#ffd870', 0.32, 0.42]];
    for (var l = 0; l < LAY.length; l++) for (var i = 0; i < n; i++) {
      var ph = t * (5 + hash(i) * 4) + i * 1.9, cx = p.x + (i + 0.5) * cw + Math.sin(t * 4 + i * 2.1) * 1.2;
      var fh = hm * (0.5 + 0.5 * Math.abs(Math.sin(ph)) * (0.7 + hash(i + 3) * 0.3)) * LAY[l][1];
      tongue(g, cx, by, cw * LAY[l][2] * 1.3, fh, Math.sin(t * 7 + i * 1.3) * cw * 0.45, LAY[l][0]);
    }
    for (i = 0; i < 6 + w / 10; i++) { var et = (t * 0.7 + hash(i * 7)) % 1, ex = p.x + hash(i) * w + Math.sin(t * 3 + i) * 3, ey = by - hm * 0.6 - et * hm * 1.6; R(g, ex, ey, 1, 1, et < 0.5 ? '#ffc060' : '#c05020'); }
    R(g, p.x - 2, by - 1, w + 4, 2, '#1a0a06');
  };
  L.fire = function (p) { return { x: p.x + (p.w || 30) / 2, y: 132, r: 70 + Math.random() * 10, a: 1, c: 'fire' }; };
  P.smoke = function (g, p, t) { for (var i = 0; i < 12; i++) { g.fillStyle = 'rgba(30,26,24,0.35)'; g.beginPath(); g.arc(p.x + (hash(i) * (p.w || 100)) + Math.sin(t + i) * 8, 30 + hash(i + 3) * 40, 14 + hash(i + 5) * 10, 0, 6.28); g.fill(); } };
  P.tank = function (g, p, t) {
    var x = p.x, w = p.w || 60, lv = p.level === undefined ? 0.5 : p.level;
    R(g, x - 2, 40, w + 4, 104, '#2a3230'); R(g, x, 42, w, 100, '#0c1416');
    var wy = 142 - 100 * lv; R(g, x, wy, w, 142 - wy, '#16343a');
    for (var i = 0; i < w / 6; i++) R(g, x + i * 6, wy + Math.sin(t * 3 + i) * 1, 4, 1, '#2a5a64');
    for (i = 0; i < 6; i++) R(g, x + hash(i) * w, wy + ((t * 20 + i * 15) % (142 - wy)), 1, 1, '#4a8a94');
    if (p.person) { var py = Math.min(142, wy + 32); A.person(g, x + w / 2, py, Object.assign({}, A.REYES, { dir: -1 }), t); }
    R(g, x + 6, 42, 1, 100, 'rgba(255,255,255,0.06)'); for (i = 0; i < 4; i++) R(g, x - 2, 50 + i * 26, w + 4, 2, '#3a4442');
  };
  P.valve = function (g, p, t) { R(g, p.x + 4, 100, 3, 44, '#2a2e2c'); g.strokeStyle = p.c || '#8a2020'; g.lineWidth = 2; g.beginPath(); g.arc(p.x + 5, 100, 6, 0, 6.28); g.stroke(); g.lineWidth = 1; R(g, p.x - 1, 99, 12, 2, p.c || '#8a2020'); R(g, p.x + 4, 94, 2, 12, p.c || '#8a2020'); };
  P.monitors = function (g, p, t) {
    var cols = p.cols || 4, rows = p.rows || 3;
    for (var cx = 0; cx < cols; cx++) for (var cy = 0; cy < rows; cy++) {
      var x = p.x + cx * 20, y = 50 + cy * 18; R(g, x, y, 18, 16, '#1a1a1a'); R(g, x + 2, y + 2, 14, 11, '#3a3e3a');
      staticNoise(g, 0.7, x + 2, y + 2, 14, 11);
      var k = (cx + cy * cols + ((t * 0.5) | 0)) % 5;
      if (k === 0) { R(g, x + 6, y + 5, 6, 3, '#ddd'); R(g, x + 8, y + 5, 2, 3, '#100'); }
      if (k === 2) { R(g, x + 7, y + 3, 4, 2, '#0a0a0a'); R(g, x + 8, y + 5, 2, 2, '#1a1a1a'); R(g, x + 6, y + 7, 6, 6, '#0e0e0e'); }
    }
  };
  L.monitors = function (p) { return { x: p.x + (p.cols || 4) * 10, y: 70, r: 70, a: 0.7, c: 'cool', flick: true }; };
  P.car = function (g, p) {
    var x = p.x; R(g, x, 124, 70, 14, p.c || '#2a2a34'); R(g, x + 14, 112, 36, 12, p.c || '#2a2a34'); R(g, x + 17, 114, 14, 9, '#0a0e14'); R(g, x + 33, 114, 14, 9, '#0a0e14');
    E(g, x + 14, 139, 6, 6, '#0a0a0a'); E(g, x + 56, 139, 6, 6, '#0a0a0a'); E(g, x + 14, 139, 2, 2, '#444'); E(g, x + 56, 139, 2, 2, '#444');
    R(g, x + 68, 126, 3, 3, p.lights ? '#ffeab0' : '#555'); R(g, x - 1, 126, 2, 3, '#5a1010');
  };
  L.car = function (p) { return p.lights ? { x: p.x + 90, y: 128, r: 46, a: 0.8, c: 'warm' } : null; };
  P.streetlamp = function (g, p) { R(g, p.x, 50, 3, 94, '#1a1a1c'); R(g, p.x, 50, 14, 2, '#1a1a1c'); R(g, p.x + 10, 52, 6, 3, p.off ? '#333' : '#e8d8a0'); };
  L.streetlamp = function (p) { return p.off ? null : { x: p.x + 13, y: 56, r: 64, a: 0.9, c: 'sodium', flick: p.flick, shaft: 'down' }; };
  P.booth = function (g, p) { R(g, p.x, 90, 24, 54, '#3a1414'); R(g, p.x + 3, 96, 18, 40, '#10141a'); R(g, p.x + 8, 108, 6, 10, '#111'); R(g, p.x, 88, 24, 4, '#5a1c1c'); };
  L.booth = function (p) { return { x: p.x + 12, y: 100, r: 30, a: 0.6, c: 'cool' }; };
  P.fence = function (g, p) { for (var i = 0; i < (p.w || 80); i += 6) R(g, p.x + i, 112, 2, 32, '#1a1a1a'); R(g, p.x, 116, p.w || 80, 1, '#222'); R(g, p.x, 130, p.w || 80, 1, '#222'); };
  P.poster = function (g, p) { R(g, p.x, p.y || 60, 16, 22, p.c || '#6a5a40'); R(g, p.x + 3, (p.y || 60) + 3, 10, 8, '#2a2018'); R(g, p.x + 3, (p.y || 60) + 14, 10, 1, '#2a2018'); R(g, p.x + 3, (p.y || 60) + 17, 7, 1, '#2a2018'); };
  P.frame = function (g, p) { R(g, p.x, p.y || 56, 22, 18, '#3a2a14'); R(g, p.x + 2, (p.y || 56) + 2, 18, 14, p.c || '#2a3028'); if (p.face) { R(g, p.x + 8, (p.y || 56) + 4, 6, 7, '#8a7a6a'); R(g, p.x + 6, (p.y || 56) + 11, 10, 5, '#3a3030'); if (p.scratched) R(g, p.x + 7, (p.y || 56) + 6, 8, 2, '#111'); } };
  P.board = function (g, p) {
    R(g, p.x, 52, 50, 36, '#4a3420'); R(g, p.x + 2, 54, 46, 32, '#7a5a38');
    var pts = [[8, 60], [22, 58], [40, 62], [14, 76], [32, 78], [44, 80]];
    g.strokeStyle = '#a01818'; g.beginPath(); g.moveTo(p.x + 10, 62); pts.forEach(function (q) { g.lineTo(p.x + q[0] + 2, q[1] + 2); }); g.stroke();
    pts.forEach(function (q, i) { R(g, p.x + q[0], q[1], 6, 7, i % 2 ? '#c8c0b0' : '#9a9890'); R(g, p.x + q[0] + 2, q[1] - 1, 1, 1, '#c01010'); });
  };
  P.switchbox = function (g, p) { R(g, p.x, 96, 18, 26, '#3a3e3a'); R(g, p.x + 2, 98, 14, 22, '#2a2e2a'); for (var i = 0; i < 4; i++) R(g, p.x + 4, 100 + i * 5, 10, 3, p.off ? '#1a1a1a' : '#6a2020'); R(g, p.x + 8, 122, 2, 20, '#222'); };
  P.radio = function (g, p) { R(g, p.x, 116, 20, 12, '#4a3020'); R(g, p.x + 2, 118, 9, 8, '#2a1a10'); E(g, p.x + 15, 122, 3, 3, '#a08050'); R(g, p.x + 2, 128, 16, 16, '#2a1e14'); };
  P.table = function (g, p) { R(g, p.x, 126, p.w || 30, 3, '#3a2a1c'); R(g, p.x + 2, 129, 2, 15, '#2a1e14'); R(g, p.x + (p.w || 30) - 4, 129, 2, 15, '#2a1e14'); };
  P.candle = function (g, p, t) { R(g, p.x, p.y || 120, 2, 6, '#c8c0a0'); R(g, p.x, (p.y || 120) - 3 + Math.sin(t * 12), 2, 3, '#ffb040'); };
  L.candle = function (p) { return { x: p.x + 1, y: (p.y || 120) - 3, r: 26 + Math.random() * 3, a: 0.8, c: 'fire' }; };
  P.cassette = function (g, p, t) { R(g, p.x, 146, 9, 6, '#1a1a1a'); R(g, p.x + 1, 147, 7, 2, '#c8c0a8'); R(g, p.x + 2, 150, 2, 1, '#444'); R(g, p.x + 5, 150, 2, 1, '#444'); if (Math.sin(t * 4) > 0.5) R(g, p.x + 4, 144, 1, 1, '#fff'); };
  P.item = function (g, p, t) { if (Math.sin(t * 4) > 0.2) { R(g, p.x, (p.y || 146) - 2, 1, 1, '#fff'); R(g, p.x - 1, (p.y || 146) - 1, 3, 1, 'rgba(255,255,255,0.4)'); } R(g, p.x - 2, p.y || 146, 4, 3, p.c || '#b8a060'); };
  P.note = function (g, p) { R(g, p.x, p.y || 96, 8, 10, '#c8c0a8'); R(g, p.x + 1, (p.y || 96) + 2, 6, 1, '#555'); R(g, p.x + 1, (p.y || 96) + 4, 5, 1, '#555'); R(g, p.x + 1, (p.y || 96) + 6, 6, 1, '#555'); };
  P.keypad = function (g, p, t) { R(g, p.x, 106, 10, 14, '#2a2a2a'); for (var i = 0; i < 9; i++) R(g, p.x + 2 + (i % 3) * 2, 108 + ((i / 3) | 0) * 3, 1, 2, '#777'); R(g, p.x + 7, 107, 1, 1, Math.sin(t * 3) > 0 ? '#f22' : '#400'); };
  P.safe = function (g, p) { R(g, p.x, 116, 24, 28, '#2a2c2e'); R(g, p.x + 2, 118, 20, 24, '#33363a'); E(g, p.x + 12, 128, 5, 5, '#1a1a1a'); E(g, p.x + 12, 128, 2, 2, '#888'); R(g, p.x + 19, 126, 2, 6, '#555'); };
  P.hide = function (g, p) { R(g, p.x, 98, 22, 46, '#2a2018'); R(g, p.x + 1, 100, 20, 42, '#33281e'); R(g, p.x + 10, 100, 1, 42, '#1a120c'); R(g, p.x + 8, 120, 1, 3, '#888'); R(g, p.x + 12, 120, 1, 3, '#888'); for (var i = 0; i < 4; i++) R(g, p.x + 3, 104 + i * 3, 6, 1, '#1a120c'); };
  P.vent = function (g, p) { R(g, p.x, 30, 20, 10, '#1a1a1a'); for (var i = 0; i < 4; i++) R(g, p.x + 1, 31 + i * 2, 18, 1, '#333'); };
  P.cross = function (g, p) { R(g, p.x + 4, 50, 3, 26, '#2a2016'); R(g, p.x, 56, 11, 3, '#2a2016'); };
  P.press = function (g, p, t) { var y = 80 + Math.abs(Math.sin(t * (p.spd || 0))) * 40; R(g, p.x, 40, 4, 104, '#2a2a2a'); R(g, p.x + 36, 40, 4, 104, '#2a2a2a'); R(g, p.x, 36, 40, 6, '#3a3a3a'); R(g, p.x + 4, y, 32, 8, '#4a4a4a'); R(g, p.x + 18, 42, 4, y - 42, '#5a5a5a'); R(g, p.x + 4, 140, 32, 4, '#3a3a3a'); };
  P.clock = function (g, p, t) { R(g, p.x, 100, 14, 44, '#2a1a10'); E(g, p.x + 7, 108, 5, 5, '#c8c0a0'); R(g, p.x + 6, 104, 1, 4, '#111'); R(g, p.x + 6 + Math.sin(t * 3) * 3, 124, 2, 10, '#8a7030'); };
  P.dollhouse = function (g, p) { R(g, p.x, 122, 22, 16, '#5a3a2a'); g.fillStyle = '#4a2a20'; g.beginPath(); g.moveTo(p.x - 2, 123); g.lineTo(p.x + 11, 114); g.lineTo(p.x + 24, 123); g.fill(); R(g, p.x + 3, 126, 5, 5, '#1a1410'); R(g, p.x + 13, 126, 5, 5, '#3a3010'); R(g, p.x, 138, 22, 6, '#2a1e14'); };
  P.lightrect = function () {};
  L.lightrect = function (p) { return { x: p.x, y: p.y || 80, r: p.r || 60, a: p.a || 0.6, c: p.c || 'warm' }; };

  var SHW = { bench: 36, desk: 46, sofa: 56, bed: 58, cabinet: 18, shelf: 32, fridge: 20, barrel: 16, tv: 22, car: 76, hbed: 48, safe: 26, hide: 24, console: 52, dollhouse: 24, clock: 16, booth: 26, carousel: 104, projector: 24, lamp: 10, sink: 20, tub: 46, chair: 12, wheelchair: 14, cabin: 64, switchbox: 0 };
  A.propShadow = function (g, p) {
    var w = SHW[p.k]; if (p.k === 'crate') w = (p.s || 16) + 2; if (p.k === 'table' || p.k === 'tapeshelf' || p.k === 'tank') w = (p.w || 30) + 2;
    if (!w) return; var cx = p.x + w / 2 - 1;
    g.fillStyle = 'rgba(0,0,0,0.38)'; g.beginPath(); g.ellipse(cx, 145, w / 2 + 2, 2.5, 0, 0, 6.2832); g.fill();
    g.fillStyle = 'rgba(0,0,0,0.2)'; g.beginPath(); g.ellipse(cx, 146, w / 2 + 7, 4, 0, 0, 6.2832); g.fill();
  };

  // building fronts behind outdoor doors, so a door never stands alone in the street
  A.facade = function (g, o, style, t) {
    var cx = o.x + 11, w = o.fw || 96, x0 = Math.round(cx - w / 2), top = o.ftop || (style === 'tent' ? 60 : style === 'wood' ? 62 : 26), i, y;
    if (style === 'brick') {
      R(g, x0, top, w, WALLB - top, '#2a1915');
      for (y = top + 2; y < WALLB; y += 5) { R(g, x0, y, w, 1, '#1e120f'); for (i = x0 + ((y / 5) % 2) * 5; i < x0 + w; i += 10) R(g, i, y - 4, 1, 4, '#1e120f'); }
      R(g, x0 - 3, top - 5, w + 6, 6, '#160e0b'); R(g, x0 - 3, top - 5, w + 6, 1, '#3a2a22'); R(g, x0 - 2, top + 30, w + 4, 2, '#1a100d');
      [top + 8, top + 38].forEach(function (wy, r) {
        for (var k = 0; k < 4; k++) {
          var wx = x0 + 8 + k * ((w - 24) / 3); if (r === 1 && Math.abs(wx + 6 - cx) < 16) continue;
          var lit = hash(o.x * 3 + k + r * 7) > 0.55;
          R(g, wx - 1, wy - 1, 14, 20, '#120b09'); R(g, wx, wy, 12, 18, lit ? '#6a5424' : '#0b0f18'); if (lit) R(g, wx, wy, 12, 6, '#7a6430');
          R(g, wx + 5, wy, 2, 18, '#120b09'); R(g, wx, wy + 8, 12, 2, '#120b09'); R(g, wx - 2, wy + 18, 16, 2, '#3a2a22');
        }
      });
      g.fillStyle = '#1a0d0d'; g.beginPath(); g.moveTo(cx - 17, 86); g.lineTo(cx + 17, 86); g.lineTo(cx + 20, 92); g.lineTo(cx - 20, 92); g.fill();
      for (i = 0; i < 8; i++) R(g, cx - 18 + i * 5, 88, 2, 4, o.sign ? '#1e4a4a' : '#4a1616');
      R(g, cx - 16, 72, 32, 9, '#0c0c0c'); R(g, cx - 15, 73, 30, 7, o.sign || '#7a2020');
      if (Math.sin(t * 7 + o.x) > -0.85) { R(g, cx - 12, 75, 24, 3, shade(o.sign || '#7a2020', 0.5)); }
      R(g, cx - 16, WALLB, 32, 2, '#2a2626'); R(g, cx - 14, WALLB + 2, 28, 2, '#222');
    } else if (style === 'concrete') {
      R(g, x0, top, w, WALLB - top, '#2a2c2c');
      for (i = x0; i < x0 + w; i += 24) R(g, i, top, 1, WALLB - top, '#1c1e1e');
      R(g, x0, top + 46, w, 1, '#1c1e1e'); R(g, x0 - 2, top - 3, w + 4, 4, '#1a1c1c');
      for (i = 0; i < Math.floor(w / 24); i++) { var gx = x0 + 6 + i * 24; if (Math.abs(gx + 6 - cx) < 18) continue; R(g, gx, top + 10, 12, 8, hash(gx) > 0.6 ? '#4a5040' : '#0c1012'); for (var b = 0; b < 3; b++) R(g, gx + 3 + b * 3, top + 10, 1, 8, '#1a1c1c'); }
      R(g, x0 + 4, top + 4, 3, WALLB - top - 4, '#202222'); R(g, x0 + 3, top + 60, 5, 2, '#303434');
      R(g, cx - 18, 70, 36, 7, '#1a1c1c'); R(g, cx - 17, 71, 34, 5, '#c8c0a0'); for (i = 0; i < 5; i++) R(g, cx - 14 + i * 6, 72, 4, 3, '#2a2a2a');
      R(g, cx - 3, 82, 6, 3, '#333');
      for (i = 0; i < w; i += 8) R(g, x0 + i, WALLB - 6, 6, 1, 'rgba(0,0,0,0.3)');
    } else if (style === 'tent') {
      for (i = 0; i < w; i += 8) R(g, x0 + i, top + 12, 8, WALLB - top - 12, (i / 8) % 2 ? '#c8b898' : '#6a1a22');
      g.fillStyle = '#4a1218'; g.beginPath(); g.moveTo(x0 - 4, top + 14); g.lineTo(cx, top - 14); g.lineTo(x0 + w + 4, top + 14); g.fill();
      for (i = 0; i < 9; i++) { var lx = x0 - 2 + i * (w + 4) / 8; R(g, lx, top + 13, 2, 2, Math.sin(t * 4 + i) > 0 ? '#ffd070' : '#5a4020'); }
      R(g, cx - 1, top - 22, 2, 10, '#2a2a2a'); g.fillStyle = '#8a1a1a'; g.beginPath(); g.moveTo(cx + 1, top - 22); g.lineTo(cx + 9 + Math.sin(t * 3) * 2, top - 19); g.lineTo(cx + 1, top - 16); g.fill();
      g.fillStyle = 'rgba(0,0,0,0.35)'; g.fillRect(x0, top + 12, w, 4);
    } else { // wood: cabin / house / shack / boathouse
      R(g, x0, top, w, WALLB - top, '#2a1e16');
      for (y = top + 3; y < WALLB; y += 5) { R(g, x0, y, w, 1, '#1a120c'); R(g, x0, y + 1, w, 1, '#33251b'); }
      g.fillStyle = '#17110d'; g.beginPath(); g.moveTo(x0 - 8, top + 2); g.lineTo(cx, top - 26); g.lineTo(x0 + w + 8, top + 2); g.fill();
      R(g, x0 - 8, top, w + 16, 3, '#120d0a');
      if (w > 70) [x0 + 10, x0 + w - 24].forEach(function (wx) { var lit = hash(wx + o.x) > 0.4; R(g, wx - 1, 99, 16, 16, '#120d0a'); R(g, wx, 100, 14, 14, lit ? '#6a4e20' : '#0a0c10'); R(g, wx + 6, 100, 2, 14, '#120d0a'); R(g, wx, 106, 14, 2, '#120d0a'); });
      R(g, cx - 18, 88, 36, 3, '#1a120c'); R(g, cx - 18, 91, 2, 49, '#1a120c'); R(g, cx + 16, 91, 2, 49, '#1a120c');
      R(g, cx - 20, WALLB, 40, 3, '#22180f');
    }
    // doorway lamp
    R(g, cx - 1, 80, 3, 4, '#222'); R(g, cx - 2, 84, 5, 3, '#ffe6a0');
  };
  A.facadeLight = function (o) { return { x: o.x + 11, y: 86, r: 44, a: 0.85, c: 'warm', shaft: 'down', flick: o.lock === 'never' }; };
  A.FACADE = { street: 'brick', forest: 'wood', fair: 'tent', lake: 'wood', dawn: 'wood' };
  A.P = P; A.L = L;
  L.moonglow = function () { var c = A.cam || 0; return { x: c + 236 - c * 0.03, y: 30, r: 130, a: 0.7, c: 'cool', nohalo: true }; };
  P.moonglow = function () {};
  P.lantern = function (g, p, t) { var y = p.y || 128; R(g, p.x, y - 6, 1, 6, '#1a1410'); R(g, p.x - 3, y, 7, 9, '#2a2016'); R(g, p.x - 2, y + 1, 5, 7, p.off ? '#2a2418' : '#ffcf7a'); R(g, p.x - 3, y + 4, 7, 1, '#2a2016'); R(g, p.x - 2, y - 1, 5, 1, '#3a2c1c'); };
  L.lantern = function (p) { return p.off ? null : { x: p.x, y: (p.y || 128) + 4, r: 46, a: 0.85, c: 'warm', flick: true }; };
  P.bench = function (g, p) { var x = p.x; R(g, x, 136, 34, 3, '#2a1e14'); R(g, x, 136, 34, 1, '#3e2e20'); R(g, x, 128, 34, 2, '#241a12'); R(g, x, 124, 34, 2, '#241a12'); R(g, x + 3, 124, 2, 26, '#1a120c'); R(g, x + 29, 124, 2, 26, '#1a120c'); R(g, x + 3, 139, 2, 11, '#1a120c'); R(g, x + 29, 139, 2, 11, '#1a120c'); };
  P.signpost = function (g, p) { var x = p.x; R(g, x + 9, 110, 2, 40, '#1e160e'); R(g, x, 104, 22, 12, '#3a2c1c'); R(g, x + 1, 105, 20, 1, '#4e3c28'); R(g, x + 3, 108, 16, 1, '#1a120a'); R(g, x + 3, 111, 12, 1, '#1a120a'); };
  A.drawProp = function (g, p, t) { var f = P[p.k]; if (f) f(g, p, t); };
  A.propLight = function (p, t) { var f = L[p.k]; return f ? f(p, t) : null; };

  // ---------------- cutscene shots (full screen illustrations) ----------------
  var S = {};
  S.black = function (g) { R(g, 0, 0, W, H, '#000'); };
  S.static = function (g, t) { R(g, 0, 0, W, H, '#222'); staticNoise(g, 1); };
  S.rain_city = function (g, t) {
    sky(g, '#04050a', '#161828', 0, H); moon(g, 260, 18, 7);
    city(g, t * 3, 120, '#0c0d14', 1, true, t); city(g, t * 8, 150, '#07070b', 7, true, t);
    R(g, 0, 150, W, 30, '#0a0a0d'); for (var i = 0; i < 20; i++) R(g, (i * 37 - t * 30) % 340, 160 + (i % 3) * 5, 14, 1, '#2a2a20');
    if (A.lightning > 0) { g.fillStyle = 'rgba(200,210,255,0.25)'; g.fillRect(0, 0, W, H); }
    rain(g, t, 160, 0.3);
  };
  S.apartment_tv = function (g, t) {
    // 3:12 AM: Elias in his armchair, seen from behind, lit only by the dead channel
    var fl = 0.78 + Math.sin(t * 23) * 0.07 + Math.sin(t * 7.3) * 0.08 + (hash(Math.floor(t * 12)) - 0.5) * 0.16;
    R(g, 0, 0, W, H, '#09070b'); R(g, 0, 118, W, 62, '#0e0a08'); R(g, 0, 118, W, 1, '#16100c');
    for (var x = 8; x < W; x += 16) R(g, x, 0, 1, 118, '#0c0a0e');
    for (x = 0; x < W; x += 22) R(g, x, 126 + (x % 3), 20, 1, '#120d0a');
    // window with blinds, a sliver of street light
    R(g, 20, 20, 54, 63, '#18141a'); R(g, 22, 22, 50, 58, '#0d0f16');
    for (var y = 24; y < 80; y += 4) R(g, 22, y, 50, 2, '#161922');
    R(g, 22, 50, 50, 1, 'rgba(230,190,120,0.18)');
    // cabinet + television
    var tx = 170, ty = 44;
    R(g, tx - 16, 108, 124, 30, '#1a120c'); R(g, tx - 16, 108, 124, 2, '#2a1e14'); R(g, tx - 10, 116, 52, 18, '#140e09'); R(g, tx + 50, 116, 52, 18, '#140e09');
    R(g, tx + 14, 124, 6, 2, '#3a2a1a'); R(g, tx + 74, 124, 6, 2, '#3a2a1a');
    g.strokeStyle = '#2c2c2c'; g.lineWidth = 1; g.beginPath(); g.moveTo(tx + 46, ty); g.lineTo(tx + 28, ty - 26); g.moveTo(tx + 46, ty); g.lineTo(tx + 68, ty - 22); g.stroke();
    E(g, tx + 46, ty - 1, 6, 3, '#1a1918');
    R(g, tx, ty, 92, 64, '#1c1b1a'); R(g, tx, ty, 92, 2, '#2c2a28'); R(g, tx, ty + 62, 92, 2, '#121110');
    R(g, tx + 5, ty + 5, 66, 54, '#0c0c0c'); R(g, tx + 7, ty + 7, 62, 50, '#4a4a4c');
    staticNoise(g, 0.95, tx + 7, ty + 7, 62, 50);
    R(g, tx + 76, ty + 10, 9, 9, '#2e241a'); R(g, tx + 78, ty + 12, 5, 5, '#3e3024'); R(g, tx + 76, ty + 26, 9, 9, '#2e241a'); R(g, tx + 78, ty + 28, 5, 5, '#3e3024');
    for (var k = 0; k < 4; k++) R(g, tx + 76, ty + 42 + k * 3, 9, 1, '#2a2a2a');
    // clock radio: 3:12
    R(g, tx - 8, 99, 24, 9, '#0c0a0a'); R(g, tx - 8, 99, 24, 1, '#1c1816');
    g.fillStyle = (Math.floor(t * 1.2) % 2) ? '#c01818' : '#8a1010'; g.font = '6px monospace'; g.fillText('3:12', tx - 6, 106);
    // the glow fills the room
    var gr = g.createRadialGradient(tx + 38, ty + 32, 4, tx + 38, ty + 60, 200); gr.addColorStop(0, 'rgba(150,165,190,' + (0.34 * fl) + ')'); gr.addColorStop(0.35, 'rgba(90,100,130,' + (0.13 * fl) + ')'); gr.addColorStop(1, 'rgba(0,0,0,0)');
    g.fillStyle = gr; g.fillRect(0, 0, W, H);
    Q(g, 'rgba(150,165,190,' + (0.07 * fl) + ')', [tx + 6, 138, tx + 72, 138, tx + 140, H, tx - 80, H]);
    // armchair from behind
    var cx = 92;
    R(g, cx - 60, 114, 20, 66, '#1c1111'); R(g, cx + 40, 114, 20, 66, '#1c1111');
    E(g, cx - 50, 114, 11, 5, '#271717'); E(g, cx + 50, 114, 11, 5, '#271717'); R(g, cx + 58, 114, 2, 66, 'rgba(150,165,190,' + (0.18 * fl) + ')');
    // whiskey glass on the arm
    R(g, cx + 47, 102, 7, 10, 'rgba(190,180,160,0.30)'); R(g, cx + 47, 107, 7, 5, 'rgba(150,90,30,0.55)'); R(g, cx + 53, 102, 1, 10, 'rgba(210,220,240,' + (0.5 * fl) + ')');
    // Elias: shoulders, neck, back of head
    var hx = cx + 3 + Math.sin(t * 0.6) * 0.5, hy = 70 + Math.sin(t * 1.1) * 0.4;
    E(g, hx, hy + 34, 30, 13, '#3a3029'); E(g, hx, hy + 31, 27, 9, '#463a31');
    R(g, hx - 7, hy + 12, 14, 16, '#8e6e5c'); R(g, hx + 4, hy + 12, 3, 16, '#a6826c');
    E(g, hx - 14, hy + 2, 3, 5, '#8e6e5c'); E(g, hx + 14, hy + 2, 3, 5, '#b48c74');
    E(g, hx, hy - 1, 14, 16, '#1b1410'); E(g, hx - 1, hy - 4, 12, 12, '#211812');
    for (k = 0; k < 7; k++) R(g, hx - 10 + k * 3, hy + 8 + (k % 2), 1, 5, '#140f0c');
    g.strokeStyle = 'rgba(175,190,215,' + (0.55 * fl) + ')'; g.lineWidth = 1;
    g.beginPath(); g.ellipse(hx, hy - 1, 14, 16, 0, -1.3, 0.7); g.stroke();
    g.beginPath(); g.ellipse(hx, hy + 31, 27, 9, 0, -1.2, -0.1); g.stroke();
    // chair back over his lower shoulders
    g.fillStyle = '#170e0e'; g.beginPath(); g.moveTo(cx - 46, H); g.lineTo(cx - 46, 112); g.quadraticCurveTo(cx, 92, cx + 46, 112); g.lineTo(cx + 46, H); g.fill();
    for (k = 0; k < 5; k++) R(g, cx - 36 + k * 18, 118, 1, 62, '#120a0a');
    g.strokeStyle = 'rgba(150,165,190,' + (0.32 * fl) + ')'; g.beginPath(); g.moveTo(cx - 40, 110); g.quadraticCurveTo(cx, 93, cx + 45, 111); g.stroke();
    // vignette
    var vg = g.createRadialGradient(170, 90, 60, 160, 90, 230); vg.addColorStop(0, 'rgba(0,0,0,0)'); vg.addColorStop(1, 'rgba(0,0,0,0.75)'); g.fillStyle = vg; g.fillRect(0, 0, W, H);
  };
  S.car_night = function (g, t) {
    // from the back seat of Elias's sedan: bench seat, wheel, hood, wipers, rain, Canal Street lamps
    var hz = 66, vx = 160, i, k;
    sky(g, '#05060a', '#17141b', 0, hz); city(g, t * 3, hz + 28, '#08090e', 11, false, t); city(g, t * 6, hz + 44, '#0c0d13', 4, true, t);
    R(g, 0, hz, W, 40, '#09090b');
    Q(g, '#121215', [vx - 5, hz, vx + 5, hz, W + 80, 104, -80, 104]);
    for (k = 0; k < 7; k++) { var z = (k / 7 + t * 0.9) % 1, z2 = z * z; R(g, vx - z2 * 90, hz + z2 * 38, 1 + z2 * 4, 1 + z2 * 3, 'rgba(200,190,150,' + (0.25 + z * 0.5) + ')'); }
    var flash = 0;
    for (k = 0; k < 4; k++) {
      var zl = (k / 4 + t * 0.45) % 1, zq = zl * zl, sd = k % 2 ? 1 : -1;
      var px = vx + sd * (12 + zq * 320), top = hz - 3 - zq * 100, pw = Math.max(1, zq * 5);
      R(g, px, top, pw, hz + zq * 38 - top, '#15151b'); R(g, px - sd * zq * 18, top, zq * 18 + pw, Math.max(1, zq * 3), '#15151b');
      E(g, px - sd * zq * 18, top + 2, 2 + zq * 12, 1 + zq * 5, 'rgba(255,205,130,' + (0.35 + zl * 0.55) + ')');
      if (zl > 0.8) flash = Math.max(flash, (zl - 0.8) / 0.2);
    }
    var hl = g.createRadialGradient(vx, 100, 4, vx, 96, 110); hl.addColorStop(0, 'rgba(255,230,180,0.18)'); hl.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = hl; g.fillRect(0, hz, W, 40);
    // hood with chrome ornament
    g.fillStyle = '#0e0e12'; g.beginPath(); g.moveTo(20, 104); g.quadraticCurveTo(160, 82, 300, 104); g.fill();
    g.strokeStyle = 'rgba(255,210,150,' + (0.16 + flash * 0.4) + ')'; g.lineWidth = 1; g.beginPath(); g.moveTo(40, 100); g.quadraticCurveTo(160, 82, 280, 100); g.stroke();
    R(g, 159, 88, 2, 4, '#8a8a90'); R(g, 158, 91, 4, 1, '#5a5a60');
    // rain on the glass
    for (i = 0; i < 80; i++) {
      var rx = hash(i * 3) * W, ry = 18 + hash(i * 7) * 84, age = (t * 0.7 + hash(i * 5)) % 1;
      g.fillStyle = 'rgba(190,190,200,' + (0.1 + age * 0.22) + ')'; g.fillRect(Math.round(rx), Math.round(ry), 1, Math.round(1 + age * 5));
    }
    // two wipers sweeping from the base of the glass
    var ph = (t % 2) / 2, sw = ph < 0.5 ? ph * 2 : 2 - ph * 2, wa = Math.PI * 1.03 + sw * Math.PI * 0.55;
    g.strokeStyle = '#050505'; g.lineWidth = 2; g.beginPath();
    g.moveTo(112, 101); g.lineTo(112 + Math.cos(wa) * 62, 101 + Math.sin(wa) * 56);
    g.moveTo(206, 101); g.lineTo(206 + Math.cos(wa) * 62, 101 + Math.sin(wa) * 56); g.stroke();
    // roof lining, pillars leaning in, sun visors, centre mirror
    R(g, 0, 0, W, 18, '#0b0a0a'); R(g, 0, 17, W, 2, '#141211');
    Q(g, '#070707', [0, 0, 62, 0, 62, 18, 24, 108, 0, 108]); Q(g, '#070707', [W, 0, W - 62, 0, W - 62, 18, W - 24, 108, W, 108]);
    R(g, 0, 40, 14, 60, '#0b0c12'); R(g, W - 14, 40, 14, 60, '#0b0c12');
    Q(g, '#15120f', [64, 18, 132, 18, 128, 30, 70, 30]); Q(g, '#15120f', [W - 64, 18, W - 132, 18, W - 128, 30, W - 70, 30]);
    R(g, 158, 18, 4, 5, '#0b0b0b'); R(g, 134, 22, 52, 13, '#0b0b0b'); R(g, 136, 24, 48, 9, '#1a1816');
    R(g, 140, 26, 40, 5, '#6a5040'); R(g, 148, 27, 5, 2, '#d8d0c0'); R(g, 166, 27, 5, 2, '#d8d0c0'); R(g, 150, 27, 2, 2, '#140e0a'); R(g, 168, 27, 2, 2, '#140e0a'); R(g, 140, 26, 40, 1, '#2a2018');
    // dashboard
    var dg = g.createLinearGradient(0, 100, 0, 140); dg.addColorStop(0, '#1c1915'); dg.addColorStop(0.15, '#110f0d'); dg.addColorStop(1, '#070605'); g.fillStyle = dg;
    g.beginPath(); g.moveTo(0, 106); g.lineTo(60, 102); g.quadraticCurveTo(104, 94, 148, 102); g.lineTo(W, 104); g.lineTo(W, 150); g.lineTo(0, 150); g.fill();
    g.strokeStyle = 'rgba(255,190,110,' + (0.14 + flash * 0.25) + ')'; g.lineWidth = 1; g.beginPath(); g.moveTo(148, 102); g.lineTo(W - 20, 104); g.stroke();
    R(g, 196, 112, 44, 6, '#0a0908'); R(g, 200, 113, 14, 3, 'rgba(255,170,80,0.5)'); R(g, 222, 113, 3, 3, 'rgba(255,170,80,0.5)');
    R(g, 250, 104, 30, 3, '#2a2418'); R(g, 252, 103, 24, 1, '#3a3222');
    // steering wheel (column shifter beside it)
    g.strokeStyle = '#181512'; g.lineWidth = 5; g.beginPath(); g.ellipse(104, 115, 48, 12, 0, 0, 6.2832); g.stroke();
    g.strokeStyle = 'rgba(255,190,120,' + (0.22 + flash * 0.3) + ')'; g.lineWidth = 1; g.beginPath(); g.ellipse(104, 113, 48, 12, 0, Math.PI * 0.85, Math.PI * 2.15); g.stroke();
    R(g, 152, 108, 10, 2, '#18160f'); E(g, 163, 109, 2, 2, '#2a2620');
    // Elias: head, hat, shoulders, arms out to the wheel
    var bob = Math.sin(t * 9) * 0.4 + Math.sin(t * 2.3) * 0.5, hx = 104, hy = 92 + bob;
    Q(g, '#3e3326', [hx - 34, hy + 36, hx - 44, hy + 27, hx - 42, hy + 21, hx - 32, hy + 26]);
    Q(g, '#3e3326', [hx + 34, hy + 36, hx + 44, hy + 27, hx + 42, hy + 21, hx + 32, hy + 26]);
    E(g, hx - 47, hy + 23, 4, 4, '#a07e6a'); E(g, hx + 47, hy + 23, 4, 4, '#b48c74');
    g.strokeStyle = '#141210'; g.lineWidth = 3; g.beginPath(); g.moveTo(hx - 48, hy + 19); g.lineTo(hx - 48, hy + 27); g.moveTo(hx + 48, hy + 19); g.lineTo(hx + 48, hy + 27); g.stroke();
    R(g, hx - 50, hy + 21, 4, 2, '#8e6e5c'); R(g, hx + 46, hy + 21, 4, 2, '#c49c84');
    Q(g, '#3e3326', [hx - 40, 150, hx - 38, hy + 28, hx - 26, hy + 20, hx + 26, hy + 20, hx + 38, hy + 28, hx + 40, 150]);
    Q(g, '#4a3d2e', [hx - 30, 150, hx - 30, hy + 30, hx - 22, hy + 23, hx + 22, hy + 23, hx + 30, hy + 30, hx + 30, 150]);
    R(g, hx - 7, hy + 9, 14, 13, '#8e6e5c'); R(g, hx + 4, hy + 9, 3, 13, '#a6826c');
    Q(g, '#382e22', [hx - 16, hy + 20, hx - 5, hy + 14, hx - 6, hy + 30, hx - 22, hy + 32]); Q(g, '#382e22', [hx + 16, hy + 20, hx + 5, hy + 14, hx + 6, hy + 30, hx + 22, hy + 32]);
    E(g, hx, hy + 2, 13, 13, '#1b1410'); E(g, hx - 13, hy + 4, 2, 4, '#8e6e5c'); E(g, hx + 13, hy + 4, 2, 4, '#b48c74');
    for (k = 0; k < 7; k++) R(g, hx - 10 + k * 3, hy + 10 + (k % 2), 1, 4, '#140f0c');
    E(g, hx, hy - 7, 14, 9, '#262019'); R(g, hx - 14, hy - 6, 28, 3, '#120e0a'); E(g, hx, hy - 3, 26, 5, '#1e1914'); E(g, hx, hy - 4, 24, 3, '#2a231b'); R(g, hx - 3, hy - 16, 6, 2, '#1e1914');
    g.strokeStyle = 'rgba(255,200,140,' + (0.22 + flash * 0.5) + ')'; g.lineWidth = 1;
    g.beginPath(); g.ellipse(hx, hy + 2, 13, 13, 0, -0.6, 1.0); g.stroke();
    g.beginPath(); g.ellipse(hx, hy - 3, 26, 5, 0, -0.5, 0.5); g.stroke();
    // front bench seat, oxblood vinyl, hides everything below his shoulders
    var sg = g.createLinearGradient(0, 134, 0, H); sg.addColorStop(0, '#3a1e18'); sg.addColorStop(0.12, '#2a1410'); sg.addColorStop(1, '#100605'); g.fillStyle = sg;
    g.beginPath(); g.moveTo(-4, H); g.lineTo(-4, 142); g.quadraticCurveTo(2, 132, 20, 132); g.lineTo(W - 20, 132); g.quadraticCurveTo(W - 2, 132, W + 4, 142); g.lineTo(W + 4, H); g.fill();
    for (k = 0; k < 15; k++) R(g, 14 + k * 21, 138, 1, 42, '#1a0b08');
    R(g, 20, 136, W - 40, 1, '#1e0c09');
    g.strokeStyle = 'rgba(255,200,140,' + (0.12 + flash * 0.35) + ')'; g.beginPath(); g.moveTo(4, 136); g.quadraticCurveTo(8, 133, 22, 133); g.lineTo(W - 22, 133); g.stroke();
    var vg = g.createRadialGradient(160, 80, 70, 160, 90, 220); vg.addColorStop(0, 'rgba(0,0,0,0)'); vg.addColorStop(1, 'rgba(0,0,0,0.6)'); g.fillStyle = vg; g.fillRect(0, 0, W, H);
    if (flash > 0) { g.fillStyle = 'rgba(255,190,110,' + (flash * 0.09) + ')'; g.fillRect(0, 0, W, H); }
  };
  S.bathhouse = function (g, t) { R(g, 0, 0, W, H, '#0f1818'); for (var x = 0; x < W; x += 12) R(g, x, 0, 1, 120, '#1a2828'); R(g, 0, 120, W, 60, '#0c1e22'); for (var i = 0; i < 30; i++) R(g, (hash(i) * W + Math.sin(t + i) * 6), 125 + hash(i + 1) * 50, 8, 1, '#1c3a40'); if (Math.random() < 0.2) { g.fillStyle = 'rgba(200,230,255,0.15)'; g.fillRect(0, 0, W, H); } A.P.body(g, { x: 150 }, t); };
  S.precinct = function (g, t) {
    sky(g, '#06060a', '#16151a', 0, H); city(g, 0, 120, '#0a0a0c', 30, true, t);
    var c = '#262219', d = '#1a1712', hi = '#3a3428';
    R(g, 80, 34, 160, 106, c); for (var y = 38; y < 140; y += 4) R(g, 80, y, 160, 1, d);
    R(g, 76, 30, 168, 5, hi); R(g, 78, 35, 164, 2, d); for (var k = 0; k < 28; k++) R(g, 80 + k * 6, 37, 3, 2, hi);
    R(g, 80, 34, 6, 106, hi); R(g, 234, 34, 6, 106, hi); R(g, 156, 34, 8, 106, hi);
    R(g, 120, 40, 80, 9, '#14120e'); for (k = 0; k < 9; k++) R(g, 125 + k * 8, 42, 5, 5, '#8a7a50');
    for (y = 56; y < 118; y += 20) for (var x = 92; x < 232; x += 22) { if (x > 148 && x < 166) continue; var lit = hash(x + y) > 0.5; R(g, x - 1, y - 1, 16, 14, d); R(g, x, y, 14, 12, lit ? '#6a5a2a' : '#121210'); R(g, x + 7, y, 1, 12, d); R(g, x, y + 5, 14, 1, d); if (lit) R(g, x, y + 6, 7, 6, '#5a4a22'); R(g, x - 2, y + 12, 18, 2, hi); }
    R(g, 144, 112, 32, 28, '#14120e'); R(g, 140, 108, 40, 4, hi); R(g, 148, 116, 11, 24, '#3a3020'); R(g, 161, 116, 11, 24, '#3a3020'); R(g, 149, 117, 9, 10, '#6a5a2a'); R(g, 162, 117, 9, 10, '#6a5a2a');
    for (k = 0; k < 3; k++) R(g, 136 - k * 3, 140 + k * 2, 48 + k * 6, 2, k % 2 ? d : hi);
    for (k = 0; k < 2; k++) { var lx = 138 + k * 44; R(g, lx, 114, 1, 10, '#0a0a08'); E(g, lx + 0.5, 112, 3, 3, '#9ac0a0'); var lg = g.createRadialGradient(lx, 112, 0, lx, 112, 14); lg.addColorStop(0, 'rgba(140,220,170,0.35)'); lg.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = lg; g.fillRect(lx - 14, 98, 28, 28); }
    R(g, 236, 6, 1, 26, '#4a4438'); g.fillStyle = '#2a3a5a'; g.beginPath(); g.moveTo(237, 7); g.quadraticCurveTo(244, 6 + Math.sin(t * 3) * 2, 250, 9); g.lineTo(250, 17); g.quadraticCurveTo(244, 14 + Math.sin(t * 3 + 1) * 2, 237, 15); g.fill();
    R(g, 0, 140, W, 40, '#0e0e10'); R(g, 0, 146, W, 1, '#1a1a1e'); A.P.streetlamp(g, { x: 50 }); A.P.car(g, { x: 220, c: '#1a2238' }); rain(g, t, 80, 0.2);
  };
  S.clinic = function (g, t) { R(g, 0, 0, W, H, '#1e1b19'); A.P.window(g, { x: 220, y: 30, w: 50, h: 60 }, t); A.P.shelf(g, { x: 30 }); A.P.chair(g, { x: 160 }); R(g, 100, 126, 50, 10, '#4a2a2a'); A.person(g, 170, 150, Object.assign({ dir: -1 }, A.HALLOWAY), t); A.person(g, 120, 150, Object.assign({ dir: 1 }, A.ELIAS, { hat: false }), t); var sw = Math.sin(t * 2) * 10; g.strokeStyle = '#aaa'; g.beginPath(); g.moveTo(140, 50); g.lineTo(140 + sw, 80); g.stroke(); E(g, 140 + sw, 82, 3, 3, '#c8a050'); R(g, 0, 150, W, 30, '#151210'); };
  S.clocktower = function (g, t) {
    sky(g, '#05050a', '#1a1a28', 0, H); city(g, 0, 160, '#08080c', 40, true, t);
    var c = '#100e0c', d = '#0a0908', hi = '#1c1916';
    R(g, 128, 96, 64, 84, c); R(g, 124, 94, 72, 3, hi); R(g, 134, 30, 52, 66, c); R(g, 130, 28, 60, 3, hi); R(g, 130, 86, 60, 3, hi);
    for (var y = 100; y < 180; y += 6) for (var x = 128 + ((y / 6) % 2) * 4; x < 192; x += 8) R(g, x, y, 1, 6, d);
    for (var k = 0; k < 3; k++) { var wx = 140 + k * 16; R(g, wx, 112, 8, 18, '#060505'); g.fillStyle = '#060505'; g.beginPath(); g.moveTo(wx, 112); g.lineTo(wx + 4, 106); g.lineTo(wx + 8, 112); g.fill(); R(g, wx + 4, 106, 1, 24, hi); }
    R(g, 134, 30, 3, 66, d); R(g, 183, 30, 3, 66, d);
    g.fillStyle = c; g.beginPath(); g.moveTo(128, 28); g.lineTo(160, -14); g.lineTo(192, 28); g.fill(); g.fillStyle = hi; g.beginPath(); g.moveTo(160, -14); g.lineTo(192, 28); g.lineTo(188, 28); g.lineTo(160, -8); g.fill();
    for (k = 0; k < 4; k++) { var px = 128 + k * 21.3; g.fillStyle = c; g.beginPath(); g.moveTo(px - 3, 28); g.lineTo(px, 14); g.lineTo(px + 3, 28); g.fill(); }
        A.P.clockface(g, { x: 160, y: 60, r: 21 }, t);
    var gl = g.createRadialGradient(160, 60, 18, 160, 60, 46); gl.addColorStop(0, 'rgba(230,220,180,0.12)'); gl.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = gl; g.fillRect(110, 10, 100, 100);
    if (A.lightning > 0) { g.fillStyle = 'rgba(220,220,255,0.3)'; g.fillRect(0, 0, W, H); } rain(g, t, 120, 0.25);
  };
  S.radio_tower = function (g, t) { sky(g, '#06050a', '#2a1824', 0, H); var rg = g.createRadialGradient(160, 120, 10, 160, 120, 170); rg.addColorStop(0, 'rgba(90,40,60,0.35)'); rg.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = rg; g.fillRect(0, 0, W, H); var bl = Math.sin(t * 3) > 0; if (bl) { var bg = g.createRadialGradient(160, 10, 0, 160, 10, 24); bg.addColorStop(0, 'rgba(255,40,40,0.5)'); bg.addColorStop(1, 'rgba(255,0,0,0)'); g.fillStyle = bg; g.fillRect(136, -14, 48, 48); } R(g, 158, 10, 4, 150, '#080608'); for (var y = 20; y < 160; y += 14) { g.strokeStyle = '#080608'; g.beginPath(); g.moveTo(150 - (y / 10), y); g.lineTo(170 + (y / 10), y + 14); g.moveTo(170 + y / 10, y); g.lineTo(150 - y / 10, y + 14); g.stroke(); } R(g, 158, 8, 4, 4, Math.sin(t * 3) > 0 ? '#f22' : '#400'); R(g, 60, 130, 70, 30, '#18141a'); R(g, 70, 140, 10, 8, '#5a4a20'); R(g, 0, 160, W, 20, '#0c0a0c'); };
  S.freezer = function (g, t) { R(g, 0, 0, W, H, '#2a343c'); for (var x = 0; x < W; x += 10) R(g, x, 0, 1, H, '#344048'); for (var i = 0; i < 5; i++) A.P.hook(g, { x: 40 + i * 60, frost: true, human: i === 2 }, t); R(g, 0, 150, W, 30, '#1e262c'); g.fillStyle = 'rgba(200,220,240,0.08)'; g.fillRect(0, 0, W, H); };
  S.lake = function (g, t) { sky(g, '#04050a', '#121a26', 0, 110); moon(g, 240, 30, 8); trees(g, 0, 108, '#06080a', 50, 0.6); R(g, 0, 108, W, 72, '#0a0f16'); for (var i = 0; i < 40; i++) R(g, hash(i) * W + Math.sin(t + i) * 4, 112 + hash(i + 4) * 60, 6 + hash(i) * 12, 1, '#1a2430'); for (i = 0; i < 16; i++) R(g, 240 - 3 - hash(i) * 3 + Math.sin(t * 2 + i) * 2, 110 + i * 3.5, 6 + hash(i) * 6 - i * 0.2, 1, 'rgba(210,210,190,' + (0.32 - i * 0.017) + ')'); A.P.dock(g, { x: 0, w: 120 }, t); };
  S.lake_1971 = function (g, t) {
    sky(g, '#a89070', '#d8c098', 0, 110); trees(g, 0, 108, '#5a5a3a', 50, 0.6); R(g, 0, 108, W, 72, '#6a7068');
    for (var i = 0; i < 30; i++) R(g, hash(i) * W + Math.sin(t + i) * 4, 112 + hash(i + 4) * 60, 8, 1, '#8a9088');
    A.P.dock(g, { x: 0, w: 140 }); A.child(g, 120, 140, {}, t); A.child(g, 40, 140, { coat: '#3a4a6a', hair: '#2a1a10' }, t);
    A.person(g, 230, 140, { coat: '#6a5a40', skin: '#c8a888', hair: '#4a3a2a' }, t);
    g.fillStyle = 'rgba(120,90,50,0.25)'; g.fillRect(0, 0, W, H);
  };
  var HC = null, HG = null;
  // An open hand seen palm-side, drawn in local space: wrist at (0,0), fingers up (-y), thumb on +x. Mirror with side=-1.
  function palmHand(g, cx, wy, side, sc, tilt, t, mud) {
    var SK = '#a07e66', SH = '#76584a', HI = '#c4a088', OL = '#2a1a12';
    g.save(); g.translate(cx, wy); g.rotate(tilt); g.scale(side * sc, sc);
    // coat sleeve + shirt cuff
    g.fillStyle = '#2c2622'; g.beginPath(); g.moveTo(-15, 4); g.lineTo(15, 4); g.lineTo(19, 60); g.lineTo(-19, 60); g.closePath(); g.fill();
    g.fillStyle = '#3a332c'; g.fillRect(-15, 4, 30, 3); g.fillStyle = '#1c1814'; g.fillRect(6, 10, 2, 50);
    g.fillStyle = '#8a8476'; g.beginPath(); g.moveTo(-11, -1); g.lineTo(11, -1); g.lineTo(13, 5); g.lineTo(-13, 5); g.closePath(); g.fill(); g.fillStyle = '#5a564c'; g.fillRect(-12, 4, 24, 1);
    var F = [{ x: 8.6, l: 21, w: 6.1, a: 0.1 }, { x: 2.6, l: 24.5, w: 6.4, a: 0.02 }, { x: -3.4, l: 22.5, w: 6.0, a: -0.05 }, { x: -9.2, l: 17.5, w: 5.2, a: -0.14 }];
    var curl = [0.0, 0.0, 0.0, 0.0].map(function (v, n) { return 0.06 * Math.sin(t * 1.7 + n * 1.1); });
    function finger(f, n, pass) {
      var bx = f.x, by = -29, a = f.a + curl[n], ex = bx + Math.sin(a) * f.l, ey = by - Math.cos(a) * f.l;
      g.lineCap = 'round';
      if (pass === 0) { g.strokeStyle = OL; g.lineWidth = f.w + 1.6; }
      else if (pass === 1) { g.strokeStyle = SK; g.lineWidth = f.w; }
      else if (pass === 2) { g.strokeStyle = SH; g.lineWidth = f.w * 0.35; g.beginPath(); g.moveTo(bx - f.w * 0.32, by); g.lineTo(ex - f.w * 0.32, ey + 1); g.stroke(); g.strokeStyle = HI; g.lineWidth = f.w * 0.3; g.beginPath(); g.moveTo(bx + f.w * 0.18, by - 2); g.lineTo(ex + f.w * 0.15, ey + 1.5); g.stroke();
        // finger pads and joint creases
        var J = [0.44, 0.74];
        for (var j = 0; j < 2; j++) { var jx = bx + (ex - bx) * J[j], jy = by + (ey - by) * J[j]; g.strokeStyle = 'rgba(70,44,32,0.85)'; g.lineWidth = 0.8; g.beginPath(); g.moveTo(jx - Math.cos(a) * f.w * 0.42, jy - Math.sin(a) * f.w * 0.42); g.lineTo(jx + Math.cos(a) * f.w * 0.42, jy + Math.sin(a) * f.w * 0.42); g.stroke(); }
        E(g, ex - Math.sin(a) * 2.6, ey + Math.cos(a) * 2.6, f.w * 0.32, f.w * 0.42, 'rgba(200,164,140,0.45)');
        return;
      }
      g.beginPath(); g.moveTo(bx, by); g.lineTo(ex, ey); g.stroke();
    }
    function thumb(pass) {
      var bx = 10, by = -12, a = 0.78 + 0.05 * Math.sin(t * 1.3), l1 = 10, l2 = 9, a2 = a - 0.35;
      var mx = bx + Math.sin(a) * l1, my = by - Math.cos(a) * l1, ex = mx + Math.sin(a2) * l2, ey = my - Math.cos(a2) * l2;
      g.lineCap = 'round'; g.lineJoin = 'round';
      if (pass === 2) { g.strokeStyle = 'rgba(70,44,32,0.85)'; g.lineWidth = 0.8; g.beginPath(); g.moveTo(mx - 3, my - 1.5); g.lineTo(mx + 2, my + 2.5); g.stroke(); E(g, ex - Math.sin(a2) * 2.4, ey + Math.cos(a2) * 2.4, 2.4, 3, 'rgba(200,164,140,0.45)'); return; }
      g.strokeStyle = pass === 0 ? OL : SK; g.lineWidth = pass === 0 ? 9 : 7.4; g.beginPath(); g.moveTo(bx, by); g.lineTo(mx, my); g.lineTo(ex, ey); g.stroke();
    }
    function palmPath() { g.beginPath(); g.moveTo(-9, 0); g.quadraticCurveTo(-13.5, -8, -12.5, -18); g.quadraticCurveTo(-12.6, -27, -11.6, -31); g.quadraticCurveTo(0, -34, 11.6, -31.5); g.quadraticCurveTo(15.5, -20, 14, -10); g.quadraticCurveTo(12, -2, 9, 0); g.closePath(); }
    // outlines
    F.forEach(function (f, n) { finger(f, n, 0); }); thumb(0); g.fillStyle = OL; palmPath(); g.save(); g.lineWidth = 1.6; g.strokeStyle = OL; g.stroke(); g.restore();
    // skin
    F.forEach(function (f, n) { finger(f, n, 1); }); thumb(1); g.fillStyle = SK; palmPath(); g.fill();
    // palm shading: thenar (thumb ball) + hypothenar mounds, shadow in the hollow
    var hg = g.createRadialGradient(1, -14, 1, 1, -14, 12); hg.addColorStop(0, 'rgba(90,64,50,0.55)'); hg.addColorStop(1, 'rgba(90,64,50,0)'); g.fillStyle = hg; g.fillRect(-12, -28, 26, 28);
    E(g, 8, -9, 5.5, 7.5, 'rgba(196,160,136,0.55)'); E(g, -8, -11, 4, 8, 'rgba(190,154,130,0.4)'); E(g, 0, -29.5, 11, 2.2, 'rgba(196,160,136,0.4)');
    // palm lines
    g.strokeStyle = 'rgba(78,50,36,0.85)'; g.lineWidth = 0.8;
    g.beginPath(); g.moveTo(-12, -22); g.bezierCurveTo(-5, -25, 3, -25, 9, -27); g.stroke();
    g.beginPath(); g.moveTo(-12.5, -16); g.bezierCurveTo(-4, -18, 4, -20, 10, -24); g.stroke();
    g.beginPath(); g.moveTo(10, -24); g.bezierCurveTo(4, -18, 3, -8, 6, 0); g.stroke();
    g.strokeStyle = 'rgba(78,50,36,0.4)'; g.beginPath(); g.moveTo(-1, -2); g.lineTo(0, -20); g.stroke();
    F.forEach(function (f, n) { finger(f, n, 2); }); thumb(2);
    // wrist creases
    g.strokeStyle = 'rgba(78,50,36,0.6)'; g.beginPath(); g.moveTo(-8, -2); g.quadraticCurveTo(0, 0, 8, -2); g.stroke();
    g.restore();
  }
  S.mud_hands = function (g, t) {
    // through the windshield: wet parking lot, sodium lamp, rain on glass
    sky(g, '#07070a', '#1a1612', 0, 96); city(g, 0, 92, '#0c0c0e', 61, true, t);
    var lg = g.createRadialGradient(232, 40, 1, 232, 40, 60); lg.addColorStop(0, 'rgba(255,170,80,0.55)'); lg.addColorStop(0.2, 'rgba(255,150,60,0.18)'); lg.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = lg; g.fillRect(170, 0, 130, 100);
    R(g, 231, 42, 2, 54, '#0a0908'); E(g, 232, 40, 3, 2, '#ffd8a0');
    for (var i = 0; i < 46; i++) { var rx = hash(i * 3) * W, ry = hash(i * 7) * 90, sl = 3 + hash(i) * 10 + ((t * 8 + i * 5) % 12); g.fillStyle = 'rgba(180,170,160,' + (0.12 + hash(i + 2) * 0.14) + ')'; g.fillRect(Math.round(rx), Math.round(ry), 1, Math.round(sl)); E(g, rx + 0.5, ry + sl, 1.2, 1.2, 'rgba(200,190,170,0.25)'); }
    // A-pillars, roof liner, dashboard
    g.fillStyle = '#060606'; g.beginPath(); g.moveTo(0, 0); g.lineTo(34, 0); g.lineTo(4, 100); g.lineTo(0, 100); g.fill(); g.beginPath(); g.moveTo(W, 0); g.lineTo(W - 34, 0); g.lineTo(W - 4, 100); g.lineTo(W, 100); g.fill(); R(g, 0, 0, W, 8, '#080808');
    var dg = g.createLinearGradient(0, 92, 0, H); dg.addColorStop(0, '#1a1714'); dg.addColorStop(0.08, '#100e0c'); dg.addColorStop(1, '#050404'); g.fillStyle = dg;
    g.beginPath(); g.moveTo(0, 100); g.quadraticCurveTo(160, 86, W, 100); g.lineTo(W, H); g.lineTo(0, H); g.fill();
    g.strokeStyle = 'rgba(255,170,90,0.18)'; g.lineWidth = 1; g.beginPath(); g.moveTo(10, 99); g.quadraticCurveTo(160, 86, 310, 99); g.stroke();
    E(g, 134, 112, 12, 9, '#0c0b0a'); E(g, 186, 112, 12, 9, '#0c0b0a'); E(g, 134, 112, 10, 7.5, '#14120e'); E(g, 186, 112, 10, 7.5, '#14120e');
    g.strokeStyle = 'rgba(200,120,60,0.5)'; g.beginPath(); g.moveTo(134, 112); g.lineTo(130, 107); g.moveTo(186, 112); g.lineTo(190, 108); g.stroke();
    // steering wheel
    g.strokeStyle = '#0d0c0b'; g.lineWidth = 9; g.beginPath(); g.ellipse(160, 168, 92, 46, 0, Math.PI * 1.08, Math.PI * 1.92); g.stroke();
    g.strokeStyle = 'rgba(255,170,90,0.14)'; g.lineWidth = 1.5; g.beginPath(); g.ellipse(160, 165, 92, 46, 0, Math.PI * 1.15, Math.PI * 1.85); g.stroke();
    // the hands
    if (!HC) { HC = document.createElement('canvas'); HC.width = W; HC.height = H; HG = HC.getContext('2d'); }
    HG.clearRect(0, 0, W, H);
    var shake = Math.sin(t * 13) * 0.4, lift = Math.min(1, t * 0.5) * 8;
    palmHand(HG, 116 + shake, 158 - lift, -1, 1.5, 0.2 + Math.sin(t * 0.8) * 0.02, t, true);
    palmHand(HG, 206 - shake, 160 - lift, 1, 1.5, -0.18 + Math.sin(t * 0.9 + 1) * 0.02, t + 2, true);
    // mud — only on skin (and sleeves), heaviest on the fingertips
    HG.globalCompositeOperation = 'source-atop';
    var mudT = HG.createLinearGradient(0, 60, 0, 120); mudT.addColorStop(0, 'rgba(34,22,10,0.95)'); mudT.addColorStop(0.3, 'rgba(48,32,18,0.55)'); mudT.addColorStop(1, 'rgba(48,32,18,0)'); HG.fillStyle = mudT; HG.fillRect(0, 0, W, 120);
    for (i = 0; i < 140; i++) {
      var hx = i % 2 ? 116 : 206, mx = hx + (hash(i * 1.3) - 0.5) * 60, my = 56 + Math.pow(hash(i * 2.1), 1.6) * 90, n = 5 + (i % 4), rr = 0.8 + hash(i * 5) * 2.6;
      HG.fillStyle = i % 5 ? 'rgba(40,28,16,0.75)' : 'rgba(84,62,40,0.6)'; HG.beginPath();
      for (var v = 0; v < n; v++) { var an = v / n * 6.2832, r2 = rr * (0.6 + hash(i * 9 + v) * 0.8); if (v) HG.lineTo(mx + Math.cos(an) * r2 * 1.4, my + Math.sin(an) * r2); else HG.moveTo(mx + Math.cos(an) * r2 * 1.4, my + Math.sin(an) * r2); }
      HG.closePath(); HG.fill();
    }
    for (i = 0; i < 18; i++) { var sx = (i % 2 ? 112 : 210) + (hash(i * 4) - 0.5) * 44, sy = 50 + hash(i * 6) * 50, sl2 = 6 + hash(i) * 12; HG.fillStyle = 'rgba(40,26,14,0.7)'; HG.fillRect(Math.round(sx), Math.round(sy), 1, Math.round(sl2)); }
    for (i = 0; i < 26; i++) { HG.fillStyle = 'rgba(230,200,160,0.35)'; HG.fillRect(Math.round((i % 2 ? 112 : 210) + (hash(i * 13) - 0.5) * 50), Math.round(40 + hash(i * 17) * 70), 1, 1); }
    var rim = HG.createLinearGradient(260, 0, 140, 0); rim.addColorStop(0, 'rgba(255,170,90,0.22)'); rim.addColorStop(1, 'rgba(255,170,90,0)'); HG.fillStyle = rim; HG.fillRect(0, 0, W, H);
    HG.globalCompositeOperation = 'source-over';
    g.drawImage(HC, 0, 0);
    var vg = g.createRadialGradient(160, 90, 50, 160, 90, 190); vg.addColorStop(0, 'rgba(0,0,0,0)'); vg.addColorStop(1, 'rgba(0,0,0,0.65)'); g.fillStyle = vg; g.fillRect(0, 0, W, H);
  };
  S.carousel = function (g, t) { sky(g, '#07050a', '#1c1220', 0, H); A.P.carousel(g, { x: 110, spd: 3, victim: true }, t); R(g, 0, 140, W, 40, '#120e12'); var gr = g.createRadialGradient(160, 80, 10, 160, 80, 140); gr.addColorStop(0, 'rgba(200,140,60,0.25)'); gr.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = gr; g.fillRect(0, 0, W, H); };
  S.mirror_face = function (g, t) { R(g, 0, 0, W, H, '#0a0a10'); for (var i = 0; i < 5; i++) { var x = 20 + i * 60; R(g, x, 30, 40, 120, '#2a2418'); R(g, x + 3, 33, 34, 114, '#111620'); g.save(); g.beginPath(); g.rect(x + 3, 33, 34, 114); g.clip(); A.person(g, x + 20, 150, Object.assign({ dir: i % 2 ? 1 : -1 }, A.ELIAS), t); if (i === 2) { A.killer(g, x + 20, 150, t, { jitter: true }); } g.restore(); } };
  S.asylum = function (g, t) {
    sky(g, '#050506', '#161a1a', 0, H); moon(g, 270, 26, 7);
    var c = '#151a16', d = '#0e120f', hi = '#222a24';
    function wing(x, w, y) { R(g, x, y, w, 150 - y, c); R(g, x, y, w, 1, hi); g.fillStyle = d; g.beginPath(); g.moveTo(x - 3, y); g.lineTo(x + 6, y - 10); g.lineTo(x + w - 6, y - 10); g.lineTo(x + w + 3, y); g.fill();
      for (var wx = x + 6; wx < x + w - 8; wx += 14) for (var wy = y + 8; wy < 140; wy += 22) { var lit = hash(wx * 7 + wy) > 0.88; R(g, wx, wy + 3, 8, 11, lit ? '#4a4626' : '#070907'); g.fillStyle = lit ? '#4a4626' : '#070907'; g.beginPath(); g.arc(wx + 4, wy + 3, 4, Math.PI, 0); g.fill(); for (var b = 1; b < 4; b++) R(g, wx + b * 2, wy, 1, 14, '#1c221d'); R(g, wx - 1, wy + 14, 10, 1, hi); } }
    wing(20, 100, 70); wing(200, 100, 70);
    R(g, 120, 46, 80, 104, c); R(g, 120, 46, 80, 1, hi); g.fillStyle = d; g.beginPath(); g.moveTo(114, 46); g.lineTo(160, 18); g.lineTo(206, 46); g.fill();
    R(g, 150, 4, 20, 20, d); g.beginPath(); g.moveTo(147, 6); g.lineTo(160, -6); g.lineTo(173, 6); g.fill(); E(g, 160, 32, 6, 6, '#1e2420'); E(g, 160, 32, 4.5, 4.5, '#3a3a2c'); R(g, 160, 29, 1, 3, '#0a0a08'); R(g, 160, 32, 3, 1, '#0a0a08');
    R(g, 60, 52, 5, 18, d); R(g, 250, 50, 5, 20, d); R(g, 134, 30, 4, 14, d);
    R(g, 148, 112, 24, 38, '#0a0c0a'); g.fillStyle = '#0a0c0a'; g.beginPath(); g.arc(160, 112, 12, Math.PI, 0); g.fill(); R(g, 159, 102, 1, 48, '#1a201b');
    for (var wx = 128; wx < 196; wx += 18) if (wx < 146 || wx > 172) for (var wy = 60; wy < 140; wy += 24) R(g, wx, wy, 8, 12, hash(wx + wy) > 0.85 ? '#4a4626' : '#070907');
    R(g, 140, 146, 40, 4, '#1a1e1a');
    trees(g, 0, 152, '#060807', 300, 0.42); A.P.fence(g, { x: 0, w: 320 }); R(g, 0, 150, W, 30, '#0a0c0a');
  };
  S.cinema_fire = function (g, t) { R(g, 0, 0, W, H, '#1a0806'); A.P.screen(g, { x: 60, w: 200, on: true }, t); A.P.fire(g, { x: 0, w: 320, h: 34 }, t); A.P.smoke(g, { x: 0, w: 320 }, t); A.P.seats(g, { x: 20, n: 20 }); };
  S.reyes_apt = function (g, t) { R(g, 0, 0, W, H, '#1c1820'); A.P.window(g, { x: 230, y: 30, w: 50, h: 60 }, t); A.P.table(g, { x: 60, w: 60 }); A.P.chair(g, { x: 130 }); R(g, 150, 146, 20, 4, '#3a3030'); A.P.cassette(g, { x: 90 }, t); R(g, 0, 150, W, 30, '#141018'); R(g, 80, 118, 14, 8, '#c8c0a8'); };
  S.water_tank = function (g, t) { R(g, 0, 0, W, H, '#0e1414'); A.P.tank(g, { x: 110, w: 100, level: 0.6 + Math.sin(t * 0.2) * 0.05, person: true }, t); A.P.pipes(g, { x: 20, n: 4 }); A.P.pipes(g, { x: 260, n: 4 }); R(g, 0, 144, W, 36, '#0c1010'); };
  S.monitors = function (g, t) { R(g, 0, 0, W, H, '#070707'); A.P.monitors(g, { x: 40, cols: 12, rows: 6 }, t); g.save(); g.translate(0, -20); g.restore(); };
  S.archive = function (g, t) { R(g, 0, 0, W, H, '#0e0b0a'); for (var i = 0; i < 8; i++) A.P.tapeshelf(g, { x: i * 40, w: 36 }, t); var gr = g.createRadialGradient(160, 100, 10, 160, 100, 120); gr.addColorStop(0, 'rgba(0,0,0,0)'); gr.addColorStop(1, 'rgba(0,0,0,0.85)'); g.fillStyle = gr; g.fillRect(0, 0, W, H); A.P.bulb(g, { x: 160, y: 40 }, t); };
  S.dock_final = function (g, t) { S.lake(g, t); A.person(g, 90, 140, Object.assign({ dir: 1 }, A.HALLOWAY), t); A.person(g, 30, 140, Object.assign({ dir: 1, gun: true }, A.ELIAS), t); };
  S.dawn = function (g, t) { sky(g, '#2a3046', '#c08a6a', 0, 110); var gr = g.createRadialGradient(240, 110, 4, 240, 110, 120); gr.addColorStop(0, 'rgba(255,210,150,0.8)'); gr.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = gr; g.fillRect(0, 0, W, H); trees(g, 0, 108, '#2a2630', 50, 0.6); R(g, 0, 108, W, 72, '#5a5060'); for (var i = 0; i < 40; i++) R(g, hash(i) * W + Math.sin(t + i) * 4, 112 + hash(i + 4) * 60, 8, 1, '#a08a88'); A.P.dock(g, { x: 0, w: 140 }); A.person(g, 110, 140, Object.assign({ dir: 1 }, A.ELIAS, { hat: false, coat: '#3a3028' }), t); A.child(g, 260, 136, { drip: false }, t); var gg = g.createRadialGradient(260, 122, 0, 260, 122, 26); gg.addColorStop(0, 'rgba(255,250,235,' + (0.32 + Math.sin(t) * 0.08) + ')'); gg.addColorStop(1, 'rgba(255,250,235,0)'); g.fillStyle = gg; g.fillRect(230, 92, 60, 60); };
  S.killer_close = function (g, t) {
    R(g, 0, 0, W, H, '#020202'); var j = Math.random() < 0.2 ? (Math.random() * 6 - 3) : 0, cx = 160 + j;
    // hood
    var hg = g.createRadialGradient(cx, 80, 20, cx, 96, 110); hg.addColorStop(0, '#16120f'); hg.addColorStop(1, '#030303'); g.fillStyle = hg;
    g.beginPath(); g.moveTo(cx - 70, H); g.bezierCurveTo(cx - 80, 100, cx - 66, 22, cx, 16); g.bezierCurveTo(cx + 66, 22, cx + 80, 100, cx + 70, H); g.closePath(); g.fill();
    g.strokeStyle = 'rgba(40,32,28,0.6)'; g.lineWidth = 1; for (var i = 0; i < 5; i++) { g.beginPath(); g.moveTo(cx - 60 + i * 4, 60 + i * 18); g.quadraticCurveTo(cx - 52 + i * 3, 110, cx - 58 + i * 5, H); g.stroke(); g.beginPath(); g.moveTo(cx + 60 - i * 4, 60 + i * 18); g.quadraticCurveTo(cx + 52 - i * 3, 110, cx + 58 - i * 5, H); g.stroke(); }
    // shadowed head inside the hood
    E(g, cx, 92, 44, 58, '#060505');
    function face() { g.beginPath(); g.moveTo(cx, 42); g.bezierCurveTo(cx + 34, 42, cx + 40, 74, cx + 36, 98); g.bezierCurveTo(cx + 32, 124, cx + 16, 140, cx, 142); g.bezierCurveTo(cx - 16, 140, cx - 32, 124, cx - 36, 98); g.bezierCurveTo(cx - 40, 74, cx - 34, 42, cx, 42); g.closePath(); }
    g.save(); face(); g.clip();
    var mg = g.createRadialGradient(cx - 8, 76, 6, cx, 92, 56); mg.addColorStop(0, '#e6e0d0'); mg.addColorStop(0.6, '#c4bca8'); mg.addColorStop(1, '#5a5448'); g.fillStyle = mg; g.fillRect(cx - 40, 40, 80, 104);
    var sh = g.createLinearGradient(0, 40, 0, 70); sh.addColorStop(0, 'rgba(0,0,0,0.55)'); sh.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = sh; g.fillRect(cx - 40, 40, 80, 30);
    // brow ridge + nose shading
    g.fillStyle = 'rgba(60,54,44,0.35)'; g.beginPath(); g.moveTo(cx - 2, 84); g.quadraticCurveTo(cx - 6, 102, cx - 8, 110); g.lineTo(cx + 2, 110); g.quadraticCurveTo(cx + 1, 98, cx + 2, 84); g.fill();
    E(g, cx - 4, 111, 6, 2.5, 'rgba(50,44,36,0.45)');
    // cracks and stains
    g.strokeStyle = 'rgba(40,34,28,0.7)'; g.lineWidth = 0.8; g.beginPath(); g.moveTo(cx + 14, 44); g.lineTo(cx + 10, 56); g.lineTo(cx + 16, 64); g.lineTo(cx + 11, 74); g.moveTo(cx + 10, 56); g.lineTo(cx + 3, 60); g.stroke();
    g.fillStyle = 'rgba(90,20,14,0.5)'; E(g, cx - 22, 120, 4, 6, 'rgba(90,20,14,0.45)'); R(g, cx - 23, 124, 1, 10, 'rgba(90,20,14,0.5)'); R(g, cx - 20, 124, 1, 6, 'rgba(90,20,14,0.4)');
    g.restore();
    // eye holes (angled almonds)
    for (var sd = -1; sd <= 1; sd += 2) {
      var ex = cx + sd * 15, ey = 84; g.fillStyle = '#000'; g.beginPath(); g.moveTo(ex - sd * 11, ey - 1); g.quadraticCurveTo(ex, ey - 10, ex + sd * 10, ey + 3); g.quadraticCurveTo(ex, ey + 8, ex - sd * 11, ey - 1); g.fill();
      g.strokeStyle = 'rgba(30,26,20,0.8)'; g.lineWidth = 1; g.stroke();
      if (Math.sin(t * 2) > 0.8) { E(g, ex + sd, ey + 1, 1.6, 1.2, '#ff2010'); var rg = g.createRadialGradient(ex, ey, 0, ex, ey, 8); rg.addColorStop(0, 'rgba(255,30,10,0.4)'); rg.addColorStop(1, 'rgba(255,0,0,0)'); g.fillStyle = rg; g.fillRect(ex - 8, ey - 8, 16, 16); }
    }
    // stitched mouth
    g.strokeStyle = '#2a2420'; g.lineWidth = 1.2; g.beginPath(); g.moveTo(cx - 14, 124); g.quadraticCurveTo(cx, 127, cx + 14, 123); g.stroke();
    g.lineWidth = 1; for (i = 0; i < 8; i++) { var sx = cx - 12 + i * 3.4, sy = 124.5 + Math.sin(i / 7 * Math.PI) * 1.2; g.beginPath(); g.moveTo(sx - 1, sy - 3); g.lineTo(sx + 1, sy + 3); g.stroke(); }
  };
  S.tape_closeup = function (g, t, p) {
    R(g, 0, 0, W, H, '#0c0a08'); R(g, 70, 40, 180, 110, '#141414'); R(g, 80, 50, 160, 40, '#c8c0a8'); R(g, 80, 58, 160, 1, '#8a8070'); R(g, 80, 70, 160, 1, '#8a8070');
    g.fillStyle = '#7a1010'; g.font = 'bold 13px monospace'; g.textAlign = 'center'; g.fillText((p && p.label) || 'NO. 001', 160, 68); g.textAlign = 'left';
    R(g, 110, 100, 100, 30, '#0a0a0a'); for (var k = 0; k < 2; k++) { var cx = 130 + k * 60; E(g, cx, 115, 11, 11, '#3a2a1a'); g.save(); g.translate(cx, 115); g.rotate(t * 3); for (var s = 0; s < 6; s++) { g.rotate(1.047); g.fillStyle = '#ddd'; g.fillRect(-1, -7, 2, 4); } g.restore(); E(g, cx, 115, 3, 3, '#ddd'); }
  };
  function bz(a, b, c, d, u) { var m = 1 - u; return m * m * m * a + 3 * m * m * u * b + 3 * m * u * u * c + u * u * u * d; }
  S.eye = function (g, t) {
    var sg = g.createRadialGradient(160, 92, 30, 160, 92, 190); sg.addColorStop(0, '#3e2a22'); sg.addColorStop(0.6, '#1a100c'); sg.addColorStop(1, '#030202'); g.fillStyle = sg; g.fillRect(0, 0, W, H);
    for (var i = 0; i < 260; i++) R(g, hash(i) * W, hash(i + 3) * H, 1, 1, 'rgba(0,0,0,' + (0.15 + hash(i * 7) * 0.2) + ')');
    var o = Math.max(0.03, Math.min(1, Math.sin(t * 0.8) * 1.4)), cx = 160, cy = 94, hw = 98, up = 46 * o, dn = 30 * o;
    var U = [cx - hw, cx - hw * 0.5, cx + hw * 0.42, cx + hw], UY = [cy + 5, cy - up * 1.3, cy - up * 1.34, cy - 3], L = [cx + hw, cx + hw * 0.5, cx - hw * 0.45, cx - hw], LY = [cy - 3, cy + dn * 1.25, cy + dn * 1.3, cy + 5];
    function shape() { g.beginPath(); g.moveTo(U[0], UY[0]); g.bezierCurveTo(U[1], UY[1], U[2], UY[2], U[3], UY[3]); g.bezierCurveTo(L[1], LY[1], L[2], LY[2], L[3], LY[3]); g.closePath(); }
    // brow crease and under-eye bags
    g.strokeStyle = 'rgba(8,4,3,0.55)'; g.lineWidth = 2; g.beginPath(); g.moveTo(cx - hw - 6, cy - 6); g.bezierCurveTo(cx - 50, cy - 46 * 1.55 - 6, cx + 46, cy - 46 * 1.6 - 6, cx + hw + 8, cy - 12); g.stroke();
    g.strokeStyle = 'rgba(8,4,3,0.35)'; g.lineWidth = 1; g.beginPath(); g.moveTo(cx - hw + 10, cy + 30); g.quadraticCurveTo(cx, cy + 50, cx + hw - 6, cy + 26); g.stroke();
    g.save(); shape(); g.clip();
    var sc = g.createRadialGradient(cx, cy - 4, 8, cx, cy, hw); sc.addColorStop(0, '#ece4d8'); sc.addColorStop(0.55, '#d4c6b4'); sc.addColorStop(1, '#8a5a50'); g.fillStyle = sc; g.fillRect(cx - hw, cy - 70, hw * 2, 140);
    g.lineWidth = 0.7;
    for (i = 0; i < 14; i++) {
      var side = i % 2 ? 1 : -1, x = cx + side * (hw - 2), y = cy + (hash(i) - 0.5) * 30, a = side > 0 ? Math.PI : 0;
      g.strokeStyle = 'rgba(' + (150 + hash(i + 1) * 60 | 0) + ',20,24,' + (0.35 + hash(i + 2) * 0.35) + ')'; g.beginPath(); g.moveTo(x, y);
      for (var sgm = 0; sgm < 9; sgm++) { a += (hash(i * 11 + sgm) - 0.5) * 0.9; x += Math.cos(a) * 6; y += Math.sin(a) * 4; g.lineTo(x, y); if (sgm === 4) { g.moveTo(x, y); g.lineTo(x + Math.cos(a + 0.9) * 8, y + Math.sin(a + 0.9) * 6); g.moveTo(x, y); } }
      g.stroke();
    }
    var ix = cx + Math.sin(t * 0.9) * 14 + (Math.random() < 0.03 ? Math.random() * 8 - 4 : 0), iy = cy - 3, ir = 31;
    var ig = g.createRadialGradient(ix, iy, 3, ix, iy, ir); ig.addColorStop(0, '#2a1a08'); ig.addColorStop(0.32, '#7a5a26'); ig.addColorStop(0.7, '#4e3416'); ig.addColorStop(0.93, '#2a1a0a'); ig.addColorStop(1, '#100804');
    g.fillStyle = ig; g.beginPath(); g.arc(ix, iy, ir, 0, 6.2832); g.fill();
    for (i = 0; i < 64; i++) { var an = i / 64 * 6.2832 + hash(i) * 0.05, r0 = 9 + hash(i + 5) * 4, r1 = ir - 2 - hash(i + 9) * 6; g.strokeStyle = i % 3 ? 'rgba(190,140,70,' + (0.18 + hash(i) * 0.2) + ')' : 'rgba(20,10,4,0.45)'; g.beginPath(); g.moveTo(ix + Math.cos(an) * r0, iy + Math.sin(an) * r0); g.lineTo(ix + Math.cos(an + 0.04) * r1, iy + Math.sin(an + 0.04) * r1); g.stroke(); }
    var pr = 10 + Math.sin(t * 1.3) * 3; g.fillStyle = '#030202'; g.beginPath(); g.arc(ix, iy, pr, 0, 6.2832); g.fill();
    E(g, ix - 10, iy - 11, 5, 3.5, 'rgba(255,255,255,0.85)'); E(g, ix + 9, iy + 7, 2, 1.5, 'rgba(255,255,255,0.45)');
    var ls = g.createLinearGradient(0, cy - up * 1.05, 0, cy - up * 0.15); ls.addColorStop(0, 'rgba(30,10,8,0.85)'); ls.addColorStop(1, 'rgba(30,10,8,0)'); g.fillStyle = ls; g.fillRect(cx - hw, cy - 70, hw * 2, 70);
    g.restore();
    g.strokeStyle = 'rgba(220,130,120,0.35)'; g.lineWidth = 1; g.beginPath(); g.moveTo(L[0], LY[0] + 1.5); g.bezierCurveTo(L[1], LY[1] + 1.5, L[2], LY[2] + 1.5, L[3], LY[3] + 1.5); g.stroke();
    g.strokeStyle = '#100604'; g.lineWidth = 2.6; shape(); g.stroke();
    g.lineWidth = 1.2; g.strokeStyle = '#0a0403';
    for (i = 1; i < 30; i++) { var u = i / 30, lx = bz(U[0], U[1], U[2], U[3], u), ly = bz(UY[0], UY[1], UY[2], UY[3], u), ln = (4 + Math.sin(u * Math.PI) * 6) * (0.6 + o * 0.4), la = -1.57 + (u - 0.5) * 1.6; g.beginPath(); g.moveTo(lx, ly); g.quadraticCurveTo(lx + Math.cos(la) * ln * 0.5, ly + Math.sin(la) * ln * 0.7, lx + Math.cos(la + 0.4) * ln, ly + Math.sin(la) * ln); g.stroke(); }
    for (i = 2; i < 18; i++) { u = i / 20; lx = bz(L[0], L[1], L[2], L[3], u); ly = bz(LY[0], LY[1], LY[2], LY[3], u); g.beginPath(); g.moveTo(lx, ly); g.lineTo(lx + (u - 0.5) * 2, ly + 2.5 + Math.sin(u * Math.PI) * 2); g.stroke(); }
  };
  S.halloway_house = function (g, t) {
    sky(g, '#050608', '#141820', 0, H); moon(g, 60, 30, 6);
    var c = '#131318', d = '#0c0c10', hi = '#1e1e26', tr = '#2a2a30';
    R(g, 100, 62, 130, 88, c); for (var y = 66; y < 150; y += 4) R(g, 100, y, 130, 1, d);
    g.fillStyle = d; g.beginPath(); g.moveTo(92, 64); g.lineTo(165, 18); g.lineTo(238, 64); g.lineTo(232, 66); g.lineTo(165, 24); g.lineTo(98, 66); g.fill();
    g.fillStyle = c; g.beginPath(); g.moveTo(98, 64); g.lineTo(165, 24); g.lineTo(232, 64); g.fill();
    R(g, 196, 26, 10, 26, d); R(g, 194, 24, 14, 3, hi);
    E(g, 165, 46, 6, 6, tr); E(g, 165, 46, 4.5, 4.5, '#0a0a0c'); R(g, 165, 41, 1, 10, tr); R(g, 160, 46, 10, 1, tr);
    for (var k = 0; k < 4; k++) { var wx = 110 + k * 30; if (k === 1 || k === 2) continue; R(g, wx - 2, 74, 16, 20, tr); R(g, wx, 76, 12, 16, k === 3 ? '#4a4020' : '#08080a'); R(g, wx + 5, 76, 1, 16, tr); R(g, wx, 83, 12, 1, tr); R(g, wx - 3, 94, 18, 2, hi); }
    R(g, 150, 70, 30, 24, tr); R(g, 152, 72, 26, 20, '#4a4020'); R(g, 164, 72, 1, 20, tr); R(g, 152, 81, 26, 1, tr); g.fillStyle = 'rgba(20,16,10,0.6)'; g.fillRect(152, 72, 9, 20);
    R(g, 96, 108, 138, 4, hi); g.fillStyle = d; g.beginPath(); g.moveTo(94, 108); g.lineTo(236, 108); g.lineTo(230, 102); g.lineTo(100, 102); g.fill();
    for (k = 0; k < 6; k++) R(g, 102 + k * 25, 112, 3, 38, tr);
    R(g, 154, 116, 20, 34, '#1a1410'); R(g, 156, 118, 7, 13, '#120e0a'); R(g, 165, 118, 7, 13, '#120e0a'); R(g, 170, 133, 1, 2, '#6a5a3a');
    R(g, 100, 128, 130, 1, tr); for (k = 0; k < 26; k++) R(g, 104 + k * 5, 128, 1, 22, '#1a1a20');
    R(g, 148, 148, 32, 2, hi); R(g, 144, 150, 40, 3, d);
    trees(g, 0, 150, '#060806', 70, 0.8); R(g, 0, 150, W, 30, '#0a0a0a'); A.P.car(g, { x: 10, lights: true, c: '#2a2218' }); rain(g, t, 60, 0.2); };
  S.interrogation = function (g, t) { R(g, 0, 0, W, H, '#1c1c1a'); A.P.bulb(g, { x: 160, y: 40, swing: 3 }, t); R(g, 100, 120, 120, 6, '#2a2a28'); R(g, 106, 126, 4, 30, '#222'); R(g, 210, 126, 4, 30, '#222'); A.person(g, 90, 156, Object.assign({ dir: 1 }, A.ELIAS), t); A.person(g, 230, 156, Object.assign({ dir: -1 }, A.LOU), t); var gr = g.createRadialGradient(160, 60, 10, 160, 100, 140); gr.addColorStop(0, 'rgba(0,0,0,0)'); gr.addColorStop(1, 'rgba(0,0,0,0.85)'); g.fillStyle = gr; g.fillRect(0, 0, W, H); };
  S.credits = function (g, t) { R(g, 0, 0, W, H, '#000'); staticNoise(g, 0.08); };
  A.S = S;
  A.drawShot = function (g, name, t, p) { (S[name] || S.black)(g, t, p); };
  return A;
})();
