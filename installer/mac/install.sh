#!/bin/bash
# ShaderImporter — macOS installer
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BUNDLE=""
for candidate in \
  "$SCRIPT_DIR/ShadertoyLoader4.bundle" \
  "$SCRIPT_DIR/payload/mac/ShadertoyLoader4.bundle"
do
  if [[ -e "$candidate" ]]; then BUNDLE="$candidate"; break; fi
done

if [[ -z "$BUNDLE" ]]; then
  echo "ShaderImporter"
  echo "ShadertoyLoader4.bundle not found next to this script."
  exit 1
fi

SAMPLES_SRC=""
for candidate in \
  "$SCRIPT_DIR/samples" \
  "$SCRIPT_DIR/payload/shaders"
do
  if [[ -d "$candidate" ]]; then SAMPLES_SRC="$candidate"; break; fi
done

candidates=()
for docs in "$HOME/Documents" "$HOME/Library/Mobile Documents/com~apple~CloudDocs/Documents"; do
  [[ -d "$docs" ]] || continue
  for product in \
    "Resolume Arena" "Resolume Avenue" \
    "Resolume Arena 7" "Resolume Avenue 7" \
    "Resolume Arena 6" "Resolume Avenue 6" \
    "Resolume"
  do
    parent="$docs/$product"
    [[ -d "$parent" ]] || continue
    candidates+=("$parent/Extra Effects")
  done
  for parent in "$docs"/Resolume*; do
    [[ -d "$parent" ]] || continue
    base="$(basename "$parent")"
    case "$base" in
      *5) ;;
      *) candidates+=("$parent/Extra Effects") ;;
    esac
  done
done

# unique
mapfile -t candidates < <(printf '%s\n' "${candidates[@]}" | awk 'NF' | sort -u)

echo "ShaderImporter — Mac installer"
echo "Plugin: $BUNDLE"
echo

if ((${#candidates[@]} == 0)); then
  echo "No Resolume folders found. Paste Extra Effects path:"
  read -r custom
  candidates=("$custom")
else
  echo "Detected:"
  i=1
  for c in "${candidates[@]}"; do
    echo "  [$i] $c"
    ((i++)) || true
  done
  echo "  [A] All   [C] Custom"
  read -r -p "Pick [A]: " choice
  choice="${choice:-A}"
  if [[ "$choice" =~ ^[Cc]$ ]]; then
    read -r -p "Path: " custom
    candidates=("$custom")
  elif [[ "$choice" =~ ^[0-9]+$ ]] && (( choice >= 1 && choice <= ${#candidates[@]} )); then
    candidates=("${candidates[$((choice-1))]}")
  fi
fi

for dest_dir in "${candidates[@]}"; do
  mkdir -p "$dest_dir"
  dest="$dest_dir/$(basename "$BUNDLE")"
  rm -rf "$dest"
  cp -R "$BUNDLE" "$dest"
  xattr -dr com.apple.quarantine "$dest" 2>/dev/null || true
  echo "Installed → $dest"
done

if [[ -n "$SAMPLES_SRC" ]]; then
  sample_dest="$HOME/Documents/ShaderImporter Samples"
  mkdir -p "$sample_dest"
  cp -f "$SAMPLES_SRC"/*.glsl "$sample_dest/" 2>/dev/null || true
  echo "Samples → $sample_dest"
fi

echo
echo "Restart Resolume 6+, then add source: ShaderToy v4"
echo "Use Sample, Browse, or Paste path."
