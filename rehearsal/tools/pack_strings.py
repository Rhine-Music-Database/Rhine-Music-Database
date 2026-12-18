"""Build the optional bowed-strings ONNX from the INTERSECT Mega 53 export.

Build only, with onnx==1.17.0. No converter or source model is used at runtime.
Source and license: https://github.com/tucktuckg00se/intersect-stem-models/releases/tag/v0.2.0
Output order: https://github.com/tucktuckg00se/INTERSECT/blob/main/src/audio/StemSeparation.cpp
"""

import argparse
import hashlib
from pathlib import Path

SOURCE_SHA = "d3b1c838303a44cffdb7358c536ec99ebf8ded1f1c34075144c413839b40101a"


def build(source, target, *, controls=False):
    import onnx
    from rehearsal.polytrack.strings_onnx import STRINGS_SHA

    with source.open("rb") as handle:
        if hashlib.file_digest(handle, "sha256").hexdigest() != SOURCE_SHA:
            raise ValueError("Expected the pinned INTERSECT v0.2.0 mvsep_mega_53.onnx")
    # The five overlapping estimates are only for control experiments.
    indices = [7, 9, 37, 47, 48] if controls else [7]
    model = onnx.load(source)
    graph = model.graph
    concat = next(n for n in graph.node if n.name == "/model/Concat_78")
    if len(concat.input) != 53:
        raise ValueError("Unexpected number of heads")
    for i in indices:
        expand = next(n for n in graph.node if concat.input[i] in n.output)
        if not expand.input[0].startswith(f"/model/mask_estimators.{i}/"):
            raise ValueError("Unexpected stem ordering")
    concat.input[:] = [concat.input[i] for i in indices]
    # Bypass the exported dense inverse DFT and huge ConvTranspose. The worker
    # uses the equivalent periodic-Hann overlap-add on the predicted spectra.
    graph.output[0].CopyFrom(onnx.helper.make_tensor_value_info(
        "/model/Reshape_59_output_0", onnx.TensorProto.FLOAT, [2 * len(indices), 1025, 257, 2]))
    needed = {graph.output[0].name}
    saved = []
    for node in reversed(graph.node):
        if needed.intersection(node.output):
            saved.append(node)
            needed.update(node.input)
    weights = [w for w in graph.initializer if w.name in needed]
    del graph.node[:], graph.initializer[:], graph.value_info[:]
    graph.node.extend(reversed(saved))
    graph.initializer.extend(weights)
    onnx.checker.check_model(model)
    raw = model.SerializeToString(deterministic=True)
    digest = hashlib.sha256(raw).hexdigest()
    if not controls and digest != STRINGS_SHA:
        raise ValueError("Unexpected output hash. Check the build environment.")
    with target.open("xb") as handle:
        handle.write(raw)
    print(digest, len(raw), target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--controls", action="store_true", help="Include four extra experimental estimates")
    options = parser.parse_args()
    build(options.source, options.output, controls=options.controls)
