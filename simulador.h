/*
 * simulador.h
 * ---------------------------------------------------------------------------
 * Lógica de las simulaciones (independiente de la interfaz gráfica):
 *  1. Inventario: N trabajadores hacen operaciones aleatorias y al final se
 *     verifica que el stock real coincida con el esperado.
 *  2. Último producto: muchos clientes intentan comprar a la vez la única
 *     unidad disponible; se cuentan las sobreventas.
 * ---------------------------------------------------------------------------
 */
#ifndef SIMULADOR_H
#define SIMULADOR_H

#include "almacen.h"

#include <QString>
#include <QStringList>
#include <QVector>

class Bitacora;

struct ConfigSimulacion
{
    Mecanismo mecanismo = Mecanismo::Mutex;
    int trabajadores = 8;
    int operaciones = 300;          // por trabajador
    int stockInicial = 30;          // por zona y producto
    int latenciaUs = 20;            // latencia simulada dentro de cada operación
    int compradores = 12;           // simulación del último producto
    int rondas = 100;
    int esperaMonitorMs = 5;
    bool registrarOperaciones = true;
};

struct ResultadoInventario
{
    Mecanismo mecanismo = Mecanismo::Mutex;
    qint64 ms = 0;
    int exitosas = 0;
    int rechazadas = 0;
    QVector<int> zonaA, zonaB, real, esperado;     // por producto
    bool consistente = true;
    int descuadre = 0;              // suma de |real - esperado|
    int negativos = 0;              // celdas con stock negativo
    long long contencion = 0;
    QString etiquetaContencion;
    bool valido = false;
};

struct ResultadoUltimo
{
    Mecanismo mecanismo = Mecanismo::Mutex;
    qint64 ms = 0;
    int rondas = 0;
    int compradores = 0;
    int rondasConSobreventa = 0;
    int unidadesVendidas = 0;       // lo correcto es == rondas (1 por ronda)
    int maxVendidasEnUnaRonda = 0;
    long long contencion = 0;
    QString etiquetaContencion;
    bool valido = false;
};

class Simulador
{
public:
    static ResultadoInventario ejecutarInventario(const ConfigSimulacion &cfg, Almacen &almacen,
                                                  Bitacora *bitacora);
    static ResultadoUltimo ejecutarUltimoProducto(const ConfigSimulacion &cfg, Almacen &almacen,
                                                  Bitacora *bitacora);

    static QStringList nombresProductos();
    static int numProductos() { return nombresProductos().size(); }
    static QString nombreZona(int zona);
};

#endif // SIMULADOR_H
