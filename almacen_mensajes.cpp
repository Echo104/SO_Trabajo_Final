#include "almacen_mensajes.h"

#include <QMutexLocker>
#include <algorithm>
#include <utility>

// ------------------------------- Buzón -------------------------------------
void Buzon::enviar(Mensaje m)
{
    QMutexLocker candado(&m_mutex);
    m_cola.push_back(std::move(m));
    m_maximo = std::max<long long>(m_maximo, static_cast<long long>(m_cola.size()));
    m_noVacio.wakeOne();
}

Mensaje Buzon::recibir()
{
    QMutexLocker candado(&m_mutex);
    while (m_cola.empty())
        m_noVacio.wait(&m_mutex);
    Mensaje m = std::move(m_cola.front());
    m_cola.pop_front();
    return m;
}

long long Buzon::maximoEnCola() const
{
    QMutexLocker candado(&m_mutex);
    return m_maximo;
}

// --------------------------- Gestor (servidor) -----------------------------
GestorInventario::GestorInventario(Buzon &buzon, int celdas, int productos, int latenciaUs)
    : m_buzon(buzon), m_stock(celdas, 0), m_productos(productos), m_latenciaUs(latenciaUs)
{
}

void GestorInventario::run()
{
    for (;;) {
        Mensaje m = m_buzon.recibir();
        if (m.tipo == Mensaje::Terminar) {
            if (m.respuesta)
                m.respuesta->lista.release();
            return;
        }

        const int i = m.zona * m_productos + m.prod;
        bool ok = false;
        int valor = 0;

        switch (m.tipo) {
        case Mensaje::Entrada:
            if (m_latenciaUs > 0) QThread::usleep(m_latenciaUs);
            m_stock[i] += m.cant;
            ok = true;
            break;
        case Mensaje::Salida:
            if (m_stock[i] >= m.cant) {
                if (m_latenciaUs > 0) QThread::usleep(m_latenciaUs);
                m_stock[i] -= m.cant;
                ok = true;
            }
            break;
        case Mensaje::Transferencia: {
            const int d = m.zonaDestino * m_productos + m.prod;
            if (m.zona != m.zonaDestino && m.cant > 0 && m_stock[i] >= m.cant) {
                if (m_latenciaUs > 0) QThread::usleep(m_latenciaUs);
                m_stock[i] -= m.cant;
                m_stock[d] += m.cant;
                ok = true;
            }
            break;
        }
        case Mensaje::Consulta:
            valor = m_stock[i];
            ok = true;
            break;
        case Mensaje::Fijar:
            m_stock[i] = m.cant;
            ok = true;
            break;
        case Mensaje::Terminar:
            break;
        }

        if (m.respuesta) {
            m.respuesta->ok = ok;
            m.respuesta->valor = valor;
            m.respuesta->lista.release();   // despierta al trabajador que espera
        }
    }
}

// ------------------------- Almacén (cliente) -------------------------------
AlmacenMensajes::AlmacenMensajes(int productos, int latenciaUs)
    : Almacen(productos, latenciaUs),
    m_gestor(m_buzon, ZONAS * productos, productos, latenciaUs)
{
    m_gestor.start();
}

AlmacenMensajes::~AlmacenMensajes()
{
    Mensaje fin;
    fin.tipo = Mensaje::Terminar;
    m_buzon.enviar(std::move(fin));
    m_gestor.wait();
}

std::shared_ptr<Respuesta> AlmacenMensajes::solicitar(Mensaje m) const
{
    auto r = std::make_shared<Respuesta>();
    m.respuesta = r;
    m_buzon.enviar(std::move(m));
    r->lista.acquire();                 // recepción bloqueante
    return r;
}

void AlmacenMensajes::fijarStock(int zona, int prod, int valor)
{
    Mensaje m;
    m.tipo = Mensaje::Fijar;
    m.zona = zona;
    m.prod = prod;
    m.cant = valor;
    solicitar(std::move(m));
}

int AlmacenMensajes::stock(int zona, int prod) const
{
    Mensaje m;
    m.tipo = Mensaje::Consulta;
    m.zona = zona;
    m.prod = prod;
    return solicitar(std::move(m))->valor;
}

bool AlmacenMensajes::entrada(int zona, int prod, int cant)
{
    Mensaje m;
    m.tipo = Mensaje::Entrada;
    m.zona = zona;
    m.prod = prod;
    m.cant = cant;
    return solicitar(std::move(m))->ok;
}

bool AlmacenMensajes::salida(int zona, int prod, int cant)
{
    Mensaje m;
    m.tipo = Mensaje::Salida;
    m.zona = zona;
    m.prod = prod;
    m.cant = cant;
    return solicitar(std::move(m))->ok;
}

bool AlmacenMensajes::transferencia(int zo, int zd, int prod, int cant)
{
    if (!transferenciaValida(zo, zd, cant))
        return false;
    Mensaje m;
    m.tipo = Mensaje::Transferencia;
    m.zona = zo;
    m.zonaDestino = zd;
    m.prod = prod;
    m.cant = cant;
    return solicitar(std::move(m))->ok;
}
