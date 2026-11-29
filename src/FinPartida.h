#ifndef FINPARTIDA_H
#define FINPARTIDA_H

// Tarjeta de fin de partida que se superpone al tablero: oscurece la
// posicion y muestra un icono (trofeo, bandera o ½), un titulo desde el
// punto de vista del jugador, el motivo y dos botones: «Nueva partida» y
// «Ver tablero» (oculta la tarjeta; un clic en el tablero la reabre).
// Se adapta al tema claro/oscuro, al tamano del tablero y a textos largos.
// Solo cabecera y sin Q_OBJECT, para copiarlo tal cual entre proyectos.

#include <QCoreApplication>
#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QtMath>

#include <functional>

class FinPartida : public QWidget {
public:
    enum Tipo { Victoria, Derrota, Tablas, Ganador };

    explicit FinPartida(QWidget *tablero)
        : QWidget(tablero)
    {
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::StrongFocus);
        hide();

        m_tarjeta = new Tarjeta(this);
        auto *lay = new QVBoxLayout(m_tarjeta);
        lay->setContentsMargins(24, ICONO + 30, 24, 20);
        lay->setSpacing(6);

        m_titulo = new QLabel(m_tarjeta);
        m_titulo->setAlignment(Qt::AlignCenter);
        m_titulo->setWordWrap(true);
        QFont ft = m_titulo->font();
        ft.setPixelSize(24);
        ft.setBold(true);
        m_titulo->setFont(ft);

        m_detalle = new QLabel(m_tarjeta);
        m_detalle->setAlignment(Qt::AlignCenter);
        m_detalle->setWordWrap(true);
        QFont fd = m_detalle->font();
        fd.setPixelSize(15);
        m_detalle->setFont(fd);

        m_extra = new QLabel(m_tarjeta);
        m_extra->setAlignment(Qt::AlignCenter);
        m_extra->setWordWrap(true);
        QFont fe = m_extra->font();
        fe.setPixelSize(12);
        m_extra->setFont(fe);

        m_btnVer = new QPushButton(QCoreApplication::translate("FinPartida", "Ver tablero"), m_tarjeta);
        m_btnNueva = new QPushButton(QCoreApplication::translate("FinPartida", "Nueva partida"), m_tarjeta);
        m_btnNueva->setDefault(true);
        for (QPushButton *b : {m_btnVer, m_btnNueva}) {
            b->setMinimumHeight(36);
            b->setCursor(Qt::PointingHandCursor);
        }

        lay->addWidget(m_titulo);
        lay->addWidget(m_detalle);
        lay->addSpacing(2);
        lay->addWidget(m_extra);
        lay->addSpacing(14);
        auto *botones = new QHBoxLayout();
        botones->setSpacing(10);
        botones->addWidget(m_btnVer, 1);
        botones->addWidget(m_btnNueva, 1);
        lay->addLayout(botones);

        QObject::connect(m_btnVer, &QPushButton::clicked, this, [this] { ocultar(); });
        QObject::connect(m_btnNueva, &QPushButton::clicked, this, [this] {
            ocultar();
            if (alNuevaPartida) alNuevaPartida();
        });

        m_efecto = new QGraphicsOpacityEffect(this);
        m_efecto->setOpacity(0.0);
        setGraphicsEffect(m_efecto);
        m_anim = new QVariantAnimation(this);
        m_anim->setStartValue(0.0);
        m_anim->setEndValue(1.0);
        m_anim->setDuration(280);
        m_anim->setEasingCurve(QEasingCurve::OutCubic);
        QObject::connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            m_t = v.toReal();
            m_efecto->setOpacity(m_t);
            colocar();
        });

        m_retardo = new QTimer(this);
        m_retardo->setSingleShot(true);
        QObject::connect(m_retardo, &QTimer::timeout, this, [this] { aparecer(); });

        tablero->installEventFilter(this);
    }

    std::function<void()> alNuevaPartida;

    // Cambia el texto de los botones (p. ej. «Ver mesa» o «Seguir jugando»).
    void setTextos(const QString &ver, const QString &nueva = QString()) {
        m_btnVer->setText(ver);
        if (!nueva.isEmpty()) m_btnNueva->setText(nueva);
    }

    // Muestra la tarjeta tras `retardoMs` (para dejar terminar la animacion).
    void mostrar(Tipo tipo, const QString &titulo, const QString &detalle,
                 const QString &extra, int retardoMs = 0) {
        m_tipo = tipo;
        m_titulo->setText(titulo);
        m_detalle->setText(detalle);
        m_detalle->setVisible(!detalle.isEmpty());
        m_extra->setText(extra);
        m_extra->setVisible(!extra.isEmpty());
        m_tarjeta->tipo = tipo;
        m_activa = true;
        m_retardo->stop();
        if (retardoMs > 0) m_retardo->start(retardoMs);
        else aparecer();
    }

    // Vuelve a mostrar la ultima tarjeta (tras «Ver tablero»).
    void reabrir() {
        if (m_activa && !isVisible()) aparecer();
    }

    // Oculta la tarjeta; con `olvidar` (nueva partida, deshacer) ya no se reabre.
    void ocultar(bool olvidar = false) {
        m_retardo->stop();
        m_anim->stop();
        hide();
        if (olvidar) m_activa = false;
        if (parentWidget()) parentWidget()->setFocus();
    }

    bool activa() const { return m_activa; }

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override {
        if (obj == parentWidget() && ev->type() == QEvent::Resize) colocar();
        return QWidget::eventFilter(obj, ev);
    }

    void keyPressEvent(QKeyEvent *ev) override {
        if (ev->key() == Qt::Key_Escape) { ocultar(); return; }
        if (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter) { m_btnNueva->click(); return; }
        QWidget::keyPressEvent(ev);
    }

    void mousePressEvent(QMouseEvent *ev) override {
        ev->accept();  // el tablero de debajo no recibe clics
    }

    void paintEvent(QPaintEvent *) override {
        QPainter pt(this);
        pt.setRenderHint(QPainter::Antialiasing);
        pt.fillRect(rect(), QColor(0, 0, 0, 120));
        // Sombra difusa bajo la tarjeta
        const QRectF t = m_tarjeta->geometry();
        pt.setPen(Qt::NoPen);
        for (int i = 1; i <= 8; ++i) {
            pt.setBrush(QColor(0, 0, 0, 10));
            pt.drawRoundedRect(t.adjusted(-i, -i + 4, i, i + 4), RADIO + i, RADIO + i);
        }
    }

private:
    static constexpr int ICONO = 64;
    static constexpr int RADIO = 16;

    class Tarjeta : public QWidget {
    public:
        explicit Tarjeta(QWidget *p) : QWidget(p) {}
        Tipo tipo = Tablas;

        static QColor acento(Tipo t) {
            switch (t) {
            case Victoria: return QColor(222, 164, 18);
            case Ganador:  return QColor(222, 164, 18);
            case Derrota:  return QColor(192, 72, 62);
            default:       return QColor(86, 124, 182);
            }
        }

    protected:
        void paintEvent(QPaintEvent *) override {
            QPainter pt(this);
            pt.setRenderHint(QPainter::Antialiasing);
            const QPalette pal = palette();
            const QColor fondo = pal.color(QPalette::Base);
            const QColor acen = acento(tipo);
            QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

            QPainterPath forma;
            forma.addRoundedRect(r, RADIO, RADIO);
            pt.setPen(QPen(pal.color(QPalette::Mid), 1));
            pt.setBrush(fondo);
            pt.drawPath(forma);

            // Franja superior suave del color del resultado
            pt.save();
            pt.setClipPath(forma);
            QLinearGradient g(r.topLeft(), QPointF(r.left(), r.top() + ICONO + 36));
            QColor a1 = acen; a1.setAlpha(70);
            QColor a2 = acen; a2.setAlpha(0);
            g.setColorAt(0, a1);
            g.setColorAt(1, a2);
            pt.fillRect(r, g);
            pt.restore();

            // Icono en un circulo
            const QPointF c(r.center().x(), r.top() + 18 + ICONO / 2.0);
            pt.setPen(Qt::NoPen);
            pt.setBrush(acen);
            pt.drawEllipse(c, ICONO / 2.0, ICONO / 2.0);
            pt.setBrush(Qt::white);
            pt.setPen(Qt::NoPen);
            const qreal s = ICONO / 64.0;
            if (tipo == Victoria || tipo == Ganador) dibujarTrofeo(pt, c, s);
            else if (tipo == Derrota) dibujarBandera(pt, c, s);
            else dibujarMedio(pt, c, s);
        }

    private:
        static void dibujarTrofeo(QPainter &pt, QPointF c, qreal s) {
            QPainterPath copa;
            const qreal x = c.x(), y = c.y();
            copa.moveTo(x - 14 * s, y - 16 * s);
            copa.lineTo(x + 14 * s, y - 16 * s);
            copa.cubicTo(x + 14 * s, y + 2 * s, x + 6 * s, y + 6 * s, x + 3 * s, y + 6 * s);
            copa.lineTo(x + 3 * s, y + 11 * s);
            copa.lineTo(x + 9 * s, y + 15 * s);
            copa.lineTo(x - 9 * s, y + 15 * s);
            copa.lineTo(x - 3 * s, y + 11 * s);
            copa.lineTo(x - 3 * s, y + 6 * s);
            copa.cubicTo(x - 6 * s, y + 6 * s, x - 14 * s, y + 2 * s, x - 14 * s, y - 16 * s);
            copa.closeSubpath();
            pt.drawPath(copa);
            pt.setBrush(Qt::NoBrush);
            pt.setPen(QPen(Qt::white, 3.2 * s, Qt::SolidLine, Qt::RoundCap));
            pt.drawArc(QRectF(x - 22 * s, y - 14 * s, 12 * s, 14 * s), 90 * 16, 180 * 16);
            pt.drawArc(QRectF(x + 10 * s, y - 14 * s, 12 * s, 14 * s), 270 * 16, 180 * 16);
            pt.drawLine(QPointF(x - 11 * s, y + 19 * s), QPointF(x + 11 * s, y + 19 * s));
        }

        static void dibujarBandera(QPainter &pt, QPointF c, qreal s) {
            const qreal x = c.x() - 10 * s, y = c.y();
            pt.save();
            pt.setPen(QPen(Qt::white, 3.4 * s, Qt::SolidLine, Qt::RoundCap));
            pt.drawLine(QPointF(x, y - 18 * s), QPointF(x, y + 19 * s));
            pt.restore();
            QPainterPath tela;
            tela.moveTo(x + 2 * s, y - 17 * s);
            tela.cubicTo(x + 10 * s, y - 21 * s, x + 16 * s, y - 13 * s, x + 24 * s, y - 16 * s);
            tela.lineTo(x + 24 * s, y + 1 * s);
            tela.cubicTo(x + 16 * s, y + 4 * s, x + 10 * s, y - 4 * s, x + 2 * s, y);
            tela.closeSubpath();
            pt.drawPath(tela);
        }

        static void dibujarMedio(QPainter &pt, QPointF c, qreal s) {
            QFont f = pt.font();
            f.setPixelSize(int(34 * s));
            f.setBold(true);
            pt.setFont(f);
            pt.setPen(Qt::white);
            pt.drawText(QRectF(c.x() - 30 * s, c.y() - 30 * s, 60 * s, 60 * s), Qt::AlignCenter,
                        QStringLiteral("½"));
        }
    };

    void aparecer() {
        if (!m_activa) return;
        // Detalles en gris suave, legibles en tema claro y oscuro
        QPalette p = m_extra->palette();
        QColor tenue = palette().color(QPalette::WindowText);
        tenue.setAlpha(150);
        p.setColor(QPalette::WindowText, tenue);
        m_extra->setPalette(p);
        m_tarjeta->update();

        setGeometry(parentWidget()->rect());
        raise();
        show();
        m_t = 0.0;
        m_efecto->setOpacity(0.0);
        colocar();
        m_anim->stop();
        m_anim->start();
        m_btnNueva->setFocus();
    }

    void colocar() {
        if (!parentWidget()) return;
        setGeometry(parentWidget()->rect());
        const int ancho = qBound(240, int(width() * 0.78), 400);
        m_tarjeta->setFixedWidth(ancho);
        const int alto = m_tarjeta->layout()->heightForWidth(ancho) > 0
                             ? m_tarjeta->layout()->heightForWidth(ancho)
                             : m_tarjeta->sizeHint().height();
        const int x = (width() - ancho) / 2;
        const int y = (height() - alto) / 2 + int((1.0 - m_t) * 18);
        m_tarjeta->setGeometry(x, y, ancho, alto);
        update();
    }

    Tarjeta *m_tarjeta = nullptr;
    QLabel *m_titulo = nullptr;
    QLabel *m_detalle = nullptr;
    QLabel *m_extra = nullptr;
    QPushButton *m_btnVer = nullptr;
    QPushButton *m_btnNueva = nullptr;
    QGraphicsOpacityEffect *m_efecto = nullptr;
    QVariantAnimation *m_anim = nullptr;
    QTimer *m_retardo = nullptr;
    Tipo m_tipo = Tablas;
    qreal m_t = 1.0;
    bool m_activa = false;
};

#endif
