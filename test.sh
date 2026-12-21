#!/bin/bash

# Run GUT tests for Godot-LiveKit GDExtension
# Downloads the compatible GUT version if missing

set -e

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m' # No Color

echo -e "${BLUE}=== Running Godot-LiveKit Tests ===${NC}"

# Check if Godot executable exists
if ! command -v godot &> /dev/null && [ ! -f "./godot" ]; then
    echo -e "${RED}Error: Godot executable not found${NC}"
    exit 1
fi

# Use local godot if it exists, otherwise use system godot
if [ -f "./godot" ]; then
    GODOT_CMD="./godot"
else
    GODOT_CMD="godot"
fi

# Check if any GDExtension library exists (platform-specific names)
LIB_FOUND=false
for pattern in "addons/godot-livekit/bin/libgodot-livekit"*.so \
               "addons/godot-livekit/bin/libgodot-livekit"*.dll \
               "addons/godot-livekit/bin/libgodot-livekit"*.dylib; do
    if [ -f "$pattern" ]; then
        LIB_FOUND=true
        break
    fi
done
if [ "$LIB_FOUND" = false ]; then
    echo -e "${RED}Error: GDExtension library not found. Run build first.${NC}"
    exit 1
fi

# Define timeout command
TIMEOUT_CMD="timeout"
if ! command -v timeout &> /dev/null && command -v gtimeout &> /dev/null; then
    TIMEOUT_CMD="gtimeout"
fi

# Auto-download GUT if not installed
GUT_VERSION="v9.5.0"
if [ ! -d "addons/gut" ]; then
    echo -e "${YELLOW}GUT not found — downloading ${GUT_VERSION}...${NC}"
    GUT_TMP=$(mktemp -d)
    git clone --depth 1 --branch "${GUT_VERSION}" https://github.com/bitwes/Gut.git "${GUT_TMP}" 2>/dev/null || {
        echo -e "${RED}Failed to download GUT. Install manually:${NC}"
        echo "  git clone --depth 1 --branch ${GUT_VERSION} https://github.com/bitwes/Gut.git /tmp/gut"
        echo "  cp -r /tmp/gut/addons/gut addons/gut"
        exit 1
    }
    mkdir -p addons
    cp -r "${GUT_TMP}/addons/gut" addons/gut
    rm -rf "${GUT_TMP}"
    echo -e "${GREEN}GUT ${GUT_VERSION} installed successfully${NC}"
fi

# Import project first
echo -e "${YELLOW}Importing project...${NC}"
# First launch under Rosetta can take over a minute on a cold runner.
"$TIMEOUT_CMD" -k 10s 300s "$GODOT_CMD" --headless --import

run_suite() {
    local suite="$1" limit="$2" status=0
    local report="test_results_${suite}.xml"
    rm -f "$report"
    echo -e "${YELLOW}Running $suite tests...${NC}"
    "$TIMEOUT_CMD" -k 10s "$limit" "$GODOT_CMD" --headless -s addons/gut/gut_cmdln.gd \
        -gdir="res://test/$suite" -gexit -gconfig=res://test/.gutconfig.json \
        -gjunit_xml_file="res://$report" || status=$?

    # Godot can hang during shutdown. Only tolerate that after GUT wrote
    # a complete report with passing tests, never on a startup or test hang.
    if [ "$status" -ne 0 ] && [ "$status" -ne 124 ]; then
        return "$status"
    fi
    python3 - "$report" <<'PYTHON'
import sys
from xml.etree import ElementTree

root = ElementTree.parse(sys.argv[1]).getroot()
if root.get("failures") != "0" or root.find(".//testcase[@status='pass']") is None:
    sys.exit(f"{sys.argv[1]}: expected passing tests and zero failures")
PYTHON
    if [ "$status" -eq 124 ]; then
        echo -e "${YELLOW}Godot timed out after reporting successful $suite tests.${NC}"
    fi
}

run_suite unit 120s
if [ -n "$LIVEKIT_TEST_URL" ]; then
    run_suite integration 180s
fi
if [ -n "$RUN_E2E" ]; then
    run_suite e2e 600s
fi
if [ -d test/performance ]; then
    run_suite performance 120s
fi

echo -e "${GREEN}All tests completed!${NC}"
