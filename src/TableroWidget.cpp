#include "TableroWidget.h"
#include "Efectos.h"
#include "FinPartida.h"
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QFont>
#include <QLinearGradient>
#include <QtMath>
#include <QImage>
#include <QSoundEffect>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QUrl>
#include <QDir>
#include <QStandardPaths>
#include <QHash>
#include <QLineF>
#include <QRandomGenerator>
#include <algorithm>
#include <cmath>

static const char *kSndFlipData =
    "RIFF\x24\x00\x00\x00WAVEfmt \x10\x00\x00\x00\x01\x00\x01\x00"
    "\x44\xac\x00\x00\x88\x58\x01\x00\x02\x00\x10\x00data\x00\x00\x00\x00";
static const int kSndFlipSize = 44;

static QByteArray GenerarTono(int freq, int durationMs, int sampleRate = 44100) {
    int numSamples = sampleRate * durationMs / 1000;
    int dataSize = numSamples * 2;
    int fileSize = 44 + dataSize;

    QByteArray buf(fileSize, 0);
    auto put32 = [&](int off, int v) { buf[off]=v; buf[off+1]=v>>8; buf[off+2]=v>>16; buf[off+3]=v>>24; };
    auto put16 = [&](int off, int v) { buf[off]=v; buf[off+1]=v>>8; };

    buf.replace(0, 4, "RIFF");
    put32(4, fileSize - 8);
    buf.replace(8, 4, "WAVE");
    buf.replace(12, 4, "fmt ");
    put32(16, 16);
    put16(20, 1);
    put16(22, 1);
    put32(24, sampleRate);
    put32(28, sampleRate * 2);
    put16(32, 2);
    put16(34, 16);
    buf.replace(36, 4, "data");
    put32(40, dataSize);

    qint16 *samples = reinterpret_cast<qint16*>(buf.data() + 44);
    for (int i = 0; i < numSamples; i++) {
        double t = (double)i / sampleRate;
        double env = 1.0 - (double)i / numSamples;
        samples[i] = (qint16)(16000.0 * env * sin(2.0 * M_PI * freq * t));
    }
    return buf;
}

static QString SonidosPath() {
    static QString path;
    if (path.isEmpty()) {
        path = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        QDir().mkpath(path);
    }
    return path;
}

TableroWidget::TableroWidget(QWidget *parent) : QWidget(parent) {
    setMinimumSize(800, 600);
    setMouseTracking(true);
    setAutoFillBackground(false);
    setFocusPolicy(Qt::StrongFocus);

    animTimer.setTimerType(Qt::PreciseTimer);
    animTimer.setInterval(16);
    connect(&animTimer, &QTimer::timeout, this, &TableroWidget::AnimarDrag);

    timerReloj.setTimerType(Qt::CoarseTimer);
    timerReloj.setInterval(1000);
    connect(&timerReloj, &QTimer::timeout, this, &TableroWidget::TickTemporizador);

    shuffleTimer.setTimerType(Qt::PreciseTimer);
    shuffleTimer.setInterval(16);
    connect(&shuffleTimer, &QTimer::timeout, this, &TableroWidget::AnimarBarajado);

    reloj.start();
    vueloTimer.setTimerType(Qt::PreciseTimer);
    vueloTimer.setInterval(16);
    connect(&vueloTimer, &QTimer::timeout, this, &TableroWidget::TicVuelos);
    cascadaTimer.setTimerType(Qt::PreciseTimer);
    cascadaTimer.setInterval(16);
    connect(&cascadaTimer, &QTimer::timeout, this, &TableroWidget::TicCascada);

    fin = new FinPartida(this);
    fin->setTextos(tr("Ver mesa"), tr("Nueva partida"));
    fin->alNuevaPartida = [this]() { emit NuevaPartidaPedida(); };

    QString sPath = SonidosPath();
    QByteArray flipData = GenerarTono(1200, 60);
    QByteArray moveData = GenerarTono(600, 100);
    QByteArray winData  = GenerarTono(800, 300);

    QString flipFile = sPath + "/flip.wav";
    QString moveFile = sPath + "/move.wav";
    QString winFile  = sPath + "/win.wav";
    QFile(flipFile).remove();
    QFile(moveFile).remove();
    QFile(winFile).remove();

    QFile f1(flipFile); f1.open(QIODevice::WriteOnly); f1.write(flipData); f1.close();
    QFile f2(moveFile); f2.open(QIODevice::WriteOnly); f2.write(moveData); f2.close();
    QFile f3(winFile);  f3.open(QIODevice::WriteOnly); f3.write(winData);  f3.close();

    sndFlip = new QSoundEffect(this);
    sndFlip->setSource(QUrl::fromLocalFile(flipFile));
    sndFlip->setVolume(0.5f);

    sndMove = new QSoundEffect(this);
    sndMove->setSource(QUrl::fromLocalFile(moveFile));
    sndMove->setVolume(0.4f);

    sndWin = new QSoundEffect(this);
    sndWin->setSource(QUrl::fromLocalFile(winFile));
    sndWin->setVolume(0.6f);
}

void TableroWidget::ReproducirSonido(const QString &tipo) {
    QSoundEffect *s = nullptr;
    if (tipo == "flip") s = sndFlip;
    else if (tipo == "move") s = sndMove;
    else if (tipo == "win") s = sndWin;
    if (s && !s->isLoaded()) return;
    if (s) s->play();
}

void TableroWidget::TickTemporizador() {
    if (barajando) return;
    tiempoSegundos++;
    emit TiempoChanged(tiempoSegundos);
}

void TableroWidget::CalcularPuntuacion() {
    int base = 0;
    switch (tipoJuego) {
    case Juego::Klondike:
        for (int i = 0; i < 4; i++) base += klondike.Foundations()[i].Tamanio() * 10;
        base -= movimientos;
        break;
    case Juego::Spider:
        for (int i = 0; i < 8; i++) base += spider.Foundations()[i].Tamanio() * 100;
        base -= movimientos;
        break;
    case Juego::FreeCell:
        for (int i = 0; i < 4; i++) base += freecell.Foundations()[i].Tamanio() * 10;
        base -= movimientos;
        break;
    }
    int bonus = qMax(0, 600 - tiempoSegundos);
    puntuacion = qMax(0, base + bonus);
    emit PuntuacionChanged(puntuacion);
}

void TableroWidget::IniciarJuego(Juego tipo) {
    tipoJuego = tipo;
    dragging = false;
    snapeando = false;
    dragCartas.clear();
    dragCol = -1;
    dragIdx = -1;
    dropColResaltado = -1;
    movimientos = 0;
    tiempoSegundos = 0;
    puntuacion = 0;
    animTimer.stop();
    timerReloj.stop();
    TerminarVuelos();
    TerminarCascada();
    fin->ocultar(true);

    switch (tipo) {
    case Juego::Klondike: klondike.Iniciar(dificultad); break;
    case Juego::Spider:   spider.Iniciar(dificultad);   break;
    case Juego::FreeCell: freecell.Iniciar(dificultad);  break;
    }

    // Shuffle animation
    shuffleCards.clear();
    barajando = true;
    int w = AnchoCarta(), h = AltoCarta();
    int sx = EspaciadoX(), sy = EspaciadoY();
    int centerX = width() / 2 - w / 2;
    int centerY = height() / 2 - h / 2;

    auto addCards = [&](QVector<Monton> &cols, int numCols) {
        for (int i = 0; i < numCols; i++) {
            for (int j = 0; j < cols[i].Tamanio(); j++) {
                int toX = sx + i * (w + sx);
                int toY = (tipoJuego == Juego::Spider) ? (sx + h + sy * 2 + j * sy) : (sy + h + sy * 2 + j * sy);
                ShuffleCard sc;
                sc.fromX = centerX + (rand() % 40 - 20);
                sc.fromY = centerY + (rand() % 40 - 20);
                sc.toX = toX;
                sc.toY = toY;
                sc.progress = 0.0f;
                sc.carta = cols[i].cartas[j];
                sc.col = i;
                sc.idx = j;
                shuffleCards.append(sc);
            }
        }
    };

    switch (tipo) {
    case Juego::Klondike: addCards(klondike.Columnas(), 7); break;
    case Juego::Spider:   addCards(spider.Columnas(), 10);  break;
    case Juego::FreeCell: addCards(freecell.Columnas(), 8);  break;
    }

    if (!shuffleCards.isEmpty()) {
        float step = 0.04f;
        for (int i = 0; i < shuffleCards.size(); i++) {
            shuffleCards[i].progress = -step * i;  // negativo: aun en el mazo
        }
        tBarajadoUltimo = Ahora();
        shuffleTimer.start();
    } else {
        barajando = false;
        timerReloj.start();
    }

    emit MovimientosChanged(0);
    emit TiempoChanged(0);
    emit PuntuacionChanged(0);
    update();
}

void TableroWidget::AnimarBarajado() {
    // El avance depende del tiempo real, no del numero de tics: en equipos
    // lentos el reparto dura lo mismo
    const double t = Ahora();
    const float paso = float(qBound(0.0, t - tBarajadoUltimo, 0.1) / 0.016 * 0.06);
    tBarajadoUltimo = t;
    bool allDone = true;
    for (auto &sc : shuffleCards) {
        if (sc.progress < 1.0f) {
            sc.progress = qMin(1.0f, sc.progress + paso);
            allDone = false;
        }
    }
    update();
    if (allDone) {
        shuffleTimer.stop();
        barajando = false;
        shuffleCards.clear();
        timerReloj.start();
    }
}

void TableroWidget::SetFondoVerde(int variante) {
    fondoVerde = variante;
    update();
}

int TableroWidget::AnchoCarta() const {
    int cols = (tipoJuego == Juego::Spider) ? 10 :
               (tipoJuego == Juego::FreeCell) ? 8 : 7;
    return qMax(40, qMin(70, (width() - 40) / cols));
}

int TableroWidget::AltoCarta() const {
    return int(AnchoCarta() * 1.45);
}

int TableroWidget::EspaciadoX() const {
    int cols = (tipoJuego == Juego::Spider) ? 10 :
               (tipoJuego == Juego::FreeCell) ? 8 : 7;
    return qMax(4, (width() - cols * AnchoCarta()) / (cols + 1));
}

// Las fundaciones se alinean con las 4 ultimas columnas (antes se anclaban
// al borde derecho sin margen y la cuarta quedaba cortada).
int TableroWidget::FundacionX(int i) const {
    const int cols = (tipoJuego == Juego::FreeCell) ? 8 : 7;
    return EspaciadoX() + (cols - 4 + i) * (AnchoCarta() + EspaciadoX());
}

int TableroWidget::EspaciadoY() const {
    return AltoCarta() / 4;
}

QRect TableroWidget::ColumnaRect(int col) const {
    int w = AnchoCarta();
    int sx = EspaciadoX(), sy = EspaciadoY();
    int topY = sy;
    int colY = (tipoJuego == Juego::Spider) ? (sx + AltoCarta() + sy * 2) : (topY + AltoCarta() + sy * 2);
    int x = sx + col * (w + sx);
    return QRect(x, colY, w, height() - colY);
}

int TableroWidget::ColumnaObjetivo(int mx, int my) const {
    int w = AnchoCarta(), h = AltoCarta();
    int sx = EspaciadoX(), sy = EspaciadoY();
    int topY = sy;
    int colY = (tipoJuego == Juego::Spider) ? (sx + h + sy * 2) : (topY + h + sy * 2);
    int numCols = (tipoJuego == Juego::Spider) ? 10 :
                  (tipoJuego == Juego::FreeCell) ? 8 : 7;

    for (int i = 0; i < numCols; i++) {
        int x = sx + i * (w + sx);
        QRect zone(x - sx/2, colY - sy, w + sx, height() - colY + sy);
        if (zone.contains(mx, my)) return i;
    }
    return -1;
}

void TableroWidget::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    DibujarFondo(p);

    if (barajando) {
        int w = AnchoCarta(), h = AltoCarta();
        for (auto &sc : shuffleCards) {
            float t = 1.0f - std::pow(1.0f - qMax(0.0f, sc.progress), 3);
            int x = sc.fromX + (int)((sc.toX - sc.fromX) * t);
            int y = sc.fromY + (int)((sc.toY - sc.fromY) * t);
            DibujarCartaBocaAbajo(p, x, y, w, h, (1.0f - t) * 0.3f);
        }
        return;
    }

    switch (tipoJuego) {
    case Juego::Klondike: DibujarKlondike(p); break;
    case Juego::Spider:   DibujarSpider(p);   break;
    case Juego::FreeCell: DibujarFreeCell(p); break;
    }
    DibujarVuelos(p);
    if (!rastro.isNull()) p.drawImage(QPointF(0, 0), rastro);
}

void TableroWidget::DibujarFondo(QPainter &p) {
    QColor top, bottom, border;
    switch (fondoVerde) {
    case 0:
        top = QColor(0, 100, 45);
        bottom = QColor(0, 70, 30);
        border = QColor(0, 60, 25);
        break;
    case 1:
        top = QColor(18, 32, 20);
        bottom = QColor(8, 18, 10);
        border = QColor(5, 12, 8);
        break;
    case 2:
        top = QColor(50, 170, 90);
        bottom = QColor(35, 130, 65);
        border = QColor(25, 100, 50);
        break;
    default:
        top = QColor(0, 100, 45);
        bottom = QColor(0, 70, 30);
        border = QColor(0, 60, 25);
    }

    QLinearGradient grad(0, 0, 0, height());
    grad.setColorAt(0, top);
    grad.setColorAt(1, bottom);
    p.fillRect(rect(), grad);

    p.setPen(QPen(border, 2));
    p.drawRect(rect().adjusted(1, 1, -2, -2));

    p.setPen(QPen(QColor(255, 255, 255, 8), 1));
    int step = 12;
    for (int y = 0; y < height(); y += step) {
        p.drawLine(0, y, width(), y);
    }
    for (int x = 0; x < width(); x += step) {
        p.drawLine(x, 0, x, height());
    }
}

void TableroWidget::DibujarCarta(QPainter &p, const Carta &c, int x, int y, int w, int h, float lift) {
    QRect r(x, y, w, h);

    int blur = int(lift * 14);
    if (blur > 0) DibujarSombra(p, x, y, w, h, blur, QColor(0, 0, 0, int(120 * lift)));

    p.setPen(QPen(QColor(150, 150, 150), 1));
    p.setBrush(QColor(248, 248, 240));
    p.drawRoundedRect(r, 4, 4);

    p.setPen(QPen(QColor(200, 200, 195), 0.5));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(r.adjusted(3, 3, -3, -3), 3, 3);

    QColor color = c.EsRojo() ? QColor(185, 25, 25) : QColor(25, 25, 25);
    QString palo = c.PaloStr();
    QString valor = c.ValorStr();

    int valPx = qMax(8, qMin(w / 3, 18));
    int suitPx = qMax(6, qMin(w / 6, 11));

    QFont fv("Noto Sans CJK SC");
    fv.setPixelSize(valPx);
    fv.setBold(true);
    if (!QFontInfo(fv).exactMatch()) {
        fv = QFont("Noto Sans");
        fv.setPixelSize(valPx);
        fv.setBold(true);
    }

    QFont fs("Noto Sans CJK SC");
    fs.setPixelSize(suitPx);
    fs.setBold(true);
    if (!QFontInfo(fs).exactMatch()) {
        fs = QFont("Noto Sans");
        fs.setPixelSize(suitPx);
        fs.setBold(true);
    }

    QFontMetrics mfv(fv);
    QFontMetrics mfs(fs);
    int pad = qMax(2, w / 16);

    p.save();
    p.setPen(color);

    int tx = x + pad;
    int ty = y + pad - int(lift * 4);
    p.setFont(fv);
    p.drawText(tx, ty + mfv.ascent(), valor);
    p.setFont(fs);
    p.drawText(tx, ty + mfv.height() + mfs.ascent() + 1, palo);

    p.save();
    p.translate(x + w - pad, y + h - pad + int(lift * 4));
    p.rotate(180);
    p.setFont(fv);
    p.drawText(0, mfv.ascent(), valor);
    p.setFont(fs);
    p.drawText(0, mfv.height() + mfs.ascent() + 1, palo);
    p.restore();

    int centerPx = qMax(12, qMin(w * 6 / 10, 40));
    QFont cs("Noto Sans CJK SC");
    cs.setPixelSize(centerPx);
    if (!QFontInfo(cs).exactMatch()) {
        cs = QFont("Noto Sans");
        cs.setPixelSize(centerPx);
    }
    p.setFont(cs);
    // Antes con opacidad 0.10: el palo central apenas se veia
    p.drawText(r, Qt::AlignCenter, palo);

    p.restore();
}

void TableroWidget::DibujarSombra(QPainter &p, int x, int y, int w, int h, int blur, QColor color) {
    if (blur <= 0 || color.alpha() <= 0) return;
    QRect r(x - blur/3, y + blur/2, w + blur/3, h + blur/2);
    int steps = blur;
    int alphaStep = color.alpha() / qMax(1, steps);
    p.save();
    p.setPen(Qt::NoPen);
    for (int i = steps; i > 0; i -= 2) {
        p.setBrush(QColor(color.red(), color.green(), color.blue(), color.alpha() - i * alphaStep * 3));
        p.drawRoundedRect(r.adjusted(-i/2, -i/2, i/2, i/2 + i), 4 + i, 4 + i);
    }
    p.restore();
}

void TableroWidget::SetReverso(int diseno) {
    reverso = qBound(0, diseno, NUM_REVERSOS - 1);
    cacheReverso.clear();
    update();
}

// El reverso se dibuja una vez por tamano y se guarda: en Spider puede haber
// decenas de cartas boca abajo en pantalla y se repinta 60 veces por segundo.
QPixmap TableroWidget::PixmapReverso(int w, int h) const {
    const qreal dpr = devicePixelRatioF();
    const quint64 clave = (quint64(w) << 32) | (quint64(h) << 8) | quint64(qRound(dpr * 4));
    auto it = cacheReverso.constFind(clave);
    if (it != cacheReverso.constEnd()) return *it;

    struct Paleta { QColor claro, base, oscuro, acento; };
    static const Paleta paletas[NUM_REVERSOS] = {
        {QColor(214, 58, 66),  QColor(168, 28, 40), QColor(96, 10, 22),  QColor(236, 196, 104)},  // rojo
        {QColor(64, 108, 204), QColor(32, 64, 150), QColor(14, 28, 82),  QColor(226, 232, 248)},  // azul
        {QColor(40, 156, 106), QColor(16, 112, 74), QColor(6, 58, 38),   QColor(236, 204, 120)},  // verde
        {QColor(70, 66, 76),   QColor(36, 34, 42),  QColor(10, 10, 14),  QColor(222, 180, 84)},   // negro y oro
        {QColor(64, 170, 255), QColor(20, 112, 222), QColor(10, 48, 130), QColor(240, 248, 255)}, // deepin
    };
    const Paleta &pal = paletas[reverso];

    QPixmap pix(QSize(w, h) * dpr);
    pix.setDevicePixelRatio(dpr);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    const QRectF r(0.5, 0.5, w - 1.0, h - 1.0);
    const qreal radio = qMax<qreal>(4, w * 0.07);

    // Margen blanco, como en una baraja de verdad
    p.setPen(QPen(QColor(150, 150, 150), 1));
    p.setBrush(QColor(250, 249, 244));
    p.drawRoundedRect(r, radio, radio);

    // Panel de color con degradado radial (mas claro en el centro)
    const qreal m = qMax<qreal>(3, w * 0.075);
    const QRectF panel = r.adjusted(m, m, -m, -m);
    const qreal rp = qMax<qreal>(2, radio - m * 0.6);
    QPainterPath formaPanel;
    formaPanel.addRoundedRect(panel, rp, rp);
    QRadialGradient g(panel.center(), qMax(panel.width(), panel.height()) * 0.75);
    g.setColorAt(0, pal.claro);
    g.setColorAt(0.55, pal.base);
    g.setColorAt(1, pal.oscuro);
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawPath(formaPanel);

    p.save();
    p.setClipPath(formaPanel);
    // Celosia diagonal fina con un rombo en cada cruce
    const qreal paso = qMax<qreal>(5, w / 7.0);
    QColor linea = pal.acento;
    linea.setAlpha(46);
    p.setPen(QPen(linea, qMax<qreal>(0.6, w / 110.0)));
    for (qreal d = -panel.height(); d < panel.width() + panel.height(); d += paso) {
        p.drawLine(QPointF(panel.left() + d, panel.top()), QPointF(panel.left() + d - panel.height(), panel.bottom()));
        p.drawLine(QPointF(panel.left() + d, panel.top()), QPointF(panel.left() + d + panel.height(), panel.bottom()));
    }
    QColor punto = pal.acento;
    punto.setAlpha(70);
    p.setPen(Qt::NoPen);
    p.setBrush(punto);
    const qreal rd = qMax<qreal>(0.8, paso * 0.11);
    for (qreal yy = panel.top(); yy < panel.bottom() + paso; yy += paso / 2) {
        const int fila = qRound((yy - panel.top()) / (paso / 2));
        for (qreal xx = panel.left() + ((fila % 2) ? paso / 2 : 0); xx < panel.right() + paso; xx += paso) {
            QPolygonF rombo({QPointF(xx, yy - rd * 1.6), QPointF(xx + rd, yy), QPointF(xx, yy + rd * 1.6), QPointF(xx - rd, yy)});
            p.drawPolygon(rombo);
        }
    }
    // Brillo suave arriba
    QLinearGradient brillo(panel.topLeft(), QPointF(panel.left(), panel.top() + panel.height() * 0.45));
    brillo.setColorAt(0, QColor(255, 255, 255, 46));
    brillo.setColorAt(1, QColor(255, 255, 255, 0));
    p.fillRect(panel, brillo);
    p.restore();

    // Marco doble del panel
    const qreal grosor = qMax<qreal>(0.8, w / 70.0);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.acento, grosor));
    const QRectF marco = panel.adjusted(grosor * 2.2, grosor * 2.2, -grosor * 2.2, -grosor * 2.2);
    p.drawRoundedRect(marco, rp * 0.7, rp * 0.7);
    QColor fino = pal.acento;
    fino.setAlpha(140);
    p.setPen(QPen(fino, grosor * 0.55));
    p.drawRoundedRect(marco.adjusted(grosor * 2, grosor * 2, -grosor * 2, -grosor * 2), rp * 0.5, rp * 0.5);

    // Adornos de esquina: un rombo con dos hojitas
    const qreal ae = qMax<qreal>(3, w * 0.085);
    const QPointF esquinas[] = {marco.topLeft() + QPointF(ae * 1.25, ae * 1.25), marco.topRight() + QPointF(-ae * 1.25, ae * 1.25),
                                marco.bottomLeft() + QPointF(ae * 1.25, -ae * 1.25), marco.bottomRight() + QPointF(-ae * 1.25, -ae * 1.25)};
    for (const QPointF &c : esquinas) {
        p.setPen(Qt::NoPen);
        p.setBrush(pal.acento);
        p.drawPolygon(QPolygonF({c + QPointF(0, -ae * 0.55), c + QPointF(ae * 0.4, 0), c + QPointF(0, ae * 0.55), c + QPointF(-ae * 0.4, 0)}));
        QColor hoja = pal.acento;
        hoja.setAlpha(150);
        p.setBrush(hoja);
        p.drawEllipse(c + QPointF(-ae * 0.75, 0), ae * 0.22, ae * 0.22);
        p.drawEllipse(c + QPointF(ae * 0.75, 0), ae * 0.22, ae * 0.22);
    }

    // Medallon central
    const QPointF cen = panel.center();
    const qreal rx = panel.width() * 0.34;
    const qreal ry = qMin(panel.height() * 0.3, rx * 1.25);
    QRadialGradient gm(cen, rx * 1.2);
    gm.setColorAt(0, pal.base.lighter(115));
    gm.setColorAt(1, pal.oscuro);
    p.setBrush(gm);
    p.setPen(QPen(pal.acento, grosor * 1.3));
    p.drawEllipse(cen, rx, ry);
    p.setPen(QPen(fino, grosor * 0.6));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(cen, rx * 0.84, ry * 0.84);

    if (reverso == 4) {
        // Logo de deepin sobre un disco blanco
        static const QImage logo = QImage(QStringLiteral(":/deepin-logo-2.png")).copy(40, 8, 248, 248);
        const qreal rl = qMin(rx, ry) * 0.74;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 235));
        p.drawEllipse(cen, rl, rl);
        if (!logo.isNull()) {
            const qreal rLogo = rl * 0.9;
            p.drawImage(QRectF(cen.x() - rLogo, cen.y() - rLogo, rLogo * 2, rLogo * 2), logo);
        }
    } else {
        // Roseton de ocho petalos
        const qreal rr = qMin(rx, ry) * 0.66;
        p.save();
        p.translate(cen);
        QColor petalo = pal.acento;
        petalo.setAlpha(215);
        QColor petalo2 = pal.acento;
        petalo2.setAlpha(110);
        for (int k = 0; k < 8; ++k) {
            p.save();
            p.rotate(k * 45.0 + 22.5);
            p.setPen(Qt::NoPen);
            p.setBrush(petalo2);
            p.drawEllipse(QPointF(0, -rr * 0.62), rr * 0.17, rr * 0.36);
            p.restore();
            p.save();
            p.rotate(k * 45.0);
            QPainterPath pet;
            pet.moveTo(0, -rr * 0.12);
            pet.cubicTo(rr * 0.26, -rr * 0.38, rr * 0.16, -rr * 0.82, 0, -rr);
            pet.cubicTo(-rr * 0.16, -rr * 0.82, -rr * 0.26, -rr * 0.38, 0, -rr * 0.12);
            p.setBrush(petalo);
            p.setPen(QPen(pal.oscuro, qMax<qreal>(0.5, grosor * 0.5)));
            p.drawPath(pet);
            p.restore();
        }
        p.setPen(QPen(pal.oscuro, qMax<qreal>(0.5, grosor * 0.6)));
        p.setBrush(pal.acento);
        p.drawEllipse(QPointF(0, 0), rr * 0.2, rr * 0.2);
        p.setBrush(pal.base);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(0, 0), rr * 0.09, rr * 0.09);
        p.restore();
    }
    p.end();

    if (cacheReverso.size() > 24) cacheReverso.clear();
    cacheReverso.insert(clave, pix);
    return pix;
}

void TableroWidget::DibujarCartaBocaAbajo(QPainter &p, int x, int y, int w, int h, float lift) {
    int blur = int(lift * 14);
    if (blur > 0) DibujarSombra(p, x, y, w, h, blur, QColor(0, 0, 0, int(120 * lift)));
    p.drawPixmap(QPointF(x, y), PixmapReverso(w, h));
}

void TableroWidget::DibujarStockCount(QPainter &p, int count, int x, int y, int w, int h) {
    if (count <= 0) return;
    QFont f("Noto Sans");
    f.setPixelSize(qMax(9, qMin(12, w / 4)));
    f.setBold(true);
    p.setFont(f);
    p.setPen(QColor(255, 255, 255, 200));
    QRect badge(x + w - 18, y + h - 16, 18, 16);
    p.setBrush(QColor(0, 0, 0, 120));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(badge, 4, 4);
    p.setPen(QColor(255, 255, 255, 220));
    p.drawText(badge, Qt::AlignCenter, QString::number(count));
}

void TableroWidget::DibujarDropTarget(QPainter &p, int col) {
    if (col < 0) return;
    int w = AnchoCarta();
    QRect zone = ColumnaRect(col);
    int x = zone.x();
    int y = zone.y();
    int h = zone.height();
    QColor cBase = dropValido ? QColor(255, 255, 100) : QColor(255, 80, 80);
    QColor fill = dropValido ? QColor(255, 255, 100, 30) : QColor(255, 80, 80, 25);

    p.setPen(QPen(cBase, 2, Qt::DashLine));
    p.setBrush(fill);
    p.drawRoundedRect(QRect(x, y, w, h), 6, 6);
}

void TableroWidget::DibujarKlondike(QPainter &p) {
    int w = AnchoCarta(), h = AltoCarta();
    int sx = EspaciadoX(), sy = EspaciadoY();
    int topY = sy;

    if (dragging) DibujarDropTarget(p, dropColResaltado);

    for (int i = 0; i < 4; i++) {
        int x = FundacionX(i);
        QRect r(x, topY, w, h);
        p.setPen(QPen(QColor(255, 255, 255, 60), 1, Qt::DashLine));
        p.setBrush(QColor(255, 255, 255, 15));
        p.drawRoundedRect(r, 4, 4);
        const int top = TopVisible(klondike.Foundations()[i], 10 + i, cascada ? cascadaRestan.value(i) : -1);
        if (top >= 0) DibujarCarta(p, klondike.Foundations()[i].cartas[top], x, topY, w, h);
    }

    int stockX = sx;
    QRect stockR(stockX, topY, w, h);
    if (TopVisible(klondike.StockMonton(), 0, -1) >= 0) {
        DibujarCartaBocaAbajo(p, stockX, topY, w, h);
        DibujarStockCount(p, klondike.Stock().size(), stockX, topY, w, h);
    } else {
        p.setPen(QPen(QColor(255, 255, 255, 60), 1, Qt::DashLine));
        p.setBrush(QColor(255, 255, 255, 15));
        p.drawRoundedRect(stockR, 4, 4);
    }

    // Robo de 3: se ven hasta las 3 ultimas cartas en abanico; solo la de
    // encima (la mas a la derecha) se puede jugar
    int wasteX = stockX + w + sx;
    const auto &waste = klondike.Waste();
    const int visibles = qMin(int(waste.size()), klondike.CartasPorRobo() == 3 ? 3 : 1);
    for (int k = 0; k < visibles; ++k) {
        const int i = waste.size() - visibles + k;
        const bool esTop = (i == waste.size() - 1);
        if (esTop && dragging && dragCol == -1) continue;
        if (EnVuelo(1, i)) continue;
        DibujarCarta(p, waste[i], wasteX + k * WasteFan(), topY, w, h);
    }

    int colY = topY + h + sy * 2;
    for (int i = 0; i < 7; i++) {
        int x = sx + i * (w + sx);
        if (klondike.Columnas()[i].Vacia()) {
            QRect r(x, colY, w, h);
            p.setPen(QPen(QColor(255, 255, 255, 40), 1, Qt::DashLine));
            p.setBrush(QColor(255, 255, 255, 10));
            p.drawRoundedRect(r, 4, 4);
        }
        for (int j = 0; j < klondike.Columnas()[i].Tamanio(); j++) {
            const Carta &c = klondike.Columnas()[i].cartas[j];
            int cy = colY + j * sy;
            if (dragging && i == dragCol && j >= dragIdx) continue;
            if (EnVuelo(20 + i, j)) continue;
            if (c.bocaArriba) DibujarCarta(p, c, x, cy, w, h);
            else DibujarCartaBocaAbajo(p, x, cy, w, h);
        }
    }

    if (dragging || snapeando) {
        for (int i = 0; i < dragCartas.size(); i++) {
            int px = dragMouseFinal.x() - w/2;
            int py = dragMouseFinal.y() + i * EspaciadoY();
            DibujarCarta(p, dragCartas[i], px, py, w, h, dragLift);
        }
    }
}

void TableroWidget::DibujarSpider(QPainter &p) {
    int w = AnchoCarta(), h = AltoCarta();
    int sx = EspaciadoX(), sy = EspaciadoY();

    if (dragging) DibujarDropTarget(p, dropColResaltado);

    if (!spider.StockMonton().Vacia()) {
        int quietas = 0;  // las que vuelven al mazo al deshacer aun estan en el aire
        for (int c = 0; c < spider.StockMonton().Tamanio(); c++)
            if (!EnVuelo(0, c)) quietas++;
        int remaining = quietas / 10;
        for (int i = 0; i < remaining && i < 5; i++) {
            DibujarCartaBocaAbajo(p, sx + i * 3, sx + i * 3, w, h);
        }
        if (remaining > 0) {
            DibujarStockCount(p, spider.StockMonton().Tamanio(), sx, sx, w, h);
        }
    }

    for (int i = 0; i < 8; i++) {
        const int top = TopVisible(spider.Foundations()[i], 10 + i, cascada ? cascadaRestan.value(i) : -1);
        if (top >= 0) {
            int x = width() - (8 - i) * (w / 2 + 4);
            DibujarCarta(p, spider.Foundations()[i].cartas[top], x, sx, w / 2, h * 2 / 3);
        }
    }

    int colY = sx + h + sy * 2;
    for (int i = 0; i < 10; i++) {
        int x = sx + i * (w + sx);
        if (spider.Columnas()[i].Vacia()) {
            QRect r(x, colY, w, h);
            p.setPen(QPen(QColor(255, 255, 255, 40), 1, Qt::DashLine));
            p.setBrush(QColor(255, 255, 255, 10));
            p.drawRoundedRect(r, 4, 4);
        }
        for (int j = 0; j < spider.Columnas()[i].Tamanio(); j++) {
            const Carta &c = spider.Columnas()[i].cartas[j];
            int cy = colY + j * sy;
            if (dragging && i == dragCol && j >= dragIdx) continue;
            if (EnVuelo(20 + i, j)) continue;
            if (c.bocaArriba) DibujarCarta(p, c, x, cy, w, h);
            else DibujarCartaBocaAbajo(p, x, cy, w, h);
        }
    }

    if (dragging || snapeando) {
        for (int i = 0; i < dragCartas.size(); i++) {
            int px = dragMouseFinal.x() - w/2;
            int py = dragMouseFinal.y() + i * EspaciadoY();
            DibujarCarta(p, dragCartas[i], px, py, w, h, dragLift);
        }
    }
}

void TableroWidget::DibujarFreeCell(QPainter &p) {
    int w = AnchoCarta(), h = AltoCarta();
    int sx = EspaciadoX(), sy = EspaciadoY();
    int topY = sy;

    if (dragging) DibujarDropTarget(p, dropColResaltado);

    int numFreeCells = freecell.CeldasLibres().size();
    for (int i = 0; i < numFreeCells; i++) {
        int x = sx + i * (w + sx);
        QRect r(x, topY, w, h);
        p.setPen(QPen(QColor(255, 255, 255, 60), 1, Qt::DashLine));
        p.setBrush(QColor(255, 255, 255, 15));
        p.drawRoundedRect(r, 4, 4);
        if (!freecell.CeldasLibres()[i].EsVacia() && !EnVuelo(30 + i, 0)) {
            DibujarCarta(p, freecell.CeldasLibres()[i], x, topY, w, h);
        }
    }

    for (int i = 0; i < 4; i++) {
        int x = FundacionX(i);
        QRect r(x, topY, w, h);
        p.setPen(QPen(QColor(255, 255, 255, 60), 1, Qt::DashLine));
        p.setBrush(QColor(255, 255, 255, 15));
        p.drawRoundedRect(r, 4, 4);
        const int top = TopVisible(freecell.Foundations()[i], 10 + i, cascada ? cascadaRestan.value(i) : -1);
        if (top >= 0) DibujarCarta(p, freecell.Foundations()[i].cartas[top], x, topY, w, h);
    }

    int colY = topY + h + sy * 2;
    for (int i = 0; i < 8; i++) {
        int x = sx + i * (w + sx);
        if (freecell.Columnas()[i].Vacia()) {
            QRect r(x, colY, w, h);
            p.setPen(QPen(QColor(255, 255, 255, 40), 1, Qt::DashLine));
            p.setBrush(QColor(255, 255, 255, 10));
            p.drawRoundedRect(r, 4, 4);
        }
        for (int j = 0; j < freecell.Columnas()[i].Tamanio(); j++) {
            const Carta &c = freecell.Columnas()[i].cartas[j];
            int cy = colY + j * sy;
            if (dragging && i == dragCol && j >= dragIdx) continue;
            if (EnVuelo(20 + i, j)) continue;
            DibujarCarta(p, c, x, cy, w, h);
        }
    }

    if (dragging || snapeando) {
        for (int i = 0; i < dragCartas.size(); i++) {
            int px = dragMouseFinal.x() - w/2;
            int py = dragMouseFinal.y() + i * EspaciadoY();
            DibujarCarta(p, dragCartas[i], px, py, w, h, dragLift);
        }
    }
}

int TableroWidget::HitTest(int mx, int my, int &col, int &idx) {
    int w = AnchoCarta(), h = AltoCarta();
    int sx = EspaciadoX(), sy = EspaciadoY();
    int topY = sy;
    int colY = (tipoJuego == Juego::Spider) ? (sx + h + sy * 2) : (topY + h + sy * 2);

    if (tipoJuego != Juego::Spider) {
        for (int i = 0; i < 4; i++) {
            int fx = FundacionX(i);
            if (QRect(fx, topY, w, h).contains(mx, my)) {
                col = -2 - i;
                idx = -1;
                return 0;
            }
        }
    }

    if (tipoJuego == Juego::Klondike) {
        if (QRect(sx, topY, w, h).contains(mx, my)) {
            col = -1; idx = -1; return 1;
        }
        int wasteX = sx + w + sx + WasteTopOffset();
        if (!klondike.Waste().isEmpty() && QRect(wasteX, topY, w, h).contains(mx, my)) {
            col = -1;
            idx = klondike.WasteMonton().Tamanio() - 1;
            return 2;
        }
    }

    if (tipoJuego == Juego::Spider) {
        if (!spider.StockMonton().Vacia() && QRect(sx, sx, w, h).contains(mx, my)) {
            col = -3; idx = -1; return 3;
        }
    }

    if (tipoJuego == Juego::FreeCell) {
        int numFree = freecell.CeldasLibres().size();
        for (int i = 0; i < numFree; i++) {
            int fx = sx + i * (w + sx);
            if (QRect(fx, topY, w, h).contains(mx, my)) {
                col = -4 - i; idx = -1; return 4;
            }
        }
    }

    int numCols = (tipoJuego == Juego::Spider) ? 10 :
                  (tipoJuego == Juego::FreeCell) ? 8 : 7;

    for (int i = numCols - 1; i >= 0; i--) {
        int x = sx + i * (w + sx);
        Monton *m = nullptr;
        switch (tipoJuego) {
        case Juego::Klondike: m = &klondike.Columnas()[i]; break;
        case Juego::Spider:   m = &spider.Columnas()[i];   break;
        case Juego::FreeCell: m = &freecell.Columnas()[i];  break;
        }
        int numCartas = m->Tamanio();

        for (int j = numCartas - 1; j >= 0; j--) {
            int cy = colY + j * sy;
            int ch = (j == numCartas - 1) ? h : sy;
            if (QRect(x, cy, w, ch).contains(mx, my) ||
                (j == numCartas - 1 && QRect(x, cy, w, h).contains(mx, my))) {
                col = i; idx = j; return 5 + i;
            }
        }
        if (numCartas == 0 && QRect(x, colY, w, h).contains(mx, my)) {
            col = i; idx = 0; return 5 + i;
        }
    }

    col = -1; idx = -1; return -1;
}

void TableroWidget::mousePressEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton) return;
    if (barajando) return;
    // Partida ganada: un clic adelanta (o vuelve a abrir) la tarjeta final
    if (cascada || victoriaPendiente || fin->activa()) {
        if (cascada && !fin->isVisible())
            fin->mostrar(FinPartida::Victoria, finTitulo, finDetalle, finExtra, 0);
        return;
    }
    TerminarVuelos();

    int col, idx;
    int hit = HitTest(event->pos().x(), event->pos().y(), col, idx);

    if (hit == 1) {
        const QVector<Lugar> antes = Lugares();
        klondike.sacarDeStock();
        ReproducirSonido("flip");
        CalcularPuntuacion();
        AnimarDesde(antes);
        update();
        return;
    }
    if (hit == 3) {
        const QVector<Lugar> antes = Lugares();
        if (spider.sacarDeStock()) {
            DespuesDeJugada();
            ReproducirSonido("flip");
            CalcularPuntuacion();
            AnimarDesde(antes);
            update();
            if (HaGanado()) {
                timerReloj.stop();
                CalcularPuntuacion();
                ReproducirSonido("win");
                emit Gano();
            }
            return;
        }
    }

    if (hit >= 5 || (hit == 4 && tipoJuego == Juego::FreeCell)) {
        IniciarDrag(event->pos().x(), event->pos().y());
    } else if (hit == 2) {
        dragCol = -1;
        dragIdx = 0;
        dragCartas.clear();
        dragCartas.append(klondike.WasteMonton().Top());
        dragging = true;
        dragLift = 0.0f;
        int w = AnchoCarta(), sx = EspaciadoX();
        int wasteX = sx + w + sx + WasteTopOffset();
        dragOrigen = QPoint(wasteX + w/2, EspaciadoY());
        dragMouseActual = event->pos();
        dragMouseFinal = event->pos();
        animTimer.start();
    }
    update();
}

void TableroWidget::IniciarDrag(int mx, int my) {
    int col, idx;
    HitTest(mx, my, col, idx);

    if (tipoJuego == Juego::FreeCell && col <= -4 && col >= -7) {
        int celda = -(col + 4);
        if (celda < 0 || celda >= 4) return;
        if (freecell.CeldasLibres()[celda].EsVacia()) return;

        dragCol = col;
        dragIdx = -1;
        dragCartas.clear();
        dragCartas.append(freecell.CeldasLibres()[celda]);
        dragging = true;
        snapeando = false;

        int w = AnchoCarta();
        int sx = EspaciadoX(), sy = EspaciadoY();
        int topY = sy;
        int x = sx + celda * (w + sx);
        dragOrigen = QPoint(x + w/2, topY);
        dragMouseActual = QPoint(mx, my);
        dragMouseFinal = dragOrigen;
        dragLift = 0.0f;
        animTimer.start();
        return;
    }

    if (col < 0) return;

    QVector<Carta> *cartas = nullptr;
    switch (tipoJuego) {
    case Juego::Klondike: cartas = &klondike.Columnas()[col].cartas; break;
    case Juego::Spider:   cartas = &spider.Columnas()[col].cartas;   break;
    case Juego::FreeCell: cartas = &freecell.Columnas()[col].cartas;  break;
    }

    if (idx >= cartas->size()) return;
    if (tipoJuego == Juego::Klondike || tipoJuego == Juego::Spider) {
        if (!(*cartas)[idx].bocaArriba) {
            if (idx == cartas->size() - 1) {
                const QVector<Lugar> antes = Lugares();
                (*cartas)[idx].bocaArriba = true;
                AnimarDesde(antes);
                ReproducirSonido("flip");
                update();
            }
            return;
        }
    }

    dragCol = col;
    dragIdx = idx;
    dragCartas.clear();
    for (int i = idx; i < cartas->size(); i++) {
        dragCartas.append((*cartas)[i]);
    }
    dragging = true;
    snapeando = false;

    int w = AnchoCarta();
    int sx = EspaciadoX(), sy = EspaciadoY();
    int topY = sy;
    int colY = (tipoJuego == Juego::Spider) ? (sx + AltoCarta() + sy * 2) : (topY + AltoCarta() + sy * 2);
    int x = sx + col * (w + sx);
    int y = colY + idx * EspaciadoY();
    dragOrigen = QPoint(x + w/2, y);
    dragMouseActual = QPoint(mx, my);
    dragMouseFinal = dragOrigen;
    dragLift = 0.0f;
    animTimer.start();
}

void TableroWidget::mouseMoveEvent(QMouseEvent *event) {
    if (!dragging) return;
    dragMouseActual = event->pos();

    int col, idx;
    HitTest(event->pos().x(), event->pos().y(), col, idx);
    int tgt = ColumnaObjetivo(event->pos().x(), event->pos().y());
    if (tgt >= 0 && tgt != dragCol) {
        dropColResaltado = tgt;
        dropValido = ValidarDropEnColumna(tgt);
    } else {
        dropColResaltado = -1;
    }
}

void TableroWidget::AnimarDrag() {
    bool needsUpdate = false;

    if (dragging && dragLift < 1.0f) {
        dragLift = qMin(1.0f, dragLift + 0.18f);
        needsUpdate = true;
    }

    if (dragging) {
        QPointF diff = dragMouseActual - dragMouseFinal;
        float k = 0.45f;
        QPoint delta(int(diff.x() * k), int(diff.y() * k));
        if (delta.manhattanLength() > 0) {
            dragMouseFinal += delta;
            needsUpdate = true;
        }
        if ((dragMouseActual - dragMouseFinal).manhattanLength() < 2) {
            dragMouseFinal = dragMouseActual;
        }
    }

    if (snapeando) {
        snapProgreso = qMin(1.0f, snapProgreso + 0.10f);
        float e = 1.0f - std::pow(1.0f - snapProgreso, 3);
        dragMouseFinal = snapOrigen + (snapDestino - snapOrigen) * e;
        dragLift = 1.0f - e;
        needsUpdate = true;
        if (snapProgreso >= 1.0f) {
            snapeando = false;
            dragCartas.clear();
            animTimer.stop();
        }
    }

    if (needsUpdate) update();
    else if (dragging && (dragMouseActual - dragMouseFinal).manhattanLength() == 0 && dragLift >= 1.0f) {
        animTimer.stop();
    }
}

void TableroWidget::mouseReleaseEvent(QMouseEvent *event) {
    if (!dragging) return;
    dragging = false;

    // Las cartas soltadas vuelan desde donde estan bajo el raton
    QVector<Lugar> antes = Lugares();
    AjustarArrastre(antes);

    int col, idx;
    // El tipo de zona (0 fundacion, 4 celda libre) evita confundir las
    // celdas 1 y 2 de FreeCell (col -4 y -5) con las fundaciones 3 y 4.
    const int hit = HitTest(event->pos().x(), event->pos().y(), col, idx);
    bool moved = false;

    if (tipoJuego == Juego::FreeCell && dragCol <= -4 && dragCol >= -7) {
        int celda = -(dragCol + 4);
        if (col >= 0) {
            moved = freecell.MoverAColumnaDesdeCeldaLibre(celda, col);
        } else if (hit == 0) {
            moved = freecell.MoverAFoundationDesdeCeldaLibre(celda);
        } else if (hit == 4 && col != dragCol) {
            int aCelda = -(col + 4);
            moved = freecell.MoverACeldaLibreDesdeCeldaLibre(celda, aCelda);
        }
    } else if (dragCol == -1 && tipoJuego == Juego::Klondike) {
        if (col >= 0) moved = klondike.MoverAColumna(-1, 0, col);
        if (!moved) moved = klondike.MoverAFoundation(-1, 0);
    } else if (col >= 0) {
        switch (tipoJuego) {
        case Juego::Klondike: moved = klondike.MoverAColumna(dragCol, dragIdx, col); break;
        case Juego::Spider:   moved = spider.MoverAColumna(dragCol, dragIdx, col); break;
        case Juego::FreeCell: moved = freecell.MoverAColumna(dragCol, dragIdx, col); break;
        }
    } else if (hit == 0) {
        if (tipoJuego == Juego::Klondike) {
            if (dragCol == -1) moved = klondike.MoverAFoundation(-1, 0);
            else moved = klondike.MoverAFoundation(dragCol, dragIdx);
        } else if (tipoJuego == Juego::FreeCell) {
            if (dragCol >= 0) moved = freecell.MoverAFoundation(dragCol, dragIdx);
        }
    } else if (hit == 4) {
        if (tipoJuego == Juego::FreeCell && dragCol >= 0 && dragCartas.size() == 1) {
            moved = freecell.MoverACeldaLibre(dragCol, dragIdx);
        }
    }

    if (!moved) {
        snapOrigen = dragMouseFinal;
        snapDestino = dragOrigen;
        snapProgreso = 0.0f;
        snapeando = true;
        animTimer.start();
    } else {
        ReproducirSonido("move");
        dragCartas.clear();
        dragLift = 0.0f;
        dropColResaltado = -1;
        animTimer.stop();

        movimientos++;
        emit MovimientosChanged(movimientos);
        CalcularPuntuacion();

        DespuesDeJugada();
        AnimarDesde(antes);
        update();
        if (HaGanado()) {
            timerReloj.stop();
            CalcularPuntuacion();
            ReproducirSonido("win");
            emit Gano();
        }
    }
}

bool TableroWidget::HaGanado() const {
    switch (tipoJuego) {
    case Juego::Klondike: return klondike.HaGanado();
    case Juego::Spider:   return spider.HaGanado();
    case Juego::FreeCell: return freecell.HaGanado();
    }
    return false;
}

void TableroWidget::resizeEvent(QResizeEvent *) {
    // La estela de la cascada se conserva al cambiar el tamano
    if (!rastro.isNull() && rastro.size() != size() * devicePixelRatioF()) {
        QImage nueva(size() * devicePixelRatioF(), QImage::Format_ARGB32_Premultiplied);
        nueva.setDevicePixelRatio(devicePixelRatioF());
        nueva.fill(Qt::transparent);
        QPainter p(&nueva);
        p.drawImage(QPointF(0, 0), rastro);
        p.end();
        rastro = nueva;
    }
    TerminarVuelos();
    update();
}

void TableroWidget::mouseDoubleClickEvent(QMouseEvent *event) {
    if (barajando || cascada || victoriaPendiente || fin->activa()) return;
    snapeando = false;
    dragging = false;
    dragCartas.clear();
    animTimer.stop();
    dropColResaltado = -1;
    TerminarVuelos();
    const QVector<Lugar> antes = Lugares();

    int col, idx;
    int hit = HitTest(event->pos().x(), event->pos().y(), col, idx);
    bool moved = false;

    if (tipoJuego == Juego::Klondike) {
        if (hit == 2) {
            moved = klondike.MoverAFoundation(-1, 0);
        } else if (hit >= 5 && col >= 0) {
            Monton &m = klondike.Columnas()[col];
            if (!m.Vacia() && m.Top().bocaArriba) {
                int topIdx = m.Tamanio() - 1;
                moved = klondike.MoverAFoundation(col, topIdx);
            }
        }
    } else if (tipoJuego == Juego::FreeCell) {
        if (hit == 4 && col <= -4 && col >= -7) {
            int celda = -(col + 4);
            moved = freecell.MoverAFoundationDesdeCeldaLibre(celda);
        } else if (hit >= 5 && col >= 0) {
            Monton &m = freecell.Columnas()[col];
            if (!m.Vacia()) {
                int topIdx = m.Tamanio() - 1;
                moved = freecell.MoverAFoundation(col, topIdx);
            }
        }
    }

    if (moved) {
        ReproducirSonido("move");
        movimientos++;
        emit MovimientosChanged(movimientos);
        CalcularPuntuacion();
        DespuesDeJugada();
        AnimarDesde(antes);
        update();
        if (HaGanado()) {
            timerReloj.stop();
            CalcularPuntuacion();
            ReproducirSonido("win");
            emit Gano();
        }
    }
}

bool TableroWidget::ValidarDropEnColumna(int tgtCol) {
    if (tgtCol < 0 || dragCartas.isEmpty()) return false;

    const Carta &first = dragCartas.first();

    switch (tipoJuego) {
    case Juego::Klondike: {
        const Monton &dest = klondike.Columnas()[tgtCol];
        if (dest.Vacia()) return first.valor == 13;
        const Carta &top = dest.Top();
        return top.EsRojo() != first.EsRojo() && top.valor == first.valor + 1;
    }
    case Juego::Spider: {
        const Monton &dest = spider.Columnas()[tgtCol];
        if (dest.Vacia()) return true;
        return dest.Top().valor == first.valor + 1;
    }
    case Juego::FreeCell: {
        const Monton &dest = freecell.Columnas()[tgtCol];
        if (dest.Vacia()) return true;
        const Carta &top = dest.Top();
        return top.EsRojo() != first.EsRojo() && top.valor == first.valor + 1;
    }
    }
    return false;
}

bool TableroWidget::TodasCartasBocaArriba() {
    switch (tipoJuego) {
    case Juego::Klondike:
        if (!klondike.StockMonton().Vacia()) return false;
        for (const auto &col : klondike.Columnas())
            for (const auto &c : col.cartas)
                if (!c.bocaArriba) return false;
        return true;
    case Juego::FreeCell:
        for (const auto &col : freecell.Columnas())
            for (const auto &c : col.cartas)
                if (!c.bocaArriba) return false;
        return true;
    case Juego::Spider:
        for (const auto &col : spider.Columnas())
            for (const auto &c : col.cartas)
                if (!c.bocaArriba) return false;
        return true;
    }
    return false;
}

// Se ejecuta tras cada jugada y forma parte de ella (un solo paso de deshacer).
void TableroWidget::DespuesDeJugada() {
    switch (tipoJuego) {
    case Juego::Spider:
        for (int i = 0; i < 10; i++) spider.CompletarSecuencia(i);
        break;
    case Juego::Klondike:
        klondike.autoFoundation(true);  // solo cartas que ya no hacen falta
        break;
    case Juego::FreeCell:
        freecell.autoFoundation(true);
        break;
    }
    AutoCompletar();
}

// Termina la partida automaticamente solo cuando ya esta resuelta: antes, en
// FreeCell (todas las cartas boca arriba desde el inicio) se disparaba tras
// cada movimiento, paraba el reloj y sonaba la musica de victoria.
void TableroWidget::AutoCompletar() {
    switch (tipoJuego) {
    case Juego::Klondike:
        if (klondike.StockMonton().Vacia() && klondike.WasteMonton().Vacia() && TodasCartasBocaArriba())
            klondike.autoFoundation(false);
        break;
    case Juego::FreeCell:
        if (freecell.ResolubleAutomaticamente())
            freecell.autoFoundation(false);
        break;
    case Juego::Spider:
        break;
    }
}

int TableroWidget::WasteFan() const {
    return AnchoCarta() / 4;
}

int TableroWidget::WasteTopOffset() const {
    if (klondike.CartasPorRobo() != 3) return 0;
    return (qMin(int(klondike.Waste().size()), 3) - 1) * WasteFan();
}

void TableroWidget::Deshacer() {
    if (barajando || cascada || victoriaPendiente || fin->activa()) return;
    TerminarVuelos();
    const QVector<Lugar> antes = Lugares();
    bool ok = false;
    switch (tipoJuego) {
    case Juego::Klondike: ok = klondike.Deshacer(); break;
    case Juego::Spider:   ok = spider.Deshacer();   break;
    case Juego::FreeCell: ok = freecell.Deshacer();  break;
    }
    if (ok) {
        movimientos++;
        emit MovimientosChanged(movimientos);
        CalcularPuntuacion();
        AnimarDesde(antes);
        update();
    }
}

void TableroWidget::Rehacer() {
    if (barajando || cascada || victoriaPendiente || fin->activa()) return;
    TerminarVuelos();
    const QVector<Lugar> antes = Lugares();
    bool ok = false;
    switch (tipoJuego) {
    case Juego::Klondike: ok = klondike.Rehacer(); break;
    case Juego::Spider:   ok = spider.Rehacer();   break;
    case Juego::FreeCell: ok = freecell.Rehacer();  break;
    }
    if (ok) {
        movimientos++;
        emit MovimientosChanged(movimientos);
        CalcularPuntuacion();
        AnimarDesde(antes);
        update();
    }
}

void TableroWidget::CancelarDrag() {
    if (!dragging && !snapeando) return;
    dragging = false;
    snapeando = false;
    dropColResaltado = -1;
    dragCartas.clear();
    animTimer.stop();
    update();
}

void TableroWidget::keyPressEvent(QKeyEvent *event) {
    if (event->matches(QKeySequence::Undo)) {
        Deshacer();
        return;
    }
    if (event->matches(QKeySequence::Redo)) {
        Rehacer();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        CancelarDrag();
        return;
    }
    QWidget::keyPressEvent(event);
}

static QJsonArray CartasToJson(const QVector<Carta> &cartas) {
    QJsonArray arr;
    for (const auto &c : cartas) {
        QJsonObject obj;
        obj["palo"] = static_cast<int>(c.palo);
        obj["valor"] = c.valor;
        obj["boca"] = c.bocaArriba;
        arr.append(obj);
    }
    return arr;
}

static QVector<Carta> CartasFromJson(const QJsonArray &arr) {
    QVector<Carta> v;
    for (const auto &val : arr) {
        QJsonObject o = val.toObject();
        v.append({static_cast<Palo>(o["palo"].toInt()), o["valor"].toInt(), o["boca"].toBool()});
    }
    return v;
}

static QJsonArray MontonesToJson(const QVector<Monton> &montones) {
    QJsonArray arr;
    for (const auto &m : montones) {
        arr.append(CartasToJson(m.cartas));
    }
    return arr;
}

static QVector<Monton> MontonesFromJson(const QJsonArray &arr) {
    QVector<Monton> v;
    for (const auto &val : arr) {
        Monton m;
        m.cartas = CartasFromJson(val.toArray());
        v.append(m);
    }
    return v;
}

QString TableroWidget::SerializarEstado() const {
    QJsonObject root;
    root["juego"] = static_cast<int>(tipoJuego);
    root["movimientos"] = movimientos;
    root["tiempo"] = tiempoSegundos;
    root["puntuacion"] = puntuacion;
    root["fondo"] = fondoVerde;
    root["dificultad"] = static_cast<int>(dificultad);

    switch (tipoJuego) {
    case Juego::Klondike:
        root["stock"] = CartasToJson(klondike.Stock());
        root["waste"] = CartasToJson(klondike.Waste());
        root["columnas"] = MontonesToJson(klondike.Columnas());
        root["foundations"] = MontonesToJson(klondike.Foundations());
        root["historial"] = klondike.HistorialRef().toJson();
        break;
    case Juego::Spider:
        root["stock"] = CartasToJson(spider.StockMonton().cartas);
        root["columnas"] = MontonesToJson(spider.Columnas());
        root["foundations"] = MontonesToJson(spider.Foundations());
        root["historial"] = spider.HistorialRef().toJson();
        break;
    case Juego::FreeCell:
        root["celdas"] = CartasToJson(freecell.CeldasLibres());
        root["columnas"] = MontonesToJson(freecell.Columnas());
        root["foundations"] = MontonesToJson(freecell.Foundations());
        root["historial"] = freecell.HistorialRef().toJson();
        break;
    }

    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

// Comprueba que una mesa cargada tenga la forma y el numero de cartas de su
// variante. Una partida guardada incompleta o danada hacia que el juego se
// cerrara en cada arranque (acceso fuera de rango al dibujar).
static bool MesaValida(Juego tipo, const QJsonObject &root)
{
    auto cartas = [](const QJsonArray &a) { return int(a.size()); };
    auto montones = [&](const QJsonArray &a, int *total) {
        for (const auto &v : a) {
            if (!v.isArray()) return false;
            *total += cartas(v.toArray());
        }
        return true;
    };
    int total = 0;
    const QJsonArray cols = root["columnas"].toArray();
    const QJsonArray fds = root["foundations"].toArray();
    if (!montones(cols, &total) || !montones(fds, &total)) return false;
    for (const auto &v : root["stock"].toArray()) { Q_UNUSED(v); ++total; }
    for (const auto &v : root["waste"].toArray()) { Q_UNUSED(v); ++total; }
    for (const auto &v : root["celdas"].toArray())
        if (v.toObject()["valor"].toInt() != 0) ++total;
    for (const QJsonArray &grupo : {cols, fds, root["stock"].toArray(), root["waste"].toArray(), root["celdas"].toArray()})
        for (const auto &x : grupo)
            for (const auto &carta : (x.isArray() ? x.toArray() : QJsonArray{x})) {
                const int v = carta.toObject()["valor"].toInt();
                const int p = carta.toObject()["palo"].toInt();
                if (v < 0 || v > 13 || p < 0 || p > 3) return false;
            }

    switch (tipo) {
    case Juego::Klondike:
        return cols.size() == 7 && fds.size() == 4 && total == 52;
    case Juego::FreeCell: {
        const int celdas = root["celdas"].toArray().size();
        return cols.size() == 8 && fds.size() == 4 && celdas >= 1 && celdas <= 8 && total == 52;
    }
    case Juego::Spider: {
        // Cada escalera completada se guarda como una sola carta (el K)
        int completas = 0;
        for (const auto &f : fds) if (!f.toArray().isEmpty()) ++completas;
        return cols.size() == 10 && fds.size() == 8 && total - completas + completas * 13 == 104;
    }
    }
    return false;
}

bool TableroWidget::IniciarJuegoFromJson(const QString &json) {
    TerminarVuelos();
    TerminarCascada();
    fin->ocultar(true);
    QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (doc.isNull() || !doc.isObject()) return false;
    QJsonObject root = doc.object();
    const int tipo = root["juego"].toInt(-1);
    if (tipo < 0 || tipo > 2 || !MesaValida(static_cast<Juego>(tipo), root)) return false;

    tipoJuego = static_cast<Juego>(root["juego"].toInt());
    movimientos = root["movimientos"].toInt();
    tiempoSegundos = root["tiempo"].toInt();
    puntuacion = root["puntuacion"].toInt();
    fondoVerde = root["fondo"].toInt(0);
    dificultad = static_cast<Dificultad>(root["dificultad"].toInt(1));

    dragging = false;
    snapeando = false;
    dragCartas.clear();
    dragCol = -1;
    dragIdx = -1;
    dropColResaltado = -1;
    animTimer.stop();
    timerReloj.stop();
    barajando = false;
    shuffleCards.clear();

    switch (tipoJuego) {
    case Juego::Klondike: {
        klondike = JuegoKlondike();
        klondike.SetCartasPorRobo(dificultad == Dificultad::Dificil ? 3 : 1);
        klondike.StockMonton().cartas = CartasFromJson(root["stock"].toArray());
        klondike.WasteMonton().cartas = CartasFromJson(root["waste"].toArray());
        QVector<Monton> cols = MontonesFromJson(root["columnas"].toArray());
        klondike.Columnas() = std::move(cols);
        QVector<Monton> fds = MontonesFromJson(root["foundations"].toArray());
        klondike.Foundations() = std::move(fds);
        // Partidas guardadas con el formato antiguo: se conserva la mesa y se
        // descarta su historial (no era fiable)
        if (root["historial"].isObject())
            klondike.HistorialRef().fromJson(root["historial"].toObject());
        break;
    }
    case Juego::Spider: {
        spider = JuegoSpider();
        spider.StockMonton().cartas = CartasFromJson(root["stock"].toArray());
        QVector<Monton> cols = MontonesFromJson(root["columnas"].toArray());
        spider.Columnas() = std::move(cols);
        QVector<Monton> fds = MontonesFromJson(root["foundations"].toArray());
        spider.Foundations() = std::move(fds);
        // Partidas guardadas con el formato antiguo: se conserva la mesa y se
        // descarta su historial (no era fiable)
        if (root["historial"].isObject())
            spider.HistorialRef().fromJson(root["historial"].toObject());
        break;
    }
    case Juego::FreeCell: {
        freecell = JuegoFreeCell();
        QVector<Carta> celdas = CartasFromJson(root["celdas"].toArray());
        freecell.CeldasLibres() = std::move(celdas);
        QVector<Monton> cols = MontonesFromJson(root["columnas"].toArray());
        freecell.Columnas() = std::move(cols);
        QVector<Monton> fds = MontonesFromJson(root["foundations"].toArray());
        freecell.Foundations() = std::move(fds);
        // Partidas guardadas con el formato antiguo: se conserva la mesa y se
        // descarta su historial (no era fiable)
        if (root["historial"].isObject())
            freecell.HistorialRef().fromJson(root["historial"].toObject());
        break;
    }
    }

    if (tiempoSegundos > 0) timerReloj.start();
    emit MovimientosChanged(movimientos);
    emit TiempoChanged(tiempoSegundos);
    emit PuntuacionChanged(puntuacion);
    update();
    return true;
}

bool TableroWidget::HayPartida() const {
    switch (tipoJuego) {
    case Juego::Klondike: return klondike.Columnas().size() == 7;
    case Juego::Spider:   return spider.Columnas().size() == 10;
    case Juego::FreeCell: return freecell.Columnas().size() == 8;
    }
    return false;
}

bool TableroWidget::HayPartidaGuardada() {
    QString path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QFile::exists(path + "/partida.json");
}

// ------------------------------------------------------------------ Vuelos

int TableroWidget::NumFundaciones() const {
    return tipoJuego == Juego::Spider ? 8 : 4;
}

const Monton &TableroWidget::Fundacion(int i) const {
    switch (tipoJuego) {
    case Juego::Spider:   return spider.Foundations()[i];
    case Juego::FreeCell: return freecell.Foundations()[i];
    default:              return klondike.Foundations()[i];
    }
}

QRect TableroWidget::FundacionRect(int i) const {
    const int w = AnchoCarta(), h = AltoCarta();
    if (tipoJuego == Juego::Spider)
        return QRect(width() - (8 - i) * (w / 2 + 4), EspaciadoX(), w / 2, h * 2 / 3);
    return QRect(FundacionX(i), EspaciadoY(), w, h);
}

// Indice de la carta mas alta del monton que no esta en el aire (o -1).
// `limite` >= 0 recorta el monton (cartas que ya salieron en la cascada).
int TableroWidget::TopVisible(const Monton &m, int pila, int limite) const {
    int k = (limite >= 0 ? qMin(limite, m.Tamanio()) : m.Tamanio()) - 1;
    while (k >= 0 && EnVuelo(pila, k)) --k;
    return k;
}

// Donde se dibuja cada carta de la mesa ahora mismo. Pilas: 0 mazo,
// 1 descarte, 10+ fundaciones, 20+ columnas, 30+ celdas libres.
QVector<TableroWidget::Lugar> TableroWidget::Lugares() const {
    QVector<Lugar> v;
    const int w = AnchoCarta(), h = AltoCarta(), sx = EspaciadoX(), sy = EspaciadoY();
    const int topY = sy;
    auto columnas = [&](const QVector<Monton> &cols, int colY, bool siempreCara) {
        for (int i = 0; i < cols.size(); ++i) {
            const int x = sx + i * (w + sx);
            for (int j = 0; j < cols[i].Tamanio(); ++j) {
                const Carta &c = cols[i].cartas[j];
                v.append({20 + i, j, QRectF(x, colY + j * sy, w, h), siempreCara || c.bocaArriba, c});
            }
        }
    };
    auto fundaciones = [&](const QVector<Monton> &fs) {
        for (int i = 0; i < fs.size(); ++i) {
            const QRectF r = FundacionRect(i);
            for (int j = 0; j < fs[i].Tamanio(); ++j)
                v.append({10 + i, j, r, true, fs[i].cartas[j]});
        }
    };
    switch (tipoJuego) {
    case Juego::Klondike: {
        const auto &stock = klondike.Stock();
        for (int j = 0; j < stock.size(); ++j)
            v.append({0, j, QRectF(sx, topY, w, h), false, stock[j]});
        const auto &waste = klondike.Waste();
        const int n = waste.size();
        const int visibles = qMin(n, klondike.CartasPorRobo() == 3 ? 3 : 1);
        const int wasteX = sx + w + sx;
        for (int j = 0; j < n; ++j) {
            const int k = j - (n - visibles);
            v.append({1, j, QRectF(wasteX + qMax(0, k) * WasteFan(), topY, w, h), true, waste[j]});
        }
        fundaciones(klondike.Foundations());
        columnas(klondike.Columnas(), topY + h + sy * 2, false);
        break;
    }
    case Juego::Spider: {
        const auto &stock = spider.StockMonton().cartas;
        for (int j = 0; j < stock.size(); ++j) {
            const int g = qMin(j / 10, 4);
            v.append({0, j, QRectF(sx + g * 3, sx + g * 3, w, h), false, stock[j]});
        }
        fundaciones(spider.Foundations());
        columnas(spider.Columnas(), sx + h + sy * 2, false);
        break;
    }
    case Juego::FreeCell: {
        const auto &celdas = freecell.CeldasLibres();
        for (int i = 0; i < celdas.size(); ++i)
            if (!celdas[i].EsVacia())
                v.append({30 + i, 0, QRectF(sx + i * (w + sx), topY, w, h), true, celdas[i]});
        fundaciones(freecell.Foundations());
        columnas(freecell.Columnas(), topY + h + sy * 2, true);
        break;
    }
    }
    return v;
}

// Las cartas que se estaban arrastrando estan bajo el raton, no en su pila
void TableroWidget::AjustarArrastre(QVector<Lugar> &lugares) const {
    if (dragCartas.isEmpty()) return;
    const int w = AnchoCarta(), h = AltoCarta(), sy = EspaciadoY();
    int pila, desde;
    if (dragCol >= 0) { pila = 20 + dragCol; desde = dragIdx; }
    else if (dragCol == -1 && tipoJuego == Juego::Klondike) { pila = 1; desde = klondike.Waste().size() - 1; }
    else if (dragCol <= -4 && dragCol >= -7) { pila = 30 - (dragCol + 4); desde = 0; }
    else return;
    for (Lugar &l : lugares)
        if (l.pila == pila && l.idx >= desde)
            l.r = QRectF(dragMouseFinal.x() - w / 2, dragMouseFinal.y() + (l.idx - desde) * sy, w, h);
}

void TableroWidget::AnimarDesde(const QVector<Lugar> &antes) {
    const QVector<Lugar> despues = Lugares();
    const double t = Ahora();
    auto clave = [](const Carta &c) { return int(c.palo) * 16 + c.valor; };

    // Emparejar cada carta con su posicion anterior. En Spider hay cartas
    // repetidas: primero las que no se han movido y luego la mas cercana.
    QHash<int, QVector<int>> libres;
    for (int k = 0; k < antes.size(); ++k) libres[clave(antes[k].c)].append(k);
    QVector<int> pareja(despues.size(), -1);
    for (int n = 0; n < despues.size(); ++n) {
        auto &lista = libres[clave(despues[n].c)];
        for (int q = 0; q < lista.size(); ++q) {
            const Lugar &a = antes[lista[q]];
            if (a.pila == despues[n].pila && a.idx == despues[n].idx && a.r == despues[n].r) {
                pareja[n] = lista[q];
                lista.remove(q);
                break;
            }
        }
    }
    for (int n = 0; n < despues.size(); ++n) {
        if (pareja[n] >= 0) continue;
        auto &lista = libres[clave(despues[n].c)];
        if (lista.isEmpty()) continue;
        int mejor = 0;
        double dmin = 1e18;
        for (int q = 0; q < lista.size(); ++q) {
            const double d = QLineF(antes[lista[q]].r.center(), despues[n].r.center()).length();
            if (d < dmin) { dmin = d; mejor = q; }
        }
        pareja[n] = lista[mejor];
        lista.remove(mejor);
    }

    QVector<Vuelo> nuevos;
    QVector<int> origen;  // pila de la que sale cada vuelo
    for (int n = 0; n < despues.size(); ++n) {
        if (pareja[n] < 0) continue;
        const Lugar &a = antes[pareja[n]];
        const Lugar &d = despues[n];
        const double dist = QLineF(a.r.topLeft(), d.r.topLeft()).length();
        const bool mueve = dist > 0.5 || std::abs(a.r.width() - d.r.width()) > 0.5;
        if (!mueve && a.cara == d.cara) continue;
        Vuelo v{d.pila, d.idx, a.r, d.r, a.cara, d.cara, d.c, t, 0.0};
        // Una carta que solo se da la vuelta espera a que se vayan las de encima
        v.dur = mueve ? 0.16 + qMin(0.2, dist / 2200.0) : 0.22;
        if (!mueve) v.t0 += 0.1;
        nuevos.append(v);
        origen.append(a.pila);
    }

    // Escalonar: lo que va a las fundaciones sube de una en una, por valor;
    // lo que sale del mazo (robar, repartir en Spider) se reparte en orden.
    QVector<int> aFund, delMazo;
    for (int k = 0; k < nuevos.size(); ++k) {
        if (nuevos[k].pila >= 10 && nuevos[k].pila < 20 && !(origen[k] >= 10 && origen[k] < 20)) aFund.append(k);
        else if (origen[k] == 0 && nuevos[k].pila != 0) delMazo.append(k);
    }
    if (aFund.size() >= 2) {
        std::sort(aFund.begin(), aFund.end(), [&](int x, int y) {
            if (nuevos[x].c.valor != nuevos[y].c.valor) return nuevos[x].c.valor < nuevos[y].c.valor;
            return nuevos[x].pila < nuevos[y].pila;
        });
        const double base = (nuevos.size() > aFund.size()) ? 0.12 : 0.0;
        for (int n = 0; n < aFund.size(); ++n) nuevos[aFund[n]].t0 = t + base + n * 0.06;
    }
    if (delMazo.size() >= 2) {
        std::sort(delMazo.begin(), delMazo.end(), [&](int x, int y) {
            if (nuevos[x].idx != nuevos[y].idx) return nuevos[x].idx < nuevos[y].idx;
            return nuevos[x].pila < nuevos[y].pila;
        });
        for (int n = 0; n < delMazo.size(); ++n) nuevos[delMazo[n]].t0 = t + n * 0.05;
    }

    vuelos = nuevos;
    enVuelo.clear();
    for (const Vuelo &v : vuelos) enVuelo.insert(v.pila * 1000 + v.idx);
    if (!vuelos.isEmpty() && !vueloTimer.isActive()) vueloTimer.start();
}

void TableroWidget::TerminarVuelos() {
    vuelos.clear();
    enVuelo.clear();
    vueloTimer.stop();
}

void TableroWidget::TicVuelos() {
    const double t = Ahora();
    for (int k = vuelos.size() - 1; k >= 0; --k) {
        if (t >= vuelos[k].t0 + vuelos[k].dur) {
            enVuelo.remove(vuelos[k].pila * 1000 + vuelos[k].idx);
            vuelos.removeAt(k);
        }
    }
    if (vuelos.isEmpty()) {
        vueloTimer.stop();
        if (victoriaPendiente) IniciarCascada();
    }
    update();
}

void TableroWidget::DibujarCartaGiro(QPainter &p, const Carta &c, const QRectF &r, bool cara,
                                     double escalaX, float lift) {
    p.save();
    if (escalaX < 0.999) {
        p.translate(r.center());
        p.scale(qMax(0.02, escalaX), 1.0);
        p.translate(-r.center());
    }
    const QRect ri = r.toRect();
    if (cara) DibujarCarta(p, c, ri.x(), ri.y(), ri.width(), ri.height(), lift);
    else DibujarCartaBocaAbajo(p, ri.x(), ri.y(), ri.width(), ri.height(), lift);
    p.restore();
}

void TableroWidget::DibujarVuelos(QPainter &p) {
    if (vuelos.isEmpty()) return;
    const double t = Ahora();
    // Primero las que esperan su turno, despues las que vuelan (las que
    // salieron mas tarde, encima)
    QVector<int> orden(vuelos.size());
    for (int k = 0; k < orden.size(); ++k) orden[k] = k;
    std::stable_sort(orden.begin(), orden.end(), [&](int a, int b) {
        const bool ea = t < vuelos[a].t0, eb = t < vuelos[b].t0;
        if (ea != eb) return ea;
        if (vuelos[a].t0 != vuelos[b].t0) return vuelos[a].t0 < vuelos[b].t0;
        return vuelos[a].idx < vuelos[b].idx;
    });
    for (int k : orden) {
        const Vuelo &v = vuelos[k];
        const double u = (t - v.t0) / v.dur;
        if (u < 0) {
            DibujarCartaGiro(p, v.c, v.desde, v.caraDesde, 1.0, 0.0f);
            continue;
        }
        const double e = Efectos::salidaCubica(u);
        const QRectF r = Efectos::mezclar(v.desde, v.hasta, e);
        const bool mueve = v.desde.topLeft() != v.hasta.topLeft();
        const float lift = mueve ? float(std::sin(Efectos::limitar(u) * M_PI) * 0.7) : 0.0f;
        double escala = 1.0;
        bool cara = v.caraHasta;
        if (v.caraDesde != v.caraHasta) {
            escala = std::abs(1.0 - 2.0 * Efectos::limitar(u));
            cara = u < 0.5 ? v.caraDesde : v.caraHasta;
        }
        DibujarCartaGiro(p, v.c, r, cara, escala, lift);
    }
}

// ---------------------------------------------------------------- Victoria

void TableroWidget::MostrarVictoria(const QString &titulo, const QString &detalle, const QString &extra) {
    finTitulo = titulo;
    finDetalle = detalle;
    finExtra = extra;
    // Primero terminan de subir las ultimas cartas a las fundaciones
    if (!vuelos.isEmpty()) victoriaPendiente = true;
    else IniciarCascada();
}

void TableroWidget::IniciarCascada() {
    TerminarCascada();
    const qreal dpr = devicePixelRatioF();
    rastro = QImage(size() * dpr, QImage::Format_ARGB32_Premultiplied);
    rastro.setDevicePixelRatio(dpr);
    rastro.fill(Qt::transparent);
    for (int i = 0; i < NumFundaciones(); ++i) cascadaRestan.append(Fundacion(i).Tamanio());
    cascada = true;
    cascadaSiguiente = 0;
    tCascadaUltimo = Ahora();
    tCascadaLanz = tCascadaUltimo + 0.2;
    cascadaTimer.start();
    fin->mostrar(FinPartida::Victoria, finTitulo, finDetalle, finExtra, 2800);
}

void TableroWidget::TerminarCascada() {
    cascada = false;
    victoriaPendiente = false;
    cascadaTimer.stop();
    rebotes.clear();
    cascadaRestan.clear();
    rastro = QImage();
}

void TableroWidget::TicCascada() {
    const double t = Ahora();
    const double dt = qBound(0.0, t - tCascadaUltimo, 0.05);
    tCascadaUltimo = t;
    const int w = AnchoCarta(), h = AltoCarta();
    auto *rng = QRandomGenerator::global();

    // Sale una carta cada poco, de cada fundacion por turnos (de K hacia A)
    while (t >= tCascadaLanz) {
        const int n = cascadaRestan.size();
        int f = -1;
        for (int k = 0; k < n; ++k) {
            const int c = (cascadaSiguiente + k) % n;
            if (cascadaRestan[c] > 0) { f = c; break; }
        }
        if (f < 0) break;
        cascadaSiguiente = (f + 1) % n;
        const int idx = --cascadaRestan[f];
        Rebote r;
        r.c = Fundacion(f).cartas[idx];
        const QRect fr = FundacionRect(f);
        r.pos = QPointF(qMin(fr.left(), width() - w), fr.top());
        // Casi siempre hacia el lado con mas espacio
        double vx = 170 + rng->generateDouble() * 260;
        const bool haciaIzq = fr.center().x() > width() / 2;
        if (haciaIzq != (rng->bounded(5) == 0)) vx = -vx;
        r.vel = QPointF(vx, -rng->generateDouble() * 420);
        rebotes.append(r);
        tCascadaLanz += 0.085;
    }

    QPainter p(&rastro);
    p.setRenderHint(QPainter::Antialiasing);
    for (int k = rebotes.size() - 1; k >= 0; --k) {
        Rebote &r = rebotes[k];
        r.vel.ry() += 1700 * dt;
        r.pos += r.vel * dt;
        if (r.pos.y() + h > height()) {
            r.pos.setY(height() - h);
            r.vel.ry() = -std::abs(r.vel.y()) * 0.74;
        }
        if (r.pos.x() > width() || r.pos.x() + w < 0) {
            rebotes.removeAt(k);
            continue;
        }
        DibujarCarta(p, r.c, int(r.pos.x()), int(r.pos.y()), w, h);
    }
    p.end();

    bool quedan = false;
    for (int c : cascadaRestan) quedan = quedan || c > 0;
    if (!quedan && rebotes.isEmpty()) cascadaTimer.stop();
    update();
}
