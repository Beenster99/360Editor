#!/usr/bin/env python3
"""Turns Meta's SAM 2.1 small checkpoint into the four ONNX files that src/track runs.

    see       picture -> features
    attend    features + what is remembered of the subject -> features that know the subject
    mark      features + clicks -> three candidate outlines, how good each is, whether the subject is there
    remember  features + outline -> one memory

SAM 2's own video code keeps the memories; here that is SubjectModel.cpp's job, so every size is fixed.
Weights are stored as 16-bit numbers, which halves the download. They are widened again when loaded.

Needs torch, torchvision, onnx, onnxscript, onnxruntime, hydra-core, iopath and SAM 2 itself (tools/get_tracker.py fetches it).
"""
import argparse, math, os, sys
import numpy as np
import onnx
import onnxruntime
from onnx import numpy_helper, helper, TensorProto
import torch
import torch.nn.functional as F

SIZE = 512          # pixels per side of the picture the model sees
MEMORIES, POINTERS = 7, 16
MEAN, STD = (0.485, 0.456, 0.406), (0.229, 0.224, 0.225)


def load(checkpoint):
    from hydra import compose
    from hydra.utils import instantiate
    from omegaconf import OmegaConf
    import sam2  # noqa: F401  registers its configuration folder with hydra
    cfg = compose(config_name="configs/sam2.1/sam2.1_hiera_s.yaml", overrides=[f"++model.image_size={SIZE}"])
    OmegaConf.resolve(cfg)
    model = instantiate(cfg.model, _recursive_=True)
    model.load_state_dict(torch.load(checkpoint, map_location="cpu", weights_only=True)["model"])
    return model.eval()


def make_rotary_real(model):
    """ONNX has no complex numbers, so the rotary position code is rewritten with sines and cosines.
    It also learns to ignore empty memory slots, through `hide`."""
    from sam2.modeling.sam.transformer import RoPEAttention
    side = SIZE // 16
    turns = RoPEAttention(256, 1, feat_sizes=(side, side)).freqs_cis
    box = {"hide": None, "turns": (turns.real.float()[None, None], turns.imag.float()[None, None])}

    def turn(x, cos, sin):
        a, b = x[..., 0::2], x[..., 1::2]
        return torch.stack([a * cos - b * sin, a * sin + b * cos], -1).flatten(-2)

    def forward(self, q, k, v, num_k_exclude_rope=0):
        q, k, v = (self._separate_heads(f(t), self.num_heads) for f, t in ((self.q_proj, q), (self.k_proj, k), (self.v_proj, v)))
        cos, sin = box["turns"]
        q = turn(q, cos, sin)
        n = side * side
        cross = self.rope_k_repeat
        times = MEMORIES if cross else 1
        turned = turn(k[:, :, :n * times], cos.repeat(1, 1, times, 1), sin.repeat(1, 1, times, 1))
        k = torch.cat([turned, k[:, :, n * times:]], 2) if cross else turned
        score = q @ k.transpose(-2, -1) / math.sqrt(q.shape[-1])
        if cross: score = score + box["hide"]
        return self.out_proj(self._recombine_heads(score.softmax(-1) @ v))
    RoPEAttention.forward = forward
    return box


class See(torch.nn.Module):
    def __init__(self, m):
        super().__init__()
        self.m = m
        self.register_buffer("mean", torch.tensor(MEAN).view(1, 3, 1, 1) * 255)
        self.register_buffer("std", torch.tensor(STD).view(1, 3, 1, 1) * 255)

    def forward(self, picture):  # 1 x SIZE x SIZE x RGB, bytes
        x = (picture.permute(0, 3, 1, 2).float() - self.mean) / self.std
        fine, middle, coarse = self.m.forward_image(x)["backbone_fpn"]
        return coarse, coarse + self.m.no_mem_embed.view(1, -1, 1, 1), fine, middle


class Attend(torch.nn.Module):
    def __init__(self, m, box):
        super().__init__()
        self.m, self.box = m, box
        side = SIZE // 16
        self.register_buffer("here", m.image_encoder.neck.position_encoding(torch.zeros(1, 1, side, side)).flatten(2).permute(2, 0, 1))
        there = m.memory_encoder.position_encoding(torch.zeros(1, 1, side, side)).flatten(2).permute(2, 0, 1)
        # Slot 0 is the picture the person clicked. Slots 1 to 6 run from the oldest to the newest.
        times = [m.maskmem_tpos_enc[MEMORIES - 1 - slot] for slot in range(MEMORIES)]
        self.register_buffer("there", torch.cat([there + t for t in times]).detach())

    def forward(self, features, memories, memory_used, pointers, pointer_age, pointer_used):
        from sam2.modeling.sam2_utils import get_1d_sine_pe
        m, side = self.m, SIZE // 16
        curr = features.flatten(2).permute(2, 0, 1)
        spatial = memories.permute(0, 2, 3, 1).reshape(MEMORIES * side * side, 1, 64)
        age = m.obj_ptr_tpos_proj(get_1d_sine_pe(pointer_age / (POINTERS - 1), dim=256))
        memory = torch.cat([spatial, pointers.reshape(POINTERS * 4, 1, 64)])
        pos = torch.cat([self.there, age[:, None].repeat(1, 4, 1).reshape(POINTERS * 4, 1, 64)])
        used = torch.cat([memory_used[:, None].repeat(1, side * side).flatten(), pointer_used[:, None].repeat(1, 4).flatten()])
        self.box["hide"] = ((1 - used) * -1e4)[None, None, None]
        out = m.memory_attention(curr=curr, curr_pos=self.here, memory=memory, memory_pos=pos, num_obj_ptr_tokens=POINTERS * 4)
        return out.permute(1, 2, 0).reshape(1, 256, side, side)


class Mark(torch.nn.Module):
    def __init__(self, m):
        super().__init__()
        self.m = m

    def forward(self, features, fine, middle, points, labels):
        m = self.m
        sparse, dense = m.sam_prompt_encoder(points=(points, labels), boxes=None, masks=None)
        masks, quality, tokens, present = m.sam_mask_decoder(
            image_embeddings=features, image_pe=m.sam_prompt_encoder.get_dense_pe(), sparse_prompt_embeddings=sparse,
            dense_prompt_embeddings=dense, multimask_output=True, repeat_image=False, high_res_features=[fine, middle])
        seen = (present > 0).float()
        return masks, quality, present, m.obj_ptr_proj(tokens) * seen + (1 - seen) * m.no_obj_ptr


class Remember(torch.nn.Module):
    def __init__(self, m):
        super().__init__()
        self.m = m

    def forward(self, features, mask, present):
        m = self.m
        big = F.interpolate(mask, size=(SIZE, SIZE), mode="bilinear", align_corners=False)
        big = torch.sigmoid(big) * m.sigmoid_scale_for_mem_enc + m.sigmoid_bias_for_mem_enc
        out = m.memory_encoder(features, big, skip_mask_sigmoid=True)["vision_features"]
        return out + (1 - (present > 0).float())[..., None, None] * m.no_obj_embed_spatial[..., None, None]


def halve(path):
    """Stores large weights as 16-bit numbers, and equal ones once."""
    model = onnx.load(path)
    first, same = {}, {}
    for w in list(model.graph.initializer):
        key = (w.data_type, tuple(w.dims), w.raw_data)
        if np.prod(w.dims) >= 256 and key in first:
            same[w.name] = first[key]
            model.graph.initializer.remove(w)
        else: first[key] = w.name
    for n in model.graph.node:
        for i, name in enumerate(n.input): n.input[i] = same.get(name, name)
    casts = []
    for w in model.graph.initializer:
        if w.data_type != TensorProto.FLOAT or np.prod(w.dims) < 256: continue
        name, values = w.name, numpy_helper.to_array(w)
        if np.abs(values).max() > 6e4: continue
        w.CopyFrom(numpy_helper.from_array(values.astype(np.float16), name + "_16"))
        casts.append(helper.make_node("Cast", [name + "_16"], [name], to=TensorProto.FLOAT))
    for c in reversed(casts): model.graph.node.insert(0, c)
    onnx.checker.check_model(model)
    onnx.save(model, path)


def build(checkpoint):
    model = load(checkpoint)
    for p in model.parameters(): p.requires_grad_(False)
    box = make_rotary_real(model)
    side = SIZE // 16
    f, fine, middle = torch.randn(1, 256, side, side), torch.randn(1, 32, side * 4, side * 4), torch.randn(1, 64, side * 2, side * 2)
    return {
        "see": (See(model), (torch.randint(0, 256, (1, SIZE, SIZE, 3), dtype=torch.uint8),), ["picture"], ["features", "first_features", "fine", "middle"]),
        "attend": (Attend(model, box), (f, torch.randn(MEMORIES, 64, side, side), torch.ones(MEMORIES), torch.randn(POINTERS, 256),
                                        torch.arange(POINTERS).float(), torch.ones(POINTERS)),
                   ["features", "memories", "memory_used", "pointers", "pointer_age", "pointer_used"], ["conditioned"]),
        "mark": (Mark(model), (f, fine, middle, torch.zeros(1, 2, 2), -torch.ones(1, 2, dtype=torch.int32)),
                 ["features", "fine", "middle", "points", "labels"], ["masks", "quality", "present", "pointers"]),
        "remember": (Remember(model), (f, torch.randn(1, 1, side * 4, side * 4), torch.ones(1, 1)),
                     ["features", "mask", "present"], ["memory"]),
    }


def check(path, want, example, inputs):
    """The file must give the checkpoint's own answers, every time."""
    session = onnxruntime.InferenceSession(path, providers=["CPUExecutionProvider"])
    for _ in range(3):
        for got, w in zip(session.run(None, {n: e.numpy() for n, e in zip(inputs, example)}), want):
            off = np.abs(got - w).max() / np.abs(w).max()
            if not off < 0.01: raise SystemExit(f"{path} differs from the checkpoint by {off:.2%}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("checkpoint")
    ap.add_argument("out", help="folder for the four files")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    with torch.no_grad():
        for name, (module, example, inputs, outputs) in build(a.checkpoint).items():
            path = os.path.join(a.out, f"sam2-{name}.onnx")
            want = module.eval()(*example)  # before exporting, which leaves stand-ins in the model's caches
            want = [w.numpy() for w in (want if isinstance(want, tuple) else (want,))]
            # The older exporter leaves sizes to be worked out at run time, and ONNX Runtime then got one wrong
            # and read memory it had not written.
            torch.onnx.export(module, example, path, input_names=inputs, output_names=outputs,
                              opset_version=18, dynamo=True, external_data=False)
            halve(path)
            check(path, want, example, inputs)
            print(f"{path}: {os.path.getsize(path) / 1e6:.1f} MB")


if __name__ == "__main__":
    sys.exit(main())
