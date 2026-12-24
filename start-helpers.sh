#!/bin/bash
# start-helpers.sh -- Backward-compatibility shim.
#
# The helpers have been split into focused modules under helpers/.
# This file sources them all so any script that still does
# `. start-helpers.sh` continues to work.

_HELPERS_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/helpers" && pwd)"

. "$_HELPERS_DIR/os_detect.sh"
. "$_HELPERS_DIR/deps.sh"
. "$_HELPERS_DIR/device.sh"
. "$_HELPERS_DIR/dfu_guide.sh"
. "$_HELPERS_DIR/usbipd.sh"
