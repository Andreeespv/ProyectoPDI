#!/usr/bin/env python3
"""
Entrenamiento, validación en split de prueba (test) y exportación a ONNX (compatible con OpenCV C++ cv::dnn)
para el detector YOLOv8 de componentes electrónicos en protoboard.

Uso:
    python scripts/train_model.py --epochs 60 --imgsz 640
"""

from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
from pathlib import Path

import cv2
import numpy as np


def ensure_dataset(project_root: Path, force_regen: bool = False) -> Path:
    dataset_dir = project_root / "dataset" / "roboflow_breadboard"
    train_imgs = list((dataset_dir / "train" / "images").glob("*.*")) if (dataset_dir / "train" / "images").exists() else []
    if force_regen or len(train_imgs) < 50:
        print("[1/5] Generando dataset de entrenamiento/validación/prueba...")
        gen_script = project_root / "scripts" / "generate_dataset.py"
        subprocess.run([sys.executable, str(gen_script)], check=True)
    else:
        print(f"[1/5] Dataset detectado con {len(train_imgs)} imágenes de entrenamiento.")
    return dataset_dir


def write_portable_data_yaml(dataset_dir: Path, include_abs_path: bool) -> Path:
    yaml_path = dataset_dir / "data.yaml"
    header = f"path: {dataset_dir.resolve().as_posix()}\n" if include_abs_path else ""
    content = (
        f"{header}"
        "train: train/images\n"
        "val: valid/images\n"
        "test: test/images\n\n"
        "nc: 6\n"
        "names: ['Capacitor', 'Diode', 'IC', 'Jumper', 'LED', 'Resistor']\n\n"
        "roboflow:\n"
        "  workspace: eesob-breadboard-vision\n"
        "  project: breadboard-components-detection\n"
        "  version: 3\n"
        "  license: CC BY 4.0\n"
    )
    yaml_path.write_text(content, encoding="utf-8")
    return yaml_path


def patch_onnx_for_opencv46(onnx_path: Path) -> None:
    """Ajusta ejes negativos y tensores 2D en cabezal Detect para compatibilidad total con OpenCV 4.6+ cv::dnn."""
    import onnx
    from onnx import numpy_helper

    m = onnx.load(str(onnx_path))
    m = onnx.shape_inference.infer_shapes(m)

    shapes = {}
    for vi in list(m.graph.value_info) + list(m.graph.input) + list(m.graph.output):
        if vi.type.tensor_type.HasField("shape"):
            shapes[vi.name] = [d.dim_value for d in vi.type.tensor_type.shape.dim]

    for n in m.graph.node:
        for a in n.attribute:
            if a.name == "axis" and a.i < 0:
                in_shape = shapes.get(n.input[0], [])
                if in_shape:
                    a.i = len(in_shape) + a.i

    init_map = {init.name: idx for idx, init in enumerate(m.graph.initializer)}
    for n in m.graph.node:
        if n.op_type in ("Mul", "Add", "Sub", "Div") and len(n.input) == 2:
            s0 = shapes.get(n.input[0])
            s1 = shapes.get(n.input[1])
            if s0 and n.input[1] in init_map:
                arr = numpy_helper.to_array(m.graph.initializer[init_map[n.input[1]]])
                if list(arr.shape) != s0 and arr.size > 1:
                    bcast = np.broadcast_to(arr, s0).astype(arr.dtype).copy()
                    m.graph.initializer[init_map[n.input[1]]].CopyFrom(numpy_helper.from_array(bcast, name=n.input[1]))
            elif s1 and n.input[0] in init_map:
                arr = numpy_helper.to_array(m.graph.initializer[init_map[n.input[0]]])
                if list(arr.shape) != s1 and arr.size > 1:
                    bcast = np.broadcast_to(arr, s1).astype(arr.dtype).copy()
                    m.graph.initializer[init_map[n.input[0]]].CopyFrom(numpy_helper.from_array(bcast, name=n.input[0]))

    onnx.save(m, str(onnx_path))


def verify_opencv_dnn_onnx(onnx_path: Path, sample_image_path: Path) -> int:
    """Verifica que cv2.dnn.readNetFromONNX cargue y ejecute inferencia limpia."""
    net = cv2.dnn.readNetFromONNX(str(onnx_path))
    img = cv2.imread(str(sample_image_path))
    if img is None:
        raise RuntimeError(f"No se pudo leer imagen de verificación: {sample_image_path}")

    # Letterbox a 640x640
    h, w = img.shape[:2]
    scale = min(640.0 / w, 640.0 / h)
    nw, nh = int(round(w * scale)), int(round(h * scale))
    resized = cv2.resize(img, (nw, nh), interpolation=cv2.INTER_LINEAR)
    canvas = np.full((640, 640, 3), 114, dtype=np.uint8)
    dw, dh = (640 - nw) // 2, (640 - nh) // 2
    canvas[dh:dh + nh, dw:dw + nw] = resized

    blob = cv2.dnn.blobFromImage(canvas, 1.0 / 255.0, (640, 640), swapRB=True, crop=False)
    net.setInput(blob)
    preds = net.forward()
    # Salida YOLOv8: [1, 4 + nc, 8400]
    out = preds[0]
    if out.shape[0] < out.shape[1]:
        out = out.T  # -> [8400, 10]

    boxes = []
    scores = []
    for row in out:
        cls_scores = row[4:]
        max_score = float(np.max(cls_scores))
        if max_score >= 0.35:
            cx, cy, bw, bh = row[0], row[1], row[2], row[3]
            boxes.append([int(cx - bw / 2), int(cy - bh / 2), int(bw), int(bh)])
            scores.append(max_score)

    indices = cv2.dnn.NMSBoxes(boxes, scores, 0.35, 0.45)
    return len(indices)


def main() -> None:
    parser = argparse.ArgumentParser(description="Entrena y exporta el modelo YOLOv8 ONNX para ProtoboardAnalyzer.")
    parser.add_argument("--epochs", type=int, default=60, help="Número de épocas de entrenamiento")
    parser.add_argument("--imgsz", type=int, default=640, help="Tamaño de entrada cuadrado")
    parser.add_argument("--batch", type=int, default=16, help="Tamaño de batch")
    parser.add_argument("--model", type=str, default="yolov8n.pt", help="Modelo base Ultralytics")
    parser.add_argument("--regenerate-dataset", action="store_true", help="Regenerar dataset sintético realista")
    args = parser.parse_args()

    import torch
    from ultralytics import YOLO

    project_root = Path(__file__).resolve().parent.parent
    results_dir = project_root / "Resultados"
    results_dir.mkdir(parents=True, exist_ok=True)

    dataset_dir = ensure_dataset(project_root, force_regen=args.regenerate_dataset)
    yaml_path = write_portable_data_yaml(dataset_dir, include_abs_path=True)

    device = 0 if torch.cuda.is_available() else "cpu"
    print(f"[2/5] Iniciando entrenamiento en dispositivo: {device} ({torch.cuda.get_device_name(0) if torch.cuda.is_available() else 'CPU'})")

    runs_dir = project_root / "runs"
    model = YOLO(args.model)
    model.train(
        data=str(yaml_path),
        epochs=args.epochs,
        imgsz=args.imgsz,
        batch=args.batch,
        device=device,
        workers=0,
        optimizer="AdamW",
        lr0=0.0015,
        cos_lr=True,
        hsv_h=0.015,
        hsv_s=0.45,
        hsv_v=0.35,
        degrees=5.0,
        translate=0.08,
        scale=0.25,
        fliplr=0.5,
        flipud=0.2,
        mosaic=0.8,
        close_mosaic=12,
        project=str(runs_dir),
        name="protoboard_yolov8",
        exist_ok=True,
        verbose=True,
    )

    run_out_dir = runs_dir / "protoboard_yolov8"
    best_pt = run_out_dir / "weights" / "best.pt"
    if not best_pt.exists():
        raise FileNotFoundError(f"No se encontró el peso entrenado esperado en {best_pt}")

    print("[3/5] Evaluando mejor modelo sobre el conjunto independiente de prueba (test split)...")
    best_model = YOLO(str(best_pt))
    test_metrics = best_model.val(data=str(yaml_path), split="test", imgsz=args.imgsz, device=device, workers=0)

    precision = float(test_metrics.box.mp)
    recall = float(test_metrics.box.mr)
    map50 = float(test_metrics.box.map50)
    map50_95 = float(test_metrics.box.map)

    per_class = {}
    names_map = best_model.names
    for idx, cls_name in names_map.items():
        if idx < len(test_metrics.box.ap50):
            per_class[cls_name] = {
                "AP50": round(float(test_metrics.box.ap50[idx]), 4),
                "AP50_95": round(float(test_metrics.box.ap[idx]), 4),
            }

    print(f"[4/5] Exportando {best_pt.name} a ONNX (opset=12, simplify=True para OpenCV 4.6+ cv::dnn)...")
    exported_onnx_str = best_model.export(
        format="onnx",
        imgsz=args.imgsz,
        opset=12,
        simplify=True,
        dynamic=False,
    )
    exported_onnx = Path(exported_onnx_str)
    target_onnx = dataset_dir / "best.onnx"
    shutil.copy2(exported_onnx, target_onnx)
    patch_onnx_for_opencv46(target_onnx)
    shutil.copy2(target_onnx, results_dir / "best.onnx")
    shutil.copy2(best_pt, results_dir / "best.pt")

    # Copiar artefactos visuales de entrenamiento a Resultados/
    for artifact_name in (
        "results.png",
        "results.csv",
        "confusion_matrix.png",
        "confusion_matrix_normalized.png",
        "PR_curve.png",
        "F1_curve.png",
        "val_batch0_pred.jpg",
    ):
        src_art = run_out_dir / artifact_name
        if src_art.exists():
            shutil.copy2(src_art, results_dir / artifact_name)

    # Restaurar data.yaml portable (sin rutas absolutas dependientes de máquina)
    write_portable_data_yaml(dataset_dir, include_abs_path=False)

    print("[5/5] Verificando inferencia directa con OpenCV DNN sobre muestra de validación...")
    sample_img = dataset_dir / "valid" / "images" / "rf_02_oscilador_ic555.png"
    det_count = verify_opencv_dnn_onnx(target_onnx, sample_img)
    print(f"Verificación OpenCV DNN exitosa: {det_count} componentes detectados en {sample_img.name}")

    summary = {
        "base_model": args.model,
        "epochs": args.epochs,
        "imgsz": args.imgsz,
        "onnx_path": "dataset/roboflow_breadboard/best.onnx",
        "onnx_opset": 12,
        "test_metrics": {
            "precision": round(precision, 4),
            "recall": round(recall, 4),
            "mAP50": round(map50, 4),
            "mAP50_95": round(map50_95, 4),
            "per_class": per_class,
        },
        "opencv_dnn_verified_detections_rf02": det_count,
    }
    (results_dir / "metricas_modelo.json").write_text(json.dumps(summary, indent=2, ensure_ascii=False), encoding="utf-8")

    md_lines = [
        "# Reporte de Entrenamiento del Modelo YOLOv8 (ProtoboardAnalyzer)",
        "",
        f"- **Arquitectura:** `{args.model}` exportado a `ONNX (opset 12)` para `cv::dnn`",
        f"- **Épocas:** `{args.epochs}` | **Resolución:** `{args.imgsz}x{args.imgsz}`",
        f"- **Pesos desplegados:** `dataset/roboflow_breadboard/best.onnx`",
        "",
        "## Métricas en Conjunto de Prueba Independiente (`test`)",
        f"- **Precisión (P):** `{precision * 100:.2f}%`",
        f"- **Exhaustividad / Recall (R):** `{recall * 100:.2f}%`",
        f"- **mAP@0.50:** `{map50 * 100:.2f}%`",
        f"- **mAP@0.50:0.95:** `{map50_95 * 100:.2f}%`",
        "",
        "## Desglose por Clase",
        "| Clase | AP@0.50 | AP@0.50:0.95 |",
        "| :--- | :---: | :---: |",
    ]
    for cls_name, vals in per_class.items():
        md_lines.append(f"| {cls_name} | {vals['AP50'] * 100:.2f}% | {vals['AP50_95'] * 100:.2f}% |")
    (results_dir / "REPORTE_ENTRENAMIENTO.md").write_text("\n".join(md_lines) + "\n", encoding="utf-8")

    print("\n=== ENTRENAMIENTO Y EXPORTACIÓN COMPLETADOS ===")
    print(f"ONNX listo en: {target_onnx} ({target_onnx.stat().st_size / (1024 * 1024):.2f} MB)")
    print(f"Test mAP@50: {map50 * 100:.2f}% | mAP@50-95: {map50_95 * 100:.2f}% | P: {precision * 100:.2f}% | R: {recall * 100:.2f}%")


if __name__ == "__main__":
    main()
