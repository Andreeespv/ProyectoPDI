#include "ui/GridCalibrationDialog.h"

#include <QCursor>
#include <QEvent>
#include <QFontDatabase>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMouseEvent>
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
        "background-color: #232323; color: #cccccc; "
        "border: 1px solid #999999; padding: 2px;"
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
    mainLayout->setContentsMargins(8, 8, 8, 8);
    mainLayout->setSpacing(8);

    // Barra superior de controles y estado
    auto* topBarLayout = new QHBoxLayout();
    m_lblSummaryBanner = new QLabel("Calibración geométrica lista.");
    m_lblSummaryBanner->setStyleSheet(
        "color: #222222; background-color: #ffffff; "
        "border: 1px solid #bfbfbf; padding: 4px 8px;"
    );

    m_chkSimulatePerspective = new QCheckBox(
        "Simular captura con perspectiva (Homografía 3x3)"
    );
    m_chkSimulatePerspective->setChecked(true);

    m_btnRecalculate = new QPushButton("Recalcular");

    topBarLayout->addWidget(m_lblSummaryBanner, 1);
    topBarLayout->addSpacing(8);
    topBarLayout->addWidget(m_chkSimulatePerspective);
    topBarLayout->addWidget(m_btnRecalculate);
    mainLayout->addLayout(topBarLayout);

    // Cuerpo central: Izquierda (Pestañas con las vistas OpenCV) + Derecha (Métricas y Matriz H)
    auto* bodyLayout = new QHBoxLayout();
    bodyLayout->setSpacing(8);

    m_tabWidget = new QTabWidget(this);

    // Pestaña 0: Vista Cuádruple 2x2 de las 4 etapas
    auto* quadPage = new QWidget();
    auto* quadGrid = new QGridLayout(quadPage);
    quadGrid->setContentsMargins(6, 6, 6, 6);
    quadGrid->setSpacing(6);

    auto setupClickableQuad = [this](QGroupBox* grp, QLabel*& outLbl, const QString& placeholder) {
        auto* lay = new QVBoxLayout(grp);
        lay->setContentsMargins(4, 6, 4, 4);
        outLbl = createImageCanvasLabel(placeholder);
        outLbl->setCursor(Qt::PointingHandCursor);
        outLbl->setToolTip("Clic para ver en tamaño completo");
        outLbl->installEventFilter(this);
        lay->addWidget(outLbl);
    };

    auto* grp1 = new QGroupBox("1. Esquinas Fiduciales (P1-P4)");
    setupClickableQuad(grp1, m_quadStep1, "Etapa 1");

    auto* grp2 = new QGroupBox("2. Rectificación por Homografía");
    setupClickableQuad(grp2, m_quadStep2, "Etapa 2");

    auto* grp3 = new QGroupBox("3. Segmentación Morfológica de Pines");
    setupClickableQuad(grp3, m_quadStep3, "Etapa 3");

    auto* grp4 = new QGroupBox("4. Grilla Lógica (A-J, 1-35) y Nodos");
    setupClickableQuad(grp4, m_quadStep4, "Etapa 4");

    quadGrid->addWidget(grp1, 0, 0);
    quadGrid->addWidget(grp2, 0, 1);
    quadGrid->addWidget(grp3, 1, 0);
    quadGrid->addWidget(grp4, 1, 1);

    m_tabWidget->addTab(quadPage, "Resumen (4 Etapas)");

    // Pestañas individuales ampliadas (1 a 4)
    auto createSinglePage = [this](QLabel*& outLabel, const QString& descText) -> QWidget* {
        auto* page = new QWidget();
        auto* layout = new QVBoxLayout(page);
        layout->setContentsMargins(6, 6, 6, 6);
        layout->setSpacing(6);

        auto* headerBar = new QHBoxLayout();
        auto* descLbl = new QLabel(descText);
        descLbl->setWordWrap(true);
        descLbl->setStyleSheet("color: #222222; padding: 4px;");
        auto* btnBack = new QPushButton("Volver al Resumen");
        connect(btnBack, &QPushButton::clicked, this, [this]() {
            m_tabWidget->setCurrentIndex(0);
        });

        headerBar->addWidget(descLbl, 1);
        headerBar->addWidget(btnBack);

        outLabel = createImageCanvasLabel("Vista detallada", 480, 320);
        layout->addLayout(headerBar);
        layout->addWidget(outLabel, 1);
        return page;
    };

    m_tabWidget->addTab(
        createSinglePage(
            m_fullStep1,
            "<b>Etapa 1 - Detección de Esquinas:</b> "
            "Identificación de los 4 vértices exteriores (P1..P4) de la protoboard."
        ),
        "1. Perspectiva"
    );

    m_tabWidget->addTab(
        createSinglePage(
            m_fullStep2,
            "<b>Etapa 2 - Homografía Planar:</b> "
            "Cálculo de la matriz proyectiva H (3x3) y rectificación métrica (paso 2.54 mm)."
        ),
        "2. Rectificación"
    );

    m_tabWidget->addTab(
        createSinglePage(
            m_fullStep3,
            "<b>Etapa 3 - Detección de Pines:</b> "
            "Transformación morfológica Black-Hat y localización de cavidades."
        ),
        "3. Pines"
    );

    m_tabWidget->addTab(
        createSinglePage(
            m_fullStep4,
            "<b>Etapa 4 - Grilla Lógica y Nodos:</b> "
            "Mapeo de 35 columnas, 10 filas (A-E y F-J) y 4 rieles de alimentación."
        ),
        "4. Grilla y Nodos"
    );

    bodyLayout->addWidget(m_tabWidget, 3);

    // Panel derecho de Parámetros de Calibración
    auto* rightGroup = new QGroupBox("Parámetros de Calibración");
    rightGroup->setMinimumWidth(275);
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
        "<b>Referencias (Etapa 4):</b><br>"
        "- Verde (A-E): Pistas superiores<br>"
        "- Ámbar (F-J): Pistas inferiores<br>"
        "- Rojo / Azul: Buses (+VCC / -GND)"
    );
    lblLegend->setWordWrap(true);
    lblLegend->setStyleSheet(
        "background-color: #ffffff; border: 1px solid #bfbfbf; padding: 6px;"
    );
    rightLayout->addWidget(lblLegend);

    bodyLayout->addWidget(rightGroup, 1);
    mainLayout->addLayout(bodyLayout, 1);

    connect(m_chkSimulatePerspective, &QCheckBox::toggled,
            this, &GridCalibrationDialog::onTogglePerspectiveSimulation);
    connect(m_btnRecalculate, &QPushButton::clicked,
            this, &GridCalibrationDialog::refreshCalibration);
    connect(m_tabWidget, &QTabWidget::currentChanged,
            this, &GridCalibrationDialog::onTabChanged);
}

bool GridCalibrationDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::MouseButtonPress) {
        auto* mouseEv = static_cast<QMouseEvent*>(event);
        if (mouseEv->button() == Qt::LeftButton) {
            if (watched == m_quadStep1) {
                m_tabWidget->setCurrentIndex(1);
                return true;
            }
            if (watched == m_quadStep2) {
                m_tabWidget->setCurrentIndex(2);
                return true;
            }
            if (watched == m_quadStep3) {
                m_tabWidget->setCurrentIndex(3);
                return true;
            }
            if (watched == m_quadStep4) {
                m_tabWidget->setCurrentIndex(4);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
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

    setRow(0, "Estado", m_lastResult.success ? "Calibrado" : "Error");
    setRow(1, "Resolución Canónica", "800 x 500 px");
    setRow(2, "Ángulo Corregido", QString::number(m_lastResult.rotationAngle_deg, 'f', 2) + "°");
    setRow(3, "Paso Horiz. (dX)", QString("%1 px (2.54 mm)").arg(m_lastResult.pitchX_px, 0, 'f', 1));
    setRow(4, "Paso Vert. (dY)", QString("%1 px (3.18 mm)").arg(m_lastResult.pitchY_px, 0, 'f', 1));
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

    setScaledPixmap(m_quadStep1, m_lastResult.step1PerspectiveInput);
    setScaledPixmap(m_quadStep2, m_lastResult.step2RectifiedBoard);
    setScaledPixmap(m_quadStep3, m_lastResult.step3HoleSegmentation);
    setScaledPixmap(m_quadStep4, m_lastResult.step4GridAndNodesMap);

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
