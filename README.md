# PDI - Photoproto

Aplicación de escritorio nativa en **C++17** para detectar componentes electrónicos sobre protoboards mediante inferencia neuronal **YOLOv8 ONNX (`cv::dnn`)**, calibrar geométricamente la grilla de pines por homografía, reconstruir la topología eléctrica de nodos (con detección de cortocircuitos) y gestionar el inventario por **"Cajas"** en **SQLite**.

## Ejecución Directa en Windows

La versión portable lista para usar en Windows (64 bits) se encuentra disponible en la sección de **Releases** del repositorio:

1. Descarga el archivo comprimido **`ProtoboardAnalyzer_Windows_Portable.zip`** desde la última **Release** de GitHub.
2. Extrae el contenido del `.zip` en una carpeta de tu computador.
3. Abre la carpeta resultante (`ProtoboardAnalyzer_Windows/`) y ejecuta **`ProtoboardAnalyzer.exe`**.

> *(No requiere instalar Qt, OpenCV ni Python; todas las dependencias y el modelo neuronal ya vienen incluidos en la carpeta extraída).*

### Compilación desde el código fuente (Opcional)

Si deseas regenerar el `.exe` portable desde el código fuente en Windows con un solo comando:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build_windows_exe.ps1
```
