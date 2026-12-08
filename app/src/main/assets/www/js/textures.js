// Procedurally generated dark textures for the on-screen controls (rusted iron / scratched bakelite).
(function () {
  function rnd(s) { return function () { s = (s * 16807) % 2147483647; return (s - 1) / 2147483646; }; }
  function make(seed, base, rust) {
    var c = document.createElement('canvas'); c.width = c.height = 96;
    var g = c.getContext('2d'), r = rnd(seed), img = g.createImageData(96, 96), d = img.data;
    for (var i = 0; i < 96 * 96; i++) {
      var n = r() * 18 - 9, x = i % 96, y = (i / 96) | 0;
      var grain = Math.sin(x * 0.35 + Math.sin(y * 0.08) * 3) * 4;
      d[i * 4] = base[0] + n + grain; d[i * 4 + 1] = base[1] + n + grain * 0.8; d[i * 4 + 2] = base[2] + n + grain * 0.7; d[i * 4 + 3] = 255;
    }
    g.putImageData(img, 0, 0);
    // rust blotches
    for (var k = 0; k < 14; k++) {
      var bx = r() * 96, by = r() * 96, br = 3 + r() * 10;
      var gr = g.createRadialGradient(bx, by, 0, bx, by, br);
      gr.addColorStop(0, rust); gr.addColorStop(1, 'rgba(0,0,0,0)');
      g.fillStyle = gr; g.fillRect(bx - br, by - br, br * 2, br * 2);
    }
    // scratches
    g.strokeStyle = 'rgba(255,240,230,0.05)'; g.lineWidth = 1;
    for (k = 0; k < 18; k++) {
      var sx = r() * 96, sy = r() * 96, a = r() * 6.28, l = 4 + r() * 22;
      g.beginPath(); g.moveTo(sx, sy); g.lineTo(sx + Math.cos(a) * l, sy + Math.sin(a) * l); g.stroke();
    }
    // dried blood specks
    for (k = 0; k < 6; k++) { g.fillStyle = 'rgba(90,8,8,' + (0.25 + r() * 0.3) + ')'; g.fillRect(r() * 96, r() * 96, 1 + r() * 2, 1 + r() * 2); }
    return c.toDataURL();
  }
  window.applyControlTextures = function () {
    var iron = make(1337, [24, 19, 20], 'rgba(70,28,14,0.35)');
    var bake = make(4242, [20, 14, 15], 'rgba(60,10,10,0.3)');
    document.querySelectorAll('.dp').forEach(function (e) { e.style.backgroundImage = 'url(' + iron + ')'; });
    document.querySelectorAll('.btn,.pbtn').forEach(function (e) { e.style.backgroundImage = 'url(' + bake + ')'; });
  };
})();
