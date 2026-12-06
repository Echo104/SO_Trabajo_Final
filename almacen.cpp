#include "almacen.h"
#include "almacenes.h"
#include "almacen_mensajes.h"

#include <QThread>

Almacen::Almacen(int productos, int latenciaUs)
    : m_productos(productos), m_latenciaUs(latenciaUs)
{
}

int Almacen::total(int prod) const
{
    int t = 0;
    for (int z = 0; z < ZONAS; ++z)
        t += stock(z, prod);
    return t;
}

void Almacen::simularLatencia() const
{
    if (m_latenciaUs > 0)
        QThread::usleep(static_cast<unsigned long>(m_latenciaUs));
    else
        QThread::yieldCurrentThread();   // aun sin latencia, cedemos la CPU
}

Almacen *Almacen::crear(Mecanismo m, int productos, int latenciaUs, int esperaMonitorMs)
{
    switch (m) {
    case Mecanismo::SinSincronizacion: return new AlmacenSinSync(productos, latenciaUs);
    case Mecanismo::Mutex:             return new AlmacenMutex(productos, latenciaUs);
    case Mecanismo::Semaforo:          return new AlmacenSemaforo(productos, latenciaUs);
    case Mecanismo::Monitor:           return new AlmacenMonitor(productos, latenciaUs, esperaMonitorMs);
    case Mecanismo::Spinlock:          return new AlmacenSpinlock(productos, latenciaUs);
    case Mecanismo::Atomico:           return new AlmacenAtomico(productos, latenciaUs);
    case Mecanismo::PasoMensajes:      return new AlmacenMensajes(productos, latenciaUs);
    }
    return nullptr;
}

QString Almacen::nombreMecanismo(Mecanismo m)
{
    switch (m) {
    case Mecanismo::SinSincronizacion: return QStringLiteral("Sin sincronización");
    case Mecanismo::Mutex:             return QStringLiteral("Mutex (exclusión mutua)");
    case Mecanismo::Semaforo:          return QStringLiteral("Semáforos");
    case Mecanismo::Monitor:           return QStringLiteral("Monitor");
    case Mecanismo::Spinlock:          return QStringLiteral("Spinlock (bloqueo activo)");
    case Mecanismo::Atomico:           return QStringLiteral("Operaciones atómicas");
    case Mecanismo::PasoMensajes:      return QStringLiteral("Paso de mensajes");
    }
    return QString();
}

QString Almacen::descripcionMecanismo(Mecanismo m)
{
    switch (m) {
    case Mecanismo::SinSincronizacion:
        return QStringLiteral(
            "Cada operación lee el stock, espera (latencia) y escribe el nuevo valor "
            "sin ninguna protección. Dos trabajadores pueden leer el mismo valor y una "
            "de las escrituras se pierde: condición de carrera, descuadre de stock y "
            "sobreventa del último producto.");
    case Mecanismo::Mutex:
        return QStringLiteral(
            "Un QMutex por celda (zona × producto) protege la sección crítica "
            "lectura → modificación → escritura. Las transferencias bloquean dos mutex "
            "siempre en el mismo orden (índice menor primero) para evitar el interbloqueo.");
    case Mecanismo::Semaforo:
        return QStringLiteral(
            "Semáforos binarios QSemaphore(1) por celda para la exclusión mutua, y un "
            "semáforo contador QSemaphore(3) que modela los 3 muelles de carga: como "
            "máximo 3 trabajadores operan a la vez; el resto espera turno.");
    case Mecanismo::Monitor:
        return QStringLiteral(
            "Todo el almacén es un monitor: un único QMutex (solo un hilo dentro) y una "
            "variable de condición QWaitCondition. Si una salida no tiene stock, espera "
            "(con tiempo límite) a que una entrada lo reponga y la despierte.");
    case Mecanismo::Spinlock:
        return QStringLiteral(
            "Bloqueo activo con std::atomic_flag::test_and_set(). El hilo que no obtiene "
            "el candado da vueltas en un bucle consumiendo CPU hasta que se libera. Se "
            "cuentan las vueltas para ver el coste de la espera activa.");
    case Mecanismo::Atomico:
        return QStringLiteral(
            "Sin candados: las entradas usan fetch_add() y las salidas un bucle "
            "compare-and-swap (CAS). Si otro hilo modificó el stock entre la lectura y la "
            "escritura, el CAS falla y la operación se reintenta con el valor nuevo.");
    case Mecanismo::PasoMensajes:
        return QStringLiteral(
            "Los trabajadores nunca tocan el stock: envían mensajes (ENTRADA, SALIDA, "
            "TRANSFERENCIA) a un buzón. Un hilo gestor, único dueño del inventario, los "
            "procesa uno a uno y responde a cada trabajador.");
    }
    return QString();
}
