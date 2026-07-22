#!/bin/bash
# ShaderImporterBeta_2v — macOS installer (bundle when available)
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
# When shipped in the stub zip, payload may sit beside the script or under release root
ROOT="$(cd "$SCRIPT_DIR/../.." 2>/dev/null && pwd || echo "$SCRIPT_DIR")"
BUNDLE=""
for candidate in \
  "$ROOT/payload/mac/ShadertoyLoader4.bundle" \
  "$SCRIPT_DIR/ShadertoyLoader4.bundle" \
  "$SCRIPT_DIR/payload/mac/ShadertoyLoader4.bundle"
do
  if [[ -e "$candidate" ]]; then BUNDLE="$candidate"; break; fi
done

PRODUCT="ShaderImporterBeta_2v"

if [[ -z "$BUNDLE" ]]; then
  echo "$PRODUCT"
  echo "Mac plugin bundle not found yet."
  echo "Expected ShadertoyLoader4.bundle next to this script or in payload/mac/"
  exit 1
fi

candidates=()
for docs in "$HOME/Documents" "$HOME/Library/Mobile Documents/com~apple~CloudDocs/Documents"; do
  [[ -d "$docs" ]] || continue
  for product in \
    "Resolume Arena" "Resolume Avenue" \
    "Resolume Arena 7" "Resolume Avenue 7" \
    "Resolume Arena 6" "Resolume Avenue 6" \
    "Resolume Arena 5" "Resolume Avenue 5" \
    "Resolume"
  do
    parent="$docs/$product"
    [[ -d "$parent" ]] || continue
    if [[ "$product" == *5 ]]; then
      candidates+=("$parent/FFGL Plugins")
    else
      candidates+=("$parent/Extra Effects")
    fi
  done
  # wildcard catch-all
  for parent in "$docs"/Resolume*; do
    [[ -d "$parent" ]] || continue
    base="$(basename "$parent")"
    case "$base" in
      *5) candidates+=("$parent/FFGL Plugins") ;;
      *)  candidates+=("$parent/Extra Effects") ;;
    esac
  done
done

mapfile -t candidates < <(printf '%s\n' "${candidates[@]}" | awk 'NF' | sort -u)

echo "$PRODUCT — Mac installer"
echo "Plugin: $BUNDLE"
echo

if ((${#candidates[@]} == 0)); then
  echo "No Resolume folders found. Paste Extra Effects or FFGL Plugins path:"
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

echo
echo "Restart Resolume. Look for ShaderToy v4."
echo "Resolume 5: Preferences → Video → add the FFGL Plugins folder."
