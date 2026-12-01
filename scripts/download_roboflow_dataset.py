#!/usr/bin/env python3
"""
Script auxiliar para descargar múltiples datasets de componentes en protoboard desde Roboflow Universe
en formato YOLOv8 compatible con ProtoboardAnalyzer (C++ / OpenCV) y entrenamiento en Ultralytics.

Uso:
    pip install roboflow
    set ROBOFLOW_API_KEY=tu_api_key_de_roboflow   (PowerShell: $env:ROBOFLOW_API_KEY="...")
    python scripts/download_roboflow_dataset.py
"""

import os
import sys
from pathlib import Path

DATASETS = [
    ("shivams7082-gmail-com", "circuit-components-detection-7gniu-n9cwv"),
    ("jbhepner", "component-detection-e5wj9"),
    ("ai-breadboard", "ai-breadboard"),
    ("py-pejtj", "breadboard-mfd5w"),
    ("53hgb8wsofpt-ozqj-mailngon-com", "electronic-components-recognition-shrmo-zdlrl"),
]


def download_single_dataset(rf, workspace: str, project_name: str, base_dir: Path) -> bool:
    target_dir = base_dir / project_name
    target_dir.mkdir(parents=True, exist_ok=True)

    print(f"\n--- Descargando {workspace}/{project_name} ---")
    try:
        project = rf.workspace(workspace).project(project_name)
        versions = project.versions()
        latest_version = versions[0].version if versions else 1

        print(f"Usando versión {latest_version} -> destino: {target_dir}")
        version = project.version(latest_version)
        version.download("yolov8", location=str(target_dir), overwrite=True)
        print(f"[OK] {project_name} descargado correctamente.")
        return True
    except Exception as exc:
        print(f"[ERROR] No se pudo descargar {workspace}/{project_name}: {exc}")
        return False


def main():
    api_key = os.environ.get("ROBOFLOW_API_KEY", "").strip()
    if not api_key:
        print("Error: Define la variable de entorno ROBOFLOW_API_KEY con tu clave privada de Roboflow.")
        print("Ejemplo PowerShell: $env:ROBOFLOW_API_KEY='xxxxxx'")
        print("Ejemplo CMD:        set ROBOFLOW_API_KEY=xxxxxx")
        print("Ejemplo Linux/WSL:  export ROBOFLOW_API_KEY=xxxxxx")
        sys.exit(1)

    try:
        from roboflow import Roboflow
    except ImportError:
        print("Instala primero el paquete de Roboflow: pip install roboflow")
        sys.exit(1)

    base_dir = Path(__file__).resolve().parent.parent / "dataset" / "roboflow_datasets"
    base_dir.mkdir(parents=True, exist_ok=True)

    rf = Roboflow(api_key=api_key)

    ok_count = 0
    for workspace, project_name in DATASETS:
        if download_single_dataset(rf, workspace, project_name, base_dir):
            ok_count += 1

    print(f"\nResumen: {ok_count}/{len(DATASETS)} datasets descargados en {base_dir}")


if __name__ == "__main__":
    main()
