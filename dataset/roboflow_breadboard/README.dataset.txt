# Breadboard Components Detection Dataset (Roboflow YOLOv8 Format)

Estructura estándar de exportación de **Roboflow Universe** (formato YOLOv8 / YOLOv5 PyTorch / OpenCV DNN):

```text
dataset/roboflow_breadboard/
├── data.yaml                  # Definición de clases (Capacitor, Diode, IC, Jumper, LED, Resistor) y metadatos de Roboflow
├── README.dataset.txt         # Documentación del dataset y formato de etiquetas YOLO
├── best.onnx                  # (Opcional) Pesos exportados desde Roboflow/Ultralytics para inferencia con cv::dnn
└── valid/
    ├── images/                # Imágenes de circuitos en protoboard (.jpg / .png)
    └── labels/                # Anotaciones de Roboflow en formato YOLO normalizado: <class_id> <cx> <cy> <w> <h>
```

## Clases del Dataset (`data.yaml`)
- `0`: **Capacitor** (Capacitor cerámico / electrolítico)
- `1`: **Diode** (Diodo 1N4007 / Zener)
- `2`: **IC** (Circuito Integrado DIP-8 / DIP-14)
- `3`: **Jumper** (Cable puente de conexión)
- `4`: **LED** (Diodo emisor de luz)
- `5`: **Resistor** (Resistencia axial)

## Cómo agregar más imágenes o reemplazar con tu propio export de Roboflow
1. Exporta tu dataset desde [Roboflow Universe](https://universe.roboflow.com/) en formato **YOLOv8** (o ejecuta `python scripts/download_roboflow_dataset.py`).
2. Descomprime el contenido dentro de `dataset/roboflow_breadboard/`.
3. Si exportaste también el modelo entrenado a **ONNX** (`best.onnx`), colócalo en `dataset/roboflow_breadboard/best.onnx`: `ProtoboardAnalyzer` lo detectará automáticamente mediante `cv::dnn::readNetFromONNX`.
