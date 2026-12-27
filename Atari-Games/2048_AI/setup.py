"""Builds the module "players"; everything else is in pyproject.toml."""

import sys

from pybind11.setup_helpers import Pybind11Extension, build_ext
from setuptools import setup

SOURCES = ["board", "files", "network", "numbers", "player", "player_text", "rating", "search"]

setup(
    ext_modules=[
        Pybind11Extension(
            "players",
            ["python/module.cpp"] + [f"src/{name}.cpp" for name in SOURCES],
            include_dirs=["src"],
            cxx_std=17,
            # The same rounding on every processor, see CMakeLists.txt.
            extra_compile_args=[] if sys.platform == "win32" else ["-ffp-contract=off"],
        )
    ],
    cmdclass={"build_ext": build_ext},
)
