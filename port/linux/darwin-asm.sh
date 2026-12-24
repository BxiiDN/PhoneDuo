#!/bin/sh
# Darwin arm64 assembly to ELF: drop the leading underscore of C symbols, and spell page relocations the ELF way.
# usage: darwin-asm.sh IN.S > OUT.S
exec sed -E \
  -e 's/([A-Za-z_][A-Za-z0-9_]*)@PAGEOFF/:lo12:\1/g' \
  -e 's/@PAGE//g' \
  -e 's/(^|[^A-Za-z0-9_)])_([a-z]|\\name)/\1\2/g' \
  "$1"
