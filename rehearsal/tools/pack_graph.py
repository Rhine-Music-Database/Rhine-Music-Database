"""Strip all weight tensors from a validated 6-source ONNX graph.

Developer utility. The packaged graph only contains the operations, constants and a
table of byte ranges. Rebuilding needs the exported graph, numpy and onnx.
"""
import argparse
import hashlib
import json
from pathlib import Path
import zipfile
import zlib

import numpy as np
import onnx


def pack(graph, archive, destination):
    model = onnx.load(graph)
    entries = {}
    with zipfile.ZipFile(archive) as weights:
        for name in weights.namelist():
            if name.startswith("archive/data/"):
                raw = np.frombuffer(weights.read(name), "<f2").astype("<f4")
                entries[hashlib.sha256(raw).digest()] = name
    ranges = []
    binary = model.SerializeToString()
    cursor = 0
    stripped = bytearray()
    for t in model.graph.initializer:
        name = entries[hashlib.sha256(t.raw_data).digest()]
        block = t.SerializeToString()
        start = binary.index(block, cursor) + block.index(t.raw_data)
        stripped += binary[cursor:start]
        ranges.append([len(stripped), name])
        cursor = start + len(t.raw_data)
    stripped += binary[cursor:]
    description = {"sha256": hashlib.sha256(binary).hexdigest(), "ranges": ranges}
    destination.write_bytes(json.dumps(description, separators=(",", ":")).encode() + b"\n" +
                            zlib.compress(stripped, 9))
    print(len(ranges), "external tensors,", destination.stat().st_size, "bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("graph", "archive", "destination"):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    pack(args.graph, args.archive, args.destination)
