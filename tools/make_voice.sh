#!/usr/bin/env bash
# Turns a recording into a clip for the DualShock 4 speaker (main/voices/):
#   tools/make_voice.sh recording.wav main/voices/classic.sbc
# SBC, mono, 32 kHz, bitpool 12: 32 bytes per 4 ms. Needs ffmpeg.
set -euo pipefail
input=$1
output=$2
REPORT_SIZE=128 # Four frames; a clip must fill its last report.

silence_cut="silenceremove=start_periods=1:start_threshold=-45dB"
# The speaker is tiny: no bass, and even loudness so that speech carries.
ffmpeg -v error -y -i "$input" -ac 1 -ar 32000 -af "$silence_cut,areverse,$silence_cut,areverse,\
highpass=f=250,lowpass=f=9000,aresample=32000,acompressor=threshold=-20dB:ratio=3:attack=5:release=60:makeup=3,\
alimiter=limit=0.75:level=false,adelay=32,apad=pad_dur=0.06" -c:a sbc -b:a 64000 -f sbc "$output"
truncate -s $(($(stat -c %s "$output") / REPORT_SIZE * REPORT_SIZE)) "$output"
