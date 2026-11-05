#include "ui/GridCalibrationDialog.h"

#include <QFontDatabase>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPixmap>
#include <QResizeEvent>
#include <QShowEvent>
#include <QVBoxLayout>

namespace pdi {

namespace {
QLabel* createImageCanvasLabel(const QString& placeholder, int minW = 280, int minH = 180)
{
    auto* lbl = new QLabel(placeholder);
    lbl->setMinimumSize(minW, minH);
    lbl->setAlignment(Qt::AlignCenter);
    lbl->setStyleSheet(
        "background-color: #16181d; color: #b0b8c4; "
        "border: 1px solid #3a3f4b; border-radius: 4px; padding: 2px;"
    );
    return lbl;
}
} // namespace

GridCalibrationDialog::GridCalibrationDialog(ProtoboardAnalyzer* analyzer, QWidget* parent)
    : QWidget(parent)
    , m_analyzer(analyzer)
{
    setupUi();
}

void GridCalibrationDialog::setupUi()
{
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(6, 6, 6, 6);

    // Barra superior de controles y estado
    auto* topBarLayout = new QHBoxLayout();
    m_lblSummaryBanner = new QLabel("Calibración geométrica lista.");
    m_lblSummaryBanner->setStyleSheet(
        "font-weight: bold; color: #1b5e20; background-color: #e8f5e9; "
        "border: 1px solid #81c784; border-radius: 4px; padding: 5px 8px;"
    );

    m_chkSimulatePerspective = new QCheckBox(
        "Simular captura con perspectiva (Homografía)"
    );
    m_chkSimulatePerspective->setChecked(true);

    m_btnRecalculate = new QPushButton("Actualizar Calibración");
    m_btnRecalculate->setStyleSheet("padding: 4px 10px;");

    topBarLayout->addWidget(m_lblSummaryBanner, 1);
    topBarLayout->addSpacing(8);
    topBarLayout->addWidget(m_chkSimulatePerspective);
    topBarLayout->addWidget(m_btnRecalculate);
    mainLayout->addLayout(topBarLayout);

    // Cuerpo central: Izquierda (Pestañas con las vistas OpenCV) + Derecha (Métricas y Matriz H)
    auto* bodyLayout = new QHBoxLayout();

    m_tabWidget = new QTabWidget(this);

    // Pestaña 0: Vista Cuádruple 2x2 de las 4 etapas
    auto* quadPage = new QWidget();
    auto* quadGrid = new QGridLayout(quadPage);
    quadGrid->setSpacing(6);

    auto* grp1 = new QGroupBox("1. Esquinas Fiduciales (P1-P4)");
    auto* l1 = new QVBoxLayout(grp1);
    m_quadStep1 = createImageCanvasLabel("Etapa 1");
    l1->addWidget(m_quadStep1);

    auto* grp2 = new QGroupBox("2. Rectificación Geométrica (Homografía)");
    auto* l2 = new QVBoxLayout(grp2);
    m_quadStep2 = createImageCanvasLabel("Etapa 2");
    l2->addWidget(m_quadStep2);

    auto* grp3 = new QGroupBox("3. Segmentación Morfológica de Pines");
    auto* l3 = new QVBoxLayout(grp3);
    m_quadStep3 = createImageCanvasLabel("Etapa 3");
    l3->addWidget(m_quadStep3);

    auto* grp4 = new QGroupBox("4. Reconstrucción de Grilla Lógica y Nodos");
    auto* l4 = new QVBoxLayout(grp4);
    m_quadStep4 = createImageCanvasLabel("Etapa 4");
    l4->addWidget(m_quadStep4);

    quadGrid->addWidget(grp1, 0, 0);
    quadGrid->addWidget(grp2, 0, 1);
    quadGrid->addWidget(grp3, 1, 0);
    quadGrid->addWidget(grp4, 1, 1);

    m_tabWidget->addTab(quadPage, "Resumen (4 Etapas)");

    // Pestañas individuales ampliadas (1 a 4)
    auto createSinglePage = [](QLabel*& outLabel, const QString& descText) -> QWidget* {
        auto* page = new QWidget();
        auto* layout = new QVBoxLayout(page);
        auto* descLbl = new QLabel(descText);
        descLbl->setWordWrap(true);
        descLbl->setStyleSheet("color: #333333; padding: 4px; font-size: 12px;");
        outLabel = createImageCanvasLabel("Vista detallada", 480, 320);
        layout->addWidget(descLbl);
        layout->addWidget(outLabel, 1);
        return page;
    };

    m_tabWidget->addTab(
        createSinglePage(
            m_fullStep1,
            "<b>Etapa 1 - Detección de Esquinas y Cuadrilátero de la Placa:</b> "
            "Se identifican los 4 vértices exteriores (P1..P4) de la protoboard y sus diagonales de control "
            "para estimar la inclinación y distorsión proyectiva respecto al plano de la cámara."
        ),
        "1. Perspectiva"
    );

    m_tabWidget->addTab(
        createSinglePage(
            m_fullStep2,
            "<b>Etapa 2 - Calibración Geométrica mediante Homografía Planar:</b> "
            "A partir de las correspondencias P1..P4 se calcula la matriz de transformación proyectiva H (3x3) "
            "con <code>cv::getPerspectiveTransform</code> y se aplica <code>cv::warpPerspective</code>. "
            "Se establece la escala física usando el paso estándar entre pines (2.54 mm)."
        ),
        "2. Rectificación"
    );

    m_tabWidget->addTab(
        createSinglePage(
            m_fullStep3,
            "<b>Etapa 3 - Detección Morfológica de Agujeros (Pines):</b> "
            "Se aplica una transformación morfológica <i>Black-Hat</i> (<code>cv::MORPH_BLACKHAT</code>) "
            "seguida de umbralización y filtrado de contornos para localizar "
            "los centroides (x, y) de cada cavidad de inserción."
        ),
        "3. Pines"
    );

    m_tabWidget->addTab(
        createSinglePage(
            m_fullStep4,
            "<b>Etapa 4 - Reconstrucción de Grilla Lógica y Nodos Eléctricos:</b> "
            "Se ajusta la malla regular sobre el plano rectificado mapeando las 35 columnas verticales, "
            "las 10 filas (A-E superiores y F-J inferiores separadas por el canal central) y los 4 buses "
            "horizontales de alimentación (VCC / GND)."
        ),
        "4. Grilla y Nodos"
    );

    bodyLayout->addWidget(m_tabWidget, 3);

    // Panel derecho de Parámetros de Calibración
    auto* rightGroup = new QGroupBox("Parámetros de Calibración");
    rightGroup->setMinimumWidth(270);
    rightGroup->setMaximumWidth(320);
    auto* rightLayout = new QVBoxLayout(rightGroup);

    m_tableMetrics = new QTableWidget(10, 2, rightGroup);
    m_tableMetrics->setHorizontalHeaderLabels({"Parámetro", "Valor"});
    m_tableMetrics->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tableMetrics->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_tableMetrics->verticalHeader()->setVisible(false);
    m_tableMetrics->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tableMetrics->setSelectionMode(QAbstractItemView::NoSelection);
    m_tableMetrics->setAlternatingRowColors(true);

    rightLayout->addWidget(m_tableMetrics, 1);

    auto* lblHomo = new QLabel("<b>Matriz de Homografía H (3x3):</b>");
    rightLayout->addWidget(lblHomo);

    m_txtHomography = new QPlainTextEdit(rightGroup);
    m_txtHomography->setReadOnly(true);
    m_txtHomography->setMaximumHeight(80);
    m_txtHomography->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    rightLayout->addWidget(m_txtHomography);

    auto* lblLegend = new QLabel(
        "<b>Leyenda de Grilla (Etapa 4):</b><br>"
        "• <span style='color:#00a83f;'><b>Verde (A-E):</b></span> Nodos sup. (5 pines/col)<br>"
        "• <span style='color:#d48800;'><b>Ámbar (F-J):</b></span> Nodos inf. (5 pines/col)<br>"
        "• <span style='color:#d32f2f;'><b>Rojo/Azul:</b></span> Buses (+VCC / -GND)"
    );
    lblLegend->setWordWrap(true);
    lblLegend->setStyleSheet(
        "background-color: #f5f7fa; border: 1px solid #d0d7de; "
        "border-radius: 4px; padding: 6px; font-size: 11px;"
    );
    rightLayout->addWidget(lblLegend);

    bodyLayout->addWidget(rightGroup, 1);
    mainLayout->addLayout(bodyLayout, 1);

    // Conexiones
    connect(m_chkSimulatePerspective, &QCheckBox::toggled,
            this, &GridCalibrationDialog::onTogglePerspectiveSimulation);
    connect(m_btnRecalculate, &QPushButton::clicked,
            this, &GridCalibrationDialog::refreshCalibration);
    connect(m_tabWidget, &QTabWidget::currentChanged,
            this, &GridCalibrationDialog::onTabChanged);
}

void GridCalibrationDialog::refreshCalibration()
{
    if (!m_analyzer) {
        return;
    }

    bool simPersp = m_chkSimulatePerspective->isChecked();
    m_lastResult = m_analyzer->runGridCalibration(simPersp);

    m_lblSummaryBanner->setText(m_lastResult.statusSummary);

    auto setRow = [this](int row, const QString& key, const QString& val) {
        m_tableMetrics->setItem(row, 0, new QTableWidgetItem(key));
        m_tableMetrics->setItem(row, 1, new QTableWidgetItem(val));
    };

    setRow(0, "Estado", m_lastResult.success ? "CALIBRADO (OK)" : "ERROR");
    setRow(1, "Resolución Canónica", "800 x 500 px");
    setRow(2, "Ángulo Corregido", QString::number(m_lastResult.rotationAngle_deg, 'f', 2) + "°");
    setRow(3, "Paso Horiz. (ΔX)", QString("%1 px (2.54 mm)").arg(m_lastResult.pitchX_px, 0, 'f', 1));
    setRow(4, "Paso Vert. (ΔY)", QString("%1 px (3.18 mm)").arg(m_lastResult.pitchY_px, 0, 'f', 1));
    setRow(5, "Escala Métrica", QString("%1 px/mm").arg(m_lastResult.scale_px_per_mm, 0, 'f', 2));
    setRow(6, "Pines Detectados", QString("%1 cavidades").arg(m_lastResult.detectedHolesCount));
    setRow(7, "Grilla",
           QString("%1 Cols x %2 Filas").arg(m_lastResult.columnsCount).arg(m_lastResult.rowsCount));
    setRow(8, "Nodos Eléctricos",
           QString("%1 pistas + 4 buses").arg(m_lastResult.columnsCount * 2));
    setRow(9, "Error RMS",
           QString("%1 px").arg(m_lastResult.rmsReprojectionError_px, 0, 'f', 2));

    m_txtHomography->setPlainText(m_lastResult.homographyMatrixStr);

    updateImagesDisplay();
}

void GridCalibrationDialog::onTogglePerspectiveSimulation(bool /*checked*/)
{
    refreshCalibration();
}

void GridCalibrationDialog::onTabChanged(int /*index*/)
{
    updateImagesDisplay();
}

void GridCalibrationDialog::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    updateImagesDisplay();
}

void GridCalibrationDialog::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (!m_lastResult.success) {
        refreshCalibration();
    } else {
        updateImagesDisplay();
    }
}

void GridCalibrationDialog::updateImagesDisplay()
{
    if (!m_lastResult.success) {
        return;
    }

    // Actualizar vista 2x2
    setScaledPixmap(m_quadStep1, m_lastResult.step1PerspectiveInput);
    setScaledPixmap(m_quadStep2, m_lastResult.step2RectifiedBoard);
    setScaledPixmap(m_quadStep3, m_lastResult.step3HoleSegmentation);
    setScaledPixmap(m_quadStep4, m_lastResult.step4GridAndNodesMap);

    // Actualizar vistas individuales ampliadas
    setScaledPixmap(m_fullStep1, m_lastResult.step1PerspectiveInput);
    setScaledPixmap(m_fullStep2, m_lastResult.step2RectifiedBoard);
    setScaledPixmap(m_fullStep3, m_lastResult.step3HoleSegmentation);
    setScaledPixmap(m_fullStep4, m_lastResult.step4GridAndNodesMap);
}

void GridCalibrationDialog::setScaledPixmap(QLabel* label, const QImage& img)
{
    if (!label || img.isNull()) {
        return;
    }
    QSize targetSize = label->size() - QSize(8, 8);
    if (targetSize.width() <= 10 || targetSize.height() <= 10) {
        targetSize = QSize(320, 200);
    }
    QPixmap pix = QPixmap::fromImage(img);
    label->setPixmap(pix.scaled(targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

} // namespace pdi
