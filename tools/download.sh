#!/usr/bin/env bash
# Downloads artifacts of a run into a folder. A transfer that hangs would hold its job for hours, so it starts over.
# usage: download.sh <run> <folder> (--name <name> | --pattern <pattern>)
set -euo pipefail

run="$1"
folder="$2"
shift 2

arriving="$(mktemp --directory --tmpdir="${RUNNER_TEMP:?}")"
trap 'rm --recursive --force "$arriving"' EXIT
for attempt in 1 2 3; do
  if timeout 20m gh run download "$run" "$@" --dir "$arriving"; then
    mkdir --parents "$folder"
    mv "$arriving"/* "$folder"
    exit 0
  fi
  echo "::warning::download $attempt of $* from run $run failed"
  rm --recursive --force "${arriving:?}"/*
done
exit 1
