#!/bin/sh
# Switch the cheddar reload demo to another theme file.

set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
themes_dir="$script_dir/../examples/themes"
target=${CHEDDAR_THEME:-/tmp/cheddar-reload.theme}
order="blue red violet"

if [ "$#" -gt 1 ]; then
  echo "usage: $0 [blue|red|violet]" >&2
  exit 2
fi

if [ "$#" -eq 1 ]; then
  name=$1
  valid=false
  for choice in $order; do
    if [ "$choice" = "$name" ]; then
      valid=true
      break
    fi
  done
  if [ "$valid" != true ]; then
    echo "unknown theme '$name'; choices: $order" >&2
    exit 2
  fi
else
  current=
  if [ -f "$target" ]; then
    for choice in $order; do
      if cmp -s "$target" "$themes_dir/$choice.theme"; then
        current=$choice
        break
      fi
    done
  fi

  name=blue
  prev=
  if [ -n "$current" ]; then
    name=
    for choice in $order; do
      if [ -n "$prev" ] && [ "$prev" = "$current" ]; then
        name=$choice
        break
      fi
      prev=$choice
    done
    if [ -z "$name" ]; then
      name=blue
    fi
  fi
fi

src="$themes_dir/$name.theme"
if [ ! -f "$src" ]; then
  echo "theme source missing: $src" >&2
  exit 1
fi

target_dir=$(dirname -- "$target")
mkdir -p -- "$target_dir"
tmp=$(mktemp "$target_dir/.cheddar-theme.XXXXXX")
trap 'rm -f "$tmp"' EXIT HUP INT TERM
cp -- "$src" "$tmp"
mv -f -- "$tmp" "$target"
trap - EXIT HUP INT TERM
printf '%s\n' "$name"
