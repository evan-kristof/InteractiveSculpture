#!/usr/bin/env bash
# Make the demo film: render the simulator's scripted demo, mix its soundtrack, and cut
# docs/media/demo.mp4, the preview GIF and the stills from it.
#
#   tools/render/film.sh [work directory]        (default: build/film)
#
#   SHARDS=4          browsers rendering side by side (default: 4)
#   SKIP_RENDER=1     reuse the frames already in the work directory
#
# Needs Node 18+ with Playwright and Chromium, Python 3 with numpy, and ffmpeg.
# About half an hour on four cores without a GPU; the frames take about 6 GB.
set -euo pipefail

repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
work="${1:-$repo/build/film}"
media="$repo/docs/media"
fps=30
mkdir -p "$work" "$media"

if [[ -z "${SKIP_RENDER:-}" ]]; then
  node "$repo/tools/render/render.mjs" --out "$work" --fps "$fps" --shards "${SHARDS:-4}"
fi
python3 "$repo/tools/audio/mix.py" "$work/sounds.json" "$work/soundtrack.wav"

length="$(python3 -c "import json,sys; print(json.load(open(sys.argv[1]))['duration'])" "$work/sounds.json")"
fade_at="$(python3 -c "print($length - 0.8)")"
quiet() { ffmpeg -hide_banner -loglevel error -y "$@"; }

# The film. H.264 in yuv420p plays everywhere; faststart lets it begin before it has loaded.
# The scene's film grain is different in every frame, which no codec can compress: left in,
# the file is nine times the size. A light denoise takes most of it out again.
quiet -framerate "$fps" -i "$work/frames/%06d.png" -i "$work/soundtrack.wav" \
  -vf "hqdn3d=3:2:8:6,fade=t=out:st=$fade_at:d=0.8,format=yuv420p" -af "afade=t=out:st=$fade_at:d=0.8" \
  -c:v libx264 -preset slow -crf 24 -x264-params aq-mode=3 -profile:v high -level 4.1 \
  -c:a aac -b:a 160k -movflags +faststart -shortest "$media/demo.mp4"

# Stills, by time in seconds.
still() {  # name seconds
  local frame
  frame="$(python3 -c "print('%06d' % round($2 * $fps))")"
  quiet -i "$work/frames/$frame.png" -q:v 3 "$media/$1.jpg"
}
still still-loaded 8.8
still still-warning 23.0
still still-buckled 30.5
still still-collapse 36.2
still still-heal 42.6
still poster 23.0

# The preview for the README: the four turning points, silent, and small enough to load
# quickly (a GIF, because that is what every Markdown viewer animates).
cuts="between(t,5.9,9.0)+between(t,27.2,29.8)+between(t,34.2,37.2)+between(t,41.1,43.5)"
quiet -framerate "$fps" -i "$work/frames/%06d.png" \
  -vf "hqdn3d=4:3:12:9,select='$cuts',setpts=N/($fps*TB),fps=10,scale=560:-1:flags=lanczos,split[a][b];[a]palettegen=max_colors=96:stats_mode=diff[p];[b][p]paletteuse=dither=bayer:bayer_scale=5:diff_mode=rectangle" \
  "$media/demo.gif"

ls -l "$media"
