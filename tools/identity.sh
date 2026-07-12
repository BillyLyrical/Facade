#!/bin/sh
# identity.sh — compute app identity from path
# Usage: identity.sh /path/to/app
# Output: name=hash[0:8]
#
# Uses FNV-1a 32-bit hash of the resolved path, matching bp_compute_identity() in C.

if [ -z "$1" ]; then
    echo "usage: identity.sh <app-path>" >&2
    exit 1
fi

# Resolve to absolute path
APP_PATH="$1"
if command -v readlink >/dev/null 2>&1 && [ -L "$APP_PATH" ]; then
    APP_PATH=$(readlink -f "$APP_PATH")
fi

# Extract basename (app name)
APP_NAME=$(basename "$APP_PATH")

# Compute FNV-1a 32-bit hash
HASH=$(printf '%s' "$APP_PATH" | python3 -c "
import sys
data = sys.stdin.buffer.read()
h = 0x811c9dc5  # FNV offset basis
for b in data:
    h ^= b
    h = (h * 0x01000193) & 0xffffffff  # FNV prime, keep 32 bits
print(f'{h & 0xfffff:05x}')  # 5 hex chars (20 bits)
")

echo "${APP_NAME}=${HASH}"
