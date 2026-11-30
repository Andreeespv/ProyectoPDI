# PDI - Analizador de Protoboard y Cajas de Componentes (YOLOv8 ONNX + OpenCV + Qt 6 + SQLite)

Aplicación de escritorio nativa en **C++17** para detectar componentes electrónicos sobre protoboards mediante inferencia neuronal **YOLOv8 ONNX (`cv::dnn`)**, calibrar geométricamente la grilla de pines por homografía, reconstruir la topología eléctrica de nodos (con detección de cortocircuitos) y gestionar el inventario por **"Cajas"** en **SQLite**.

## Ejecución Directa en Windows (Sin Docker)

La versión portable lista para usar en Windows (64 bits) se encuentra empaquetada en:
- **Ejecutable directo:** `dist/ProtoboardAnalyzer_Windows/ProtoboardAnalyzer.exe`
- **Paquete comprimido distribuible:** `dist/ProtoboardAnalyzer_Windows_Portable.zip`

Para regenerar el `.exe` portable desde el código fuente en Windows con un solo comando:
```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build_windows_exe.ps1
```

## Documentación Principal

- **[Manual de Instalación](MANUAL_INSTALACION.md):** Uso directo del `.exe` portable en Windows, compilación nativa con MSVC/Qt6 y alternativa Docker (<= 2 hojas).
- **[Manual de Usuario](MANUAL_USUARIO.md):** Guía paso a paso de la interfaz gráfica, modos de inferencia IA, consultas de nodos, alertas de cortocircuito y exportación (`JSON`, `CSV`, `SPICE`, `PNG`) (<= 2 hojas).
- **[Reporte de Entrenamiento IA](Resultados/REPORTE_ENTRENAMIENTO.md):** Métricas del modelo `YOLOv8n` en el conjunto de prueba independiente (`mAP@0.50 = 100.0%`, `mAP@0.50:0.95 = 95.45%`, `Precisión = 99.83%`, `Recall = 99.96%`).
