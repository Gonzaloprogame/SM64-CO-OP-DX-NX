# Estado del port

Leyenda: **Verificado** = comprobado con una prueba automática o de compilación en
este repositorio. **Pendiente de hardware** = implementado y compila, pero no se ha
ejecutado en una Switch ni en un emulador. **No implementado** = aún no existe.

| Fase | Estado | Detalle |
|---|---|---|
| 1. Auditoría | Verificado | `docs/FEASIBILITY.md` |
| 2. Arquitectura | Verificado | upstream fijado (v1.5.1, `8cd6e59`) + `port/overlay` + `port/patches` |
| 3. Entorno | Verificado | `scripts/build.sh` compila en Docker (`devkitpro/devkita64`). Lua 5.3, libjuice 1.6.2 y coopnet compilan para AArch64 con parches propios en `deps/patches` |
| 4. Motor | Verificado (compila y enlaza) / Pendiente de hardware (ejecución) | `sm64coopdx.nro` (~58 MB) sin símbolos sin resolver; `scripts/verify_nro.py` valida la cabecera, el NACP y el icono |
| 5. Controles/gráficos | Confirmado en consola: gráficos, controles y audio ("funciona todo excepto el online"). Audio propio de los mods (miniaudio): mudo hasta la 0.2.3; mezclado con el audio del juego desde la 0.2.4, verificado en emulador y **confirmado en consola**. Arranque con antialiasing guardado: corregido en 0.2.1, confirmado en consola. Imagen con antialiasing: verificada en emulador, pendiente de consola | GLES2 vía Mesa/EGL, pantalla completa al tamaño de la pantalla, mando activo = el último que pulsa un botón, teclado del sistema (swkbd) en los campos de texto, chat en R3. Antialiasing (MSAA) con un framebuffer propio, hasta 4x (ver "Vídeo" abajo) |
| 6. Multijugador en red | No funcionaba en consola (0.1.x). Corregido y verificado en emulador; con la 0.2.1 el usuario informa de que funciona en consola (falta detallar modos: CoopNet/directa, anfitrión/unirse, PC/Switch). Unirse a una sala con un mod que no estaba en la caché cerraba el juego (0.2.1/0.2.2): corregido en la 0.2.3 y **confirmado en consola** (se une a una sala con el mod "Speedrun Timer Reworked", el mod funciona y juega con otro jugador en el mismo nivel) | Conexión directa: sockets IPv4 (la Switch no tiene IPv6). CoopNet: varias correcciones en libcoopnet/libjuice. Pruebas `port/tests/net` con el código de red real (ver abajo) |
| 6. Inalámbrico local (LDN) | No implementado | Investigado: LDN da direcciones IPv4 utilizables con sockets; falta el transporte |
| 6b. Cooperativo en la misma consola | No implementado (el usuario no lo necesita: aparcado) | El motor solo admite un jugador local por instancia; requiere cambios en el motor y el protocolo (ver FEASIBILITY §5) |
| 7. Optimización | Confirmado en consola: **60 FPS estables** con el límite de FPS del juego configurable (informe del usuario, 0.2.6) | Objetivo inicial 30 FPS. Primera medida en consola (0.2.3): 30 FPS en el exterior del castillo, 2 jugadores en línea, pantalla de la consola (con el límite por defecto). Después el usuario confirma 60 FPS estables al subir el límite. Falta medir Bob-omb Battlefield con 4 jugadores y en dock. No se ha tocado el reloj de la CPU/GPU |
| 8. Instalador | Verificado (lógica) / Confirmado en consola (instalar) / Icono del menú HOME: **confirmado en consola** (0.2.6) | 280 comprobaciones del núcleo (ROM, hashes, manifiesto, instalar/actualizar/reparar/desinstalar, cifrado y paquetes del icono HOME) pasan en el host con ASan/UBSan; el `.nro` compila sin avisos y `verify_nro.py --payload` comprueba el SHA-1 de los 413 archivos embebidos |
| 9. Pruebas | En curso (host: instalador, shaders GLES; emulador: red directa y CoopNet) | Checklist en `docs/TESTING.md` para ejecutar en hardware |
| 10. Distribución | Verificado | `scripts/build.sh package` genera los ZIP y `SHA256SUMS.txt` |

## Icono del menú HOME (0.2.5)

El instalador crea en la consola una aplicación instalada ("SM64 Co-op DX",
`050B81EEA266B000`) cuyo programa es un *forwarder*: abre
`/switch/sm64coopdx/sm64coopdx.nro` en modo aplicación (toda la memoria).

* **Forwarder** (`port/forwarder`): nx-hbloader 2.4.5 (licencia ISC) con tres cambios
  marcados `forwarder:` en el código: carga el juego (o el instalador si falta el
  juego) en lugar de hbmenu, respeta `envSetNextLoad`, y al salir el programa sin pedir
  otro termina el proceso (vuelve al menú HOME) en lugar de abrir hbmenu.
* **Paquete** (`installer/source/core/forwarder.c`, `nca.c`, `crypto.c`, C portable):
  NCA de programa (PFS0 con `main` + `main.npdm`, hashes SHA-256 por bloques), de control
  (RomFS + IVFC con `control.nacp` y el icono en los 16 idiomas) y de metadatos (CNMT).
  Secciones sin cifrar; la cabecera de cada NCA va cifrada con AES-XTS usando el
  `header_key` de la propia consola (`/switch/prod.keys`). **El proyecto no contiene
  ninguna clave**; las pruebas usan claves aleatorias. Firmas a cero: la consola necesita
  sigpatches, como con cualquier forwarder.
* **Instalación** (`installer/source/home.c`): comprueba la clave descifrando el
  principio de archivos del sistema (ncm, BuiltInSystem); registra las tres NCA en la SD
  (placeholder → escribir → registrar), guarda los metadatos (base de datos de contenido
  de la SD) y añade el registro de la aplicación con ns (comandos 16 y 404 de
  `IApplicationManagerInterface`, que libnx no envuelve). Quitar: ns
  `DeleteApplicationCompletely` más limpieza de restos.

Verificado:

* Cifrado: AES-128 (FIPS-197), SHA-256 (FIPS 180-4) y AES-XTS con el tweak de Nintendo
  contra una implementación independiente (Python `cryptography`).
* hactool (implementación independiente) con una clave de prueba: abre las tres NCA,
  todos los hashes (superbloque, tabla PFS0, niveles IVFC 0-5) son correctos y los
  archivos extraídos son idénticos a los originales; detecta el NPDM. Un script aparte
  comprueba el NACP, el CNMT (hashes, tamaños, ID de contenido) y los metadatos para ncm.
* Ryujinx (con otra carpeta de datos y la clave de prueba; el `prod.keys` principal
  sigue vacío), con comprobación de integridad del sistema de archivos activada: carga el
  `.nsp`, muestra "SM64 Co-op DX v1.5.1 [050b81eea266b000]", arranca el forwarder y este
  abre el juego (`log.txt`: `executable: /switch/sm64coopdx/sm64coopdx.nro`,
  `memory: 3285 MB (application mode)`).
* Forwarder: si falta el juego abre el instalador; un programa que pide cargar otro
  (`envSetNextLoad`) lo encadena (`port/tests/forwarder`).
* Instalador en Ryujinx: pantalla, estado de la clave y *Only save it as an .nsp file*;
  el `.nsp` construido en el emulador es **idéntico byte a byte** al de la herramienta de
  PC con la misma clave.

Primera prueba en consola (0.2.5): la clave, la escritura de las tres NCA en la SD y la
base de datos de contenido funcionaron; falló el último paso, *Adding the icon to the
HOME menu failed: error 2001-0114 (0xe401)* (handle no válido). Causa: desde el firmware
3.0.0, `nsGetServiceSession_ApplicationManagerInterface()` de libnx es una sesión vacía;
`IApplicationManagerInterface` hay que pedirla con `nsGetApplicationManagerInterface()`.
Los tres comandos enviados directamente (16, 27 y 404) usaban la sesión vacía; las
funciones de libnx (borrar la aplicación, listar registros) no estaban afectadas. Al
fallar, el instalador deshizo lo escrito. Corregido en la 0.2.6 y **confirmado en consola**: el icono se
añade al menú HOME y abre el juego ("funciona genial").

Sin verificar en emulador (Ryujinx no implementa ncm, el servicio de contenido): el registro en el
sistema (*Add the icon*) y *Remove the icon*. En Ryujinx terminan con un error
controlado, sin cerrarse. Tampoco se puede ver en el emulador la vuelta al menú HOME al
salir del juego (Ryujinx congela la imagen al terminar cualquier programa).

También en la 0.2.5: **salir del instalador con + o con *Exit* lo cerraba con un error**
(acceso a la dirección 0). Se cerraba la RomFS antes que la fuente de la interfaz, que es
un archivo de la RomFS. Encontrado al probar el forwarder; corregido y comprobado en
Ryujinx.

## Pruebas en consola real

* 0.1.0 (primera prueba de usuario): el juego se cerraba con "Se ha cerrado el programa
  a causa de un error" al encontrar la ROM y dejaba un `baserom.us.z64` de 0 bytes.
  Causa (reproducida en Ryujinx): `std::filesystem::copy_file` llama a `fchmod`, que
  newlib/libnx no implementan (ENOSYS); crea el destino vacío y lanza una excepción no
  capturada. Corregido con una copia por stdio (archivo temporal + renombrar) que además
  sustituye un `baserom.us.z64` de tamaño incorrecto. Confirmado en consola: la ROM se
  acepta y la carga (DynOS, mods) termina.
* Segunda prueba: error fatal tras la carga, sin el motivo en `log.txt`. Causa del log
  vacío: el sistema de archivos de la Switch no permite abrir un archivo dos veces para
  escritura, así que la redirección de stderr fallaba (en emuladores sí funciona).
  Corregido: stdout y stderr se redirigen por la tabla devoptab a un único descriptor
  (probado en Ryujinx, también desde otros hilos).
* Tercera prueba: el log mostró el motivo: "fragment shader compilation failed". El
  bloque de efectos de shader que sm64coopdx añade a la geometría del nivel
  (`world_geometry`) no es GLSL ES 1.00 válido: `float - 2` (sin conversión implícita
  int→float), `vec3 * int` y el parámetro `filter` (palabra reservada). Corregido en
  `gfx_opengl.c` (bajo `TARGET_SWITCH`). Verificado con `port/tests/shaders`: compila los
  shaders con el generador real del juego en Mesa GLES 2 (mismo compilador GLSL que la
  Switch; reproduce exactamente el error de la consola). Confirmado en consola: el juego
  llega al menú principal, con el nivel del castillo renderizado de fondo y la interfaz
  DJUI (selección de idioma) visible, incluidos caracteres japoneses.
* Cuarta prueba: controles, audio y el resto funcionan; el juego en línea no. Causas
  encontradas (ver "Red" más abajo); corregidas en la 0.2.0, pendiente de confirmar en
  consola.
* Quinta prueba (0.2.0): error fatal 2-0000 al arrancar, "Could not create the game
  window: Could not create GLES window surface". Reproducido en Ryujinx con la opción
  de antialiasing activada (`msaa` distinto de 0 en `user/sm64config.txt`); es la única
  causa encontrada que da este error, y no depende de los cambios de red de la 0.2.0.
  Corregido en la 0.2.1 (ver "Vídeo" abajo). Confirmado en consola: con la 0.2.1 y la
  misma configuración el juego arranca y llega al menú. Falta confirmar que el
  antialiasing se ve bien (4x y 2x).
* Sexta prueba (0.2.1): el usuario informa de que el juego en línea "parece que
  funciona". Pendiente de saber qué modos se probaron (CoopNet o conexión directa,
  anfitrión o unirse, con PC o con otra Switch) y de recibir `log.txt`.
* Séptima prueba (0.2.1): la pantalla genérica del sistema "Se ha cerrado el programa
  a causa de un error" (un fallo de memoria o similar en el código, no el error propio
  del juego). El usuario lo describió como "al salir de una partida en línea" (CoopNet,
  alojando él). **Causa encontrada** con el informe de Atmosphère y una captura del
  último frame: el fallo ocurre al **unirse** a una sala de CoopNet con un mod que no
  estaba en la caché de mods (en la captura, "Uniéndose" y el mod "Speedrun Timer
  Reworked"), no al salir. Ver "Fallo al unirse a una sala con mods" abajo; corregido en
  la 0.2.3.
* Octava prueba (0.2.3): foto de la consola en una partida en línea: la Switch se ha unido
  a una sala con el mod "Speedrun Timer Reworked" (se ven su cronómetro y su mejor
  tiempo), hay otro jugador en el mismo nivel con su nombre encima y el contador marca
  30 FPS en el exterior del castillo. Confirma la corrección de la séptima prueba.
* Antes de tener el informe se revisó el camino de salida, sin encontrar fallos (sigue
  siendo válido):
  * CoopNet al salir: el cliente se destruye en el frame siguiente (`coopnet_update`),
    lo que cierra los agentes de libjuice y su hilo. Todas las llamadas a callbacks del
    juego comprueban NULL, y este camino ya pasaba en `coopnettest` (Ryujinx).
  * CoopNet como anfitrión (lo que hacía el usuario): `coopnettest` tiene ahora un modo
    "host" que reproduce la salida del juego: avisar de que se va,
    `ns_coopnet_shutdown` (con los callbacks a NULL) y `network_update_coopnet` en cada
    frame. Después vuelve a alojar. En Ryujinx pasa entero, sin fallos y con dos sesiones
    seguidas: el PC se une, hay datos en los dos sentidos, recibe "leaving" y el cliente
    de la Switch se destruye. La causa debe de estar en otra parte de `network_shutdown`
    (Lua, mods, DynOS…) o en algo que el emulador no reproduce.
  * Conexión directa: solo cierra el socket.
  * Audio de mods (miniaudio, lo usa p. ej. el modo Arena): en la Switch solo existía el
    backend nulo. Iniciar y parar el motor tres veces seguidas funciona en Ryujinx, así
    que no parecía la causa; el audio propio de los mods no sonaba (corregido en la 0.2.4,
    ver "Audio de los mods" abajo).

## Pruebas en emulador (Ryujinx 1.4.0, renderizado por software)

Ryujinx necesita un `prod.keys` para arrancar; con un archivo vacío carga homebrew
(sin firmware del sistema). No sustituye a la consola real.

* Juego: arranca, inicializa libnx (modo aplicación, 3285 MB, sockets OK), dibuja con
  GLES el logo y la fuente DJUI y muestra la pantalla "No ROM found" a ~58 FPS. Sin
  ROM no se puede probar más allá.
* Instalador: menú, detección de payload/ROM/espacio, confirmación sin ROM, barra de
  progreso, instalación completa; los archivos de la SD emulada son idénticos al
  payload, se escribe el manifiesto y no quedan `.tmp`. Desinstalar conservando datos
  borra el juego y mantiene `user/` (partida y configuración) intacto.
* Encontrado y corregido gracias al emulador: `log.txt` vacío (búfer completo), el
  instalador dependía de la fuente del sistema (ahora DejaVu Sans incluida), el
  diálogo de desinstalar empezaba en una opción destructiva y daba la vuelta, y
  el desinstalador llamaba a `rmdir` sobre carpetas no vacías (Ryujinx fallaba).

## Vídeo: antialiasing (MSAA)

* Causa del error de la quinta prueba: el menú de sm64coopdx ofrece antialiasing
  porque el driver informa de `GL_MAX_SAMPLES` = 8, y el juego pedía entonces una
  ventana multisample. La EGL de la Switch (Mesa) solo tiene 7 configuraciones de
  ventana, todas sin multisample, así que la ventana no se puede crear y el juego se
  cierra en cada arranque mientras la opción siga guardada.
* Corrección (0.2.1, `gfx_sdl.c` y `gfx_opengl.c` bajo `TARGET_SWITCH`): la ventana se
  crea siempre sin multisample. Con el antialiasing activado, cada frame se dibuja en
  un framebuffer multisample propio (renderbuffers de color RGBA8 y profundidad de 24
  bits) y al final del frame se resuelve en la ventana con `glBlitFramebuffer`. Se
  vuelve a crear si cambia el tamaño de la ventana (modo portátil/TV). Si el
  framebuffer no se puede crear (por ejemplo, sin memoria), se sigue sin antialiasing
  en vez de cerrarse. El nivel se lee al arrancar, como en las demás plataformas (el
  menú ya avisa de que hay que reiniciar).
* Máximo 4x: en Ryujinx el resultado de 8x sale mal (la imagen ocupa 1/4 del ancho y
  1/2 del alto) y a 1080p 8x necesita unos 130 MB y mucho más ancho de banda del que
  tiene la Tegra X1. Un valor guardado de 8x o 16x usa 4x; el menú ofrece Off, 2x y 4x.
* Verificación (`port/tests/gfx/egltest.c`, en Ryujinx):
  * SDL con multisample 2x, 4x, 8x y 16x: falla con el mismo mensaje que en la consola.
    Sin multisample funciona, también justo después de un intento fallido.
  * EGL: 7 configuraciones, 0 con muestras. `eglChooseConfig` no encuentra ninguna
    para 2x a 16x.
  * Ruta del juego: un triángulo dibujado directamente en la ventana tiene 0 píxeles de
    borde intermedios; dibujado en el framebuffer 4x y resuelto, tiene 512 (bordes
    suavizados, comprobado también a la vista).
  * El juego (0.2.1) con `msaa` 0, 4, 8 y 16 arranca y dibuja la pantalla "No ROM
    found" a pantalla completa (el framebuffer 4x se crea a 1920x1080).
  * Con 2x la imagen sale comprimida a la mitad del ancho en Ryujinx. Es el mismo
    problema del emulador al resolver 2x y 8x (4x sale bien). En la consola no se ha
    probado; si pasa, el menú sigue visible para cambiarlo.

## Fallo al unirse a una sala con mods (0.2.3)

* Informe de Atmosphère de la séptima prueba (build ID `df219df9…`, la 0.2.1),
  traducido con `scripts/symbolize.py`:
  `strchr` ← `FindDevice` ← `_stat_r` ← `fs_sys_get_modified_time` (fs.c:369) ←
  `mod_activate` (mod.c:156) ← `mods_activate` ← `network_receive_join` ←
  `coopnet_on_receive` ← `coopnet_update` ← `network_update` ← `produce_one_frame`.
  Lectura en la dirección 0 con X0 = 0 (la ruta) y X1 = 0x3a (`':'`).
* Causa, en el código original de sm64coopdx: al terminar de descargar los mods de la
  sala, `mod_activate()` pide la fecha de cada archivo (`fs_sys_get_modified_time`)
  **antes** de que `mod_cache_add()` le asigne la ruta (`file->cachedPath`). Para un mod
  recién descargado que se guarda en la caché, la ruta aún es NULL y se llama a
  `stat(NULL)`. En Linux, glibc devuelve -1 (EFAULT) y la fecha queda en 0; en Windows
  `GetFileAttributesExA(NULL)` también falla sin más. En la Switch, newlib busca el
  dispositivo de la ruta (`sdmc:`, …) con `strchr(ruta, ':')` y el programa se cae.
* A quién afecta: a quien **se une** a una sala con al menos un mod que no tenga en la
  caché. Al anfitrión no (sus mods locales tienen la ruta desde que se cargan) ni a las
  salas sin mods (por eso el juego en línea "funcionaba"). Se repetía en cada intento:
  el fallo llega antes de guardar el mod en la caché, así que se volvía a descargar.
* Corrección (`port/overlay/src/pc/switch/switch_libc_compat.c` y `Makefile.patch`): el
  juego se enlaza con `-Wl,--wrap` para `stat`, `fopen`, `open`, `opendir`, `mkdir`,
  `rmdir`, `remove`, `unlink`, `rename`, `access` y `chdir`. Con una ruta NULL
  devuelven el mismo error que glibc (-1 o NULL, `errno` = EFAULT); cualquier otra ruta
  pasa sin cambios a newlib. Así el juego se comporta como en Linux en este caso y en
  cualquier otro sitio que dependa de lo mismo, sin tocar los archivos originales. Las
  primeras 16 rutas NULL se anotan en `log.txt` con la dirección de quien llamó
  (`switch: stat() got a NULL path, … (call from sm64coopdx + 0x…)`), para poder
  encontrarlas con `symbolize.py`.
* Verificación (`port/tests/libc`, en Ryujinx):
  * `libctest_nowrap.nro` (sin la corrección) llama a `stat(NULL)` como la 0.2.1 y falla
    igual que en la consola: PC en `strchr`, LR en `FindDevice`, X0 = 0, X1 = 0x3a.
  * `libctest.nro` (con la corrección): 34 comprobaciones, 0 fallos. Las 11 funciones
    con ruta NULL devuelven el error de glibc; `fs_sys_get_modified_time(NULL)` devuelve
    0; con rutas reales todo sigue funcionando (crear carpeta, escribir, `stat`,
    `access`, leer, renombrar, listar, borrar). Las direcciones anotadas en el registro
    se traducen a las líneas correctas del test.
  * El juego 0.2.3 enlaza todas las llamadas a `stat` del juego a través del envoltorio
    (0 llamadas directas; `fs_sys_get_modified_time` llama a `__wrap_stat`) y arranca en
    Ryujinx como antes.
  * Unirse de verdad a una sala con mods no se puede probar aquí (hace falta la ROM para
    pasar del menú). **Confirmado en consola** con la 0.2.3 (octava prueba).

## Audio de los mods (0.2.4)

* Los mods cargan sus propios sonidos y músicas con miniaudio (`audio_stream_load`,
  `audio_sample_load`, …; p. ej. Arena pone música propia en los mapas Spire, Rainbow y
  City y quita la del juego). En PC miniaudio abre su propio dispositivo de salida. En la
  Switch no tiene backend para la consola (solo el nulo, que no suena) y SDL, que usa el
  audio del juego, no permite abrir un segundo dispositivo de salida en la consola. Hasta
  la 0.2.3 el audio de los mods no sonaba (en esos mapas de Arena no había música).
* Corrección (`port/overlay/src/pc/switch/switch_mod_audio.c`, parches de
  `smlua_audio_utils.c` y `pc_main.c` bajo `TARGET_SWITCH`):
  * El motor de miniaudio se crea sin dispositivo, al formato de salida del juego
    (32 kHz estéreo); miniaudio convierte cada sonido a ese formato.
  * Un hilo propio hace de dispositivo: lee del motor y mantiene ~40 ms decodificados en
    un búfer circular sin bloqueos (`ma_pcm_rb`). Decodifica en ese hilo, como en PC el
    hilo del dispositivo, así que los avisos de fin de sonido llegan desde fuera del hilo
    principal, como espera el código original. Va en otro núcleo de la CPU (el 1) si el
    proceso puede usarlo: no quita tiempo al hilo principal del juego.
  * `buffer_audio()` suma el audio de los mods al del juego, con recorte a ±32767, justo
    antes de entregarlo a SDL, después del volumen general (los sonidos de los mods ya lo
    incluyen, como en PC). Con el audio del juego silenciado, el de los mods se consume
    igual para que no se desfase.
  * Si una mezcla no encuentra bastante audio decodificado, esa parte queda en silencio
    solo para los mods, se anota en `log.txt` (`mod audio: mixed X of Y frames`) y el hilo
    pasa a decodificar más por adelantado (8 ms más cada vez, hasta 80 ms).
* Diferencias con PC: el audio de los mods suena ~40 ms más tarde que en PC (lo que va
  decodificado por adelantado) y va al ritmo del audio del juego. Si el juego va por
  debajo de 30 FPS, el audio del juego se entrecorta y el de los mods con él.
* Verificación (`port/tests/audio/modaudiotest.nro`, en Ryujinx): usa el miniaudio del
  juego tal cual y repite el camino del juego: dispositivo SDL como `audio_sdl.c`, un
  ciclo cada 1/30 s, tamaños de búfer como `buffer_audio()` y carga de sonidos como
  `smlua_audio_utils.c`. 118 comprobaciones, 0 fallos (en tres ejecuciones):
  * Suma exacta: un sonido constante de 0,25 añade exactamente 8191 durante exactamente
    sus 3200 frames; con 30000 de base se recorta a 32767 y con -30000 a -32768.
  * Ogg Vorbis (44,1 kHz estéreo), MP3 (48 kHz mono) y AIFF (22,05 kHz estéreo), los
    tres formatos que admiten los mods: suenan a su frecuencia exacta (FFT del audio
    mezclado: 440,00 / 660,00 / 880,00 Hz), con el nivel esperado (11671 y 10999 frente a
    11585 de un seno a media escala), duran lo que deben (1,500 s) y después hay silencio.
    Retardo medido entre empezar un sonido y oírse en la mezcla: 6–40 ms.
  * Tres reproducciones superpuestas de un sample (copias como en `audio_sample_play`):
    el aviso de fin de cada copia llega desde el hilo lector, no desde el principal.
  * Con el audio del juego silenciado, una música de 1,5 s termina a su tiempo.
  * Tres ciclos de iniciar, reproducir y parar (cada vez que se entra en una partida y se
    sale), con el hilo lector en el núcleo 1.
  * Las tres músicas reales de Arena (`city.ogg`, `rainbow.ogg`, `snow.ogg`) suenan.
  * Por qué no basta con abrir otro dispositivo: con el del juego abierto, SDL rechaza un
    segundo dispositivo de salida («Audio device already open»; el controlador de audio
    de SDL para la Switch es el mismo en el emulador y en la consola).
  * Mezclas cortas: 2 en la ronda de calentamiento (primera vez que se usa cada
    decodificador), 0–1 en la primera ronda y 0 en las demás y con las músicas de Arena.
    Se atribuyen al emulador (traduce el código la primera vez y comparte 4 núcleos del PC
    con su compilador y su renderizado por software); la prueba admite hasta 2 por ronda.
    En la consola deberían ser 0: `log.txt` las anota si las hay.
  * El juego 0.2.4 enlaza las llamadas en su sitio (`audio_load_internal` →
    `switch_mod_audio_engine_init`, `buffer_audio` → `switch_mod_audio_mix`, también el
    caso silenciado) y arranca en Ryujinx como antes.
  * No probado: el audio de mods dentro del juego (hace falta la ROM para pasar del menú).

## Informe de fallos (0.2.2)

* `port/overlay/src/pc/switch/switch_crash.c`: manejador de excepciones de libnx
  (`__libnx_exception_handler`, con una pila propia de 32 KB). Si un hilo del juego
  falla (acceso a memoria inválido, instrucción no definida, …), escribe en `log.txt` el
  tipo de excepción, el hilo, PC/LR/SP/FP, la dirección accedida (FAR), los registros
  X0–X28, la cadena de marcos (backtrace) y las direcciones de código que hay cerca del
  puntero de pila. Después el sistema cierra el programa como antes.
* Escribe sin stdio, malloc ni cerrojos (el fallo puede ocurrir con ellos tomados) y
  hace `fsync` al terminar. Las direcciones salen como `sm64coopdx + 0x<offset>`, el
  mismo formato que Atmosphère.
* `scripts/symbolize.py <log.txt|informe de Atmosphère> <sm64coopdx.elf>` traduce esas
  direcciones a función, archivo y línea. Hace falta el `.elf` exacto de la versión que
  falló: se guardan en `build/symbols/` (no van en el repositorio por tamaño: ~100 MB).
  * 0.2.1: build ID `df219df9066a998c623b971f95e8c2ae0733cf89`.
  * 0.2.2: build ID `1343fc2103e1981417d2de9bf6eb596f1de64dfc`.
  * 0.2.3: build ID `82f57e55b636e3c547c2e87fd587badb35f04dff`.
  * 0.2.4: build ID `7fd29bd590adf3dc293fd30dc3ec421275e70038`.
* `log.txt` empieza ahora con la versión: `sm64coopdx v1.5.1, Switch port 0.2.2`.
* Verificación (`port/tests/crash`, en Ryujinx): con los registros de una cadena de
  llamadas conocida, el informe se escribe completo y `symbolize.py` da
  `level3 → level2 → level1 → main` con las líneas correctas. El camino real
  (kernel → hbloader → libnx → manejador) no se puede probar en Ryujinx, que detiene la
  emulación en el fallo ("Invalid memory access") sin pasarlo al programa. Se prueba en la
  consola con `crashtest.nro` y el archivo `sdmc:/crashtest_real.txt`.
* Efecto secundario: con el manejador, el informe de Atmosphère de un fallo de la 0.2.2
  muestra el final del manejador y no el punto del fallo. El informe útil es el de
  `log.txt`.

## Red: causas encontradas y verificación

Conexión directa (IP y puerto):

* `src/pc/network/socket` solo crea sockets IPv6 de doble pila (`AF_INET6`). La Switch
  no tiene IPv6: `socket()` falla con `EAFNOSUPPORT` y no se podía ni alojar ni unirse.
  Ahora usa IPv4 en la Switch. Los PC conservan sus sockets de doble pila y ven la
  Switch como un par IPv4 (dirección IPv4 mapeada), así que pueden jugar juntos.
* En la Switch, un `recvfrom()` que falla (el `EWOULDBLOCK` que termina cada bucle de
  recepción) reescribe la dirección que recibe (`sin_len` pasa a 0). Esa dirección es
  la del último remitente que el juego sigue usando y compara con `memcmp`, así que ya
  no se reconocía a un jugador por su dirección. Ahora se recibe en una variable local.
* Prueba: `port/tests/net/nettest.nro` enlaza el módulo de red real del juego y habla
  con `peer.py` en el PC. En Ryujinx, el código original falla (3 comprobaciones,
  `EAFNOSUPPORT`). El corregido pasa todas: alojar, reconocer al jugador 1 por su
  dirección, unirse por IPv4 y por nombre de host.

CoopNet (salas en línea y conexión P2P):

* Cliente de salas (libcoopnet):
  * Un `connect()` no bloqueante en curso puede volver como `EAGAIN` en lugar de
    `EINPROGRESS`: se trata igual. Tras `select()` se comprueba `SO_ERROR`.
  * Ya no se limita el `recv()` con `FIONREAD`: en las pilas de red BSD (macOS, la
    Switch) un `recv()` de 0 bytes devuelve 0, que se interpretaba como "conexión
    cerrada".
  * No se pasa `MSG_NOSIGNAL`.
* P2P (libjuice):
  * El hilo de `poll()` moría con `EBADF` porque las entradas vacías (fd -1) llegaban
    al servicio de sockets; ahora solo se le pasan sockets válidos.
  * El aviso para despertar ese hilo era un datagrama de 0 bytes; ahora es de 1 byte y
    la espera máxima es de 10 ms (antes había bloqueos de hasta 60 s).
  * Las IPv4 numéricas (candidatos ICE) se convierten sin el servicio de resolución
    del sistema, y nunca se envía a una dirección vacía.
  * Modo no bloqueante con `fcntl`, sockets solo IPv4.
* Al salir del juego se libera el cliente CoopNet antes de cerrar los sockets. Antes, el
  hilo de libjuice podía seguir vivo y acceder a memoria liberada.
* Errores de red siempre en `user/log.txt` (antes solo con la depuración activada).
* Prueba: `port/tests/net/coopnettest.nro` (libcoopnet.a/libjuice.a del juego) contra un
  servidor CoopNet y un cliente compilados en el PC desde `deps/coopnet`. En Ryujinx
  pasa todo: conexión al servidor, lista de salas, entrar en la sala, conexión P2P,
  datos en ambos sentidos, 20 s conectado y cierre limpio.
* Límites de esta prueba: un emulador traduce los sockets a los del PC (Linux), así que
  no reproduce todos los comportamientos de la consola. Varias correcciones vienen de
  diferencias del emulador; son inocuas en la consola, pero hasta probar en consola no
  hay confirmación. Tampoco se ha probado STUN/NAT entre redes distintas: aquí el STUN
  de Google no es accesible y los dos extremos estaban en la misma máquina.

## Cambios respecto al original (resumen)

Todos los cambios al código de sm64coopdx están en `port/patches/sm64coopdx/` (un
parche por archivo, todo bajo `TARGET_SWITCH`) y `port/overlay/src/pc/switch/`.

* Desactivado en Switch: Discord SDK, actualizador automático, Mumble (no existen
  en la plataforma), reinicio por `execl`, cancelación de hilos (`pthread_cancel`).
* Sustituido: entrada de texto SDL → teclado del sistema; selección fija de mando →
  sigue al último mando usado; mensaje de "falta la ROM" adaptado a la SD.
* Añadido: inicialización de libnx (sockets, registro en `user/log.txt`, aviso en
  modo applet, error del sistema en errores fatales).
* Red: sockets IPv4 en la conexión directa; correcciones de libcoopnet y libjuice
  (`deps/patches`, ver "Red" arriba); errores de red siempre registrados.
* Vídeo: antialiasing con un framebuffer multisample en lugar de una ventana
  multisample, máximo 4x (ver "Vídeo" arriba).
* Añadido: informe de fallos en `log.txt` (ver "Informe de fallos" arriba).
* Añadido: rutas NULL en las funciones de archivos devuelven el error de glibc en lugar
  de cerrar el juego (ver "Fallo al unirse a una sala con mods" arriba).
* Audio de los mods: el motor de miniaudio funciona sin dispositivo y su salida se mezcla
  con el audio del juego (ver "Audio de los mods" arriba).

## Limitaciones conocidas

* En consola se ha probado el juego hasta jugar (gráficos, audio, controles) y en línea
  uniéndose a una sala con un mod (0.2.3), alojando partidas desde la Switch y con el
  audio de los mods. Sin confirmar todavía: la conexión directa por IP, dos Switch
  juntas y la imagen con antialiasing (el arranque con el antialiasing guardado sí está
  confirmado).
* Antialiasing: máximo 4x. El 2x no se ha podido comprobar (el emulador lo dibuja mal).
* Audio propio de los mods (0.2.4): suena ~40 ms más tarde que en PC y va al ritmo del
  audio del juego (ver "Audio de los mods"). Confirmado en consola: suena bien.
* El modo applet (abrir desde el álbum) da muy poca memoria; se avisa en pantalla.
* Un solo jugador por consola (fase 6b aparcada: el usuario no la necesita).
* Icono del menú HOME: necesita `prod.keys` de la consola (Lockpick_RCM) y sigpatches.
  Confirmado en consola con la 0.2.6. Sin probar en consola: *Remove the icon* y la
  exportación a `.nsp`.
