# sm64coopdx para Nintendo Switch: instalación

> Port homebrew no oficial de [sm64coopdx](https://github.com/coop-deluxe/sm64coopdx).
> No incluye ninguna ROM ni datos originales del juego: necesitas tu propio volcado de
> **Super Mario 64 (USA)**.

## Requisitos

* Una Nintendo Switch capaz de ejecutar homebrew (CFW con Homebrew Menu / hbmenu).
* Una tarjeta SD con unos **200 MB libres**.
* Tu volcado de **Super Mario 64 (USA)** en formato `.z64`, `.v64` o `.n64` (8 MB). Las
  versiones japonesa, europea y Shindou no son compatibles con sm64coopdx.

## Instalación con el instalador (recomendada)

1. Descomprime `sm64coopdx-switch-<versión>.zip` en la raíz de la SD. Quedará
   `/switch/sm64coopdx-installer/sm64coopdx-installer.nro`.
2. Copia tu ROM a la SD, por ejemplo a `/roms/n64/` o a `/switch/sm64coopdx/user/`.
   El nombre del archivo da igual.
3. Abre el Homebrew Menu **manteniendo R mientras abres cualquier juego** (modo título:
   da al homebrew toda la memoria de la consola) y ejecuta **sm64coopdx installer**.
4. Comprueba que en la línea **ROM** aparece tu archivo en verde. Si no aparece, elige
   *Rescan SD card*; si aparece en rojo, *Choose ROM...* explica el motivo.
5. Pulsa **Install**. El instalador:
   * comprueba el espacio libre,
   * copia el juego a `/switch/sm64coopdx/`, verificando el SHA-1 de cada archivo,
   * convierte tu ROM a `.z64` si hace falta, comprueba su MD5 y la guarda como
     `/switch/sm64coopdx/user/baserom.us.z64`.
6. Abre **sm64coopdx** desde el Homebrew Menu (también en modo título).

La primera vez, el juego extrae los gráficos y sonidos de la ROM; tarda un poco más.

## Instalación manual (sin instalador)

1. Descomprime `sm64coopdx-switch-<versión>-manual.zip` en la raíz de la SD.
2. Copia tu ROM **USA en formato `.z64`** a `/switch/sm64coopdx/user/`.
   Si tu ROM es `.v64` o `.n64`, usa el instalador (que la convierte) o conviértela en el PC.
3. Abre **sm64coopdx** desde el Homebrew Menu.

## Actualizar

Ejecuta el instalador de la nueva versión y elige **Update**. Solo se sustituyen los
archivos del juego; **nunca se toca** `/switch/sm64coopdx/user/` (configuración,
partidas guardadas, mods propios, ROM). Los archivos que la nueva versión ya no usa se
eliminan.

## Desinstalar

En el instalador, elige **Uninstall** y después:

* *Remove the game, keep saves...*: borra el juego y conserva `user/`.
* *Remove everything*: borra también partidas, configuración, mods propios y la copia de la ROM.

## Estructura en la SD

```
/switch/sm64coopdx/
├── sm64coopdx.nro            el juego
├── lang/ mods/ palettes/ dynos/   datos del juego (los reemplaza cada actualización)
├── .install-manifest.txt     registro del instalador (versión y lista de archivos)
└── user/                     TUS datos: nunca los modifica una actualización
    ├── baserom.us.z64        tu ROM (copiada por el instalador)
    ├── sm64config.txt        configuración
    ├── sm64_save_file.bin    partidas
    ├── mods/                 mods que añadas tú
    └── log.txt               registro de la última ejecución (para informar de errores)
```

## Controles por defecto

| Switch | Juego |
|---|---|
| Stick izquierdo | Mover |
| A | Saltar |
| B | Puñetazo |
| ZL | Agacharse (Z) |
| R / ZR | R (cámara) |
| Stick derecho | Cámara (botones C) |
| + | Pausa / Start |
| − | Lista de jugadores |
| Clic del stick derecho | Abrir el chat |
| Cruceta | Cruceta (emotes y mods) |

Cualquier mando conectado (Joy-Con en la consola, en el agarre, Pro Controller o mando
USB) toma el control al pulsar un botón. Los controles se pueden cambiar en
*Options → Controls*.

Los campos de texto (chat, IP, nombre) abren el teclado del sistema.

## Multijugador

* **Internet / red local**: *Host* para crear partida (comparte tu IP y el puerto 7777) o
  *Join → Direct connection* para unirte. Funciona entre Switch y entre Switch y PC con
  la misma versión de sm64coopdx.
* **CoopNet** (salas públicas): incluido; requiere conexión a Internet.
* **Varios jugadores en una misma consola**: el motor original no lo admite (ver
  `docs/STATUS.md`).

Más ayuda: `TROUBLESHOOTING.txt`.
