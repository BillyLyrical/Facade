#!/bin/bash
# migrate_dirs.sh — Move blueprints from old layout to new identity-based layout
#
# Old: ~/.facade/blueprints/{app_name}/{bp_name}={version}.facade
# New: ~/.facade/apps/{app_name}=manual/blueprints/{bp_name}={version}.facade
#
# Identity is "name=manual" for migrated blueprints since we can't compute
# the FNV-1a hash without the exe path. User should re-pin via groucho
# after running this.

set -e

FACADE_HOME="${HOME}/.facade"
OLD_DIR="${FACADE_HOME}/blueprints"
NEW_DIR="${FACADE_HOME}/apps"

echo "=== Facade directory migration ==="
echo "Old layout: ${OLD_DIR}/"
echo "New layout: ${NEW_DIR}/"
echo ""

if [ ! -d "$OLD_DIR" ]; then
    echo "No old blueprints directory found. Nothing to migrate."
    exit 0
fi

mkdir -p "$NEW_DIR"

# Migrate subdirectories
for app_dir in "${OLD_DIR}"/*/; do
    [ -d "$app_dir" ] || continue
    app_name=$(basename "$app_dir")
    identity="${app_name}=manual"
    target="${NEW_DIR}/${identity}/blueprints"
    
    echo "Migrating ${app_name} → ${identity}"
    mkdir -p "$target"
    
    count=0
    shopt -s nullglob
    for bp in "${app_dir}"*.facade "${app_dir}"*.blueprint; do
        [ -f "$bp" ] || continue
        bp_basename=$(basename "$bp")
        cp "$bp" "${target}/${bp_basename}"
        echo "  → ${bp_basename}"
        count=$((count + 1))
    done
    
    if [ "$count" -eq 0 ]; then
        echo "  (no .facade or .blueprint files found)"
        rmdir "$target" 2>/dev/null || true
        rmdir "${NEW_DIR}/${identity}" 2>/dev/null || true
    fi
done

# Migrate loose files in blueprints/ root
shopt -s nullglob
for bp in "${OLD_DIR}"/*.facade "${OLD_DIR}"/*.blueprint; do
    [ -f "$bp" ] || continue
    bp_basename=$(basename "$bp")
    
    # Guess app name from filename: "groucho-admin-v0.1.blueprint" → "groucho-admin"
    app_name="${bp_basename%%-*}"
    [ -z "$app_name" ] && app_name="unknown"
    
    # Derive a clean bp name
    case "$bp_basename" in
        *.blueprint)
            bp_name="${bp_basename%.blueprint}"
            bp_name="${bp_name#*-}"  # strip "groucho-" prefix
            ;;
        *.facade)
            bp_name="${bp_basename%.facade}"
            ;;
        *)
            bp_name="$bp_basename"
            ;;
    esac
    
    identity="${app_name}=manual"
    target="${NEW_DIR}/${identity}/blueprints"
    mkdir -p "$target"
    
    echo "Migrating loose file: ${bp_basename} → ${identity}/${bp_name}.facade"
    cp "$bp" "${target}/${bp_name}.facade"
done

echo ""
echo "Migration complete."
echo ""
echo "Files in new layout:"
find "$NEW_DIR" -name "*.facade" -o -name "*.blueprint" | sort
echo ""
echo "Note: identity is 'name=manual' for migrated files."
echo "Run facaded to get proper identity from /proc/{pid}/exe."
