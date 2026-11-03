# PDI - Analizador de Protoboard y Cajas de Componentes (OpenCV + Qt 6 + SQLite)

Aplicación de escritorio en C++17 para analizar fotos de protoboards, reconocer sus componentes electrónicos, verificar sus conexiones en los nodos de la placa y almacenar el inventario agrupado por **"Cajas"** en una base de datos SQLite local.

Incluye un entorno **Docker** con todas las dependencias preinstaladas (`Qt 6`, `OpenCV 4`, `SQLite 3`, `CMake`, `Ninja`, `GCC/Clang`, `GDB`) pensado para conectarse directamente como **Docker Device en Qt Creator** desde el PC de cada integrante del equipo.

---

## Estructura del Proyecto

```text
PDI/
├── CMakeLists.txt                  # Configuración de compilación CMake (Qt6 Widgets/Sql + OpenCV)
├── Dockerfile                      # Imagen Ubuntu 24.04 con Qt6, OpenCV y toolchain C++
├── docker-compose.yml              # Servicio de contenedor con montaje de workspace y X11/WSLg
├── .gitignore                      # Exclusiones para Git (builds, .user, bases de datos locales)
└── src/
    ├── main.cpp                    # Punto de entrada de la aplicación de escritorio
    ├── models/
    │   └── Types.h                 # Estructuras de datos (BoxRecord, BoardPhotoRecord, ComponentRecord, ConnectionRecord)
    ├── database/
    │   ├── DatabaseManager.h       # Capa de acceso a datos SQLite con Qt6::Sql
    │   └── DatabaseManager.cpp     # Creación automática de tablas (boxes, board_photos, components, connections)
    ├── vision/
    │   ├── ProtoboardAnalyzer.h    # Pipeline de procesamiento de imágenes con OpenCV
    │   └── ProtoboardAnalyzer.cpp  # Detección de componentes, mapeo de pines, comprobación de nodos y generador Demo
    └── ui/
        ├── MainWindow.h            # Ventana principal de escritorio
        ├── MainWindow.cpp          # Lógica de UI (selección de Cajas, carga de fotos, visualización de resultados)
        └── MainWindow.ui           # Diseño visual editable en el diseñador de Qt Creator
```

---

## 1. Construir la Imagen Docker (Una sola vez por desarrollador)

Abre una terminal en la carpeta raíz del proyecto y ejecuta:

```bash
docker build -t pdi-protoboard-dev:latest .
```

*(Opcionalmente, si prefieres usar Docker Compose)*:
```bash
docker compose build
```

---

## 2. Configurar Qt Creator Local con el Contenedor Docker

Qt Creator (versión 10 / 12 / 14+) soporta compilar, ejecutar y depurar directamente dentro de una imagen Docker sin instalar OpenCV ni librerías en tu máquina local:

1. **Activar el plugin Docker (si no está activo):**
   - En Qt Creator ve a **Help > About Plugins...** (o *Ayuda > Acerca de los plugins...*).
   - Busca **Docker** (bajo *Device Support*), márcalo y reinicia Qt Creator si te lo pide.

2. **Añadir la imagen como Dispositivo Docker:**
   - Ve a **Edit > Preferences > Devices** (*Editar > Preferencias > Dispositivos*).
   - En la pestaña **Devices**, haz clic en **Add... > Docker Device > Start Wizard**.
   - Selecciona el repositorio `pdi-protoboard-dev` y tag `latest`.
   - En **Paths to mount** (Rutas a montar), asegúrate de que esté incluida la carpeta donde tienes clonado este repositorio (ej. `C:/Users/tu_usuario/Documents/Proyectos/PDI`).
   - Haz clic en **Auto-detect Kit Items** (esto detectará automáticamente el compilador GCC/Clang, CMake, GDB y Qt 6 de dentro del contenedor y creará el Kit de compilación).
   - Pulsa **Apply** y **OK**.

3. **Abrir el proyecto:**
   - Ve a **File > Open File or Project...** y selecciona el archivo `CMakeLists.txt`.
   - Selecciona el Kit `Docker Image "pdi-protoboard-dev:latest"` que se acaba de crear y pulsa **Configure Project**.
   - ¡Listo! Ya puedes editar la interfaz en `MainWindow.ui`, compilar con `Ctrl+B` y ejecutar con `Ctrl+R`.

---

## 3. Visualizar la Ventana Gráfica (GUI) desde Docker en Windows

Para que al ejecutar la aplicación desde el contenedor Linux se abra la ventana en tu escritorio de Windows:
- **Con WSL 2 moderno (Windows 11 / Windows 10 actualizado con WSLg):** Funciona automáticamente a través de `/tmp/.X11-unix` y `DISPLAY=:0` (ya preconfigurado en `docker-compose.yml`).
- **Con servidor X11 externo en Windows (VcXsrv / XLaunch):** Si tu instalación de Docker Desktop requiere X11 por red, inicia *XLaunch* con *"Disable access control"* marcado y define la variable de entorno `DISPLAY=host.docker.internal:0.0` en la configuración de *Run* del proyecto en Qt Creator.

---

## 4. Probar el Flujo Completo sin Cámara / Fotos Reales

Al iniciar la aplicación:
1. Verás creada por defecto la **`[Caja #1] Caja Laboratorio 01`** (puedes añadir más cajas con el botón **+ Nueva Caja**).
2. Pulsa el botón **"Generar Protoboard Demo"**: OpenCV dibujará una protoboard sintética con resistencias, un LED, un circuito integrado y un cable puente.
3. Pulsa **"Analizar y Guardar"**:
   - Se registrará la foto asociada a la Caja activa en `protoboard_data.db`.
   - El módulo `ProtoboardAnalyzer` procesará la imagen con OpenCV, dibujará los recuadros delimitadores (*bounding boxes*) y estimará los nodos conectados.
   - Se actualizarán la tabla de componentes reconocidos y la lista de conexiones detectadas.
