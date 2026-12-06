# Sistema de inventario concurrente para un almacén

**Implementación de mecanismos de sincronización de procesos en C++ con Qt**

---

## 1. INTRODUCCIÓN

En un almacén real, varios trabajadores registran al mismo tiempo entradas de mercadería, despachos (salidas) y traslados entre zonas. Si el sistema que lleva el inventario permite que dos operaciones modifiquen el mismo dato a la vez sin ningún control, el stock termina con **inconsistencias**:
- unidades que "desaparecen" o "aparecen" sin explicación;
- y, en el peor caso, la **venta de un producto que ya no existe** (sobreventa).

Este fenómeno se conoce en sistemas operativos como **condición de carrera** (*race condition*). Se produce cuando el resultado de una operación depende del orden impredecible en que el planificador del sistema operativo ejecuta los hilos.

El presente trabajo implementa un **sistema de inventario concurrente** en C++ orientado a objetos, con interfaz gráfica en Qt, que:

1. **Reproduce el problema**: muestra cómo se descuadra el stock cuando no hay sincronización.
2. **Lo resuelve con seis mecanismos de sincronización** vistos en el curso:
   - Mútex (exclusión mutua)
   - Semáforos
   - Monitores
   - Spinlocks (bloqueos activos)
   - Operaciones atómicas
   - Paso de mensajes
3. **Incorpora como innovación** la simulación de la *venta simultánea del último producto disponible*: muchos clientes intentan comprar a la vez la única unidad en stock.
4. **Compara** los mecanismos en corrección, tiempo de ejecución y contención.

El problema del inventario representa directamente varios de los casos planteados en el curso:

| Problema del curso | Cómo aparece en el inventario |
|---|---|
| Base de datos: actualizaciones simultáneas | Cada celda de stock es un registro que varios hilos leen y escriben a la vez |
| Cuentas bancarias: retiros simultáneos | Vender la última unidad equivale a dos retiros sobre un saldo que solo alcanza para uno |
| Redes: solicitudes simultáneas | En el paso de mensajes, un hilo gestor atiende las peticiones desde una cola, como un servidor |
| Impresoras: varios usuarios | Los "muelles de carga" son un recurso limitado (3 a la vez), controlado con un semáforo contador |
| Videojuegos / hospitales: datos compartidos | La tabla de stock es un estado compartido que se consulta en vivo mientras otros lo modifican |

---

## 2. EXPLICACIÓN DEL CÓDIGO

### 2.1 Arquitectura general

El programa está dividido en capas, de modo que la lógica de concurrencia es independiente de la interfaz gráfica:

```
┌──────────────────────────────────────────────────────────────┐
│  INTERFAZ (hilo principal de Qt)                             │
│  MainWindow  ── QTimer (100 ms) ── lee Bitácora y stock      │
└───────────────┬──────────────────────────────────────────────┘
                │ start() / finished()
┌───────────────▼──────────────────────────────────────────────┐
│  HiloSimulacion (QThread)                                    │
│  crea el Almacén y lanza la simulación elegida               │
└───────────────┬──────────────────────────────────────────────┘
                │
┌───────────────▼──────────────────────────────────────────────┐
│  Simulador                                                   │
│  crea N hilos Trabajador / Comprador, los libera a la vez    │
│  y verifica la consistencia al final                         │
└───────────────┬──────────────────────────────────────────────┘
                │ entrada() / salida() / transferencia()
┌───────────────▼──────────────────────────────────────────────┐
│  Almacen (clase abstracta)  ◄── polimorfismo                 │
│   ├─ AlmacenSinSync     ├─ AlmacenMonitor   ├─ AlmacenAtomico│
│   ├─ AlmacenMutex       ├─ AlmacenSpinlock  └─ AlmacenMensajes│
│   └─ AlmacenSemaforo                                         │
└──────────────────────────────────────────────────────────────┘
```

| Archivo | Responsabilidad |
|---|---|
| `almacen.h/.cpp` | Clase base abstracta `Almacen`, fábrica `Almacen::crear()` y descripciones de cada mecanismo |
| `almacenes.h/.cpp` | Implementaciones: sin sincronización, mutex, semáforos, monitor, spinlock y atómicos |
| `almacen_mensajes.h/.cpp` | Paso de mensajes: `Buzon`, `GestorInventario` y `AlmacenMensajes` |
| `spinlock.h` | Clase `SpinLock` basada en `std::atomic_flag` |
| `trabajador.h/.cpp` | Hilos `Trabajador` (operaciones de inventario) y `Comprador` (último producto) |
| `simulador.h/.cpp` | Las dos simulaciones y la verificación de resultados |
| `hilosimulacion.h/.cpp` | Ejecuta las simulaciones fuera del hilo de la interfaz |
| `bitacora.h` | Registro de eventos compartido entre hilos |
| `mainwindow.h/.cpp`, `main.cpp` | Interfaz gráfica |

### 2.2 Modelo de datos

El almacén tiene **2 zonas** (A y B) y **5 productos**: Laptop, Monitor, Teclado, Impresora y Consola (edición limitada). Cada par *(zona, producto)* es una **celda** de stock, lo que da 10 celdas en total. El índice de una celda se calcula como:

```cpp
int indice(int zona, int prod) const { return zona * m_productos + prod; }
```

### 2.3 Programación orientada a objetos

La clase `Almacen` define la **interfaz común** con métodos virtuales puros:

```cpp
class Almacen {
public:
    virtual bool entrada(int zona, int prod, int cant) = 0;
    virtual bool salida(int zona, int prod, int cant) = 0;
    virtual bool transferencia(int zonaOrigen, int zonaDestino, int prod, int cant) = 0;
    virtual int  stock(int zona, int prod) const = 0;
    virtual long long contencion() const { return 0; }
    static Almacen *crear(Mecanismo m, int productos, int latenciaUs, int esperaMonitorMs);
    ...
};
```

El diseño aplica estos principios de POO:
- **Abstracción:** los trabajadores solo conocen `Almacen*`; no saben qué mecanismo hay detrás.
- **Herencia y polimorfismo:** cada mecanismo es una subclase que redefine las tres operaciones.
- **Encapsulamiento:** el stock y los candados son privados; nadie puede modificar el stock sin pasar por la sincronización.
- **Patrón fábrica:** `Almacen::crear()` construye el objeto correcto según la opción elegida en la interfaz.
- **RAII:** `QMutexLocker` libera el candado automáticamente al salir del bloque.

### 2.4 La latencia simulada: dónde nace la condición de carrera

Toda operación sigue el patrón **leer → procesar → escribir**. Entre la lectura y la escritura se llama a `simularLatencia()`, que imita el tiempo de una consulta a base de datos o del escaneo de un producto:

```cpp
void Almacen::simularLatencia() const {
    if (m_latenciaUs > 0) QThread::usleep(m_latenciaUs);
    else                  QThread::yieldCurrentThread();
}
```

Ese intervalo es la **sección crítica**. Si dos hilos entran en ella a la vez sobre la misma celda, se pierde una actualización.

### 2.5 Mecanismo 0: sin sincronización (el problema)

```cpp
bool AlmacenSinSync::salida(int zona, int prod, int cant) {
    auto &celda = m_stock[indice(zona, prod)];
    const int actual = celda.load(std::memory_order_relaxed);   // 1. leer
    if (actual < cant) return false;
    simularLatencia();                                          // 2. procesar
    celda.store(actual - cant, std::memory_order_relaxed);      // 3. escribir
    return true;
}
```

Si quedan 1 unidad y 5 clientes, los 5 pueden leer `actual = 1` antes de que ninguno escriba. Los 5 pasan la verificación, los 5 escriben `0` y los 5 reciben "compra confirmada". Resultado: **5 ventas de 1 unidad**.

Se usan `std::atomic` con lecturas y escrituras separadas solo para que el programa sea válido en C++. La secuencia completa *no* es atómica, así que el error ocurre igual que con un `int` normal.

### 2.6 Mecanismo 1: Mútex (exclusión mutua)

Cada celda tiene su propio `QMutex`. Solo un hilo a la vez puede ejecutar la sección crítica de una celda:

```cpp
bool AlmacenMutex::salida(int zona, int prod, int cant) {
    const int i = indice(zona, prod);
    bloquear(m_mutex[i]);               // ---- inicio sección crítica ----
    const int actual = m_stock[i];
    bool ok = false;
    if (actual >= cant) { simularLatencia(); m_stock[i] = actual - cant; ok = true; }
    m_mutex[i].unlock();                // ---- fin sección crítica ----
    return ok;
}
```

- **Granularidad fina:** como hay un mutex por celda y no uno global, dos trabajadores que operan sobre productos distintos no se estorban.
- **Prevención de interbloqueo:** una transferencia necesita dos candados (zona origen y zona destino). Si el hilo 1 bloquea A y espera B mientras el hilo 2 bloquea B y espera A, ocurre un *deadlock*. Para evitarlo se impone un **orden global de adquisición**: siempre se bloquea primero el índice menor. Así se rompe la condición de *espera circular* de Coffman.

```cpp
QMutex &primero = m_mutex[std::min(io, id)];
QMutex &segundo = m_mutex[std::max(io, id)];
```

- **Métrica:** se intenta `tryLock()` y, si falla, se cuenta como "bloqueo con espera" antes de llamar a `lock()`.

### 2.7 Mecanismo 2: Semáforos

Se usan los dos tipos de semáforo de Dijkstra:
- **Semáforos binarios** `QSemaphore(1)`, uno por celda, para la exclusión mutua. La operación `P()` (wait) entra y `V()` (signal) sale.
- **Un semáforo contador** `QSemaphore(3)`, que modela los **3 muelles de carga** del almacén. Como máximo 3 trabajadores operan simultáneamente; el cuarto queda bloqueado hasta que uno libere su muelle. Es el mismo patrón que controla el acceso a un conjunto limitado de recursos, como impresoras o conexiones.

```cpp
P(m_muelles);        // ocupar un muelle (máx. 3)
P(m_celda[i]);       // exclusión mutua sobre la celda
... sección crítica ...
V(m_celda[i]);
V(m_muelles);
```

### 2.8 Mecanismo 3: Monitor

Todo el almacén funciona como un **monitor** (Hoare/Brinch Hansen):
- un único `QMutex` garantiza que solo un hilo está "dentro" del monitor;
- una **variable de condición** `QWaitCondition m_hayStock` permite esperar a que se cumpla una condición.

Si una salida no encuentra stock suficiente, en lugar de fallar de inmediato **espera** (con un tiempo límite configurable) a que una entrada reponga mercadería y la despierte:

```cpp
bool AlmacenMonitor::esperarStock(int i, int cant) {
    QDeadlineTimer plazo(m_esperaMs);
    while (m_stock[i] < cant) {                       // siempre en un while
        if (!m_hayStock.wait(&m_monitor, plazo))      // libera el candado y duerme
            return m_stock[i] >= cant;                // venció el plazo
    }
    return true;
}
// En entrada(): m_stock[i] += cant; m_hayStock.wakeAll();
```

`wait()` libera el candado mientras el hilo duerme y lo recupera al despertar. La condición se revisa en un `while`, no en un `if`, para protegerse de despertares espurios y de que otro hilo haya consumido el stock primero.

### 2.9 Mecanismo 4: Spinlock (bloqueo activo)

Se implementa desde cero con la instrucción atómica de hardware *test-and-set*:

```cpp
long long SpinLock::lock() noexcept {
    long long vueltas = 0;
    while (m_bandera.test_and_set(std::memory_order_acquire)) {
        ++vueltas;
        if ((vueltas & 0x3F) == 0) std::this_thread::yield();
    }
    return vueltas;
}
void SpinLock::unlock() noexcept { m_bandera.clear(std::memory_order_release); }
```

El hilo que no obtiene el candado **no se duerme**: sigue preguntando en un bucle y consume CPU. El programa cuenta las **vueltas de espera activa** para mostrar ese coste. Para no bloquear equipos con pocos núcleos, cede la CPU cada 64 vueltas.

### 2.10 Mecanismo 5: Operaciones atómicas (lock-free)

No se usa ningún candado:
- **Entradas:** `fetch_add()`, una sola instrucción atómica indivisible.
- **Salidas y transferencias:** un bucle **compare-and-swap (CAS)**.

```cpp
int actual = celda.load();
for (;;) {
    if (actual < cant) return false;
    simularLatencia();
    if (celda.compare_exchange_weak(actual, actual - cant))
        return true;                 // nadie cambió la celda: escritura confirmada
    ++m_reintentos;                  // alguien la cambió: "actual" trae el valor nuevo
}
```

El CAS escribe solo si la celda **todavía vale lo que se leyó**. Si otro hilo vendió la unidad entre la lectura y la escritura, el CAS falla, se relee el valor (ahora 0) y la venta se rechaza correctamente. Se cuentan los **reintentos CAS** como métrica de contención.

### 2.11 Mecanismo 6: Paso de mensajes

Los trabajadores **no comparten memoria** con el inventario. El flujo es:
1. El trabajador crea un `Mensaje` (ENTRADA, SALIDA, TRANSFERENCIA o CONSULTA) y lo deposita en un `Buzon`.
2. El buzón es una cola productor–consumidor protegida con mutex y variable de condición.
3. Un único hilo, `GestorInventario`, es el **dueño exclusivo** del stock: saca los mensajes uno por uno, los procesa y responde.
4. Cada trabajador espera su `Respuesta` bloqueado en un semáforo (recepción bloqueante).

```
Trabajador 1 ─┐  enviar()             recibir()
Trabajador 2 ─┼──────────► [ Buzón: cola FIFO ] ──────────► GestorInventario
Trabajador N ─┘                                              (único que toca el stock)
      ▲                                                          │
      └────────────── respuesta (QSemaphore.release) ────────────┘
```

Como un solo hilo modifica el stock, las condiciones de carrera son imposibles por diseño. Es el modelo de los servidores de red, de los microkernels y del modelo de actores.

### 2.12 Los hilos: Trabajador y Comprador

Ambos heredan de `QThread`. Para maximizar la concurrencia, todos esperan en una **"puerta"**, un `QSemaphore` iniciado en 0. Cuando todos están creados, el simulador hace `puerta.release(N)` y arrancan exactamente a la vez.

- **Trabajador:** realiza operaciones aleatorias (40 % entradas, 40 % salidas, 20 % transferencias, de 1 a 5 unidades). Guarda el **cambio neto** que logró en cada producto.
- **Comprador:** intenta comprar una sola unidad. Si lo logra, incrementa un contador atómico `std::atomic<int> vendidos`.

### 2.13 Verificación de consistencia

Al terminar la simulación de inventario se calcula, para cada producto:

```
esperado = stock inicial total + Σ (entradas exitosas − salidas exitosas)
```

Las transferencias no cambian el total, porque solo mueven unidades entre zonas. Si `stock real ≠ esperado`, se perdieron actualizaciones y el programa lo marca como **descuadre**.

En la simulación del último producto, cada ronda debe vender **exactamente 1 unidad**. Si se vende más de una, se cuenta como **ronda con sobreventa**.

### 2.14 Interfaz gráfica y comunicación entre hilos

- `HiloSimulacion` (un `QThread`) ejecuta todo el trabajo pesado, así la ventana nunca se congela.
- La `Bitacora` es un búfer compartido protegido por `QMutex`: los hilos escriben en ella (productores) y la interfaz la vacía cada 100 ms con un `QTimer` (consumidor).
- Durante la simulación, la interfaz pide una *instantánea* del stock para mostrarlo cambiando en vivo.
- La señal `finished()` del hilo, entregada por Qt como conexión en cola (*queued connection*), avisa a la ventana para que muestre los resultados.

La ventana ofrece tres modos: **Simular inventario**, **Venta del último producto** y **Comparar todos los mecanismos**. Este último genera una tabla con tiempo, consistencia, sobreventas y contención de cada mecanismo.

### 2.15 Resultados obtenidos

Prueba con 8 trabajadores × 300 operaciones, 12 clientes × 60 rondas y latencia de 20 µs:

| Mecanismo | Stock | Último producto (vendidas / disponibles) | Contención |
|---|---|---|---|
| Sin sincronización | **Descuadre de 119 unidades** | **715 / 60** (sobreventa en todas las rondas) | – |
| Mútex | Consistente | 60 / 60 | 1 141 bloqueos con espera |
| Semáforos | Consistente | 60 / 60 | 2 048 esperas en P |
| Monitor | Consistente | 60 / 60 | 247 esperas en condición |
| Spinlock | Consistente | 60 / 60 | ≈ 2,4 millones de vueltas |
| Operaciones atómicas | Consistente | 60 / 60 | 1 133 reintentos CAS |
| Paso de mensajes | Consistente | 60 / 60 | máx. 8 mensajes en cola |

*(Los valores exactos varían según el equipo y la ejecución.)*

---

## 3. IMPORTANCIA DE LOS TEMAS DE SISTEMAS OPERATIVOS APLICADOS

### 3.1 Procesos, hilos y planificación
El sistema operativo reparte la CPU entre los hilos mediante el **planificador**, y puede interrumpir un hilo en cualquier instrucción (*preemption*). Por eso el orden de ejecución es impredecible y aparecen las condiciones de carrera. El programa lo hace visible: la misma simulación sin sincronización da un resultado distinto en cada ejecución.

### 3.2 Sección crítica y sus requisitos
Toda solución correcta debe garantizar estas tres condiciones:
- **Exclusión mutua:** solo un hilo a la vez en la sección crítica.
- **Progreso:** si la sección crítica está libre, algún hilo que quiera entrar puede hacerlo.
- **Espera limitada:** ningún hilo espera indefinidamente.

Los seis mecanismos cumplen la exclusión mutua; el monitor además acota la espera con un tiempo límite.

### 3.3 Mútex
Es el mecanismo base de casi todo software concurrente: bases de datos, núcleos de sistemas operativos, servidores web. El trabajo muestra además la importancia de la **granularidad**: un candado por celda permite más paralelismo que uno global.

### 3.4 Semáforos
Generalizan el mútex: además de exclusión mutua, permiten **contar recursos**. Así gestiona el sistema operativo los conjuntos limitados de recursos, como impresoras, buffers o conexiones. También son la base para resolver problemas clásicos como productor–consumidor y lectores–escritores.

### 3.5 Monitores
Ofrecen sincronización de **alto nivel y menos propensa a errores**: el candado y las condiciones están encapsulados en el propio objeto. Las variables de condición permiten **esperar un evento** ("hay stock") sin consumir CPU. Lenguajes como Java (`synchronized`, `wait/notify`) y C# (`lock`, `Monitor`) los incorporan directamente.

### 3.6 Spinlocks
Son el mecanismo que usan los **núcleos de los sistemas operativos** (por ejemplo, Linux) para secciones críticas muy cortas y en contextos donde un hilo no puede dormir, como los manejadores de interrupciones. El trabajo muestra su gran desventaja: con secciones largas o mucha contención, desperdician millones de ciclos de CPU en espera activa.

### 3.7 Operaciones atómicas
Son el **soporte de hardware** (instrucciones como `LOCK XADD`, `CMPXCHG` o `LL/SC`) sobre el que se construyen todos los demás mecanismos. Permiten estructuras **lock-free**: sin interbloqueos ni inversión de prioridad, y muy eficientes con baja contención. Se usan en contadores, colas concurrentes y conteo de referencias.

### 3.8 Paso de mensajes
Elimina la memoria compartida. Es el modelo de la **comunicación entre procesos** (IPC: *pipes*, colas de mensajes, *sockets*), de los **sistemas distribuidos** y de los **microkernels**. Su ventaja es la simplicidad y la ausencia de condiciones de carrera; su coste es que serializa las operaciones en el hilo gestor.

### 3.9 Interbloqueo (deadlock)
Las transferencias necesitan dos recursos a la vez, el escenario típico de interbloqueo. Aplicar un **orden total en la adquisición de recursos** rompe la condición de *espera circular*, una de las cuatro condiciones de Coffman. Es una técnica de **prevención** que usan bases de datos y sistemas operativos reales.

### 3.10 Aplicación práctica
Estos conceptos no son solo teóricos. Las mismas fallas aparecen en:
- tiendas en línea que venden más entradas o productos de los que existen;
- bancos que permiten retiros dobles;
- historias clínicas sobrescritas;
- servidores que corrompen datos con solicitudes simultáneas.

Elegir el mecanismo adecuado es parte del diseño de cualquier sistema multiusuario.

---

## 4. CONCLUSIÓN

El trabajo demuestra de forma experimental que **la concurrencia sin control produce resultados incorrectos**. Sin sincronización, el inventario perdió o inventó unidades y el último producto se vendió hasta 715 veces en lugar de 60. Además, el error no es determinista: cambia en cada ejecución, lo que lo hace especialmente peligroso y difícil de detectar en sistemas reales.

Los seis mecanismos implementados (mútex, semáforos, monitores, spinlocks, operaciones atómicas y paso de mensajes) **eliminan por completo las inconsistencias**: el stock siempre cuadró y nunca hubo sobreventa. Sin embargo, no son equivalentes en costo ni en uso:

| Mecanismo | Cuándo conviene usarlo |
|---|---|
| **Operaciones atómicas** | Las más rápidas para operaciones simples sobre un solo valor; difíciles de extender a operaciones complejas |
| **Mútex** | Excelente equilibrio entre simplicidad y rendimiento, sobre todo con granularidad fina |
| **Spinlock** | Rápido con secciones críticas muy cortas, pero desperdicia CPU en espera activa |
| **Semáforos** | Ideales cuando además hay que limitar cuántos hilos usan un recurso |
| **Monitor** | El más seguro y expresivo (permite esperar condiciones), pero un candado global reduce el paralelismo |
| **Paso de mensajes** | Elimina la memoria compartida y escala a sistemas distribuidos, con el coste de serializar las peticiones |

La simulación del **último producto disponible** resume el problema central de la sincronización: verificar ("¿hay stock?") y actuar ("descontar") deben ser **una sola operación indivisible**. Cada mecanismo logra esa indivisibilidad de forma distinta: bloqueando a los demás, esperando turno, reintentando con hardware atómico o delegando en un único dueño del dato.

Finalmente, el diseño orientado a objetos permitió encapsular cada mecanismo detrás de una misma interfaz (`Almacen`), de modo que el resto del programa no depende de cómo se sincroniza. Esto facilita compararlos de manera justa y muestra cómo los conceptos de sistemas operativos se integran en el diseño de software real.
