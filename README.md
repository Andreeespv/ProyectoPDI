# PDI - Photoproto

Aplicación de escritorio nativa en **C++17** para detectar componentes electrónicos sobre protoboards mediante inferencia neuronal **YOLOv8 ONNX (`cv::dnn`)**, calibrar geométricamente la grilla de pines por homografía, reconstruir la topología eléctrica de nodos (con detección de cortocircuitos) y gestionar el inventario por **"Cajas"** en **SQLite**.

## Ejecución Directa en Windows 

La versión portable lista para usar en Windows (64 bits) se encuentra empaquetada en:
- **Ejecutable directo:** `dist/ProtoboardAnalyzer_Windows/ProtoboardAnalyzer.exe`
- **Paquete comprimido distribuible:** `dist/ProtoboardAnalyzer_Windows_Portable.zip`

Para regenerar el `.exe` portable desde el código fuente en Windows con un solo comando:
```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build_windows_exe.ps1
```
