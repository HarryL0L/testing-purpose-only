# js2gd

Translates the web build's `art.js` (Canvas2D procedural art) into `godot/art/art.gd`.

    cd godot/tools/js2gd && npm install acorn@8
    node tx.js ../../../app/src/main/assets/www/js/art.js ../../art/art.gd

The output draws through `gfx/ctx.gd`, a Canvas2D-style layer over Godot's RenderingServer.
`tools/preview.tscn` renders rooms and cutscene shots to PNG for side-by-side checks.
