# Reporte de Entrenamiento del Modelo YOLOv8 (ProtoboardAnalyzer)

- **Arquitectura:** `yolov8n.pt` exportado a `ONNX (opset 12)` para `cv::dnn`
- **Épocas:** `60` | **Resolución:** `640x640`
- **Pesos desplegados:** `dataset/roboflow_breadboard/best.onnx`

## Métricas en Conjunto de Prueba Independiente (`test`)
- **Precisión (P):** `99.83%`
- **Exhaustividad / Recall (R):** `99.96%`
- **mAP@0.50:** `100.00%`
- **mAP@0.50:0.95:** `95.45%`

## Desglose por Clase
| Clase | AP@0.50 | AP@0.50:0.95 |
| :--- | :---: | :---: |
| Capacitor | 100.00% | 98.10% |
| Diode | 100.00% | 95.79% |
| IC | 100.00% | 100.00% |
| Jumper | 100.00% | 85.90% |
| LED | 100.00% | 98.81% |
| Resistor | 100.00% | 94.08% |
