#!/usr/bin/env python3
"""Turns the weights of RIFE 4.26 into between.onnx, which src/slow runs to make pictures in between two others.

RIFE works out where everything in the picture moves, then bends both pictures to the moment asked for and mixes them.
Here it only answers with the movement and the mix. The app does the bending itself, on the graphics card and with the
full-size pictures, so that this model can look at small ones: quick, and the result is as sharp as the footage.

    before, after   1 x 3 x height x width, red, green and blue from 0 to 1; sizes must be multiples of 64
    when            1 x 1 x 1 x 1, from 0 at `before` to 1 at `after`
    ways            1 x 5 x height x width: how far to look aside in `before` (x, y) and in `after` (x, y), in pixels,
                    and how much of the first to take, 0 to 1

The network is that of https://github.com/hzwer/Practical-RIFE (MIT licence), written out again for ONNX.

    python tools/export_between.py flownet.pkl between.onnx
"""
import sys
import numpy as np
import onnx
from onnx import helper, numpy_helper, TensorProto
import onnxruntime
import torch
import torch.nn as nn
import torch.nn.functional as F

SCALES = (16, 8, 4, 2, 1)


def conv(a, b, stride=2): return nn.Sequential(nn.Conv2d(a, b, 3, stride, 1), nn.LeakyReLU(0.2))


class Head(nn.Module):
    def __init__(self):
        super().__init__()
        self.cnn0, self.cnn1, self.cnn2 = nn.Conv2d(3, 16, 3, 2, 1), nn.Conv2d(16, 16, 3, 1, 1), nn.Conv2d(16, 16, 3, 1, 1)
        self.cnn3 = nn.ConvTranspose2d(16, 4, 4, 2, 1)

    def forward(self, x):
        for layer in (self.cnn0, self.cnn1, self.cnn2): x = F.leaky_relu(layer(x), 0.2)
        return self.cnn3(x)


class ResConv(nn.Module):
    def __init__(self, c):
        super().__init__()
        self.conv, self.beta = nn.Conv2d(c, c, 3, 1, 1), nn.Parameter(torch.ones(1, c, 1, 1))

    def forward(self, x): return F.leaky_relu(self.conv(x) * self.beta + x, 0.2)


def resize(x, factor): return x if factor == 1 else F.interpolate(x, scale_factor=factor, mode="bilinear", align_corners=False)


class Block(nn.Module):
    def __init__(self, inputs, c):
        super().__init__()
        self.conv0 = nn.Sequential(conv(inputs, c // 2), conv(c // 2, c))
        self.convblock = nn.Sequential(*(ResConv(c) for _ in range(8)))
        self.lastconv = nn.Sequential(nn.ConvTranspose2d(c, 52, 4, 2, 1), nn.PixelShuffle(2))

    def forward(self, x, flow, scale):
        x = resize(x, 1 / scale)
        if flow is not None: x = torch.cat((x, resize(flow, 1 / scale) / scale), 1)
        out = resize(self.lastconv(self.convblock(self.conv0(x))), scale)
        return out[:, :4] * scale, out[:, 4:5], out[:, 5:]


def bend(x, flow):
    """Each point of the answer comes from as far aside in x as `flow` says, in pixels."""
    h, w = x.shape[2:]
    ys, xs = torch.arange(h, dtype=x.dtype).view(1, h, 1), torch.arange(w, dtype=x.dtype).view(1, 1, w)
    at = torch.stack(((xs + flow[:, 0]) * (2 / (w - 1)) - 1, (ys + flow[:, 1]) * (2 / (h - 1)) - 1), -1)
    return F.grid_sample(x, at, mode="bilinear", padding_mode="border", align_corners=True)


class Between(nn.Module):
    def __init__(self):
        super().__init__()
        self.encode = Head()
        for i, c in enumerate((192, 128, 96, 64, 32)): setattr(self, f"block{i}", Block(15 if i == 0 else 28, c))

    def forward(self, before, after, when):
        when = when.expand(1, 1, *before.shape[2:])
        f0, f1 = self.encode(before), self.encode(after)
        flow, mask, feat = self.block0(torch.cat((before, after, f0, f1, when), 1), None, SCALES[0])
        for i in range(1, 5):
            a, b = flow[:, :2], flow[:, 2:4]
            seen = torch.cat((bend(before, a), bend(after, b), bend(f0, a), bend(f1, b), when, mask, feat), 1)
            more, mask, feat = getattr(self, f"block{i}")(seen, flow, SCALES[i])
            flow = flow + more
        return torch.cat((flow, torch.sigmoid(mask)), 1)


def tidy(path):
    """Names the sizes, stores big weights as 16-bit numbers and widens them when the file is loaded."""
    model = onnx.load(path)
    for value in (*model.graph.input, *model.graph.output, *model.graph.value_info):
        for d in value.type.tensor_type.shape.dim:
            if d.dim_param: d.dim_param = {"64*h64": "height", "64*w64": "width"}.get(d.dim_param, d.dim_param)
    first = []
    for w in list(model.graph.initializer):
        if w.data_type != TensorProto.FLOAT or np.prod(w.dims) < 256: continue
        small = numpy_helper.from_array(numpy_helper.to_array(w).astype(np.float16), w.name + "_16")
        model.graph.initializer.remove(w)
        model.graph.initializer.append(small)
        first.append(helper.make_node("Cast", [small.name], [w.name], to=TensorProto.FLOAT))
    for i, n in enumerate(first): model.graph.node.insert(i, n)
    onnx.checker.check_model(model)
    onnx.save(model, path)


def main():
    if len(sys.argv) != 3: sys.exit(__doc__)
    weights = {k.removeprefix("module."): v for k, v in torch.load(sys.argv[1], map_location="cpu", weights_only=True).items()}
    model = Between().eval()
    missing, unused = model.load_state_dict({k: v for k, v in weights.items() if k.split(".")[0] not in ("teacher", "caltime")}, strict=False)
    if missing or unused: sys.exit(f"The weights don't fit. Missing: {missing}. Unused: {unused}.")
    torch.manual_seed(1)
    h, w = 256, 448
    ys, xs = torch.meshgrid(torch.arange(h) / 20.0, torch.arange(w) / 20.0, indexing="ij")
    def picture(shift): return torch.stack([0.5 + 0.4 * torch.sin((xs + shift) * a) * torch.cos(ys * b) for a, b in ((1, 1.3), (1.7, 0.8), (0.6, 2.1))])[None]
    inputs = (picture(0.0), picture(0.3), torch.full((1, 1, 1, 1), 0.5))
    size = {2: torch.export.Dim("h64", min=1, max=64) * 64, 3: torch.export.Dim("w64", min=1, max=64) * 64}
    with torch.no_grad():
        want = model(*inputs).numpy()
        torch.onnx.export(model, inputs, sys.argv[2], input_names=["before", "after", "when"], output_names=["ways"], opset_version=18,
                          dynamo=True, external_data=False, dynamic_shapes=(size, size, None))
    tidy(sys.argv[2])
    run = onnxruntime.InferenceSession(sys.argv[2], providers=["CPUExecutionProvider"])
    got = run.run(None, {n: v.numpy() for n, v in zip(("before", "after", "when"), inputs)})[0]
    off = np.abs(got - want).max()
    print(f"between.onnx: movement {want[0, 0].mean():.2f} and {want[0, 2].mean():.2f} pixels (6 in all), at most {off:.4f} from the original")
    if off > 0.05: sys.exit("The ONNX file gives other answers than the original.")


if __name__ == "__main__":
    main()
