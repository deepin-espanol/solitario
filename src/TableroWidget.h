#ifndef TABLEROWIDGET_H
#define TABLEROWIDGET_H

#include <QWidget>
#include <QPoint>
#include <QVector>
#include <QTimer>
#include <QElapsedTimer>
#include <QImage>
#include <QSet>
#include <QHash>
#include <QPixmap>
#include "Carta.h"
#include "Monton.h"
#include "JuegoKlondike.h"
#include "JuegoSpider.h"
#include "JuegoFreeCell.h"

class QSoundEffect;
class FinPartida;

struct ShuffleCard {
    int fromX, fromY;
    int toX, toY;
    float progress;
    Carta carta;
    int col;
    int idx;
};

class TableroWidget : public QWidget {
    Q_OBJECT
public:
    explicit TableroWidget(QWidget *parent = nullptr);

    void IniciarJuego(Juego tipo);
    bool IniciarJuegoFromJson(const QString &json);
    Juego TipoJuego() const { return tipoJuego; }
    Dificultad DificultadActual() const { return dificultad; }
    void SetDificultad(Dificultad d) { dificultad = d; }

    QString SerializarEstado() const;
    bool HayPartidaGuardada();
    bool HayPartida() const;

    int TiempoSegundos() const { return tiempoSegundos; }
    int Puntuacion() const { return puntuacion; }
    int Movimientos() const { return movimientos; }

    void SetFondoVerde(int variante);
    // Diseno del reverso: 0 rojo clasico, 1 azul real, 2 verde esmeralda,
    // 3 negro y oro, 4 deepin
    void SetReverso(int diseno);
    static constexpr int NUM_REVERSOS = 5;
    bool Ganada() const { return HaGanado(); }

    // Celebra la victoria (cascada de cartas) y despues muestra la tarjeta
    // de fin con los textos dados.
    void MostrarVictoria(const QString &titulo, const QString &detalle, const QString &extra);

signals:
    void Gano();
    void MovimientosChanged(int n);
    void TiempoChanged(int s);
    void PuntuacionChanged(int s);
    void PartidaGuardada();
    void NuevaPartidaPedida();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

public slots:
    void Deshacer();
    void Rehacer();
    void CancelarDrag();

private slots:
    void AnimarDrag();
    void TickTemporizador();
    void AnimarBarajado();
    void TicVuelos();
    void TicCascada();

private:
    void DibujarCarta(QPainter &p, const Carta &c, int x, int y, int w, int h, float lift = 0.0f);
    void DibujarCartaBocaAbajo(QPainter &p, int x, int y, int w, int h, float lift = 0.0f);
    QPixmap PixmapReverso(int w, int h) const;
    void DibujarSombra(QPainter &p, int x, int y, int w, int h, int blur, QColor c);
    void DibujarDropTarget(QPainter &p, int col);
    void DibujarFondo(QPainter &p);
    void DibujarKlondike(QPainter &p);
    void DibujarSpider(QPainter &p);
    void DibujarFreeCell(QPainter &p);
    void DibujarStockCount(QPainter &p, int count, int x, int y, int w, int h);

    int HitTest(int mx, int my, int &col, int &idx);
    void IniciarDrag(int mx, int my);
    bool HaGanado() const;
    bool TodasCartasBocaArriba();
    int ColumnaObjetivo(int mx, int my) const;
    bool ValidarDropEnColumna(int tgtCol);
    void AutoCompletar();
    void DespuesDeJugada();
    int WasteFan() const;
    int WasteTopOffset() const;
    void CalcularPuntuacion();
    void ReproducirSonido(const QString &tipo);

    // Animacion de vuelo: antes de cada jugada se toma una foto de donde esta
    // cada carta; despues, las que han cambiado de sitio (o de cara) vuelan
    // de la posicion vieja a la nueva. Sirve igual para doble clic,
    // autocompletar, robar, repartir en Spider, deshacer y rehacer.
    struct Lugar { int pila; int idx; QRectF r; bool cara; Carta c; };
    struct Vuelo { int pila, idx; QRectF desde, hasta; bool caraDesde, caraHasta; Carta c; double t0, dur; };
    QVector<Lugar> Lugares() const;
    void AjustarArrastre(QVector<Lugar> &lugares) const;
    void AnimarDesde(const QVector<Lugar> &antes);
    void TerminarVuelos();
    bool EnVuelo(int pila, int idx) const { return !vuelos.isEmpty() && enVuelo.contains(pila * 1000 + idx); }
    int TopVisible(const Monton &m, int pila, int limite) const;
    void DibujarVuelos(QPainter &p);
    void DibujarCartaGiro(QPainter &p, const Carta &c, const QRectF &r, bool cara, double escalaX, float lift);
    double Ahora() const { return reloj.elapsed() / 1000.0; }
    void IniciarCascada();
    void TerminarCascada();
    QRect FundacionRect(int i) const;
    int NumFundaciones() const;
    const Monton &Fundacion(int i) const;

    QRect ColumnaRect(int col) const;
    int AnchoCarta() const;
    int AltoCarta() const;
    int EspaciadoX() const;
    int EspaciadoY() const;
    int FundacionX(int i) const;

    Juego tipoJuego = Juego::Klondike;
    Dificultad dificultad = Dificultad::Medio;
    JuegoKlondike klondike;
    JuegoSpider spider;
    JuegoFreeCell freecell;

    // Drag state
    bool dragging = false;
    int dragCol = -1;
    int dragIdx = -1;
    QVector<Carta> dragCartas;
    QPoint dragOrigen;
    QPoint dragMouseActual;
    QPoint dragMouseFinal;
    float dragLift = 0.0f;
    QTimer animTimer;
    bool snapeando = false;
    QPoint snapOrigen;
    QPoint snapDestino;
    float snapProgreso = 0.0f;

    int dropColResaltado = -1;
    bool dropValido = false;
    int movimientos = 0;

    // Timer & score
    int tiempoSegundos = 0;
    int puntuacion = 0;
    QTimer timerReloj;

    // Shuffle animation
    bool barajando = false;
    QVector<ShuffleCard> shuffleCards;
    QTimer shuffleTimer;
    double tBarajadoUltimo = 0;

    // Vuelos de cartas
    QElapsedTimer reloj;
    QTimer vueloTimer;
    QVector<Vuelo> vuelos;
    QSet<int> enVuelo;

    // Celebracion de la victoria: las cartas saltan de las fundaciones y
    // rebotan dejando estela (se pinta sobre una imagen que no se borra)
    struct Rebote { Carta c; QPointF pos, vel; };
    bool cascada = false;
    bool victoriaPendiente = false;
    QImage rastro;
    QVector<Rebote> rebotes;
    QVector<int> cascadaRestan;
    int cascadaSiguiente = 0;
    double tCascadaLanz = 0;
    double tCascadaUltimo = 0;
    QTimer cascadaTimer;
    FinPartida *fin = nullptr;
    QString finTitulo, finDetalle, finExtra;

    // Background variant (0=classic, 1=dark, 2=light)
    int fondoVerde = 0;
    int reverso = 0;
    mutable QHash<quint64, QPixmap> cacheReverso;

    // Sound effects
    QSoundEffect *sndFlip = nullptr;
    QSoundEffect *sndMove = nullptr;
    QSoundEffect *sndWin = nullptr;
};

#endif
