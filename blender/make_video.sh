#!/bin/bash
# make_video.sh frames_dir out.mp4 : glow, light grade, 1080x1920, loop repeated 3x
ffmpeg -v error -y -framerate 24 -stream_loop 2 -i "$1/%04d.png" -filter_complex \
"format=gbrp,split[a][b];[b]curves=all='0/0 0.6/0 1/0.8',gblur=sigma=14[g];[a][g]blend=all_mode=screen:all_opacity=0.5,format=gbrp,eq=contrast=1.03,vignette=PI/7,scale=1080:1920:flags=lanczos,unsharp=5:5:0.4,format=yuv420p" \
-c:v libx264 -crf 17 -preset slow -movflags +faststart "$2"
