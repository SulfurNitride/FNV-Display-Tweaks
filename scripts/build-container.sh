#!/usr/bin/env bash
set -euo pipefail

engine=""
if command -v podman >/dev/null 2>&1; then
    engine="podman"
elif command -v docker >/dev/null 2>&1; then
    engine="docker"
else
    echo "Podman or Docker is required." >&2
    exit 1
fi

project_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
image_name="fnv-display-tweaks-builder"
source_revision="unknown"
if command -v git >/dev/null 2>&1 &&
    source_revision="$(git -C "${project_root}" rev-parse --short=12 HEAD 2>/dev/null)"; then
    if [[ -n "$(git -C "${project_root}" status --porcelain --untracked-files=all 2>/dev/null)" ]]; then
        source_revision+="-dirty"
    fi
else
    source_revision="unknown"
fi

"${engine}" build \
    -t "${image_name}" \
    -f "${project_root}/Containerfile" \
    "${project_root}"

"${engine}" run --rm \
    --env "FNVDT_GIT_REVISION_OVERRIDE=${source_revision}" \
    -v "${project_root}:/work:Z" \
    "${image_name}"
