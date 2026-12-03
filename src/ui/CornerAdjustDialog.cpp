#include "ui/CornerAdjustDialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace pdi {

namespace {
const char* kNames[4] = {"P1", "P2", "P3", "P4"};
const QColor kHandleColors[4] = {QColor(220, 40, 40), QColor(255, 150, 0), QColor(30, 150, 60), QColor(30, 110, 220)};
constexpr double kHandleRadius = 9.0;
} // namespace

// =====================================================================
// CornerCanvas
// =====================================================================
CornerCanvas::CornerCanvas(const QImage& image, QWidget* parent)
    : QWidget(parent)
    , m_image(image)
{
    setMouseTracking(true);
    setMinimumSize(640, 420);
    setCursor(Qt::CrossCursor);
}

void CornerCanvas::setCorners(const QVector<QPointF>& imageCorners)
{
    m_corners = imageCorners;
    update();
    emit cornersChanged();
}

void CornerCanvas::startClickPlacement()
{
    m_placing = true;
    m_placed = 0;
    m_corners.clear();
    update();
    emit placementProgress(0);
}

void CornerCanvas::updateTransform()
{
    if (m_image.isNull()) return;
    const double sx = static_cast<double>(width()) / m_image.width();
    const double sy = static_cast<double>(height()) / m_image.height();
    m_scale = std::min(sx, sy);
    m_offset = QPointF((width() - m_image.width() * m_scale) / 2.0, (height() - m_image.height() * m_scale) / 2.0);
}

QPointF CornerCanvas::toWidget(const QPointF& p) const
{
    return QPointF(m_offset.x() + p.x() * m_scale, m_offset.y() + p.y() * m_scale);
}

QPointF CornerCanvas::toImage(const QPointF& w) const
{
    const double x = (w.x() - m_offset.x()) / m_scale;
    const double y = (w.y() - m_offset.y()) / m_scale;
    return QPointF(std::clamp(x, 0.0, static_cast<double>(m_image.width() - 1)),
                   std::clamp(y, 0.0, static_cast<double>(m_image.height() - 1)));
}

int CornerCanvas::handleAt(const QPointF& w) const
{
    int best = -1;
    double bestD = 2.2 * kHandleRadius;
    for (int i = 0; i < m_corners.size(); ++i) {
        const QPointF d = toWidget(m_corners[i]) - w;
        const double dist = std::hypot(d.x(), d.y());
        if (dist < bestD) {
            bestD = dist;
            best = i;
        }
    }
    return best;
}

void CornerCanvas::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    updateTransform();
}

void CornerCanvas::paintEvent(QPaintEvent* /*event*/)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), QColor(35, 35, 35));
    updateTransform();
    const QRectF target(m_offset, QSizeF(m_image.width() * m_scale, m_image.height() * m_scale));
    p.drawImage(target, m_image);

    // Contorno de la placa
    if (m_corners.size() >= 2) {
        QPainterPath path;
        path.moveTo(toWidget(m_corners[0]));
        for (int i = 1; i < m_corners.size(); ++i) path.lineTo(toWidget(m_corners[i]));
        if (m_corners.size() == 4) path.closeSubpath();
        p.setPen(QPen(QColor(255, 215, 0), 2.5));
        p.setBrush(m_corners.size() == 4 ? QColor(255, 215, 0, 35) : Qt::NoBrush);
        p.drawPath(path);
        // Borde superior resaltado (P1 -> P2): será el borde de arriba de la placa rectificada
        p.setPen(QPen(QColor(220, 40, 40), 4));
        p.drawLine(toWidget(m_corners[0]), toWidget(m_corners[1]));
    }

    // Esquinas
    QFont f = font();
    f.setBold(true);
    p.setFont(f);
    for (int i = 0; i < m_corners.size(); ++i) {
        const QPointF c = toWidget(m_corners[i]);
        p.setPen(QPen(Qt::white, 2));
        p.setBrush(kHandleColors[i]);
        p.drawEllipse(c, kHandleRadius, kHandleRadius);
        p.setPen(QPen(Qt::black, 1));
        p.drawLine(c - QPointF(4, 0), c + QPointF(4, 0));
        p.drawLine(c - QPointF(0, 4), c + QPointF(0, 4));
        const QRectF lbl(c.x() + 11, c.y() - 24, 30, 18);
        p.fillRect(lbl, QColor(0, 0, 0, 170));
        p.setPen(Qt::white);
        p.drawText(lbl, Qt::AlignCenter, kNames[i]);
    }

    // Lupa de precisión mientras se arrastra o se colocan esquinas
    if (m_showLoupe && !m_image.isNull()) {
        const int boxSize = 150;
        const double zoom = 4.0;
        const QPointF ic = toImage(m_cursor);
        const double half = boxSize / (2.0 * zoom);
        const QRectF srcRect(ic.x() - half, ic.y() - half, 2 * half, 2 * half);
        QRectF dst(width() - boxSize - 10, 10, boxSize, boxSize);
        if (m_cursor.x() > width() - boxSize - 30 && m_cursor.y() < boxSize + 30) dst.moveLeft(10);
        p.setPen(QPen(Qt::white, 2));
        p.setBrush(QColor(20, 20, 20));
        p.drawRect(dst);
        p.drawImage(dst, m_image, srcRect);
        p.setPen(QPen(QColor(255, 60, 60), 1));
        p.drawLine(QPointF(dst.center().x(), dst.top()), QPointF(dst.center().x(), dst.bottom()));
        p.drawLine(QPointF(dst.left(), dst.center().y()), QPointF(dst.right(), dst.center().y()));
    }
}

void CornerCanvas::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) return;
    const QPointF w = event->position();
    m_cursor = w;
    if (m_placing) {
        m_corners.append(toImage(w));
        ++m_placed;
        if (m_placed >= 4) {
            m_placing = false;
            m_showLoupe = false;
            emit cornersChanged();
        }
        emit placementProgress(m_placed);
        update();
        return;
    }
    m_dragIndex = handleAt(w);
    if (m_dragIndex >= 0) {
        m_showLoupe = true;
        update();
    }
}

void CornerCanvas::mouseMoveEvent(QMouseEvent* event)
{
    m_cursor = event->position();
    if (m_dragIndex >= 0) {
        m_corners[m_dragIndex] = toImage(m_cursor);
        update();
        return;
    }
    m_showLoupe = m_placing;
    setCursor(handleAt(m_cursor) >= 0 ? Qt::OpenHandCursor : Qt::CrossCursor);
    if (m_placing) update();
}

void CornerCanvas::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && m_dragIndex >= 0) {
        m_dragIndex = -1;
        m_showLoupe = false;
        update();
        emit cornersChanged();
    }
}

// =====================================================================
// CornerAdjustDialog
// =====================================================================
CornerAdjustDialog::CornerAdjustDialog(const QImage& image, const QVector<QPointF>& corners, bool currentlyManual,
                                       QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle("Ajustar esquinas de la protoboard (Etapa 1)");
    resize(1100, 760);

    auto* layout = new QVBoxLayout(this);
    m_hint = new QLabel(this);
    m_hint->setWordWrap(true);
    m_hint->setStyleSheet("background-color: #ffffff; color: #1f1f1f; border: 1px solid #bfbfbf; padding: 6px;");
    layout->addWidget(m_hint);

    m_canvas = new CornerCanvas(image, this);
    m_canvas->setCorners(corners);
    layout->addWidget(m_canvas, 1);

    auto* buttons = new QHBoxLayout();
    auto* btnClicks = new QPushButton("Marcar con 4 clics", this);
    btnClicks->setToolTip("Haga clic en P1, P2, P3 y P4 en orden (sentido horario).");
    auto* btnRotate = new QPushButton("Girar orientación 90°", this);
    btnRotate->setToolTip("Cambia qué borde de la placa queda arriba tras la rectificación\n"
                          "(la fila A arriba y la columna 1 a la izquierda).");
    auto* btnAuto = new QPushButton("Volver a detección automática", this);
    btnAuto->setEnabled(currentlyManual);
    auto* btnCancel = new QPushButton("Cancelar", this);
    m_btnApply = new QPushButton("Aplicar esquinas", this);
    m_btnApply->setDefault(true);

    buttons->addWidget(btnClicks);
    buttons->addWidget(btnRotate);
    buttons->addWidget(btnAuto);
    buttons->addStretch(1);
    buttons->addWidget(btnCancel);
    buttons->addWidget(m_btnApply);
    layout->addLayout(buttons);

    connect(btnClicks, &QPushButton::clicked, this, [this]() {
        m_canvas->startClickPlacement();
        updateHint();
    });
    connect(btnRotate, &QPushButton::clicked, this, [this]() {
        QVector<QPointF> c = m_canvas->corners();
        if (c.size() == 4) {
            // El borde izquierdo pasa a ser el superior (P1 <- P4, P2 <- P1, ...)
            m_canvas->setCorners({c[3], c[0], c[1], c[2]});
        }
    });
    connect(btnAuto, &QPushButton::clicked, this, [this]() {
        m_resetToAuto = true;
        accept();
    });
    connect(btnCancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_btnApply, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_canvas, &CornerCanvas::placementProgress, this, [this](int) { updateHint(); });
    connect(m_canvas, &CornerCanvas::cornersChanged, this, [this]() { updateHint(); });

    updateHint();
}

QVector<QPointF> CornerAdjustDialog::corners() const
{
    return m_canvas->corners();
}

void CornerAdjustDialog::updateHint()
{
    const int n = m_canvas->corners().size();
    if (m_canvas->isPlacing()) {
        m_hint->setText(QString("<b>Marcando esquinas:</b> haga clic en <b>%1</b> (%2 de 4). Orden: P1 = esquina "
                                "que quedará arriba a la izquierda, luego P2, P3 y P4 en sentido horario.")
                            .arg(kNames[std::min(n, 3)])
                            .arg(n + 1));
    } else {
        m_hint->setText("<b>Arrastre cada esquina</b> hasta el borde exterior de la protoboard (aparece una lupa "
                        "al arrastrar). El borde <span style='color:#dc2828'><b>rojo P1→P2</b></span> quedará "
                        "arriba en la placa rectificada: la fila A arriba y la columna 1 a la izquierda. Si la "
                        "placa queda girada, use <i>Girar orientación 90°</i>.");
    }
    m_btnApply->setEnabled(n == 4 && !m_canvas->isPlacing());
}

} // namespace pdi
