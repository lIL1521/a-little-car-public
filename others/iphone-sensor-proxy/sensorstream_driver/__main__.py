"""
``python -m sensorstream_driver`` 的入口点。

也可直接运行: python __main__.py
"""
from __future__ import annotations

import sys as _sys

if __package__ is None:
    from pathlib import Path
    _script_dir = Path(__file__).resolve().parent
    _sys.path.insert(0, str(_script_dir))
    _sys.path.insert(0, str(_script_dir.parent))
    __package__ = "sensorstream_driver"

from .main import main  # noqa: E402
_sys.exit(main())
