#!/usr/bin/env python3
"""Compatibility wrapper delegating to generate_plots.py."""

from __future__ import annotations

from generate_plots import main

if __name__ == "__main__":
    raise SystemExit(main())
