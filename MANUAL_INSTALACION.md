# Manual de Instalación — ProtoboardAnalyzer (PDI)

Guía rápida de instalación y despliegue para el analizador de protoboards (**C++17 + Qt 6 + OpenCV DNN + YOLOv8 ONNX + SQLite**). El sistema puede usarse **directamente como ejecutable portable `.exe` en Windows (sin Docker)** o compilarse desde el código fuente.

## 1. Opción A (Recomendada): Uso Directo en Windows sin Docker (`.exe` Portable)

La aplicación ya incluye una distribución nativa de 64 bits autocontenida con todas sus librerías (`Qt 6`, `OpenCV 4.10`, plugin `SQLite`) y el modelo neuronal entrenado (`best.onnx`).

### Requisitos Mínimos (Usuario Final)
- **Sistema Operativo:** Windows 10 o Windows 11 (64 bits).
- **Espacio en disco:** ~180 MB libres. No requiere instalar Docker, Python, Qt ni OpenCV.

### Pasos de Instalación y Ejecución
1. Ubica la carpeta portable generada en el proyecto:
   `dist/ProtoboardAnalyzer_Windows/` *(o descomprime `dist/ProtoboardAnalyzer_Windows_Portable.zip` en cualquier carpeta de tu PC)*.
2. Haz doble clic sobre **`ProtoboardAnalyzer.exe`**.
3. ¡Listo! La ventana gráfica abrirá de inmediato conectada a su base de datos local `protoboard_data.db` y al motor `YOLOv8 ONNX`.

> **Importante:** Mantén `ProtoboardAnalyzer.exe` dentro de su carpeta junto a las librerías `.dll` y la subcarpeta `dataset/roboflow_breadboard/`. Si deseas un acceso directo en el Escritorio, haz clic derecho en `ProtoboardAnalyzer.exe` -> *Enviar a > Escritorio (crear acceso directo)*.

---

## 2. Opción B: Compilar y Generar el `.exe` Nativo en Windows (Desarrolladores)

Si modificas el código fuente C++ y deseas regenerar el ejecutable portable de Windows sin usar Docker:

1. **Requisitos de compilación en Windows:**
   - **Visual Studio 2022** (carga de trabajo *Desarrollo para el escritorio con C++*).
   - **Qt 6.x (MSVC 64-bit)** instalado en `C:\Qt\` (incluye `CMake`, `Ninja` y `windeployqt`).
2. **Compilación y empaquetado automático en un comando:**
   Abre **PowerShell** en la raíz del repositorio y ejecuta:
   ```powershell
   powershell -ExecutionPolicy Bypass -File .\scripts\build_windows_exe.ps1
   ```
   El script descarga automáticamente el SDK oficial de OpenCV 4.10 si no existe, compila en modo `Release`, ejecuta la suite de pruebas `ProtoboardTests.exe` y actualiza tanto `dist\ProtoboardAnalyzer_Windows\ProtoboardAnalyzer.exe` como `dist\ProtoboardAnalyzer_Windows_Portable.zip`.

---

## 3. Opción C (Alternativa Multiplataforma / Linux): Entorno Docker

Para compilar o depurar en Linux / contenedores aislados:

```bash
docker compose up -d --build
docker exec -it pdi-protoboard-dev bash -c \
  "cmake -S /workspace -B /workspace/build -DCMAKE_BUILD_TYPE=Release && \
   cmake --build /workspace/build -j4 && \
   ctest --test-dir /workspace/build --output-on-failure"
```
En Windows 11 con **WSLg**, ejecuta `docker exec -it pdi-protoboard-dev /workspace/build/ProtoboardAnalyzer`. En Windows 10 con *VcXsrv*, inicia *XLaunch* con *Disable access control* y usa `DISPLAY=host.docker.internal:0.0`.

---

## 4. Reentrenamiento Opcional del Modelo IA (`best.onnx`)

El modelo `dataset/roboflow_breadboard/best.onnx` ya se entrega entrenado (`mAP@50 = 100%`, `mAP@50-95 = 95.45%`). Solo si deseas regenerar el dataset o reentrenar con nuevas imágenes:

```bash
python -m venv .venv
.venv\Scripts\activate
pip install ultralytics onnx onnxslim opencv-python
python scripts/generate_dataset.py
python scripts/train_model.py --epochs 60 --imgsz 640
```
Tras reentrenar, reemplaza `best.onnx` en `dist/ProtoboardAnalyzer_Windows/dataset/roboflow_breadboard/` (o vuelve a ejecutar `build_windows_exe.ps1`).
