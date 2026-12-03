#pragma once

// =====================================================================
// CornerAdjustDialog - Corrección manual de la etapa 1 (esquinas de la placa)
// ---------------------------------------------------------------------
// Muestra la foto original con las 4 esquinas P1..P4 (detectadas o manuales).
// El usuario puede arrastrarlas (con lupa de precisión), marcarlas de nuevo
// con 4 clics, o girar la orientación 90° (cambia qué esquina es P1, es
// decir, qué borde de la placa queda arriba tras la rectificación).
// =====================================================================

#include <QDialog>
#include <QImage>
#include <QPointF>
#include <QVector>
#include <QWidget>

class QLabel;
class QPushButton;

namespace pdi {

/// Lienzo que dibuja la foto escalada y permite mover las 4 esquinas.
class CornerCanvas : public QWidget {
    Q_OBJECT

public:
    explicit CornerCanvas(const QImage& image, QWidget* parent = nullptr);

    void setCorners(const QVector<QPointF>& imageCorners);
    QVector<QPointF> corners() const { return m_corners; }

    /// Modo "4 clics": los próximos clics colocan P1, P2, P3 y P4 en orden.
    void startClickPlacement();
    bool isPlacing() const { return m_placing; }

signals:
    void cornersChanged();
    void placementProgress(int placedCount);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void updateTransform();
    QPointF toWidget(const QPointF& imagePt) const;
    QPointF toImage(const QPointF& widgetPt) const;
    int handleAt(const QPointF& widgetPt) const;

    QImage m_image;
    QVector<QPointF> m_corners; // coordenadas de la imagen original
    double m_scale = 1.0;
    QPointF m_offset;
    int m_dragIndex = -1;
    QPointF m_cursor;           // posición del cursor (widget) para la lupa
    bool m_showLoupe = false;
    bool m_placing = false;
    int m_placed = 0;
};

class CornerAdjustDialog : public QDialog {
    Q_OBJECT

public:
    CornerAdjustDialog(const QImage& image, const QVector<QPointF>& corners, bool currentlyManual,
                       QWidget* parent = nullptr);

    QVector<QPointF> corners() const;
    /// true si el usuario pidió volver a la detección automática.
    bool resetToAutomatic() const { return m_resetToAuto; }

private:
    void updateHint();

    CornerCanvas* m_canvas = nullptr;
    QLabel* m_hint = nullptr;
    QPushButton* m_btnApply = nullptr;
    bool m_resetToAuto = false;
};

} // namespace pdi
