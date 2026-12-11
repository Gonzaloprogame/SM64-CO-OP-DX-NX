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
| 5. Controles/gráficos | Gráficos: confirmado en consola (menú y nivel de fondo). Controles, dock y audio: pendientes | GLES2 vía Mesa/EGL, pantalla completa al tamaño de la pantalla, mando activo = el último que pulsa un botón, teclado del sistema (swkbd) en los campos de texto, chat en R3 |
| 6. Multijugador en red | Pendiente de hardware | Sockets UDP directos (libnx BSD sockets) y CoopNet (libjuice parcheado: sin `pipe()`/`ifaddrs`) compilados |
| 6. Inalámbrico local (LDN) | No implementado | Investigado: LDN da direcciones IPv4 utilizables con sockets; falta el transporte |
| 6b. Cooperativo en la misma consola | No implementado | El motor solo admite un jugador local por instancia; requiere cambios en el motor y el protocolo (ver FEASIBILITY §5) |
| 7. Optimización | No implementado | Objetivo 30 FPS; sin medidas hasta tener hardware. No se ha tocado el reloj de la CPU/GPU |
| 8. Instalador | Verificado (lógica) / Pendiente de hardware (interfaz) | 168 comprobaciones del núcleo (ROM, hashes, manifiesto, instalar/actualizar/reparar/desinstalar) pasan en el host con ASan/UBSan; el `.nro` compila sin avisos y `verify_nro.py --payload` comprueba el SHA-1 de los 413 archivos embebidos |
| 9. Pruebas | En curso (pruebas de host: instalador, shaders GLES) | Checklist en `docs/TESTING.md` para ejecutar en hardware |
| 10. Distribución | Verificado | `scripts/build.sh package` genera los ZIP y `SHA256SUMS.txt` |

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

## Cambios respecto al original (resumen)

Todos los cambios al código de sm64coopdx están en `port/patches/sm64coopdx/` (un
parche por archivo, todo bajo `TARGET_SWITCH`) y `port/overlay/src/pc/switch/`.

* Desactivado en Switch: Discord SDK, actualizador automático, Mumble (no existen
  en la plataforma), reinicio por `execl`, cancelación de hilos (`pthread_cancel`).
* Sustituido: entrada de texto SDL → teclado del sistema; selección fija de mando →
  sigue al último mando usado; mensaje de "falta la ROM" adaptado a la SD.
* Añadido: inicialización de libnx (sockets, registro en `user/log.txt`, aviso en
  modo applet, error del sistema en errores fatales).

## Limitaciones conocidas

* No se ha ejecutado nada en hardware: cualquier fallo en tiempo de ejecución
  (render, audio, memoria) está sin descubrir.
* El modo applet (abrir desde el álbum) da muy poca memoria; se avisa en pantalla.
* Un solo jugador por consola hasta la fase 6b.
