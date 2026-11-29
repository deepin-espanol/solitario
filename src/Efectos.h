#ifndef EFECTOS_CARTAS_H
#define EFECTOS_CARTAS_H

// Efectos visuales comunes a los juegos de cartas: curvas de animacion,
// confeti, carteles de resultado que aparecen con un pequeno rebote, fichas
// de casino y textos flotantes. Solo cabecera y sin Q_OBJECT, para copiarlo
// tal cual entre proyectos (BlackJack, Poker, Solitario).

#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QVector>
#include <QtMath>

#include <algorithm>

namespace Efectos {

inline double limitar(double u) { return u < 0 ? 0 : (u > 1 ? 1 : u); }
inline double salidaCubica(double u) { u = limitar(u); return 1 - std::pow(1 - u, 3); }
inline double entradaSalida(double u) {
    u = limitar(u);
    return u < 0.5 ? 4 * u * u * u : 1 - std::pow(-2 * u + 2, 3) / 2;
}
// Sobrepasa un poco el final y vuelve: da el "pop" a carteles y sellos
inline double salidaRebote(double u) {
    u = limitar(u);
    const double c1 = 1.70158, c3 = c1 + 1;
    return 1 + c3 * std::pow(u - 1, 3) + c1 * std::pow(u - 1, 2);
}
inline QPointF mezclar(QPointF a, QPointF b, double u) { return a + (b - a) * u; }
inline QRectF mezclar(const QRectF &a, const QRectF &b, double u) {
    return QRectF(mezclar(a.topLeft(), b.topLeft(), u), QSizeF(a.width() + (b.width() - a.width()) * u,
                                                               a.height() + (b.height() - a.height()) * u));
}

// ---------------------------------------------------------------- Confeti

class Confeti {
public:
    // Lanza `n` papelitos desde `origen` en abanico hacia arriba.
    void lanzar(QPointF origen, int n, double t, double fuerza = 1.0,
                const QVector<QColor> &colores = {}) {
        static const QVector<QColor> base = {QColor(255, 205, 60), QColor(240, 80, 90), QColor(80, 190, 255),
                                             QColor(120, 220, 120), QColor(255, 140, 220), QColor(255, 255, 255)};
        const QVector<QColor> &cs = colores.isEmpty() ? base : colores;
        auto *rng = QRandomGenerator::global();
        for (int i = 0; i < n; ++i) {
            Papel p;
            p.pos = origen;
            const double ang = qDegreesToRadians(-90 + (rng->generateDouble() - 0.5) * 120);
            const double vel = (260 + rng->generateDouble() * 380) * fuerza;
            p.vel = QPointF(std::cos(ang) * vel, std::sin(ang) * vel);
            p.color = cs[int(rng->bounded(cs.size()))];
            p.giro = rng->generateDouble() * 360;
            p.vGiro = (rng->generateDouble() - 0.5) * 900;
            p.tam = 4 + rng->generateDouble() * 5;
            p.t0 = t;
            p.vida = 1.6 + rng->generateDouble() * 1.2;
            p.forma = int(rng->bounded(3));
            m_papeles.append(p);
        }
    }

    // Avanza la simulacion hasta el instante t (segundos).
    void avanzar(double t) {
        if (m_ultimo < 0) m_ultimo = t;
        const double dt = qBound(0.0, t - m_ultimo, 0.05);
        m_ultimo = t;
        for (Papel &p : m_papeles) {
            p.vel.ry() += 900 * dt;
            p.vel *= std::pow(0.35, dt);  // rozamiento del aire
            p.pos += p.vel * dt;
            p.giro += p.vGiro * dt;
        }
        m_papeles.erase(std::remove_if(m_papeles.begin(), m_papeles.end(),
                                       [t](const Papel &p) { return t - p.t0 > p.vida; }),
                        m_papeles.end());
        if (m_papeles.isEmpty()) m_ultimo = -1;
    }

    void pintar(QPainter &pt, double t) const {
        pt.save();
        pt.setPen(Qt::NoPen);
        for (const Papel &p : m_papeles) {
            const double edad = (t - p.t0) / p.vida;
            QColor c = p.color;
            c.setAlphaF(edad > 0.7 ? limitar((1 - edad) / 0.3) : 1.0);
            pt.save();
            pt.translate(p.pos);
            pt.rotate(p.giro);
            // El "aleteo" del papel: se estrecha y ensancha al girar
            pt.scale(1.0, 0.35 + 0.65 * std::abs(std::cos(qDegreesToRadians(p.giro * 2))));
            pt.setBrush(c);
            if (p.forma == 0) pt.drawRect(QRectF(-p.tam / 2, -p.tam / 4, p.tam, p.tam / 2));
            else if (p.forma == 1) pt.drawEllipse(QPointF(0, 0), p.tam / 2.6, p.tam / 2.6);
            else {
                QPainterPath estrella;
                for (int k = 0; k < 10; ++k) {
                    const double r = (k % 2 ? 0.45 : 1.0) * p.tam * 0.6;
                    const double a = qDegreesToRadians(-90 + k * 36.0);
                    const QPointF q(std::cos(a) * r, std::sin(a) * r);
                    if (k == 0) estrella.moveTo(q); else estrella.lineTo(q);
                }
                estrella.closeSubpath();
                pt.drawPath(estrella);
            }
            pt.restore();
        }
        pt.restore();
    }

    bool activo() const { return !m_papeles.isEmpty(); }
    void limpiar() { m_papeles.clear(); m_ultimo = -1; }

private:
    struct Papel {
        QPointF pos, vel;
        QColor color;
        double giro = 0, vGiro = 0, tam = 6, t0 = 0, vida = 2;
        int forma = 0;
    };
    QVector<Papel> m_papeles;
    double m_ultimo = -1;
};

// ---------------------------------------------------------------- Carteles

// Cartel de resultado: cinta con titulo grande y subtitulo, que entra con un
// rebote (fase = segundos desde que aparece). `centro` es su punto medio.
inline void pintarCartel(QPainter &pt, QPointF centro, double anchoMax, const QString &titulo,
                         const QString &subtitulo, const QColor &acento, double fase,
                         int tamTitulo = 28) {
    if (fase < 0) return;
    const double esc = 0.55 + 0.45 * salidaRebote(fase / 0.42);
    const double alfa = limitar(fase / 0.18);

    QFont ft = pt.font();
    ft.setPixelSize(tamTitulo);
    ft.setBold(true);
    ft.setLetterSpacing(QFont::PercentageSpacing, 104);
    QFont fs = pt.font();
    fs.setPixelSize(qMax(11, tamTitulo / 2));
    fs.setBold(false);
    const QFontMetricsF mt(ft), ms(fs);
    // Si el texto no cabe, se reduce la letra en lugar de cortarlo
    double anchoTxt = qMax(mt.horizontalAdvance(titulo), subtitulo.isEmpty() ? 0.0 : ms.horizontalAdvance(subtitulo));
    if (anchoTxt > anchoMax - 48) {
        const double k = (anchoMax - 48) / anchoTxt;
        ft.setPixelSize(qMax(12, int(ft.pixelSize() * k)));
        fs.setPixelSize(qMax(10, int(fs.pixelSize() * k)));
        anchoTxt = anchoMax - 48;
    }
    const QFontMetricsF mt2(ft), ms2(fs);
    const double alto = mt2.height() + (subtitulo.isEmpty() ? 0 : ms2.height() + 2) + 16;
    const double ancho = qMin(anchoMax, anchoTxt + 64);

    pt.save();
    pt.setRenderHint(QPainter::Antialiasing);
    pt.translate(centro);
    pt.scale(esc, esc);
    pt.setOpacity(pt.opacity() * alfa);

    const QRectF r(-ancho / 2, -alto / 2, ancho, alto);
    // Puntas de cinta a los lados
    QPainterPath cinta;
    const double pico = alto * 0.32;
    cinta.moveTo(r.left() - pico, r.top() + 6);
    cinta.lineTo(r.left() + 6, r.top() + 6);
    cinta.lineTo(r.left() + 6, r.bottom() + 4);
    cinta.lineTo(r.left() - pico, r.bottom() + 4);
    cinta.lineTo(r.left() - pico * 0.45, r.center().y() + 5);
    cinta.closeSubpath();
    QPainterPath cintaD;
    cintaD.moveTo(r.right() + pico, r.top() + 6);
    cintaD.lineTo(r.right() - 6, r.top() + 6);
    cintaD.lineTo(r.right() - 6, r.bottom() + 4);
    cintaD.lineTo(r.right() + pico, r.bottom() + 4);
    cintaD.lineTo(r.right() + pico * 0.45, r.center().y() + 5);
    cintaD.closeSubpath();
    pt.setPen(Qt::NoPen);
    pt.setBrush(acento.darker(170));
    pt.drawPath(cinta);
    pt.drawPath(cintaD);

    // Sombra y cuerpo
    pt.setBrush(QColor(0, 0, 0, 90));
    pt.drawRoundedRect(r.translated(0, 4), 10, 10);
    QLinearGradient g(r.topLeft(), r.bottomLeft());
    g.setColorAt(0, acento.lighter(125));
    g.setColorAt(1, acento.darker(125));
    pt.setBrush(g);
    pt.setPen(QPen(QColor(255, 255, 255, 170), 1.6));
    pt.drawRoundedRect(r, 10, 10);
    pt.setPen(QPen(QColor(255, 255, 255, 60), 1));
    pt.setBrush(Qt::NoBrush);
    pt.drawRoundedRect(r.adjusted(4, 4, -4, -4), 7, 7);

    // Brillo que cruza el cartel una vez
    const double barrido = (fase - 0.25) / 0.7;
    if (barrido > 0 && barrido < 1) {
        pt.save();
        QPainterPath forma;
        forma.addRoundedRect(r, 10, 10);
        pt.setClipPath(forma);
        const double x = r.left() + (r.width() + 80) * barrido - 40;
        QLinearGradient b(QPointF(x - 30, 0), QPointF(x + 30, 0));
        b.setColorAt(0, QColor(255, 255, 255, 0));
        b.setColorAt(0.5, QColor(255, 255, 255, 110));
        b.setColorAt(1, QColor(255, 255, 255, 0));
        pt.fillRect(r, b);
        pt.restore();
    }

    // Textos con una sombra suave
    QRectF rt(r.left(), r.top() + 7, r.width(), mt2.height());
    pt.setFont(ft);
    pt.setPen(QColor(0, 0, 0, 110));
    pt.drawText(rt.translated(0, 2), Qt::AlignCenter, titulo);
    pt.setPen(Qt::white);
    pt.drawText(rt, Qt::AlignCenter, titulo);
    if (!subtitulo.isEmpty()) {
        pt.setFont(fs);
        pt.setPen(QColor(255, 255, 255, 225));
        pt.drawText(QRectF(r.left(), rt.bottom() + 1, r.width(), ms2.height()), Qt::AlignCenter, subtitulo);
    }
    pt.restore();
}

// Sello inclinado sobre una mano ("¡PASADO!", "BLACKJACK"): cae desde mas
// grande y se queda fijo.
inline void pintarSello(QPainter &pt, QPointF centro, const QString &texto, const QColor &color,
                        double fase, int tam = 30, double angulo = -10) {
    if (fase < 0) return;
    const double u = limitar(fase / 0.28);
    const double esc = 1.8 - 0.8 * salidaCubica(u);
    pt.save();
    pt.setRenderHint(QPainter::Antialiasing);
    pt.translate(centro);
    pt.rotate(angulo);
    pt.scale(esc, esc);
    pt.setOpacity(pt.opacity() * limitar(u * 1.6));
    QFont f = pt.font();
    f.setPixelSize(tam);
    f.setBold(true);
    f.setLetterSpacing(QFont::PercentageSpacing, 108);
    pt.setFont(f);
    const QFontMetricsF fm(f);
    const double w = fm.horizontalAdvance(texto) + 28, h = fm.height() + 10;
    const QRectF r(-w / 2, -h / 2, w, h);
    QColor fondo(255, 255, 255, 215);
    pt.setBrush(fondo);
    pt.setPen(QPen(color, 4));
    pt.drawRoundedRect(r, 8, 8);
    pt.setPen(QPen(color, 1.4));
    pt.setBrush(Qt::NoBrush);
    pt.drawRoundedRect(r.adjusted(5, 5, -5, -5), 5, 5);
    pt.setPen(color);
    pt.drawText(r, Qt::AlignCenter, texto);
    pt.restore();
}

// ---------------------------------------------------------------- Fichas

inline void pintarFicha(QPainter &pt, QPointF c, double radio, const QColor &color,
                        const QString &texto = QString(), double opacidad = 1.0) {
    pt.save();
    pt.setRenderHint(QPainter::Antialiasing);
    pt.setOpacity(pt.opacity() * opacidad);
    pt.setPen(Qt::NoPen);
    pt.setBrush(QColor(0, 0, 0, 80));
    pt.drawEllipse(c + QPointF(1.5, 2.5), radio, radio);
    QRadialGradient g(c - QPointF(radio * 0.3, radio * 0.35), radio * 1.4);
    g.setColorAt(0, color.lighter(135));
    g.setColorAt(1, color.darker(130));
    pt.setBrush(g);
    pt.drawEllipse(c, radio, radio);
    // Muescas blancas del canto
    pt.setPen(QPen(Qt::white, radio * 0.2, Qt::SolidLine, Qt::FlatCap));
    pt.setBrush(Qt::NoBrush);
    const QRectF aro(c.x() - radio * 0.86, c.y() - radio * 0.86, radio * 1.72, radio * 1.72);
    for (int k = 0; k < 6; ++k) pt.drawArc(aro, (k * 60 + 15) * 16, 24 * 16);
    pt.setPen(QPen(QColor(255, 255, 255, 170), 1, Qt::DashLine));
    pt.drawEllipse(c, radio * 0.62, radio * 0.62);
    if (!texto.isEmpty()) {
        QFont f = pt.font();
        f.setBold(true);
        f.setPixelSize(qMax(8, int(radio * (texto.size() > 3 ? 0.5 : 0.62))));
        pt.setFont(f);
        pt.setPen(Qt::white);
        pt.drawText(QRectF(c.x() - radio, c.y() - radio, radio * 2, radio * 2), Qt::AlignCenter, texto);
    }
    pt.restore();
}

// Texto que sube y se desvanece ("+150").
inline void pintarFlotante(QPainter &pt, QPointF origen, const QString &texto, const QColor &color,
                           double fase, double duracion = 1.3, int tam = 22) {
    if (fase < 0 || fase > duracion) return;
    const double u = fase / duracion;
    pt.save();
    QFont f = pt.font();
    f.setPixelSize(tam);
    f.setBold(true);
    pt.setFont(f);
    pt.setOpacity(pt.opacity() * (u < 0.7 ? 1.0 : (1 - u) / 0.3));
    const QPointF p = origen - QPointF(0, 46 * salidaCubica(u));
    const QRectF r(p.x() - 120, p.y() - 16, 240, 32);
    pt.setPen(QColor(0, 0, 0, 140));
    pt.drawText(r.translated(1, 2), Qt::AlignCenter, texto);
    pt.setPen(color);
    pt.drawText(r, Qt::AlignCenter, texto);
    pt.restore();
}

// Contador que sube de `desde` a `hasta` durante `duracion` segundos.
inline int contador(int desde, int hasta, double fase, double duracion) {
    return desde + int(std::round((hasta - desde) * salidaCubica(fase / duracion)));
}

}  // namespace Efectos

#endif
