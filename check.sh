#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
a="$work/a.csv"
b="$work/b.csv"
./shaftscope demo 1800 > "$a"
./shaftscope demo 2400 > "$b"
./shaftscope compare "$a" 1800 "$b" 2400 > "$work/result"
awk -F, '
NR==2 && $1=="1x" && $2==30 && $3==40 && $4>.084 && $5<.086 && $5>.084 && $4<.086 {a=1}
NR==3 && $1=="2x" && $2==60 && $3==80 {b=1}
NR==4 && $2>92.8 && $2<93.2 && $4>.055 && $4<.058 {c=1}
END{exit !(a && b && c)}' "$work/result"
sed '20d' "$a" > "$work/gap"
if ./shaftscope spectrum "$work/gap" 2>/dev/null; then exit 1; fi
if ./shaftscope demo nan 2>/dev/null; then exit 1; fi
echo "Replay and malformed input tests passed"
