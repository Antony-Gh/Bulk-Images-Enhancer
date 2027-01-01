import importlib.util
from pathlib import Path


def load_runner():
    root = Path(__file__).resolve().parents[2]
    path = root / "scripts" / "onnx_restore.py"
    spec = importlib.util.spec_from_file_location("onnx_restore", path)
    module = importlib.util.module_from_spec(spec)
    assert spec and spec.loader
    spec.loader.exec_module(module)
    return module
