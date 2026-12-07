#!/usr/bin/env python3
"""
Pre-build mechanical guard to detect banned legacy symbols in 6502 sources.
Fails immediately with non-zero exit code if any banned symbol is found.
"""

import glob
import os
import sys

BANNED_SYMBOLS = [
    "MOUNTED_VOL_TABLE",
    "REG_VOL_",
    "SHIM_FILTER_PATH",
    "FLAG_PATH",
    "SHIM_MATCHED_VOL",
    "SHIM_CHAR_TEMP",
    "STR_VOL_A2FILES",
    "SHIM_FULLPATH_BUF",
    "PREFIX_BUF",
    "ONLINE_SCAN_PTR",
    "ONLINE_MATCH_COUNT",
    "ONLINE_SLOT_IDX",
]


def main():
    if len(sys.argv) > 1:
        target_dir = sys.argv[1]
    else:
        target_dir = os.path.join(
            os.path.dirname(os.path.abspath(__file__)), "..", "6502"
        )

    files = sorted(
        glob.glob(os.path.join(target_dir, "*.s"))
        + glob.glob(os.path.join(target_dir, "*.inc"))
    )

    if not files:
        print(f"[ERROR] No .s or .inc files found in {target_dir}", file=sys.stderr)
        sys.exit(1)

    violations = []

    for file_path in files:
        with open(file_path, "r", encoding="ascii", errors="replace") as f:
            for line_no, line in enumerate(f, 1):
                for sym in BANNED_SYMBOLS:
                    if sym in line:
                        violations.append(
                            (file_path, line_no, sym, line.strip())
                        )

    if violations:
        print("=" * 70, file=sys.stderr)
        print(
            "[PRE-BUILD GUARD FAILURE] Banned legacy symbol(s) detected in 6502 sources:",
            file=sys.stderr,
        )
        print("=" * 70, file=sys.stderr)
        for fpath, lno, sym, line in violations:
            print(f"  {fpath}:{lno}: [{sym}] -> {line}", file=sys.stderr)
        print("=" * 70, file=sys.stderr)
        print(f"Total violations found: {len(violations)}", file=sys.stderr)
        sys.exit(1)

    print(
        f"[PRE-BUILD GUARD] Checked {len(files)} files in {target_dir}. No banned symbols found."
    )
    sys.exit(0)


if __name__ == "__main__":
    main()

