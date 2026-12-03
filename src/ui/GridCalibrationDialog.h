#pragma once

#include "vision/ProtoboardAnalyzer.h"

#include <QCheckBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QWidget>

namespace pdi {

/**
 * @brief Panel/pestaña demostrativa que visualiza paso a paso la
 *        Calibración Geométrica (Homografía) y la Detección de Grilla de la protoboard.
 */
class GridCalibrationDialog : public QWidget {
    Q_OBJECT

public:
    explicit GridCalibrationDialog(ProtoboardAnalyzer* analyzer, QWidget* parent = nullptr);
    ~GridCalibrationDialog() override = default;

    /**
     * @brief Ejecuta nuevamente el pipeline de calibración y actualiza todas las vistas.
     */
    void refreshCalibration();

signals:
    /// Se emite cuando el usuario corrige (o restablece) las esquinas de la placa.
    void boardCornersChanged();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void onTogglePerspectiveSimulation(bool checked);
    void onTabChanged(int index);
    void onAdjustCorners();

private:
    void setupUi();
    void updateImagesDisplay();
    void setScaledPixmap(QLabel* label, const QImage& img);

    ProtoboardAnalyzer* m_analyzer = nullptr;
    GridCalibrationResult m_lastResult;

    QCheckBox* m_chkSimulatePerspective = nullptr;
    QPushButton* m_btnRecalculate = nullptr;
    QPushButton* m_btnAdjustCorners = nullptr;
    QTabWidget* m_tabWidget = nullptr;

    // Etiquetas para la vista cuádruple (2x2)
    QLabel* m_quadStep1 = nullptr;
    QLabel* m_quadStep2 = nullptr;
    QLabel* m_quadStep3 = nullptr;
    QLabel* m_quadStep4 = nullptr;

    // Etiquetas para las vistas individuales ampliadas
    QLabel* m_fullStep1 = nullptr;
    QLabel* m_fullStep2 = nullptr;
    QLabel* m_fullStep3 = nullptr;
    QLabel* m_fullStep4 = nullptr;

    // Panel derecho de métricas y matriz de homografía
    QTableWidget* m_tableMetrics = nullptr;
    QPlainTextEdit* m_txtHomography = nullptr;
    QLabel* m_lblSummaryBanner = nullptr;
};

} // namespace pdi
