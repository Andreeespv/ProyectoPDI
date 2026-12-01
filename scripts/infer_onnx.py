#!/usr/bin/env python3
"""
Inferencia YOLOv8 ONNX mediante ONNX Runtime para ProtoboardAnalyzer.
Evita el bug de OpenCV 4.6.0 (shape_utils.hpp) al ejecutar modelos YOLOv8 ONNX en Linux/WSL.

Salida por stdout:
    CLASSES <c0>|<c1>|...
    DET <class_id> <class_name> <confidence> <x> <y> <w> <h>
"""

import ast
import sys
import numpy as np


def load_image_rgb(image_path: str):
    try:
        import cv2
        raw = np.fromfile(image_path, dtype=np.uint8)
        bgr = cv2.imdecode(raw, cv2.IMREAD_COLOR) if raw.size > 0 else None
        if bgr is None:
            bgr = cv2.imread(image_path)
        if bgr is None:
            raise RuntimeError(f"No se pudo leer la imagen: {image_path}")
        return cv2.cvtColor(bgr, cv2.COLOR_BGR2RGB)
    except ImportError:
        from PIL import Image
        img = Image.open(image_path).convert("RGB")
        return np.array(img)


def resize_rgb(img: np.ndarray, new_w: int, new_h: int) -> np.ndarray:
    try:
        import cv2
        return cv2.resize(img, (new_w, new_h), interpolation=cv2.INTER_LINEAR)
    except ImportError:
        from PIL import Image
        return np.array(Image.fromarray(img).resize((new_w, new_h), Image.BILINEAR))


def nms_class_aware(boxes: np.ndarray, class_ids: np.ndarray, scores: np.ndarray,
                    iou_thresh: float, max_dim: float) -> list[int]:
    if len(boxes) == 0:
        return []
    offsets = class_ids.astype(np.float32) * (max_dim * 2.0)
    x1 = boxes[:, 0] + offsets
    y1 = boxes[:, 1] + offsets
    x2 = x1 + boxes[:, 2]
    y2 = y1 + boxes[:, 3]
    areas = np.maximum(0.0, x2 - x1) * np.maximum(0.0, y2 - y1)
    order = scores.argsort()[::-1]

    keep = []
    while order.size > 0:
        i = int(order[0])
        keep.append(i)
        if order.size == 1:
            break
        xx1 = np.maximum(x1[i], x1[order[1:]])
        yy1 = np.maximum(y1[i], y1[order[1:]])
        xx2 = np.minimum(x2[i], x2[order[1:]])
        yy2 = np.minimum(y2[i], y2[order[1:]])

        inter = np.maximum(0.0, xx2 - xx1) * np.maximum(0.0, yy2 - yy1)
        union = areas[i] + areas[order[1:]] - inter + 1e-6
        iou = inter / union
        inds = np.where(iou <= iou_thresh)[0]
        order = order[inds + 1]
    return keep


def parse_class_names(meta_map: dict, num_classes: int) -> dict[int, str]:
    raw_names = meta_map.get("names", "")
    if raw_names:
        try:
            parsed = ast.literal_eval(raw_names)
            if isinstance(parsed, dict):
                return {int(k): str(v) for k, v in parsed.items()}
            if isinstance(parsed, list):
                return {i: str(v) for i, v in enumerate(parsed)}
        except Exception:
            pass

    if num_classes == 7:
        defaults = ["Breadboard", "Capacitor", "Diode", "IC", "LED", "Jumper", "Resistor"]
    elif num_classes == 8:
        defaults = ["Breadboard", "Capacitor", "Component Leg", "Diode", "IC", "Jumper", "LED", "Resistor"]
    else:
        defaults = ["Capacitor", "Diode", "IC", "Jumper", "LED", "Resistor"]
    return {i: defaults[i] if i < len(defaults) else f"Class-{i}" for i in range(num_classes)}


def main():
    if len(sys.argv) < 3:
        print("Uso: infer_onnx.py <model.onnx> <image_path> [conf_thresh] [iou_thresh]", file=sys.stderr)
        sys.exit(2)

    model_path = sys.argv[1]
    image_path = sys.argv[2]
    conf_thresh = float(sys.argv[3]) if len(sys.argv) > 3 else 0.18
    iou_thresh = float(sys.argv[4]) if len(sys.argv) > 4 else 0.45

    try:
        import onnxruntime as ort
    except ImportError:
        print("ERROR: Falta instalar onnxruntime (pip install onnxruntime numpy pillow)", file=sys.stderr)
        sys.exit(3)

    img_rgb = load_image_rgb(image_path)
    orig_h, orig_w = img_rgb.shape[:2]

    session = ort.InferenceSession(model_path, providers=["CPUExecutionProvider"])
    input_meta = session.get_inputs()[0]
    input_name = input_meta.name
    input_shape = input_meta.shape
    input_size = int(input_shape[2]) if len(input_shape) >= 4 and isinstance(input_shape[2], int) else 640

    scale = min(input_size / orig_w, input_size / orig_h)
    new_w = int(round(orig_w * scale))
    new_h = int(round(orig_h * scale))
    pad_x = (input_size - new_w) // 2
    pad_y = (input_size - new_h) // 2

    resized = resize_rgb(img_rgb, new_w, new_h)
    canvas = np.full((input_size, input_size, 3), 114, dtype=np.uint8)
    canvas[pad_y:pad_y + new_h, pad_x:pad_x + new_w] = resized

    blob = canvas.astype(np.float32) / 255.0
    blob = np.transpose(blob, (2, 0, 1))[np.newaxis, ...]

    outputs = session.run(None, {input_name: blob})
    out = outputs[0]
    if out.ndim == 3:
        out = out[0]
    if out.shape[0] < out.shape[1]:
        out = out.T

    num_classes = out.shape[1] - 4
    class_names = parse_class_names(session.get_modelmeta().custom_metadata_map, num_classes)
    ordered_names = [class_names.get(i, f"Class-{i}").strip() for i in range(num_classes)]
    print("CLASSES " + "|".join(ordered_names))

    scores_mat = out[:, 4:]
    class_ids = np.argmax(scores_mat, axis=1)
    confidences = scores_mat[np.arange(len(out)), class_ids]

    mask = confidences >= conf_thresh
    if not np.any(mask):
        return

    filtered = out[mask]
    class_ids = class_ids[mask]
    confidences = confidences[mask]

    cx = filtered[:, 0]
    cy = filtered[:, 1]
    bw = filtered[:, 2]
    bh = filtered[:, 3]
    if np.all(cx <= 2.0) and np.all(cy <= 2.0) and np.all(bw <= 2.0) and np.all(bh <= 2.0):
        cx = cx * input_size
        cy = cy * input_size
        bw = bw * input_size
        bh = bh * input_size

    cx = (cx - pad_x) / scale
    cy = (cy - pad_y) / scale
    bw = bw / scale
    bh = bh / scale

    x = np.clip(np.round(cx - bw * 0.5), 0, orig_w - 1)
    y = np.clip(np.round(cy - bh * 0.5), 0, orig_h - 1)
    w = np.clip(np.round(bw), 4, orig_w - x)
    h = np.clip(np.round(bh), 4, orig_h - y)

    boxes = np.stack([x, y, w, h], axis=1)
    keep = nms_class_aware(boxes, class_ids, confidences, iou_thresh, float(max(orig_w, orig_h)))

    for idx in keep:
        cid = int(class_ids[idx])
        cname = class_names.get(cid, f"Class-{cid}").strip().replace(" ", "_")
        conf = float(confidences[idx])
        bx, by, bw_i, bh_i = [int(v) for v in boxes[idx]]
        print(f"DET {cid} {cname} {conf:.4f} {bx} {by} {bw_i} {bh_i}")


if __name__ == "__main__":
    main()
