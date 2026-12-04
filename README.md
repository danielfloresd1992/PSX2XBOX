<div align="center">

<img src="psx2xbox/assets/logo_256.png" alt="Logo de PSX2XBOX" width="180">

# PSX2XBOX

### Recompilador estático de PlayStation 1 → Xbox original

Traduce el código MIPS de tus juegos de PS1 a **C nativo**, lo compila para el **Pentium III del Xbox clásico**
y te entrega un `default.xbe` (o una ISO) listo para copiar a la consola.

<br>

![Versión](https://img.shields.io/badge/versi%C3%B3n-0.1.0-7dff3a?style=for-the-badge&labelColor=0a0d0b)
![Estado](https://img.shields.io/badge/estado-experimental-ff4d5e?style=for-the-badge&labelColor=0a0d0b)
![Licencia](https://img.shields.io/badge/licencia-Apache_2.0-5b8cff?style=for-the-badge&labelColor=0a0d0b)

![Origen](https://img.shields.io/badge/origen-PS1_%C2%B7_MIPS_R3000A-c9ccd3?style=flat-square&logo=playstation&logoColor=white&labelColor=1c1c1c)
![Destino](https://img.shields.io/badge/destino-Xbox_%C2%B7_Pentium_III-7dff3a?style=flat-square&logo=xbox&logoColor=white&labelColor=1c1c1c)
![Python](https://img.shields.io/badge/Python-3.12+-3776AB?style=flat-square&logo=python&logoColor=white)
![PySide6](https://img.shields.io/badge/PySide6-Qt_6-41CD52?style=flat-square&logo=qt&logoColor=white)
![LLVM](https://img.shields.io/badge/LLVM-clang_+_lld-262D3A?style=flat-square&logo=llvm&logoColor=white)
![nxdk](https://img.shields.io/badge/SDK-nxdk-107C10?style=flat-square)
![C](https://img.shields.io/badge/runtime-C99-A8B9CC?style=flat-square&logo=c&logoColor=white)

<br>

[**Qué es**](#-qué-es-psx2xbox) ·
[**Características**](#-características) ·
[**Cómo funciona**](#-cómo-funciona) ·
[**Instalación**](#-instalación) ·
[**Uso**](#-uso) ·
[**En el Xbox**](#-en-el-xbox) ·
[**Estado**](#-estado-del-proyecto) ·
[**Desarrollo**](#-para-desarrolladores)

</div>

---

> [!IMPORTANT]
> PSX2XBOX está en su **versión 0.1, experimental**. La parte de CPU, gráficos, CD-ROM, videos y mando ya
> funciona, pero **todavía no hay sonido** y muchos juegos comerciales aún no se ven ni suenan completos.
> Revisa el [estado del proyecto](#-estado-del-proyecto) antes de probar tus juegos.

## 📑 Índice

- [🧠 Qué es PSX2XBOX](#-qué-es-psx2xbox)
- [✨ Características](#-características)
- [🔬 Cómo funciona](#-cómo-funciona)
  - [1. Lectura del disco](#1-lectura-del-disco)
  - [2. Análisis del código MIPS](#2-análisis-del-código-mips)
  - [3. Generación de C](#3-generación-de-c)
  - [4. Compilación para el Xbox](#4-compilación-para-el-xbox)
  - [5. Resultado](#5-resultado)
- [🧩 El runtime: la PS1 reconstruida en C](#-el-runtime-la-ps1-reconstruida-en-c)
- [📊 Estado del proyecto](#-estado-del-proyecto)
- [📥 Instalación](#-instalación)
- [🚀 Uso](#-uso)
- [🎮 En el Xbox](#-en-el-xbox)
- [💻 Para desarrolladores](#-para-desarrolladores)
- [🧭 Hoja de ruta](#-hoja-de-ruta)
- [❓ Preguntas frecuentes](#-preguntas-frecuentes)
- [📜 Aviso legal y licencia](#-aviso-legal-y-licencia)

---

## 🧠 Qué es PSX2XBOX

PSX2XBOX **no es un emulador**. Un emulador lee las instrucciones del juego una por una *mientras juegas* e
imita la CPU de la PlayStation en tiempo real. PSX2XBOX hace ese trabajo **una sola vez, en tu PC**: analiza el
ejecutable del juego, convierte cada función MIPS en una función de C y la compila con LLVM para la CPU x86 del
Xbox. El resultado es un programa nativo del Xbox (`default.xbe`) que ejecuta el juego directamente.

Todo lo que no es la CPU (la GPU, la unidad de CD, el mando, los timers, la BIOS…) lo pone un **runtime
escrito en C** que reproduce el hardware de la PS1 sobre el hardware del Xbox.

| | 🕹️ Emulador clásico | ⚡ PSX2XBOX (recompilación estática) |
|---|---|---|
| **Cuándo se traduce el código** | Mientras juegas, instrucción por instrucción | Antes de jugar, una sola vez, en tu PC |
| **Qué corre en el Xbox** | Un programa que imita la CPU de la PS1 | El código del juego convertido en x86 nativo |
| **Optimización** | Limitada por el tiempo real | `clang -O2 -march=pentium3` sobre todo el juego |
| **Gráficos** | Normalmente por software | GPU NV2A del Xbox por hardware |
| **Lo que copias al Xbox** | Emulador + imagen del juego | Un `default.xbe` por juego + sus datos del CD |

> [!NOTE]
> El código que no se puede conocer de antemano (overlays cargados desde el CD, código automodificable,
> saltos a destinos desconocidos) no se pierde: lo ejecuta un **intérprete de respaldo** integrado en el
> runtime, que vuelve al código recompilado en cuanto puede.

---

## ✨ Características

<table>
<tr>
<td width="33%" valign="top">

### 💿 Lee casi cualquier disco
CUE/BIN multipista, ISO, IMG, MDF/MDS, CCD, ECM, PBP (eboot de PSN), CHD, ZIP y ejecutables PS-X EXE.
Sectores de 2048, 2336, 2352 y 2448 bytes. **Cualquier región**: NTSC-U, PAL y NTSC-J.

</td>
<td width="33%" valign="top">

### 🔁 Traducción MIPS → C
Descubre funciones, bloques, tablas de saltos y punteros a función. Respeta los **delay slots** y el
**load delay** del R3000A. Verificada contra la ejecución nativa.

</td>
<td width="33%" valign="top">

### 🧩 Runtime completo
CPU, COP0, GTE, GPU, DMA, IRQ, timers, VBlank 50/60 Hz, CD-ROM, MDEC, mando y memory card,
y una BIOS reescrita en C.

</td>
</tr>
<tr>
<td valign="top">

### 🟩 Gráficos por la NV2A
En el Xbox la imagen la dibuja la **GPU NV2A por hardware** (pbkit): VRAM de 1024×512 como superficie,
caché de texturas, mezclas y combiners.

</td>
<td valign="top">

### 📦 XBE e ISO
Genera una carpeta lista para `E:\Games\` y/o una **XISO** del Xbox, con un compilador integrado
(LLVM + nxdk). No hacen falta `make` ni `bash`.

</td>
<td valign="top">

### 📡 Envío por FTP
Manda el juego al Xbox desde la propia aplicación (UnleashX, XBMC, EvoX, Rocky5…), sin sobrescribir
las memory cards que ya estén en la consola.

</td>
</tr>
<tr>
<td valign="top">

### 🎬 Videos STR
Decodificador **MDEC** completo (RLE, IDCT y YUV → RGB de 15/24 bits): las películas de introducción
se ven.

</td>
<td valign="top">

### 🕹️ Controles y memory cards
Mapeo de botones editable (`controles.ini`, también en el propio Xbox) y memory cards `.mcd`
estándar, compatibles con emuladores de PC.

</td>
<td valign="top">

### 🖼️ Extracción de recursos
Opcional: texturas TIM → PNG, sonidos VAG/VAB → WAV, audio XA → WAV y música SEQ → MIDI.

</td>
</tr>
</table>

---

## 🔬 Cómo funciona

```mermaid
flowchart LR
    A["💿 Disco de PS1<br/>.cue · .iso · .chd · .pbp…"] --> B["📖 Lectura<br/>ISO 9660 + SYSTEM.CNF"]
    B --> C["🔍 Análisis MIPS<br/>funciones · saltos · tablas"]
    C --> D["📝 Generación de C<br/>una función C por función MIPS"]
    D --> E["🛠️ clang + lld-link<br/>i386 · nxdk"]
    R["🧩 Runtime en C<br/>CPU · GPU · CD · SIO…"] --> E
    E --> F["📦 cxbe<br/>default.xbe"]
    F --> G["💽 extract-xiso<br/>ISO del Xbox"]
    F --> X["🎮 Xbox"]
    G --> X
```

### 1. Lectura del disco

[`psx2xbox/core/disc.py`](psx2xbox/core/disc.py) abre la imagen en cualquiera de los formatos soportados,
detecta el tamaño de sector y recorre el sistema de archivos ISO 9660. De `SYSTEM.CNF` obtiene el ejecutable
de arranque, y de él el **ID del juego** (p. ej. `SLUS-00684`) y la **región**. Los datos del CD se copian a
`disco.bin`, que en el Xbox lee la unidad de CD emulada.

### 2. Análisis del código MIPS

[`psx2xbox/core/analyzer.py`](psx2xbox/core/analyzer.py) recorre el código desde el punto de entrada
siguiendo los saltos, igual que los recompiladores estáticos modernos:

- 🎯 Cada destino de `jal` es una **función nueva**, y también las direcciones de código construidas con
  `lui` + `addiu/ori` (punteros a función) y los punteros en datos que parecen inicios de función.
- 🔀 Los `jr` que no son retornos se analizan como **tablas de saltos** (`switch` de C). Se reconoce el patrón
  clásico `lui/addiu/addu/lw/jr`, y también tablas cuya base se cargó antes en un registro (por ejemplo en el
  prólogo de la función).
- 🧭 Si un destino no se puede conocer, el código generado usará un **despacho dinámico**.

### 3. Generación de C

[`psx2xbox/core/codegen.py`](psx2xbox/core/codegen.py) convierte cada función MIPS en una función
`void f_XXXXXXXX(void)`. Los registros viven en la estructura global `cpu` del runtime (macro `R(n)`), los
saltos internos son `goto` y las llamadas son llamadas de C.

Este es un ejemplo **real**, sacado de un programa de prueba: es la rutina que llama a `printf` de la BIOS
(tabla `A0`, función `0x3F`).

<table>
<tr><th>MIPS R3000A original</th><th>C generado por PSX2XBOX</th></tr>
<tr>
<td valign="top">

```asm
f_80010050:
  addiu  t2, zero, 0xA0   # tabla A0 de la BIOS
  jr     t2               # saltar a la BIOS…
  addiu  t1, zero, 0x3F   # …delay slot: 0x3F = printf
```

</td>
<td valign="top">

```c
void f_80010050(void)
{
    const uint32_t ra0 = R(31); (void)ra0;
L_80010050:
    CYC(3);
    /* 80010050: addiu t2, zero, 160 */
    R(10) = R(0) + 0x000000A0u;
    /* 80010054: jr t2 */
    {
        uint32_t t = R(10);
        /* 80010058: addiu t1, zero, 63 */
        R(9) = R(0) + 0x0000003Fu;
        CHECK_EVENTS(t); /* salto indirecto */
        switch (t) {
            case 0x80010050u: goto L_80010050;
            default: psx_jump(t, ra0); return;
        }
    }
}
```

</td>
</tr>
</table>

Lo que hay que fijarse:

| Detalle | Para qué sirve |
|---|---|
| El destino se guarda en `t` **antes** del delay slot | En el R3000A la instrucción que sigue a un salto se ejecuta siempre, y puede cambiar registros. |
| `CYC(n)` | Cuenta los ciclos de CPU para que timers, VBlank y CD-ROM avancen al ritmo correcto. |
| `CHECK_EVENTS(...)` | En los saltos se atienden las interrupciones pendientes (VBlank, CD, DMA…). |
| `switch` + `goto` | Los destinos conocidos se resuelven dentro de la propia función, sin coste extra. |
| `psx_jump(t, ra0)` | Para un destino desconocido: lo atiende la BIOS en C, otra función recompilada o el intérprete, que sigue hasta el **retorno real** de la función (`ra0`). |

### 4. Compilación para el Xbox

[`psx2xbox/core/toolchain.py`](psx2xbox/core/toolchain.py) compila el C generado junto con el runtime, en
paralelo, con `clang -target i386-pc-win32 -march=pentium3 -O2` y las librerías de **nxdk**. Después enlaza
con `lld-link`, crea el `default.xbe` con `cxbe` y, si lo pides, la ISO con `extract-xiso`. Funciona igual en
Windows y en Linux, sin `make` ni `bash`.

### 5. Resultado

```text
📁 <Título del juego>/
├── 🎮 default.xbe      el juego traducido
├── 💿 disco.bin        los datos del CD (los lee la unidad de CD emulada)
├── 🕹️ controles.ini    el mapeo del mando (editable en el propio Xbox)
├── 📄 LEEME.txt
├── 💾 memcard1.mcd     se crea al guardar la primera partida
└── 💾 memcard2.mcd
```

> [!TIP]
> En la **ISO** las partidas se guardan en `E:\UDATA\PSX2XBOX\<ID del juego>`, porque la ISO es de solo lectura.

---

## 🧩 El runtime: la PS1 reconstruida en C

El código recompilado no habla con el hardware del Xbox directamente: lee y escribe en direcciones de la
PS1, como el juego original. El runtime ([`runtime/`](runtime/)) intercepta esos accesos y los convierte en
operaciones del Xbox.

```mermaid
flowchart TB
    subgraph JUEGO["📝 Código del juego (generado)"]
        F["f_80010000() · f_80010050() · …"]
    end
    subgraph RT["🧩 Runtime (runtime/)"]
        CPU["cpu.c · interp.c<br/>llamadas, excepciones, intérprete"]
        MEM["mem.c<br/>mapa de memoria"]
        GTE["gte.c<br/>GTE (3D)"]
        BIOS["bios_hle.c<br/>BIOS en C"]
        HW["hw.c<br/>DMA · IRQ · timers · SIO0"]
        GPU["gpu.c"]
        CD["cdrom.c"]
        MDEC["mdec.c"]
    end
    F -->|"lw / sw"| MEM
    F -->|"COP2"| GTE
    F -->|"A0 · B0 · C0 · syscall"| BIOS
    F -.->|"destino desconocido"| CPU
    MEM --> HW & GPU & CD & MDEC
    GPU --> NV2A["🟩 GPU NV2A del Xbox"]
    CD --> DISCO["💿 disco.bin"]
    HW --> PAD["🎮 Mando del Xbox"]
```

| Hardware de la PS1 | Archivo | Qué hace |
|---|---|---|
| 🧠 CPU R3000A + COP0 | [`cpu.c`](runtime/cpu.c), [`interp.c`](runtime/interp.c) | Despacho de llamadas, excepciones, arranque e intérprete de respaldo (overlays y código automodificable). |
| 🗺️ Memoria | [`mem.c`](runtime/mem.c) | Mapa de memoria con tabla de páginas. Protege las páginas de código para detectar código que se modifica. |
| 📐 GTE (COP2) | [`gte.c`](runtime/gte.c) | Coprocesador 3D completo: división UNR, saturaciones y registro FLAG. |
| 🖼️ GPU | [`gpu.c`](runtime/gpu.c), [`gpu_nv2a.c`](runtime/gpu_nv2a.c), [`gpu_soft.c`](runtime/gpu_soft.c) | Decodifica GP0/GP1. En el Xbox dibuja con la NV2A por hardware; en PC, por software para las pruebas. |
| ⏱️ DMA, IRQ, timers | [`hw.c`](runtime/hw.c) | Registros de 8/16/32 bits, DICR, timers con sus IRQ y VBlank de 50/60 Hz. |
| 🎮 SIO0 (mando y memory card) | [`hw.c`](runtime/hw.c), [`config.c`](runtime/config.c) | Protocolo del mando y de la memory card, con el pulso **/ACK** y su IRQ 7 para los juegos con driver propio. |
| 💿 CD-ROM | [`cdrom.c`](runtime/cdrom.c) | Comandos de libcd y lectura de `disco.bin` (2352/2048) por puerto y por DMA3. |
| 🎬 MDEC | [`mdec.c`](runtime/mdec.c) | Videos STR: RLE, IDCT y YUV → RGB de 15/24 bits, por puerto y por DMA0/DMA1. |
| 📟 BIOS | [`bios_hle.c`](runtime/bios_hle.c) | Funciones A0/B0/C0 (printf, memcpy, malloc, strtol…), reparto de IRQ (`SysEnqIntRP`, `HookEntryInt`, `ReturnFromException`), eventos, `InitPad` y memory card por la BIOS. |
| 🔊 SPU | [`hw.c`](runtime/hw.c) | Por ahora solo un *stub*: todavía no hay sonido. |
| 🖥️ Plataforma | [`plat_xbox.c`](runtime/plat_xbox.c), [`plat_host.c`](runtime/plat_host.c) | Video, mando y tiempo en el Xbox (nxdk); versión de PC para las pruebas. |

<div align="center">
<img src="demo_cubo_gte.gif" alt="Programa de prueba de PS1 recompilado: polígonos con sombreado gouraud" width="480">
<br>
<sub>Programa de prueba de PS1 (GPU + GTE) recompilado a C y ejecutado por el runtime.</sub>
</div>

---

## 📊 Estado del proyecto

| Área | Estado | Notas |
|---|:---:|---|
| Lectura de discos (todos los formatos) | ✅ | Probado |
| Traducción MIPS → C | ✅ | Verificada contra la ejecución nativa |
| CPU, GTE | ✅ | |
| GPU: polígonos, texturas, gouraud, semitransparencia | ✅ | |
| DMA, IRQ, timers, VBlank | ✅ | |
| CD-ROM: comandos de libcd, puerto de datos y DMA3 | ✅ | |
| MDEC / videos STR | ✅ | |
| Mando y memory card (incluido /ACK) | ✅ | |
| BIOS en C: funciones A0/B0/C0, IRQ y eventos | ✅ | |
| XBE, ISO y envío por FTP | ✅ | |
| Dibujado con la GPU NV2A | 🧪 | Implementado, **todavía sin probar en una consola real** |
| Sonido: SPU, pistas CD-DA y audio XA | ❌ | Próxima fase |
| Archivos abiertos por la BIOS (`cdrom:`, `bu00:`) y `_bu_init` | ❌ | |
| Bit de máscara de la GPU al dibujar | ❌ | |

### 🎯 Juegos probados

| Juego | ID | Resultado |
|---|---|---|
| Jackie Chan Stuntmaster | `SLUS-00684` | 🧪 En el build de PC llega a jugar el primer nivel: videos de introducción, menú (mando detectado), video del prólogo, carga y control del personaje. Sin sonido. Pendiente de confirmar en el Xbox. |

> [!NOTE]
> Los juegos que cargan código adicional desde el CD (**overlays**) ejecutan esa parte con el intérprete
> integrado en lugar del código recompilado. Funcionan, pero esa parte va más lenta.

---

## 📥 Instalación

### Opción A: instalador de Windows

El instalador `PSX2XBOX-Setup-0.1.0.exe` lleva **todo** dentro: Python, PySide6, Pillow, LLVM, nxdk, `cxbe` y
`extract-xiso`. Tras instalarlo no hace falta nada más. Se genera desde este repositorio con
[`crear_instalador.bat`](crear_instalador.bat); los pasos están en [Crear el instalador](#-crear-el-instalador).

### Opción B: desde el código fuente

<details>
<summary><b>📋 Requisitos</b></summary>
<br>

| Componente | Para qué | ¿Obligatorio? |
|---|---|:---:|
| [Python](https://www.python.org/) 3.12 o superior | La aplicación | ✅ |
| [PySide6](https://pypi.org/project/PySide6/) | La interfaz gráfica | ✅ |
| [Pillow](https://pypi.org/project/pillow/) | Exportar PNG (sin ella se usa un exportador propio) | ➖ |
| [LLVM](https://llvm.org/) (`clang` y `lld-link`) | Compilar para el Xbox | ✅ |
| [nxdk](https://github.com/XboxDev/nxdk) con sus librerías compiladas | SDK libre del Xbox | ✅ |
| `cxbe` y `extract-xiso` | Crear el XBE y la ISO (vienen con nxdk) | ✅ |
| `chdman` (de MAME) | Abrir imágenes `.chd` | ➖ |

</details>

```bash
git clone https://github.com/danielfloresd1992/PSX2XBOX.git
cd PSX2XBOX
python -m pip install PySide6 Pillow
python -m psx2xbox
```

La aplicación busca el compilador en este orden:

1. La carpeta que elijas en la pestaña **🔧 Toolchain** → *Usar otra carpeta de toolchain…*, con `llvm/bin/` y `nxdk/` dentro.
2. Una carpeta `toolchain/` junto a la aplicación, con esa misma estructura (es la que trae el instalador).
3. `clang` y `lld-link` en el `PATH` y la variable `NXDK_DIR` apuntando a nxdk.

```powershell
# Ejemplo en Windows (PowerShell) para una instalación de desarrollo
$env:PATH = "C:\Program Files\LLVM\bin;$env:PATH"
$env:NXDK_DIR = "C:\nxdk"
python -m psx2xbox
```

> [!WARNING]
> Si al compilar aparece **"Compilador incompleto: falta …"**, la aplicación no encuentra alguna de esas
> herramientas. La pestaña **🔧 Toolchain** muestra qué falta y permite volver a verificar.

---

## 🚀 Uso

1. Abre **PSX2XBOX**. Verás la pantalla de arranque y después la ventana principal.
2. **Arrastra tu juego** a la zona *"Arrastra aquí tus juegos de PS1"* (o pulsa *Buscar archivos…*).
   Puedes añadir varios y usar **Compilar todos**.
3. Si quieres, cambia los botones en la pestaña **🕹 Controles**.
4. En **⚙ Compilar** elige el formato (**XBE**, **ISO** o ambos) y pulsa **COMPILAR PARA XBOX**.
   La aplicación te preguntará en qué carpeta guardar los builds.
5. Copia la carpeta del juego a `E:\Games\` de tu Xbox, o usa **📡 Enviar (FTP)**.

| Pestaña | Qué encontrarás |
|---|---|
| 🎮 **Juego** | ID del disco, región, ejecutable, punto de entrada, funciones encontradas y cobertura del análisis. Aquí eliges el título con el que aparecerá en el dashboard. |
| 🕹 **Controles** | Presets y mapeo botón a botón. Opción de usar el stick izquierdo como cruceta. |
| ⚙ **Compilar** | Formato de salida, extraer recursos y enviar por FTP al terminar. Registro de la compilación y botón para abrir la carpeta del build. |
| 📡 **Enviar (FTP)** | IP, puerto (21), usuario y contraseña (`xbox` / `xbox` por defecto) y ruta de destino (`/E/Games/{titulo}`). Botón de *Probar conexión*. |
| 🖼 **Recursos** | Extraer texturas, sonidos, audio XA y música del disco sin compilar el juego. |
| 🔧 **Toolchain** | Estado del compilador integrado: qué herramientas hay y cuáles faltan. |
| ★ **Créditos** | Autoría, componentes de terceros y aviso legal. |

---

## 🎮 En el Xbox

> [!IMPORTANT]
> Necesitas un **Xbox con softmod o modchip** y un dashboard con FTP (UnleashX, XBMC, EvoX, Rocky5…).
> La ISO también puede probarse en el emulador **xemu**.

### Controles por defecto

| PS1 | Xbox | | PS1 | Xbox |
|---|---|---|---|---|
| ✕ Cruz | <kbd>A</kbd> | | L1 | <kbd>Blanco</kbd> |
| ○ Círculo | <kbd>B</kbd> | | R1 | <kbd>Negro</kbd> |
| □ Cuadrado | <kbd>X</kbd> | | L2 | <kbd>LT</kbd> |
| △ Triángulo | <kbd>Y</kbd> | | R2 | <kbd>RT</kbd> |
| Start | <kbd>Start</kbd> | | L3 / R3 | Clic de los sticks |
| Select | <kbd>Back</kbd> | | Cruceta | Cruceta y stick izquierdo |

🚪 **Volver al dashboard:** <kbd>Back</kbd> + <kbd>Start</kbd> + <kbd>LT</kbd> + <kbd>RT</kbd> a la vez.

### `controles.ini`

Cada juego lleva su `controles.ini`, que se puede editar directamente en el disco duro del Xbox.
Para una acción se pueden usar varios botones: `A+B` (todos a la vez) o `A,B` (cualquiera de ellos).

```ini
[mando]
cruz = A
circulo = B
cuadrado = X
triangulo = Y
l1 = BLANCO
r1 = NEGRO
start = START
select = BACK
stick_izquierdo_como_dpad = si
; combinación para volver al dashboard
salir = BACK+START+LT+RT

[memcard]
slot1 = memcard1.mcd
slot2 = memcard2.mcd
```

### 💾 Memory cards

- `memcard1.mcd` y `memcard2.mcd` en la carpeta del juego, en el formato `.mcd` estándar de 128 KB,
  **compatible con emuladores de PC**: puedes llevar tus partidas en ambos sentidos.
- Al reenviar un juego por FTP, las memory cards que ya están en el Xbox **no se sobrescriben**.

---

## 💻 Para desarrolladores

### 📂 Estructura del proyecto

```text
PSX2XBOX/
├── psx2xbox/                  aplicación en Python
│   ├── core/
│   │   ├── disc.py            lectura de discos (todos los formatos) + ISO 9660
│   │   ├── psxexe.py          formato PS-X EXE
│   │   ├── mips.py            decodificador / desensamblador MIPS R3000A
│   │   ├── analyzer.py        funciones, tablas de saltos y punteros a función
│   │   ├── codegen.py         generador de C
│   │   ├── assets.py          TIM→PNG, VAG/VAB→WAV, XA→WAV, SEQ→MIDI
│   │   ├── toolchain.py       clang → lld-link → cxbe → extract-xiso
│   │   ├── project.py         flujo completo y controles.ini
│   │   └── ftp.py             envío al Xbox por FTP
│   ├── gui/                   interfaz (PySide6), tema y pantalla de arranque
│   └── assets/                logo, ícono y fuente Orbitron
├── runtime/                   runtime en C que corre en el Xbox (ver arriba)
├── tests/                     programas de PS1 propios, disco de prueba y batería de pruebas
├── packaging/windows/         lanzador, instalador NSIS y script de empaquetado
├── crear_instalador.bat       genera el instalador de Windows con doble clic
├── LEEME.txt                  guía para el usuario final
└── DESARROLLO.txt             notas técnicas para desarrolladores
```

### 🧪 Pruebas

```bash
python tests/run_tests.py
```

La batería compila programas de PS1 propios, los recompila a C, los ejecuta con el runtime **en el PC** y
compara el resultado:

| Prueba | Qué comprueba |
|---|---|
| `cpu_test` | La CPU, recompilada y con el intérprete, frente al mismo programa compilado de forma nativa. |
| `asm_test` | 18 casos del R3000A: load delay, división por cero, `lwl`/`lwr`, saltos indirectos y tablas de saltos (preservando `sp` y los registros `s`). |
| `gpu_test` | GPU + GTE: dibuja una escena y comprueba que la imagen final tenga contenido (más de 20 colores distintos). |
| `sio_test` | Mapeo del mando y lectura/escritura de la memory card. |
| `irq_test` | Kernel en C: IRQ con `HookEntryInt`, eventos, `InitPad` y memory card por la BIOS. |
| `cd_test` | CD-ROM con discos de prueba `.bin` y `.iso`: comandos, puerto de datos y DMA3. |

> [!TIP]
> Para compilar los programas de PS1 hace falta un `clang` con soporte **MIPS**. El LLVM oficial para
> Windows no lo trae; en Windows sirve el `clang` de **MSYS2 (ucrt64)**:
> ```bash
> PATH="/c/msys64/ucrt64/bin:$PATH" PYTHONUTF8=1 python tests/run_tests.py
> ```

### 🐞 Depurar un juego en el PC

El runtime se puede compilar para PC (`plat_host.c` y la GPU por software) y ejecutar el juego recompilado
sin Xbox. Sirve el [`runtime/Makefile.host`](runtime/Makefile.host):

```bash
make -f runtime/Makefile.host RECOMP=<carpeta con recomp_*.c> OUT=psx_host
PSX_DISC=disco.bin PSX_FRAMES=3000 PSX_DUMP=capturas/f PSX_DUMP_EVERY=100 ./psx_host
```

| Variable | Efecto |
|---|---|
| `PSX_DISC=disco.bin` | Imagen del disco. |
| `PSX_FRAMES=N` | Parar tras N fotogramas (por defecto 600). |
| `PSX_DUMP=prefijo` | Guardar fotogramas en PPM. |
| `PSX_DUMP_EVERY=N` | Guardar un fotograma cada N. |
| `PSX_BUTTONS=máscara` | Botones del Xbox pulsados todo el tiempo (bits `XB_*` de `psxrt.h`). |
| `PSX_PRESS=m@f+n,…` | Pulsaciones programadas: botones `m` del fotograma `f` al `f+n-1`. Ejemplo: `PSX_PRESS=0x100@2550+8` pulsa START. |
| `PSX_INTERP=1` | Ejecutar todo con el intérprete, para compararlo con el código recompilado. |

### 📦 Crear el instalador

1. Instala **Python 3** para Windows, **LLVM** para Windows y **NSIS**, y ten **nxdk** compilado (por defecto en `C:\nxdk`).
2. Si alguna ruta no es la habitual, edítala al principio de [`crear_instalador.bat`](crear_instalador.bat)
   (`PY_DIR`, `LLVM_DIR`, `NSIS_DIR`, `NXDK_DIR`, `TOOLS_DIR`, `WHEELS_DIR`).
3. Haz doble clic en `crear_instalador.bat`. Revisa qué hay y qué falta, descarga los paquetes de PySide6 y
   Pillow si no están y llama a [`packaging/windows/build_installer.py`](packaging/windows/build_installer.py).
4. El instalador queda en `packaging/windows/build/PSX2XBOX-Setup-0.1.0.exe`.

---

## 🧭 Hoja de ruta

- [x] Lectura de discos en todos los formatos habituales
- [x] Recompilador MIPS → C con tablas de saltos y despacho dinámico
- [x] CPU, GTE, GPU, DMA, timers, IRQ
- [x] CD-ROM de datos, MDEC y videos STR
- [x] Mando y memory card (con /ACK), BIOS en C
- [x] XBE, ISO, FTP e instalador de Windows
- [x] Dibujado con la GPU NV2A del Xbox
- [ ] **CD-ROM:** audio CD-DA y XA-ADPCM (hoy esos sectores se saltan)
- [ ] **SPU:** 24 voces ADPCM + reverb con salida de audio del Xbox
- [ ] **Kernel:** archivos por la BIOS (`cdrom:` y `bu00:`), hilos, `_bu_init` (A0:70)
- [ ] **GPU NV2A:** bit de máscara al dibujar (E6 bit 1) con stencil y copias VRAM → VRAM en la GPU
- [ ] Pruebas en un Xbox real

---

## ❓ Preguntas frecuentes

<details>
<summary><b>¿Necesito una BIOS de PlayStation?</b></summary>
<br>
No. PSX2XBOX trae una BIOS reescrita en C (<code>runtime/bios_hle.c</code>) que atiende las llamadas
A0/B0/C0, el reparto de interrupciones, los eventos, el mando y la memory card.
</details>

<details>
<summary><b>¿Por qué un juego va más lento en algunas partes?</b></summary>
<br>
Las partes que se cargan desde el CD durante la partida (overlays) o el código que se modifica a sí mismo
no se pueden recompilar de antemano y las ejecuta el intérprete integrado.
</details>

<details>
<summary><b>¿Por qué no se oye nada?</b></summary>
<br>
La SPU (el chip de sonido) y el audio CD-DA y XA todavía no están implementados. Es la próxima fase del
proyecto.
</details>

<details>
<summary><b>He actualizado PSX2XBOX. ¿Tengo que volver a convertir mis juegos?</b></summary>
<br>
Sí. Cada <code>default.xbe</code> lleva dentro el runtime y el código generado por la versión con la que se
creó, así que las correcciones nuevas solo llegan a los juegos convertidos de nuevo.
</details>

<details>
<summary><b>¿Puedo probarlo sin un Xbox?</b></summary>
<br>
Sí: la ISO del Xbox se puede abrir en el emulador <b>xemu</b>. Para depurar, el runtime también se compila
para PC (ver <a href="#-depurar-un-juego-en-el-pc">Depurar un juego en el PC</a>).
</details>

<details>
<summary><b>¿Puedo compartir los juegos que convierto?</b></summary>
<br>
No. Los builds de juegos comerciales contienen el código y los datos del juego original. Úsalos solo con tus
propias copias y no los distribuyas.
</details>

---

## 📜 Aviso legal y licencia

> [!CAUTION]
> Usa solo juegos que hayas extraído de **tus propias copias**. **No distribuyas** los builds de juegos
> comerciales. PlayStation es una marca de Sony Interactive Entertainment y Xbox es una marca de Microsoft;
> este proyecto no está afiliado ni respaldado por ninguna de ellas.

PSX2XBOX se distribuye bajo la licencia **[Apache 2.0](LICENSE)**.

**Componentes de terceros** (detalle en [`packaging/windows/LICENCIAS.txt`](packaging/windows/LICENCIAS.txt)):

| Componente | Licencia |
|---|---|
| [LLVM / clang / lld](https://llvm.org) | Apache 2.0 con excepciones LLVM |
| [nxdk](https://github.com/XboxDev/nxdk) (con pdclib, SDL2, lwIP…) | MIT y otras licencias libres |
| cxbe y extract-xiso | Licencias libres |
| Python 3.12 | Python Software Foundation License |
| Qt 6 y [PySide6](https://doc.qt.io/qtforpython-6/) | GNU LGPL v3 |
| Pillow | MIT-CMU (HPND) |
| Fuente Orbitron | SIL Open Font License 1.1 |

La documentación técnica **psx-spx** (Martin Korth y la comunidad) se usó como referencia para reproducir
el hardware de la PlayStation.

<div align="center">
<br>

**PSX2XBOX** · desarrollado por **raterito66**

<sub>Hecho con 💚 para los que todavía enchufan el Xbox clásico.</sub>

</div>
