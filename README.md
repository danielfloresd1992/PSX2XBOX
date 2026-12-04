<div align="center">

<img src="docs/img/banner.svg" width="100%" alt="PSX2XBOX: recompilador estático de PlayStation a Xbox original">

<br><br>

<img src="https://img.shields.io/badge/VERSI%C3%93N-0.1.0-7dff3a?style=for-the-badge&labelColor=0a0d0b" alt="Versión 0.1.0">
<img src="https://img.shields.io/badge/ESTADO-EXPERIMENTAL-ff4d5e?style=for-the-badge&labelColor=0a0d0b" alt="Estado: experimental">
<img src="https://img.shields.io/badge/LICENCIA-APACHE_2.0-5b8cff?style=for-the-badge&labelColor=0a0d0b" alt="Licencia Apache 2.0">
<img src="https://img.shields.io/badge/IDIOMA-ESPA%C3%91OL-ff7ad9?style=for-the-badge&labelColor=0a0d0b" alt="Idioma: español">

<img src="https://img.shields.io/badge/origen-PS1_%C2%B7_MIPS_R3000A-c9ccd3?style=flat-square&logo=playstation&logoColor=white&labelColor=121814" alt="Origen: PS1, MIPS R3000A">
<img src="https://img.shields.io/badge/destino-Xbox_%C2%B7_Pentium_III-7dff3a?style=flat-square&logo=xbox&logoColor=white&labelColor=121814" alt="Destino: Xbox, Pentium III">
<img src="https://img.shields.io/badge/Python-3.12+-3776AB?style=flat-square&logo=python&logoColor=white&labelColor=121814" alt="Python 3.12+">
<img src="https://img.shields.io/badge/PySide6-Qt_6-41CD52?style=flat-square&logo=qt&logoColor=white&labelColor=121814" alt="PySide6">
<img src="https://img.shields.io/badge/LLVM-clang_+_lld-9dff4a?style=flat-square&logo=llvm&logoColor=white&labelColor=121814" alt="LLVM">
<img src="https://img.shields.io/badge/SDK-nxdk-3ddc97?style=flat-square&labelColor=121814" alt="nxdk">
<img src="https://img.shields.io/badge/runtime-C-A8B9CC?style=flat-square&logo=c&logoColor=white&labelColor=121814" alt="Runtime en C">

<br><br>

<a href="#que-es"><img src="docs/img/boton-que-es.svg" height="38" alt="Qué es"></a>
<a href="#caracteristicas"><img src="docs/img/boton-caracteristicas.svg" height="38" alt="Funciones"></a>
<a href="#capturas"><img src="docs/img/boton-capturas.svg" height="38" alt="Capturas"></a>
<a href="#como-funciona"><img src="docs/img/boton-como-funciona.svg" height="38" alt="Cómo funciona"></a>
<a href="#instalacion"><img src="docs/img/boton-instalacion.svg" height="38" alt="Instalar"></a>
<a href="#uso"><img src="docs/img/boton-uso.svg" height="38" alt="Uso"></a>
<a href="#xbox"><img src="docs/img/boton-xbox.svg" height="38" alt="En el Xbox"></a>
<a href="#desarrollo"><img src="docs/img/boton-desarrollo.svg" height="38" alt="Desarrollo"></a>

</div>

<br>

<p align="center">
<b>PSX2XBOX</b> toma un juego de <b>PlayStation</b>, lee su código máquina MIPS, lo <b>traduce a C</b>
y lo <b>compila</b> para el procesador del <b>Xbox clásico</b>.<br>
El resultado no es un emulador con un juego dentro: es el propio juego convertido en un programa nativo del Xbox,
con un <code>default.xbe</code> listo para copiar a <code>E:\Games\</code> o una ISO para grabar o probar en xemu.
</p>

> [!IMPORTANT]
> **Versión 0.1, experimental.** La CPU, la GTE, los gráficos, el CD-ROM, los videos y el mando ya funcionan,
> pero **todavía no hay sonido** y muchos juegos comerciales aún no se ven ni suenan completos.
> Revisa el [estado del proyecto](#estado) antes de convertir tus juegos.

<br>

<a id="que-es"></a>
<img src="docs/img/seccion-que-es.svg" width="100%" alt="01 · Qué es PSX2XBOX">

Hay dos formas de jugar un juego de una consola en otra máquina:

- **Emularlo.** Un programa imita a la consola original *mientras juegas*. Lee cada instrucción del juego,
  averigua qué significa y la ejecuta, millones de veces por segundo. Es como un intérprete que traduce un
  discurso en vivo, frase por frase.
- **Recompilarlo.** Se traduce el juego entero **una sola vez, antes de jugar**, y se entrega ya convertido.
  Es como recibir el libro ya traducido.

**PSX2XBOX hace lo segundo.** Analiza el ejecutable del juego, convierte cada función MIPS en una función de C y
la compila con LLVM para el Pentium III del Xbox. Lo que no es la CPU (la GPU, la unidad de CD, el mando,
los timers, la BIOS…) lo aporta un **runtime escrito en C** que reproduce el hardware de la PlayStation sobre
el hardware del Xbox.

| | 🕹️ Emulador clásico | ⚡ PSX2XBOX |
|---|---|---|
| **Cuándo se traduce el código** | Mientras juegas, instrucción por instrucción | Antes de jugar, una sola vez, en tu PC |
| **Qué corre en el Xbox** | Un programa que imita la CPU de la PS1 | El código del juego convertido en x86 nativo |
| **Optimización** | Limitada: hay que traducir en tiempo real | `clang -O2 -march=pentium3` sobre todo el juego |
| **Gráficos** | Normalmente por software | La GPU NV2A del Xbox, por hardware |
| **Lo que copias al Xbox** | El emulador y la imagen del juego | Un `default.xbe` por juego y sus datos del CD |

<details>
<summary><b>🎮 ¿Por qué el Xbox original?</b></summary>
<br>

El Xbox tiene **mucha más potencia** que una PlayStation, pero es una máquina muy distinta. Traducir el juego a
código nativo aprovecha esa potencia sin pagar el coste de emular la CPU instrucción por instrucción.

| | PlayStation | Xbox original |
|---|---|---|
| **CPU** | MIPS R3000A a 33,87 MHz | Intel Pentium III a 733 MHz (x86) |
| **Memoria** | 2 MB de RAM + 1 MB de VRAM | 64 MB compartidos |
| **Gráficos** | GPU 2D + coprocesador GTE para el 3D | NVIDIA NV2A |
| **Soporte del juego** | CD-ROM | Disco duro (y DVD) |

Son dos arquitecturas distintas (MIPS frente a x86) y dos formas de dibujar distintas, así que no basta con
"copiar" el juego: hay que traducir el código y reconstruir el hardware. De eso se encarga PSX2XBOX.
</details>

<details>
<summary><b>📖 Glosario rápido</b></summary>
<br>

| Término | Qué es |
|---|---|
| **MIPS R3000A** | La CPU de la PlayStation. |
| **Recompilación estática** | Traducir el programa entero a otro procesador *antes* de ejecutarlo. |
| **Delay slot** | En MIPS, la instrucción que va justo después de un salto se ejecuta siempre, antes del salto. |
| **Load delay** | En el R3000A, el valor leído de memoria no está disponible en la instrucción siguiente. |
| **GTE** | *Geometry Transformation Engine*: el coprocesador de matemáticas 3D de la PS1 (COP2). |
| **MDEC** | El decodificador de video de la PS1; reproduce las películas en formato STR. |
| **SPU** | El chip de sonido de la PS1 (24 voces ADPCM). |
| **SIO0** | El puerto serie por el que hablan el mando y la memory card. |
| **HLE** | *High Level Emulation*: sustituir la BIOS original por funciones equivalentes escritas en C. |
| **Overlay** | Código que el juego carga desde el CD durante la partida. |
| **NV2A** | La GPU del Xbox, diseñada por NVIDIA. |
| **XBE / XISO** | El ejecutable del Xbox y su formato de imagen de disco. |
| **nxdk** | Kit de desarrollo libre para el Xbox original. |
</details>

<br>

<a id="caracteristicas"></a>
<img src="docs/img/seccion-caracteristicas.svg" width="100%" alt="02 · Características">

<table>
<tr>
<td width="33%" valign="top">

### 💿 Lee casi cualquier disco
**CUE/BIN** multipista, **ISO**, **IMG**, **MDF/MDS**, **CCD**, **ECM**, **PBP** (eboot de PSN), **CHD**,
**ZIP** y ejecutables **PS-X EXE**. Sectores de 2048, 2336, 2352 y 2448 bytes.

</td>
<td width="33%" valign="top">

### 🌎 Cualquier región
**NTSC-U**, **PAL** y **NTSC-J**. El ID del juego (p. ej. `SLUS-00684`) y la región se detectan solos desde
`SYSTEM.CNF`.

</td>
<td width="33%" valign="top">

### 🔁 Traducción MIPS → C
Descubre funciones, tablas de saltos y punteros a función. Respeta los **delay slots** y el **load delay**.
Verificada contra la ejecución nativa.

</td>
</tr>
<tr>
<td valign="top">

### 🧩 Runtime completo
CPU, COP0, **GTE**, GPU, DMA, IRQ, timers, VBlank de 50/60 Hz, **CD-ROM**, **MDEC**, mando, memory card y una
**BIOS reescrita en C**.

</td>
<td valign="top">

### 🟩 Gráficos por la NV2A
En el Xbox la imagen la dibuja la **GPU NV2A por hardware**: VRAM de 1024×512 como superficie, caché de
texturas, mezclas y combiners.

</td>
<td valign="top">

### 🎬 Videos STR
Decodificador **MDEC** completo (RLE, IDCT y YUV → RGB de 15/24 bits): las películas de introducción se ven.

</td>
</tr>
<tr>
<td valign="top">

### 📦 XBE e ISO
Una carpeta lista para `E:\Games\`, una **XISO** del Xbox o ambas, en un solo clic. Varios juegos a la vez con
**Compilar todos**.

</td>
<td valign="top">

### 🛠️ Compilador integrado
LLVM/clang, `lld-link`, **nxdk**, `cxbe` y `extract-xiso` incluidos en el instalador. Sin `make`, sin `bash`,
sin instalar nada más.

</td>
<td valign="top">

### 📡 Envío por FTP
Manda el juego al Xbox desde la app (UnleashX, XBMC, EvoX, Rocky5…) **sin sobrescribir** las partidas que ya
estén en la consola.

</td>
</tr>
<tr>
<td valign="top">

### 🕹️ Controles a tu gusto
Mapeo botón a botón, presets y combinaciones. Se guarda en `controles.ini`, que también se edita **en el propio
Xbox**.

</td>
<td valign="top">

### 💾 Memory cards `.mcd`
Formato estándar de 128 KB, **compatible con emuladores de PC**: tus partidas van y vienen entre el PC y el Xbox.

</td>
<td valign="top">

### 🖼️ Extracción de recursos
Opcional: texturas **TIM → PNG**, sonidos **VAG/VAB → WAV**, audio **XA → WAV** y música **SEQ → MIDI**.

</td>
</tr>
</table>

<br>

<a id="capturas"></a>
<img src="docs/img/seccion-capturas.svg" width="100%" alt="03 · La aplicación">

Capturas reales de **PSX2XBOX 0.1.0** con un juego de prueba cargado. Así se ve la aplicación: negro y verde
neón como el Xbox clásico, con los colores de los botones de la PlayStation.

<p align="center">
<img src="docs/img/capturas/arranque.png" width="600" alt="Pantalla de arranque de PSX2XBOX">
<br><sub><b>Pantalla de arranque.</b> Carga el traductor, el lector de discos y verifica el compilador integrado.</sub>
</p>

<p align="center">
<img src="docs/img/capturas/juego.png" width="100%" alt="Pestaña Juego con Jackie Chan Stuntmaster cargado">
<br><sub><b>🎮 Juego.</b> Arrastra el disco y PSX2XBOX lo analiza en segundos: ID, región, punto de entrada,
3610 funciones encontradas, el 85,9 % del ejecutable cubierto y todo el contenido del disco.</sub>
</p>

<table>
<tr>
<td width="50%" align="center">
<img src="docs/img/capturas/controles.png" alt="Pestaña Controles">
<br><sub><b>🕹 Controles.</b> Cada botón de la PS1 con su botón del Xbox, la combinación para volver al
dashboard y las memory cards.</sub>
</td>
<td width="50%" align="center">
<img src="docs/img/capturas/compilar.png" alt="Pestaña Compilar">
<br><sub><b>⚙ Compilar.</b> Elige XBE, ISO o ambas, extrae recursos y envía por FTP al terminar. El registro
muestra cada paso.</sub>
</td>
</tr>
<tr>
<td align="center">
<img src="docs/img/capturas/ftp.png" alt="Pestaña Enviar por FTP">
<br><sub><b>📡 Enviar (FTP).</b> IP, usuario y carpetas de destino del Xbox. <code>{titulo}</code> se
sustituye por el nombre del juego.</sub>
</td>
<td align="center">
<img src="docs/img/capturas/toolchain.png" alt="Pestaña Toolchain">
<br><sub><b>🔧 Toolchain.</b> Comprueba que el compilador integrado está completo: clang, lld-link, nxdk, cxbe y
extract-xiso.</sub>
</td>
</tr>
</table>

<br>

<a id="como-funciona"></a>
<img src="docs/img/seccion-como-funciona.svg" width="100%" alt="04 · Cómo funciona">

<img src="docs/img/flujo.svg" width="100%" alt="Flujo: disco de PS1, lectura, análisis, código C, compilación, XBE/ISO y Xbox">

Todo el trabajo pesado ocurre **en tu PC y una sola vez**. Estos son los pasos, con el módulo que se encarga de
cada uno.

### 1. Lectura del disco

📁 [`psx2xbox/core/disc.py`](psx2xbox/core/disc.py)

Abre la imagen en cualquiera de los formatos soportados, detecta el tamaño de sector y recorre el sistema de
archivos **ISO 9660**. En `SYSTEM.CNF` encuentra el ejecutable de arranque, y con él el **ID del juego** y la
**región**. Los datos del CD se copian a `disco.bin`, que en el Xbox lee la unidad de CD-ROM emulada.

### 2. Análisis del código MIPS

📁 [`psx2xbox/core/analyzer.py`](psx2xbox/core/analyzer.py)

Recorre el código desde el punto de entrada siguiendo los saltos, como los recompiladores estáticos modernos:

- 🎯 **Funciones.** Cada destino de `jal` es una función nueva. También lo son las direcciones de código
  construidas con `lui` + `addiu/ori` (punteros a función) y los punteros guardados en datos.
- 🔀 **Tablas de saltos.** Los `jr` que no son retornos se analizan como tablas de saltos (los `switch` de C):
  el patrón clásico `lui/addiu/addu/lw/jr` y también las tablas cuya base se cargó antes en un registro.
- 🧭 **Destinos desconocidos.** Si un salto no se puede resolver, el código generado usará un despacho dinámico.

> [!NOTE]
> **Un ejemplo real.** Con *Jackie Chan Stuntmaster* (`SLUS-00684`), el análisis encuentra **3610 funciones**
> (1096 de ellas a partir de punteros en datos), **161 414 instrucciones** traducibles y **68 tablas de saltos**,
> y cubre el **85,9 %** del ejecutable. Todo en un par de segundos.

### 3. Generación de C

📁 [`psx2xbox/core/codegen.py`](psx2xbox/core/codegen.py)

Cada función MIPS se convierte en una función `void f_XXXXXXXX(void)`. Los registros viven en la estructura
`cpu` del runtime (macro `R(n)`), los saltos internos son `goto` y las llamadas son llamadas de C.

Este es un ejemplo **real**, sacado de un programa de prueba: la rutina que llama a `printf` de la BIOS
(tabla `A0`, función `0x3F`).

<table>
<tr><th>🟦 MIPS R3000A original</th><th>🟩 C generado por PSX2XBOX</th></tr>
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

| 🔍 Detalle | Para qué sirve |
|---|---|
| El destino se guarda en `t` **antes** del delay slot | En el R3000A la instrucción que sigue a un salto se ejecuta siempre, y puede cambiar registros. |
| `CYC(n)` | Cuenta los ciclos de CPU para que timers, VBlank y CD-ROM avancen al ritmo correcto. |
| `CHECK_EVENTS(...)` | En los saltos se atienden las interrupciones pendientes (VBlank, CD, DMA…). |
| `switch` + `goto` | Los destinos conocidos se resuelven dentro de la propia función, sin coste extra. |
| `psx_jump(t, ra0)` | Un destino desconocido lo atiende la BIOS en C, otra función recompilada o el intérprete, que sigue hasta el **retorno real** de la función (`ra0`). |

### 4. Compilación para el Xbox

📁 [`psx2xbox/core/toolchain.py`](psx2xbox/core/toolchain.py)

El C generado se compila junto con el runtime, **en paralelo** y con `clang -target i386-pc-win32
-march=pentium3 -O2`, contra las librerías de **nxdk**. Después `lld-link` enlaza, `cxbe` crea el `default.xbe`
y, si lo pides, `extract-xiso` crea la ISO. Funciona igual en Windows y en Linux, sin `make` ni `bash`.

### 5. Resultado

```text
📁 Jackie Chan Stuntmaster/
├── 🎮 default.xbe      el juego traducido
├── 💿 disco.bin        los datos del CD (los lee la unidad de CD emulada)
├── 🕹️ controles.ini    el mapeo del mando (editable en el propio Xbox)
├── 📄 LEEME.txt
├── 💾 memcard1.mcd     se crea al guardar la primera partida
└── 💾 memcard2.mcd
```

> [!TIP]
> En la **ISO** las partidas se guardan en `E:\UDATA\PSX2XBOX\<ID del juego>`, porque la ISO es de solo lectura.

<br>

<a id="runtime"></a>
<img src="docs/img/seccion-runtime.svg" width="100%" alt="05 · El runtime">

El código recompilado no habla con el hardware del Xbox directamente: lee y escribe en las direcciones de la PS1,
igual que el juego original. El runtime ([`runtime/`](runtime/)) intercepta esos accesos y los convierte en
operaciones del Xbox.

<img src="docs/img/runtime.svg" width="100%" alt="Arquitectura del runtime: código del juego, módulos del runtime y hardware del Xbox">

| Hardware de la PS1 | Archivo | Qué hace |
|---|---|---|
| 🧠 **CPU R3000A + COP0** | [`cpu.c`](runtime/cpu.c), [`interp.c`](runtime/interp.c) | Despacho de llamadas, excepciones, arranque e intérprete de respaldo para overlays y código automodificable. |
| 🗺️ **Memoria** | [`mem.c`](runtime/mem.c) | Mapa de memoria con tabla de páginas. Protege las páginas de código para detectar código que se modifica. |
| 📐 **GTE (COP2)** | [`gte.c`](runtime/gte.c) | Coprocesador 3D completo: división UNR, saturaciones y registro FLAG. |
| 🖼️ **GPU** | [`gpu.c`](runtime/gpu.c), [`gpu_nv2a.c`](runtime/gpu_nv2a.c), [`gpu_soft.c`](runtime/gpu_soft.c) | Decodifica GP0/GP1. En el Xbox dibuja con la NV2A por hardware; en PC, por software para las pruebas. |
| ⏱️ **DMA, IRQ, timers** | [`hw.c`](runtime/hw.c) | Registros de 8/16/32 bits, DICR, timers con sus IRQ y VBlank de 50/60 Hz. |
| 🎮 **SIO0: mando y memory card** | [`hw.c`](runtime/hw.c), [`config.c`](runtime/config.c) | Protocolo del mando y de la memory card, con el pulso **/ACK** y su IRQ 7 para los juegos con driver propio. |
| 💿 **CD-ROM** | [`cdrom.c`](runtime/cdrom.c) | Comandos de libcd y lectura de `disco.bin` (2352/2048) por puerto y por DMA3. |
| 🎬 **MDEC** | [`mdec.c`](runtime/mdec.c) | Videos STR: RLE, IDCT y YUV → RGB de 15/24 bits, por puerto y por DMA0/DMA1. |
| 📟 **BIOS** | [`bios_hle.c`](runtime/bios_hle.c) | Funciones A0/B0/C0 (printf, memcpy, malloc, strtol…), reparto de IRQ, eventos, `InitPad` y memory card por la BIOS. |
| 🔊 **SPU** | [`hw.c`](runtime/hw.c) | Por ahora solo un *stub*: todavía no hay sonido. |
| 🖥️ **Plataforma** | [`plat_xbox.c`](runtime/plat_xbox.c), [`plat_host.c`](runtime/plat_host.c) | Video, mando y tiempo en el Xbox (nxdk), y la versión de PC para las pruebas. |

<p align="center">
<img src="demo_cubo_gte.gif" width="480" alt="Programa de prueba de PS1 recompilado: polígonos con sombreado gouraud">
<br><sub>Programa de prueba de PS1 (GPU + GTE) recompilado a C y ejecutado por el runtime.</sub>
</p>

<br>

<a id="estado"></a>
<img src="docs/img/seccion-estado.svg" width="100%" alt="06 · Estado del proyecto">

| Área | Estado | Notas |
|---|:---:|---|
| Lectura de discos (todos los formatos) | ✅ | Probado |
| Traducción MIPS → C | ✅ | Verificada contra la ejecución nativa |
| CPU y GTE | ✅ | |
| GPU: polígonos, texturas, gouraud, semitransparencia | ✅ | |
| DMA, IRQ, timers, VBlank | ✅ | |
| CD-ROM: comandos de libcd, puerto de datos y DMA3 | ✅ | |
| MDEC y videos STR | ✅ | |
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
| **Jackie Chan Stuntmaster** | `SLUS-00684` | 🧪 En el build de PC llega a jugar el primer nivel: videos de introducción, menú (con el mando detectado), video del prólogo, carga y control del personaje. Sin sonido. Pendiente de confirmar en el Xbox. |

> [!NOTE]
> Los juegos que cargan código adicional desde el CD (**overlays**) ejecutan esa parte con el intérprete
> integrado en lugar del código recompilado. Funcionan, pero esa parte va más lenta.

<br>

<a id="instalacion"></a>
<img src="docs/img/seccion-instalacion.svg" width="100%" alt="07 · Instalación">

### 🅰️ Opción A: instalador de Windows

El instalador `PSX2XBOX-Setup-0.1.0.exe` lleva **todo** dentro: Python, PySide6, Pillow, LLVM, nxdk, `cxbe` y
`extract-xiso`. Se instala, se abre desde el menú Inicio y no hace falta nada más.

Se genera desde este repositorio con [`crear_instalador.bat`](crear_instalador.bat); los pasos están en
[Crear el instalador](#crear-instalador).

### 🅱️ Opción B: desde el código fuente

<details>
<summary><b>📋 Requisitos</b></summary>
<br>

| Componente | Para qué | ¿Obligatorio? |
|---|---|:---:|
| [Python](https://www.python.org/) 3.12 o superior | La aplicación | ✅ |
| [PySide6](https://pypi.org/project/PySide6/) | La interfaz gráfica | ✅ |
| [Pillow](https://pypi.org/project/pillow/) | Exportar PNG (sin ella se usa un exportador propio) | ➖ |
| [LLVM](https://llvm.org/): `clang` y `lld-link` | Compilar para el Xbox | ✅ |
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

1. 📂 La carpeta que elijas en **🔧 Toolchain → Usar otra carpeta de toolchain…**, con `llvm/bin/` y `nxdk/` dentro.
2. 📦 Una carpeta `toolchain/` junto a la aplicación, con esa misma estructura (es la que trae el instalador).
3. 🌐 `clang` y `lld-link` en el `PATH`, y la variable `NXDK_DIR` apuntando a nxdk.

```powershell
# Ejemplo en Windows (PowerShell) para una instalación de desarrollo
$env:PATH = "C:\Program Files\LLVM\bin;$env:PATH"
$env:NXDK_DIR = "C:\nxdk"
python -m psx2xbox
```

> [!WARNING]
> Si al compilar aparece **"Compilador incompleto: falta …"**, la aplicación no encuentra alguna de esas
> herramientas. La pestaña **🔧 Toolchain** muestra qué falta y permite volver a verificar.

<br>

<a id="uso"></a>
<img src="docs/img/seccion-uso.svg" width="100%" alt="08 · Uso">

| Paso | Qué hacer |
|:---:|---|
| **1** | Abre **PSX2XBOX**. Verás la pantalla de arranque y después la ventana principal. |
| **2** | **Arrastra tu juego** a *"Arrastra aquí tus juegos de PS1"* o pulsa *Buscar archivos…*. Puedes añadir varios y usar **Compilar todos**. |
| **3** | Revisa la pestaña **🎮 Juego** y escribe el **título** con el que aparecerá en el dashboard del Xbox. |
| **4** | Si quieres, cambia los botones en **🕹 Controles**. |
| **5** | En **⚙ Compilar** elige **XBE**, **ISO** o **ambas** y pulsa **COMPILAR PARA XBOX**. Copia la carpeta del juego a `E:\Games\` o usa **📡 Enviar (FTP)**. |

| Pestaña | Qué encontrarás |
|---|---|
| 🎮 **Juego** | ID del disco, región, ejecutable, punto de entrada, funciones encontradas, cobertura del análisis y el contenido completo del disco. |
| 🕹 **Controles** | Presets y mapeo botón a botón, el stick izquierdo como cruceta, la combinación de salida y las memory cards. |
| ⚙ **Compilar** | Formato de salida, extraer recursos y enviar por FTP al terminar. Barra de progreso, registro y botón para abrir la carpeta del build. |
| 📡 **Enviar (FTP)** | IP, puerto (21), usuario y contraseña (`xbox` / `xbox` por defecto), carpeta para el XBE (`/E/Games/{titulo}`) y para las ISO (`/F/ISOs`). |
| 🖼 **Recursos** | Extraer texturas, sonidos, audio XA y música del disco sin compilar el juego. |
| 🔧 **Toolchain** | Estado del compilador integrado: qué herramientas hay y cuáles faltan. |
| ★ **Créditos** | Autoría, componentes de terceros y aviso legal. |

<br>

<a id="xbox"></a>
<img src="docs/img/seccion-xbox.svg" width="100%" alt="09 · En el Xbox">

> [!IMPORTANT]
> Necesitas un **Xbox con softmod o modchip** y un dashboard con FTP (UnleashX, XBMC, EvoX, Rocky5…).
> La ISO también se puede probar en el emulador **xemu**.

### 🕹️ Controles por defecto

<img src="docs/img/controles.svg" width="100%" alt="Controles por defecto: Cruz=A, Círculo=B, Cuadrado=X, Triángulo=Y, L1=Blanco, R1=Negro, L2=LT, R2=RT, Start=Start, Select=Back, cruceta y stick izquierdo, L3/R3=clic de los sticks. Volver al dashboard: Back+Start+LT+RT">

🚪 **Volver al dashboard:** <kbd>Back</kbd> + <kbd>Start</kbd> + <kbd>LT</kbd> + <kbd>RT</kbd> a la vez.

### 📝 `controles.ini`

Cada juego lleva su `controles.ini`, que se puede editar directamente en el disco duro del Xbox. Una acción
puede usar varios botones: `A+B` (todos a la vez) o `A,B` (cualquiera de ellos).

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

- `memcard1.mcd` y `memcard2.mcd` se guardan en la carpeta del juego, en el formato `.mcd` estándar de 128 KB.
  Son **compatibles con emuladores de PC**, así que puedes llevar tus partidas en los dos sentidos.
- Al reenviar un juego por FTP, las memory cards que ya están en el Xbox **no se sobrescriben**.

<br>

<a id="desarrollo"></a>
<img src="docs/img/seccion-desarrollo.svg" width="100%" alt="10 · Para desarrolladores">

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
├── runtime/                   runtime en C que corre en el Xbox
├── tests/                     programas de PS1 propios, disco de prueba y batería de pruebas
├── packaging/windows/         lanzador, instalador NSIS y script de empaquetado
├── docs/                      imágenes de este README y el script que las genera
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
> Para compilar los programas de PS1 hace falta un `clang` con soporte **MIPS**. El LLVM oficial para Windows
> no lo trae; en Windows sirve el `clang` de **MSYS2 (ucrt64)**:
> ```bash
> PATH="/c/msys64/ucrt64/bin:$PATH" PYTHONUTF8=1 python tests/run_tests.py
> ```

<a id="depurar"></a>

### 🐞 Depurar un juego en el PC

El runtime también se compila para PC (`plat_host.c` y la GPU por software) y ejecuta el juego recompilado sin
Xbox, guardando fotogramas para ver qué pasa. Sirve el [`runtime/Makefile.host`](runtime/Makefile.host):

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

<a id="crear-instalador"></a>

### 📦 Crear el instalador

1. Instala **Python 3** para Windows, **LLVM** para Windows y **NSIS**, y ten **nxdk** compilado (por defecto en
   `C:\nxdk`).
2. Si alguna ruta no es la habitual, edítala al principio de [`crear_instalador.bat`](crear_instalador.bat)
   (`PY_DIR`, `LLVM_DIR`, `NSIS_DIR`, `NXDK_DIR`, `TOOLS_DIR`, `WHEELS_DIR`).
3. Haz doble clic en `crear_instalador.bat`. Revisa qué hay y qué falta, descarga PySide6 y Pillow si no están y
   llama a [`packaging/windows/build_installer.py`](packaging/windows/build_installer.py).
4. El instalador queda en `packaging/windows/build/PSX2XBOX-Setup-0.1.0.exe`.

### 🎨 Imágenes de este README

Los banners, las cabeceras y los diagramas son SVG generados con los colores de
[`psx2xbox/gui/theme.py`](psx2xbox/gui/theme.py) y la fuente Orbitron de la app. Para regenerarlos:

```bash
python -m pip install fonttools
python docs/generar_imagenes.py
```

<br>

<a id="hoja-de-ruta"></a>
<img src="docs/img/seccion-hoja-de-ruta.svg" width="100%" alt="11 · Hoja de ruta">

- [x] Lectura de discos en todos los formatos habituales
- [x] Recompilador MIPS → C con tablas de saltos y despacho dinámico
- [x] CPU, GTE, GPU, DMA, timers e IRQ
- [x] CD-ROM de datos, MDEC y videos STR
- [x] Mando y memory card (con /ACK), BIOS en C
- [x] XBE, ISO, FTP e instalador de Windows
- [x] Dibujado con la GPU NV2A del Xbox
- [ ] 🔊 **CD-ROM:** audio CD-DA y XA-ADPCM (hoy esos sectores se saltan)
- [ ] 🎵 **SPU:** 24 voces ADPCM + reverb con salida de audio del Xbox
- [ ] 📟 **Kernel:** archivos por la BIOS (`cdrom:` y `bu00:`), hilos, `_bu_init` (A0:70)
- [ ] 🟩 **GPU NV2A:** bit de máscara al dibujar (E6 bit 1) con stencil y copias VRAM → VRAM en la GPU
- [ ] 🎮 Pruebas en un Xbox real

<br>

<a id="faq"></a>
<img src="docs/img/seccion-faq.svg" width="100%" alt="12 · Preguntas frecuentes">

<details>
<summary><b>¿Necesito una BIOS de PlayStation?</b></summary>
<br>
No. PSX2XBOX trae una BIOS reescrita en C (<code>runtime/bios_hle.c</code>) que atiende las llamadas A0/B0/C0, el
reparto de interrupciones, los eventos, el mando y la memory card.
</details>

<details>
<summary><b>¿Por qué un juego va más lento en algunas partes?</b></summary>
<br>
Las partes que se cargan desde el CD durante la partida (overlays) o el código que se modifica a sí mismo no se
pueden recompilar de antemano, y las ejecuta el intérprete integrado.
</details>

<details>
<summary><b>¿Por qué no se oye nada?</b></summary>
<br>
La SPU (el chip de sonido) y el audio CD-DA y XA todavía no están implementados. Es la próxima fase del proyecto.
</details>

<details>
<summary><b>He actualizado PSX2XBOX. ¿Tengo que volver a convertir mis juegos?</b></summary>
<br>
Sí. Cada <code>default.xbe</code> lleva dentro el runtime y el código generado por la versión con la que se creó,
así que las correcciones nuevas solo llegan a los juegos convertidos de nuevo.
</details>

<details>
<summary><b>¿Puedo probarlo sin un Xbox?</b></summary>
<br>
Sí: la ISO del Xbox se puede abrir en el emulador <b>xemu</b>. Para depurar, el runtime también se compila para PC
(ver <a href="#depurar">Depurar un juego en el PC</a>).
</details>

<details>
<summary><b>¿Puedo compartir los juegos que convierto?</b></summary>
<br>
No. Los builds de juegos comerciales contienen el código y los datos del juego original. Úsalos solo con tus
propias copias y no los distribuyas.
</details>

<br>

<a id="legal"></a>
<img src="docs/img/seccion-legal.svg" width="100%" alt="13 · Legal y licencia">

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
| Python | Python Software Foundation License |
| Qt 6 y [PySide6](https://doc.qt.io/qtforpython-6/) | GNU LGPL v3 |
| Pillow | MIT-CMU (HPND) |
| Fuente Orbitron | SIL Open Font License 1.1 |

La documentación técnica **psx-spx** (Martin Korth y la comunidad) se usó como referencia para reproducir el
hardware de la PlayStation.

<br>

<img src="docs/img/pie.svg" width="100%" alt="PSX2XBOX, desarrollado por raterito66">
