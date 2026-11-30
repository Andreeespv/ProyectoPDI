# Manual de Usuario — ProtoboardAnalyzer (PDI)

Aplicación de escritorio para identificar componentes electrónicos en protoboards, sus tipos, valores y conexiones eléctricas, gestionando el inventario por **Cajas** en SQLite.

## 1. Descripción de la Pantalla Principal y Menú Superior

La interfaz está organizada de forma limpia para priorizar la carga de fotografías desde el computador y la consulta de componentes, valores y conexiones:

- **Menú Superior (`Barra de Menús`):**
  1. **Archivo y Exportación:** Permite cargar una foto desde el PC (`Ctrl+O`) y exportar reportes en formato `JSON`, `CSV (Excel)`, `Netlist SPICE (.cir)` o `Imagen Anotada (.png)` (`Ctrl+E`).
  2. **Diagnóstico:** Abre la ventana dedicada de **Grilla y Calibración Geométrica por Homografía (`Ctrl+D`)**, donde se visualizan las 4 etapas de rectificación proyectiva y detección de pines.
  3. **Motor de IA y Análisis:** Permite configurar internamente el modo de detección, ajustar la sensibilidad (`Ctrl+U`), activar/desactivar la **Vista Previa Automática** y ejecutar el análisis (`F5`).
  4. **Ayuda:** Muestra la guía rápida de uso (`F1`).

- **Barra Superior de Control Rápido:**
  - **Caja de Inventario:** Selector de caja activa, botones `+ Nueva Caja` y `Eliminar`, y resumen del inventario guardado.
  - **Fotografía de Protoboard:** Botón **`Cargar Foto desde PC...`** y soporte para **arrastrar y soltar (*Drag & Drop*)** imágenes directamente en la ventana.
  - **Acciones Principales:** Contiene únicamente los dos botones esenciales de trabajo: **`Analizar`** y **`Exportar`**.

- **Área Central de Trabajo:**
  - **Panel Izquierdo (Componentes, Valores y Conexiones):**
    - **4 Tarjetas KPI:** Muestran **Componentes**, **Conexiones / Nodos**, **Estado Eléctrico** y **Estado Registro**.
    - **Tabla de 4 Columnas (`Componente`, `Tipo`, `Valor`, `Conexiones`):** Muestra cada elemento detectado (ej. `R1`, `Resistencia`, `220 Ω`, `C5 ↔ C11 (Conecta con: LED1)`). Puedes hacer **doble clic sobre cualquier celda de la columna `Valor`** para personalizar o ajustar el valor nominal y guardarlo en la base de datos.
    - **Pestañas Inferiores:** Muestran el listado de **Nodos y Conexiones** y el **Historial en Caja**.
  - **Panel Derecho (Visor Interactivo de Protoboard):**
    - Muestra la placa con selección por clic directo sobre los componentes, información emergente (*tooltips*), casilla **`Ver imagen original sin marcas`**, tarjeta de detalle del componente seleccionado y la **`Leyenda de clases:`** en español (**Resistencia, LED, Condensador, Circuito Integrado, Cable Puente, Diodo**).

---

## 2. Flujo de Uso

1. **Seleccionar o Crear una Caja:**
   - Elige una caja en el desplegable de *Caja de Inventario* o pulsa **`+ Nueva Caja`**.
2. **Cargar una Fotografía desde el PC:**
   - Pulsa **`Cargar Foto desde PC...`** (`Ctrl+O`) o **arrastra y suelta** cualquier archivo `.png`, `.jpg`, `.jpeg` o `.bmp` sobre la ventana.
3. **Analizar y Exportar:**
   - Pulsa el botón **`Analizar`** (`F5`) para guardar el registro en SQLite (`protoboard_data.db`). Si vuelves a pulsar **`Analizar`** sobre la misma foto, el sistema **actualiza el registro existente sin duplicar ni sumar componentes repetidos**.
   - Pulsa **`Exportar`** (`Ctrl+E`) para guardar los resultados en `JSON`, `CSV`, `SPICE (.cir)` o `PNG`.
