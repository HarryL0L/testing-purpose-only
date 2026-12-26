#!/bin/bash
# make_video.sh frames_dir out.mp4 [ao_dir] : film-style finish, 1080x1920, loop repeated 3x
# With ao_dir, contact shadows (see render_ao.py) are multiplied into folds and creases first.
IN=(-framerate 24 -stream_loop 2 -i "$1/%04d.png"); SRC="[0]format=gbrp,scale=1080:1920:flags=lanczos"
if [ -n "$3" ]; then
  IN+=(-framerate 24 -stream_loop 2 -i "$3/%04d.png")
  SRC="[0]format=gbrp,scale=1080:1920:flags=lanczos[c];[1]format=gbrp,scale=1080:1920:flags=lanczos[o];[c][o]blend=all_mode=multiply:all_opacity=0.35,format=gbrp"
fi
# faint glow + faint horizontal light streak, soft contrast, colour fringe, sharpen, vignette, grain
FX="split=3[a][b][s];[b]curves=all='0/0 0.7/0 1/0.7',gblur=sigma=22[g];\
[s]curves=all='0/0 0.75/0 1/0.8',gblur=sigma=90:sigmaV=2[k];\
[a][g]blend=all_mode=screen:all_opacity=0.25,format=gbrp[x];[x][k]blend=all_mode=screen:all_opacity=0.22,format=gbrp,\
curves=all='0/0 0.25/0.235 0.5/0.52 0.75/0.79 1/1',rgbashift=rh=1:bh=-1,unsharp=5:5:0.6,vignette=PI/6,noise=alls=5:allf=t,format=yuv420p"
if [[ "$2" == *.png ]]; then ffmpeg -v error -y "${IN[@]}" -filter_complex "$SRC,${FX%,format=yuv420p}" -frames:v 1 "$2"
else ffmpeg -v error -y "${IN[@]}" -filter_complex "$SRC,$FX" -c:v libx264 -crf 17 -preset slow -movflags +faststart "$2"; fi
