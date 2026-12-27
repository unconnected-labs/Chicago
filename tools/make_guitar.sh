#!/bin/sh
# the 6 guitar recordings as IMA ADPCM, only once. fmod keeps that packed in
# memory and can start anywhere for free, streaming the orignals hitched like
# 25ms every pluck. needs ffmpeg
#   tools/make_guitar.sh [game_dir]
set -eu
game=${1:-$(cd "$(dirname "$0")/../.." && pwd)}
out="$game/.chicago_export/guitar"
mkdir -p "$out"
for s in e a d g b ee; do
    ffmpeg -nostdin -v error -y -i "$game/Sounds/Guitar/guitar_fix_${s}_string.ogg" \
        -ac 1 -c:a adpcm_ima_wav "$out/$s.wav"
done
