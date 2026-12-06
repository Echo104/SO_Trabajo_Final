/*
 * almacen.h
 * ---------------------------------------------------------------------------
 * Clase base abstracta del inventario. Cada mecanismo de sincronización
 * (mutex, semáforo, monitor, spinlock, atómicos, paso de mensajes) es una
 * subclase que implementa las mismas operaciones: entrada, salida y
 * transferencia. Así se aplica polimorfismo (POO) y la interfaz gráfica
 * puede intercambiar el mecanismo sin cambiar nada más.
 *
 * El stock se organiza en "celdas": una por cada par (zona, producto).
 * ---------------------------------------------------------------------------
 */
#ifndef ALMACEN_H
#define ALMACEN_H

#include <QString>

enum class Mecanismo : int {
    SinSincronizacion = 0,
    Mutex,
    Semaforo,
    Monitor,
    Spinlock,
    Atomico,
    PasoMensajes
};
constexpr int NUM_MECANISMOS = 7;

class Almacen
{
public:
    static constexpr int ZONAS = 2;          // Zona A y Zona B

    Almacen(int productos, int latenciaUs);
    virtual ~Almacen() = default;
    Almacen(const Almacen &) = delete;
    Almacen &operator=(const Almacen &) = delete;

    virtual Mecanismo tipo() const = 0;

    // Fija el stock directamente (solo se usa cuando no hay hilos trabajando).
    virtual void fijarStock(int zona, int prod, int valor) = 0;
    // Consulta el stock de una celda.
    virtual int stock(int zona, int prod) const = 0;

    // Operaciones concurrentes que realizan los trabajadores.
    virtual bool entrada(int zona, int prod, int cant) = 0;
    virtual bool salida(int zona, int prod, int cant) = 0;
    virtual bool transferencia(int zonaOrigen, int zonaDestino, int prod, int cant) = 0;

    // Métrica de contención propia de cada mecanismo (esperas, vueltas, reintentos...).
    virtual long long contencion() const { return 0; }
    virtual QString etiquetaContencion() const { return QStringLiteral("Contención"); }

    QString nombre() const { return nombreMecanismo(tipo()); }
    int productos() const { return m_productos; }
    int total(int prod) const;

    // Fábrica y textos descriptivos
    static Almacen *crear(Mecanismo m, int productos, int latenciaUs, int esperaMonitorMs);
    static QString nombreMecanismo(Mecanismo m);
    static QString descripcionMecanismo(Mecanismo m);

protected:
    int indice(int zona, int prod) const { return zona * m_productos + prod; }
    int celdas() const { return ZONAS * m_productos; }
    bool transferenciaValida(int zo, int zd, int cant) const
    {
        return zo != zd && cant > 0 && zo >= 0 && zd >= 0 && zo < ZONAS && zd < ZONAS;
    }

    // Simula el tiempo que tarda una operación real (consulta a una BD, escaneo
    // de código de barras...). Es el hueco donde aparecen las condiciones de carrera.
    void simularLatencia() const;

    const int m_productos;
    const int m_latenciaUs;
};

#endif // ALMACEN_H
