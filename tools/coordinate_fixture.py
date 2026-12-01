import json
from pathlib import Path
import struct


def write_fixture(path):
    positions = [-1,-2,-3, 4,-2,-3, -1,6,-3, -1,-2,8]
    indices = [0,2,1, 0,1,3, 0,3,2, 1,2,3]
    binary = struct.pack("<12f12H", *positions, *indices)
    document = {"asset": {"version": "2.0", "generator": "SaUnreal coordinate fixture"},
                "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}],
                "meshes": [{"name": "AxisFixture", "primitives": [
                    {"attributes": {"POSITION": 0}, "indices": 1}]}],
                "buffers": [{"byteLength": len(binary)}],
                "bufferViews": [{"buffer": 0, "byteLength": 48},
                                {"buffer": 0, "byteOffset": 48, "byteLength": 24}],
                "accessors": [{"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3",
                               "min": [-1,-2,-3], "max": [4,6,8]},
                              {"bufferView": 1, "componentType": 5123, "count": 12, "type": "SCALAR"}]}
    payload = json.dumps(document, separators=(",", ":")).encode()
    payload += b" " * (-len(payload) % 4)
    encoded = struct.pack("<II", len(payload), 0x4E4F534A) + payload
    encoded += struct.pack("<II", len(binary), 0x004E4942) + binary
    Path(path).write_bytes(struct.pack("<III", 0x46546C67, 2, len(encoded)+12) + encoded)

