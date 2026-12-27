#!/bin/bash
set -eu
cd "$(dirname "$0")"
exec python3 -u patch.py launch --direct
