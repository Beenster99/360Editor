#!/usr/bin/env python3
"""Rewrites two things in a model that DirectML gets wrong, so that it runs on a graphics card. The answers stay the same.

    python tools/ready_for_cards.py tracker/dfine-s.onnx

Found on an RTX 4090 with ONNX Runtime 1.24.4 and DirectML 1.15.4, by comparing the card with the processor part by part:
- Reshape with allowzero = 1 and a -1 in the shape: "The parameter is incorrect", and the model doesn't open.
- MatMul with a plain row of numbers as its second input: wrong numbers, without an error.
"""
import sys

import numpy as np
import onnx
from onnx import helper, numpy_helper


def ready_for_cards(path):
    model = onnx.load(path)
    graph = model.graph
    known = {i.name: numpy_helper.to_array(i) for i in graph.initializer}
    for n in graph.node:
        if n.op_type == "Constant" and n.attribute[0].name == "value": known[n.output[0]] = numpy_helper.to_array(n.attribute[0].t)
        if n.op_type == "Identity" and n.input[0] in known: known[n.output[0]] = known[n.input[0]]
    nodes, reshapes, rows = [], 0, 0
    for n in graph.node:
        if n.op_type == "Reshape":
            shape = known.get(n.input[1])
            for a in [a for a in n.attribute if a.name == "allowzero" and a.i]:
                # It only matters when the shape holds a 0.
                if shape is None or 0 in shape: raise SystemExit(f"{path}: can't tell what {n.name} does with a 0")
                n.attribute.remove(a)
                reshapes += 1
        if n.op_type == "MatMul" and n.input[1] in known and known[n.input[1]].ndim == 1:
            column, answer = n.output[0] + "_column", n.output[0]
            graph.initializer.append(numpy_helper.from_array(known[n.input[1]].reshape(-1, 1), column + "_right"))
            graph.initializer.append(numpy_helper.from_array(np.array([-1], np.int64), column + "_axis"))
            n.input[1], n.output[0] = column + "_right", column
            nodes += [n, helper.make_node("Squeeze", [column, column + "_axis"], [answer], n.name + "/Squeeze")]
            rows += 1
            continue
        nodes.append(n)
    del graph.node[:]
    graph.node.extend(nodes)
    onnx.checker.check_model(model)
    onnx.save(model, path)
    print(f"{path}: {reshapes} Reshape and {rows} MatMul made ready for graphics cards")


if __name__ == "__main__":
    for file in sys.argv[1:]: ready_for_cards(file)
