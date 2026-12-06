/*
 * almacen_mensajes.h
 * ---------------------------------------------------------------------------
 * 6) PASO DE MENSAJES
 * Los trabajadores no comparten memoria con el inventario: envían un Mensaje
 * a un Buzón (cola protegida) y esperan la Respuesta. Un único hilo,
 * GestorInventario, es el dueño del stock y atiende los mensajes en orden.
 * Como solo un hilo modifica el stock, no hay condiciones de carrera.
 * ---------------------------------------------------------------------------
 */
#ifndef ALMACEN_MENSAJES_H
#define ALMACEN_MENSAJES_H

#include "almacen.h"

#include <QMutex>
#include <QSemaphore>
#include <QThread>
#include <QWaitCondition>

#include <deque>
#include <memory>
#include <vector>

struct Respuesta
{
    QSemaphore lista;      // el gestor hace release() cuando la respuesta está lista
    bool ok = false;
    int valor = 0;
};

struct Mensaje
{
    enum Tipo { Entrada, Salida, Transferencia, Consulta, Fijar, Terminar };
    Tipo tipo = Consulta;
    int zona = 0;
    int zonaDestino = 0;
    int prod = 0;
    int cant = 0;
    std::shared_ptr<Respuesta> respuesta;
};

// Buzón: cola productor-consumidor (mutex + variable de condición)
class Buzon
{
public:
    void enviar(Mensaje m);
    Mensaje recibir();                  // bloquea hasta que haya un mensaje
    long long maximoEnCola() const;

private:
    mutable QMutex m_mutex;
    QWaitCondition m_noVacio;
    std::deque<Mensaje> m_cola;
    long long m_maximo = 0;
};

class GestorInventario : public QThread
{
public:
    GestorInventario(Buzon &buzon, int celdas, int productos, int latenciaUs);

protected:
    void run() override;

private:
    Buzon &m_buzon;
    std::vector<int> m_stock;           // solo este hilo lo toca
    const int m_productos;
    const int m_latenciaUs;
};

class AlmacenMensajes : public Almacen
{
public:
    AlmacenMensajes(int productos, int latenciaUs);
    ~AlmacenMensajes() override;
    Mecanismo tipo() const override { return Mecanismo::PasoMensajes; }

    void fijarStock(int zona, int prod, int valor) override;
    int stock(int zona, int prod) const override;
    bool entrada(int zona, int prod, int cant) override;
    bool salida(int zona, int prod, int cant) override;
    bool transferencia(int zo, int zd, int prod, int cant) override;

    long long contencion() const override { return m_buzon.maximoEnCola(); }
    QString etiquetaContencion() const override { return QStringLiteral("Máx. mensajes en cola"); }

private:
    // Envía el mensaje y espera (bloqueado) la respuesta del gestor.
    std::shared_ptr<Respuesta> solicitar(Mensaje m) const;

    mutable Buzon m_buzon;
    GestorInventario m_gestor;
};

#endif // ALMACEN_MENSAJES_H
