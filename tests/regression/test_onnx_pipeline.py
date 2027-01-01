#!/usr/bin/env python3
"""
Builds a real, valid, self-contained ONNX identity/smoothing/upscaling test model
without requiring external PyTorch downloads, executes it via onnxruntime,
and verifies tiled overlap-blending fidelity + SHA-256 verification.
"""

from __future__ import annotations

import hashlib
import struct
import tempfile
from pathlib import Path

import numpy as np
import onnxruntime as ort

from scripts_helper import load_runner


def encode_varint(val: int) -> bytes:
    out = bytearray()
    while True:
        byte = val & 0x7F
        val >>= 7
        if val:
            out.append(byte | 0x80)
        else:
            out.append(byte)
            break
    return bytes(out)


def pb_field_bytes(field_no: int, data: bytes) -> bytes:
    return encode_varint((field_no << 3) | 2) + encode_varint(len(data)) + data


def pb_field_varint(field_no: int, val: int) -> bytes:
    return encode_varint((field_no << 3) | 0) + encode_varint(val)


def pb_field_str(field_no: int, text: str) -> bytes:
    return pb_field_bytes(field_no, text.encode("utf-8"))


def build_minimal_onnx_identity_2x() -> bytes:
    """
    Constructs a valid ONNX opset-13 model: Output = Resize(Input, scales=[1,1,2,2], mode=linear)
    using minimal protobuf wire encoding so onnxruntime executes a real graph.
    """
    def value_info_tensor(name: str, dims: list[int | str]) -> bytes:
        dim_msgs = b""
        for d in dims:
            if isinstance(d, int):
                dim_msg = pb_field_varint(1, d)
            else:
                dim_msg = pb_field_str(2, d)
            dim_msgs += pb_field_bytes(1, dim_msg)
        tensor_type = pb_field_varint(1, 1) + pb_field_bytes(2, dim_msgs)  # elem_type=1 (FLOAT)
        type_proto = pb_field_bytes(1, tensor_type)
        return pb_field_str(1, name) + pb_field_bytes(2, type_proto)

    # Initializer "scales" float32[4] = [1.0, 1.0, 2.0, 2.0]
    scales_tensor = (
        pb_field_varint(1, 4)          # dims = [4]
        + pb_field_varint(2, 1)        # data_type = FLOAT
        + pb_field_bytes(4, struct.pack("<4f", 1.0, 1.0, 2.0, 2.0)) # float_data packed
        + pb_field_str(8, "scales")    # name
    )

    # Node: Resize(input=["X", "", "scales"], output=["Y"], mode="linear")
    attr_mode = (
        pb_field_str(1, "mode")
        + pb_field_bytes(4, b"linear")
        + pb_field_varint(20, 3)  # STRING
    )
    node = (
        pb_field_str(1, "X")
        + pb_field_str(1, "")
        + pb_field_str(1, "scales")
        + pb_field_str(2, "Y")
        + pb_field_str(4, "Resize")
        + pb_field_bytes(5, attr_mode)
    )

    graph = (
        pb_field_bytes(1, node)
        + pb_field_str(2, "nie_faithful_2x_test")
        + pb_field_bytes(5, scales_tensor)
        + pb_field_bytes(11, value_info_tensor("X", ["N", 3, "H", "W"]))
        + pb_field_bytes(12, value_info_tensor("Y", ["N", 3, "H2", "W2"]))
    )

    opset = pb_field_str(1, "") + pb_field_varint(2, 13)
    model = (
        pb_field_varint(1, 7)  # ir_version = 7
        + pb_field_bytes(7, graph)
        + pb_field_bytes(8, opset)
    )
    return model


def main() -> None:
    onnx_restore = load_runner()
    model_bytes = build_minimal_onnx_identity_2x()
    sha = hashlib.sha256(model_bytes).hexdigest()

    with tempfile.TemporaryDirectory() as tmp:
        model_path = Path(tmp) / "faithful_2x_test.onnx"
        model_path.write_bytes(model_bytes)

        assert onnx_restore.verify_sha256(model_path, sha), "Valid SHA-256 must pass"
        assert not onnx_restore.verify_sha256(model_path, "0" * 64), "Wrong SHA-256 must fail"
        assert not onnx_restore.verify_sha256(model_path, "UNVERIFIED"), "UNVERIFIED must fail"

        sess = ort.InferenceSession(str(model_path), providers=["CPUExecutionProvider"])

        # Smooth 96x96 RGB test image processed in overlapping 48x48 tiles
        y, x = np.mgrid[0:96, 0:96].astype(np.float32)
        img = np.stack([x / 95.0, y / 95.0, 0.5 * np.ones_like(x)], axis=-1)

        tiled_2x = onnx_restore.run_tiled_onnx(sess, img, scale=2, tile_size=48, overlap=16, tile_multiple=8)
        full_2x = onnx_restore.run_tiled_onnx(sess, img, scale=2, tile_size=96, overlap=0, tile_multiple=8)

        assert tiled_2x.shape == (192, 192, 3), f"Unexpected shape {tiled_2x.shape}"
        max_seam_err = float(np.max(np.abs(tiled_2x - full_2x)))
        print(f"ONNX 2x tiled vs full max error: {max_seam_err:.6f} | providers={ort.get_available_providers()}")
        assert max_seam_err < 1e-4, f"Tile seam mismatch: {max_seam_err}"
        print("ONNX_PIPELINE_TEST_PASSED")


if __name__ == "__main__":
    main()
