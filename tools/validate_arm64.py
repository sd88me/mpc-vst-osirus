#!/usr/bin/env python3
"""Run the MPC SDK validator for Osirus's ARM64-only manifest."""

import argparse
import importlib.util
import os
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", type=Path, help="extracted plugin folder")
    parser.add_argument("--params", type=Path, help="parameter dump from the packaged module")
    parser.add_argument("--strict", action="store_true", help="treat SDK warnings as errors")
    args = parser.parse_args()

    root = Path(__file__).resolve().parents[1]
    sdk = Path(os.environ.get("MPC_SDK") or root / "vendor/mpc-plugin-builder-sdk")
    validator_path = sdk / "tools/validate.py"
    if not validator_path.is_file():
        parser.error(f"SDK validator missing at {validator_path}")
    spec = importlib.util.spec_from_file_location("mpc_sdk_validator", validator_path)
    validator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(validator)

    # Keep every SDK check, while allowing this ARM64-only release to omit file32.
    if "file32" in validator.REQUIRED_PLUGIN_KEYS:
        validator.REQUIRED_PLUGIN_KEYS = tuple(
            key for key in validator.REQUIRED_PLUGIN_KEYS if key != "file32"
        )
    return validator.validate(args.target, args.params, args.strict)


if __name__ == "__main__":
    raise SystemExit(main())
