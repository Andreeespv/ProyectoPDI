#!/usr/bin/env python3
"""
Script auxiliar para descargar un dataset de componentes en protoboard desde Roboflow Universe
en formato YOLOv8 compatible directamente con ProtoboardAnalyzer (C++ / OpenCV).

Uso:
    pip install roboflow
    export ROBOFLOW_API_KEY="tu_api_key_de_roboflow"
    python scripts/download_roboflow_dataset.py
"""

import os
import sys
from pathlib import Path

def main():
    api_key = os.environ.get("ROBOFLOW_API_KEY", "").strip()
    if not api_key:
        print("Error: Define la variable de entorno ROBOFLOW_API_KEY con tu clave privada de Roboflow.")
        print("Ejemplo: set ROBOFLOW_API_KEY=xxxxxx  (Windows) o export ROBOFLOW_API_KEY=xxxxxx (Linux)")
        sys.exit(1)

    workspace = os.environ.get("ROBOFLOW_WORKSPACE", "android-yolo")
    project_name = os.environ.get("ROBOFLOW_PROJECT", "eesob")
    version_num = int(os.environ.get("ROBOFLOW_VERSION", "1"))

    try:
        from roboflow import Roboflow
    except ImportError:
        print("Instala primero el paquete de Roboflow: pip install roboflow")
        sys.exit(1)

    target_dir = Path(__file__).resolve().parent.parent / "dataset" / "roboflow_breadboard"
    target_dir.mkdir(parents=True, exist_ok=True)

    print(f"Descargando dataset Roboflow ({workspace}/{project_name} v{version_num}) en {target_dir}...")
    rf = Roboflow(api_key=api_key)
    project = rf.workspace(workspace).project(project_name)
    version = project.version(version_num)
    version.download("yolov8", location=str(target_dir), overwrite=True)
    print("Dataset descargado exitosamente en:", target_dir)

if __name__ == "__main__":
    main()
