"""Development files for building extension modules against the itk wheel."""

from pathlib import Path


def get_cmake_dir() -> Path:
    """Return the directory that contains ITKConfig.cmake, for use as ITK_DIR."""
    return next((Path(__file__).parent / "lib" / "cmake").glob("ITK-*"))
