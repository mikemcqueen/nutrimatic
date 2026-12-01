#!/usr/bin/env bash
set -euo pipefail

pair_prior=$(realpath "$1")
make_p1_index=$(realpath "$2")
test_dir=$(mktemp -d "${TMPDIR:-/tmp}/nutrimatic-pair-prior.XXXXXX")

cleanup() {
  rm -rf "$test_dir"
}
trap cleanup EXIT
cd "$test_dir"

fail() {
  echo "FAIL: $*" >&2
  exit 1
}

# npy FILE WIDTH VALUES...: a 1-D little-endian .npy file of WIDTH-byte
# unsigned integers, WIDTH 1, 2 or 4.
npy() {
  local file=$1 width=$2
  shift 2
  local descr='<u4'
  (( width == 2 )) && descr='<u2'
  (( width == 1 )) && descr='|u1'
  local header="{'descr': '$descr', 'fortran_order': False, 'shape': ($#,), }"
  while (( (10 + ${#header} + 1) % 64 != 0 )); do header+=' '; done
  header+=$'\n'
  {
    printf '\x93NUMPY\x01\x00'
    printf "\\x$(printf %02x $(( ${#header} & 255 )))\\x$(printf %02x $(( ${#header} >> 8 )))"
    printf '%s' "$header"
    local value byte
    for value in "$@"; do
      for (( byte = 0; byte < width; ++byte )); do
        printf "\\x$(printf %02x $(( (value >> (8 * byte)) & 255 )))"
      done
    done
  } > "$file"
}

mkdir "$test_dir/p1"
cat > "$test_dir/p1/a.jsonl" <<'JSON'
{"pair": "pound,writer", "seq": 0, "logprobs": {"fwd": [{"YES": 0.9}, {"NO": 0.1}], "rvs": [{"NO": 0.3}, {"YES": 0.7}]}}
{"pair": "author,abelard", "seq": 1, "logprobs": {"fwd": [{"NO": 0.5}, {"YES": 0.5}], "rvs": [{"YES": 0.6}, {"NO": 0.4}]}}
JSON
"$make_p1_index" --threads 1 -d "$test_dir/p1" -o "$test_dir/p1.idx" ||
  fail "make-p1-index failed"

# Two answers, POUND and ABELARD; clue "American writer" -> POUND, and
# "Nine-darts code" with no answer. Its index, as cluer's build_index.py
# would write it: words american, code, darts, nine, writer.
mkdir "$test_dir/data"
printf '\x02\x00\x00\x00\x05POUND\x07ABELARD\x02\x00\x00\x00'\
'\x0fAmerican writer\x01\x00\x00\x00\x00\x00\x00\x00'\
'\x0fNine-darts code\x00\x00\x00\x00' > "$test_dir/data/cluedata"
index=$test_dir/data/index
mkdir "$index"
printf '%s\n' american code darts nine writer > "$index/tokens.txt"
printf '%s\n' POUND ABELARD > "$index/answers.txt"
npy "$index/postings.npy" 4 0 1 1 1 0
npy "$index/postings_start.npy" 4 0 1 2 3 4 5
npy "$index/clue_off.npy" 4 22 46
npy "$index/ref_start.npy" 4 0 1 1
npy "$index/refs.npy" 4 0
npy "$index/clue_words.npy" 1 2 3
npy "$index/pair_start.npy" 4 0 1 3 4 4 4
npy "$index/pair_high.npy" 4 4 2 3 3
npy "$index/pair_together.npy" 4 1 1 1 1
npy "$index/pair_adjacent.npy" 2 1 1 0 1
npy "$index/pair_adjacent_short.npy" 2 1 1 0 1
npy "$index/pair_min_words.npy" 1 2 3 3 3
npy "$index/pair_exact.npy" 1 1 0 0 0
size=$(stat -c %s "$test_dir/data/cluedata")
mtime=$(date -r "$test_dir/data/cluedata" +%s%N)
printf '{"version": 5, "source_size": %s, "source_mtime_ns": %s}\n' \
  "$size" "$mtime" > "$index/metadata.json"

printf '%s\n' pound,writer nine,darts abelard,author writer,pound \
  > "$test_dir/pairs"

actual=$("$pair_prior" --p1 "$test_dir/p1.idx" \
  --clues "$test_dir/data/cluedata" "$test_dir/pairs")
expected='3.800008 pound,writer
3.000000 nine,darts
1.550004 abelard,author'
[[ $actual == "$expected" ]] || fail "default scores are wrong: $actual"

actual=$("$pair_prior" --p1 "$test_dir/p1.idx" \
  --clues "$test_dir/data/cluedata" --prior-weights min=1,link=2,exact=5 \
  "$test_dir/pairs")
expected='2.700008 pound,writer
0.000000 nine,darts
0.500008 abelard,author'
[[ $actual == "$expected" ]] || fail "weighted scores are wrong: $actual"

actual=$("$pair_prior" --clues "$test_dir/data/cluedata" --features \
  "$test_dir/pairs")
expected='-1.000000 -1.000000   0   0  0  0  0  1  0  2  0 0 1 pound,writer
-1.000000 -1.000000   1   1  1  0  3  0  0  0  0 1 1 nine,darts
-1.000000 -1.000000   0   0  0  0  0  0  0  0  0 0 0 abelard,author'
[[ $actual == "$expected" ]] || fail "features are wrong: $actual"

indexes=(--p1 "$test_dir/p1.idx" --clues "$test_dir/data/cluedata")
printf '  2 abelard author\n10 pound writer\n5 nine darts\n' > "$test_dir/ranked"
actual=$("$pair_prior" "${indexes[@]}" --ranked "$test_dir/ranked")
expected='38 pound writer
15 nine darts
3 abelard author'
[[ $actual == "$expected" ]] || fail "--ranked is wrong: $actual"

actual=$("$pair_prior" "${indexes[@]}" --ranked --as-pairs -n 2 - \
  < "$test_dir/ranked")
[[ $actual == $'pound,writer\nnine,darts' ]] ||
  fail "--as-pairs -n is wrong: $actual"

printf 'mean=1\nexact=1\nadjacent=1\nadjacent-short=1\nlink=1\nlink-short=1\n' \
  > "$test_dir/manifest"
printf 'rare-answer=1\noptions=squared\n' >> "$test_dir/manifest"
actual=$("$pair_prior" "${indexes[@]}" --manifest "$test_dir/manifest" \
  --ranked "$test_dir/ranked")
expected='144 pound writer
45 nine darts
5 abelard author'
[[ $actual == "$expected" ]] || fail "options=squared is wrong: $actual"

{ cat "$test_dir/pairs"; seq 40000 | awk '{ print "w" $1 ",writer" }'; } \
  > "$test_dir/many"
for mode in --features '--prior-weights mean=1,link=2'; do
  # shellcheck disable=SC2086
  one=$("$pair_prior" "${indexes[@]}" $mode --threads 1 - < "$test_dir/many")
  # shellcheck disable=SC2086
  three=$("$pair_prior" "${indexes[@]}" $mode --threads 3 - \
    < "$test_dir/many")
  [[ $one == "$three" && $(wc -l <<< "$one") == 40003 ]] ||
    fail "$mode differs on 3 threads"
done
grep -vx writer,pound "$test_dir/many" | awk '{ print NR, $0 }' | tr , ' ' \
  > "$test_dir/many-ranked"
one=$("$pair_prior" "${indexes[@]}" --ranked --threads 1 \
  "$test_dir/many-ranked")
three=$("$pair_prior" "${indexes[@]}" --ranked --threads 3 \
  "$test_dir/many-ranked")
[[ $one == "$three" && $(wc -l <<< "$one") == 40003 ]] ||
  fail "--ranked differs on 3 threads"

printf '10 pound writer\n7 writer pound\n' > "$test_dir/dupe"
"$pair_prior" "${indexes[@]}" --ranked "$test_dir/dupe" 2> err &&
  fail "--ranked accepted a reversed duplicate"
grep -q 'line 2: duplicate pair' err || fail "no duplicate error: $(cat err)"

"$pair_prior" "${indexes[@]}" --prior-weights mean=-1 --ranked \
    "$test_dir/ranked" 2> /dev/null && fail "--ranked took a negative weight"

printf 'options=squared\n' > "$test_dir/no-terms"
"$pair_prior" "${indexes[@]}" --manifest "$test_dir/no-terms" --ranked \
    "$test_dir/ranked" 2> /dev/null && fail "a manifest with no terms was read"

printf 'mean=1\n\nexact=1\n' > "$test_dir/blank"
"$pair_prior" "${indexes[@]}" --manifest "$test_dir/blank" --ranked \
    "$test_dir/ranked" 2> err && fail "a manifest blank line was read"
grep -q 'line 2:' err || fail "no line number for a blank line: $(cat err)"

actual=$("$pair_prior" --clues "$test_dir/data/cluedata" "$test_dir/pairs")
expected='3.000000 pound,writer
3.000000 nine,darts
1.000000 abelard,author'
[[ $actual == "$expected" ]] || fail "clue-only scores are wrong: $actual"

if "$pair_prior" --clues "$test_dir/data/cluedata" --prior-weights mean=1 \
    "$test_dir/pairs" 2> /dev/null; then
  fail "a p1 term ran without --p1"
fi
mkdir idx
cp "$test_dir/p1.idx" idx/p1.idx
actual=$("$pair_prior" --clues "$test_dir/data/cluedata" "$test_dir/pairs")
expected='3.800008 pound,writer
3.000000 nine,darts
1.550004 abelard,author'
[[ $actual == "$expected" ]] || fail "idx/p1.idx was not the default: $actual"

"$pair_prior" --p1 "$test_dir/p1.idx" "$test_dir/pairs" 2> /dev/null &&
  fail "a missing default clue index was skipped"
actual=$("$pair_prior" --p1 "$test_dir/p1.idx" --prior-weights mean=1 \
  "$test_dir/pairs")
expected='0.800008 pound,writer
0.000000 nine,darts
0.550004 abelard,author'
[[ $actual == "$expected" ]] || fail "p1 terms needed the clue index: $actual"

mkdir -p cluer/data
cp "$test_dir/data/cluedata" cluer/data/cluedata
"$pair_prior" --p1 "$test_dir/p1.idx" "$test_dir/pairs" 2> err &&
  fail "a bad default clue index was skipped"
grep -q 'cluer/data' err || fail "no error for the bad clue index: $(cat err)"

touch -d '2001-01-01' "$test_dir/data/cluedata"
if "$pair_prior" --clues "$test_dir/data/cluedata" --features \
    "$test_dir/pairs" 2> /dev/null; then
  fail "a stale clue index was read"
fi

echo PASS
