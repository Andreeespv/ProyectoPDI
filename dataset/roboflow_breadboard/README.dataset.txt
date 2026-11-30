# Breadboard Components Detection Dataset (YOLOv8 + OpenCV DNN Format)

Estructura estándar compatible con **Roboflow Universe**, **Ultralytics YOLOv8** e inferencia directa en C++ mediante **OpenCV `cv::dnn`**:

```text
dataset/roboflow_breadboard/
├── data.yaml                  # Definición de las 6 clases y rutas relativas de splits
├── best.onnx                  # Modelo YOLOv8n entrenado y exportado (ONNX opset 12) para cv::dnn
├── README.dataset.txt         # Documentación del dataset y flujo de entrenamiento
├── train/                     # 540 imágenes de entrenamiento + etiquetas YOLO (.txt)
├── valid/                     # 96 imágenes de validación (incluye circuitos curados rf_01..rf_06)
└── test/                      # 64 imágenes independientes de evaluación final
```

## Clases del Modelo (`data.yaml`)
- `0`: **Capacitor** (Cerámico de disco, monolítico y electrolítico radial)
- `1`: **Diode** (Rectificador 1N4007 y señal 1N4148)
- `2`: **IC** (Circuitos integrados DIP-8 / DIP-14 / DIP-16 sobre el canal central)
- `3`: **Jumper** (Cables puente horizontales, verticales y conexión a buses)
- `4`: **LED** (Diodos emisores de luz de 3 mm y 5 mm)
- `5`: **Resistor** (Resistencias axiales con bandas de color EIA)

## Regeneración y Reentrenamiento
1. Generar dataset local sintético-realista: `python scripts/generate_dataset.py`
2. Entrenar modelo YOLOv8 y exportar `best.onnx`: `python scripts/train_model.py --epochs 60 --imgsz 640`
3. (Opcional) Importar dataset externo desde Roboflow Universe: `python scripts/download_roboflow_dataset.py`
