#!/usr/bin/env python3
"""Makes third_party/beat_this/beat_this_small.onnx, the model that finds the beat of music. The file is in the
repository, so this is only needed to make it again.

    pip install torch==2.16.0 onnx==1.24.0 onnxscript==0.7.2 onnxruntime==1.24.4 beat-this==1.1.0
    python tools/export_beat.py third_party/beat_this/beat_this_small.onnx

In: "spect", 1 x 1500 x 128, the loudness of 128 pitches for each fiftieth of a second. Out: "beat" and "downbeat",
1 x 1500, above 0 where one is likely. Numbers are kept with half the usual precision, which halves the file.
"""
import sys

import numpy as np
import onnx
import onnxruntime
import rotary_embedding_torch.rotary_embedding_torch as rotary
import torch
from beat_this.inference import load_model
from onnx import TensorProto, helper, numpy_helper

FRAMES = 1500  # what it was trained on: 30 seconds


# Switching number formats on graphics cards has no place in the file, and the exporter can't follow it.
rotary.apply_rotary_emb = rotary.apply_rotary_emb.__wrapped__
rotary.RotaryEmbedding.forward = rotary.RotaryEmbedding.forward.__wrapped__
torch.amp.is_autocast_available = lambda device: False


class Both(torch.nn.Module):
    def __init__(self):
        super().__init__()
        self.model = load_model("small0", "cpu")
        for m in self.model.modules():
            if isinstance(m, rotary.RotaryEmbedding): m.cache_if_possible = False

    def forward(self, spect):
        out = self.model(spect)
        return out["beat"], out["downbeat"]


def halve(model):
    """Stores the large tables as 16 bit numbers, turned back into 32 bit ones when the model is loaded."""
    graph, casts = model.graph, []
    for t in list(graph.initializer):
        if t.data_type != TensorProto.FLOAT or np.prod(t.dims) < 64: continue
        small = numpy_helper.from_array(numpy_helper.to_array(t).astype(np.float16), t.name + ".half")
        casts.append(helper.make_node("Cast", [small.name], [t.name], to=TensorProto.FLOAT))
        graph.initializer.remove(t)
        graph.initializer.append(small)
    nodes = casts + list(graph.node)
    del graph.node[:]
    graph.node.extend(nodes)


def main():
    if len(sys.argv) != 2: sys.exit(__doc__)
    both = Both().eval()
    spect = torch.rand(1, FRAMES, 128) * 5
    program = torch.onnx.export(both, (spect,), input_names=["spect"], output_names=["beat", "downbeat"], opset_version=18, dynamo=True)
    model = program.model_proto
    halve(model)
    del model.graph.value_info[:]
    for node in model.graph.node: del node.metadata_props[:]
    onnx.checker.check_model(model)
    onnx.save(model, sys.argv[1])
    got = onnxruntime.InferenceSession(sys.argv[1]).run(None, {"spect": spect.numpy()})
    with torch.no_grad(): want = both(spect)
    print("Largest difference from the original:", max(float(np.abs(g - w.numpy()).max()) for g, w in zip(got, want)))


if __name__ == "__main__":
    main()
