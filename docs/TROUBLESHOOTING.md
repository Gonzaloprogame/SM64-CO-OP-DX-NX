# sm64coopdx para Switch: solución de problemas

Antes de nada, el juego escribe un registro de cada ejecución en
`/switch/sm64coopdx/user/log.txt`. Adjúntalo siempre que informes de un problema.

## Instalador

| Mensaje | Causa y solución |
|---|---|
| **ROM: Not found** | No hay archivos `.z64/.v64/.n64` en las carpetas que se revisan (`/`, `/roms`, `/roms/n64`, `/n64`, `/Download`, `/switch`, `/switch/sm64coopdx/user`). Copia la ROM a una de ellas y elige *Rescan SD card*. |
| **Super Mario 64 (Japan/Europe): only the USA version is supported** | sm64coopdx solo funciona con la versión USA. |
| **not an unmodified Super Mario 64 (USA) ROM (checksum mismatch)** | El volcado está modificado (hack, parche, traducción) o dañado. Hace falta un volcado limpio: MD5 `20b854b239203baf6c961b850a4a51a2` (formato `.z64`). |
| **not an unmodified 8 MB Super Mario 64 dump** | El tamaño no es 8 MB: es otro juego, un hack o un archivo recortado. |
| **This package: Damaged** | El `.nro` del instalador está incompleto. Vuelve a descargarlo y copiarlo. |
| **Not enough free space on the SD card** | Libera el espacio indicado y vuelve a intentarlo. |
| **Integrity check failed for ...** | Lo escrito en la SD no coincide con lo esperado: suele ser una SD dañada o falsificada. Prueba otra vez; si se repite, comprueba la SD (por ejemplo con h2testw o F3 en el PC). |
| **Cannot write ... read-only or full** | La SD está protegida, llena o con errores de sistema de archivos. Revísala en el PC. |
| **Cannot replace ... (is the game still open?)** | Cierra sm64coopdx y vuelve a ejecutar el instalador. |

### Icono del menú HOME

| Mensaje o síntoma | Causa y solución |
|---|---|
| **Keys: Not found** / **No keys file found** | Falta `/switch/prod.keys`. Arranca Lockpick_RCM como payload y vuelca las claves (las guarda en `/switch/prod.keys`). |
| **no valid header_key** | El archivo no tiene una línea `header_key = ...` de 64 cifras hexadecimales. Vuelve a volcar las claves con Lockpick_RCM. |
| **not this console's keys** | Las claves son de otra consola o de otra instalación: no descifran los archivos del sistema. Vuelca las de esta consola. |
| **... failed: error 2xxx-yyyy** al añadir el icono | El sistema rechazó la instalación. Apunta el código y abre un informe; mientras tanto puedes usar *Only save it as an .nsp file* e instalar el `.nsp` con otro instalador. |
| El icono aparece pero al abrirlo sale un error del sistema | La consola no acepta contenido sin firma de Nintendo: faltan los parches de firma (sigpatches) para tu versión de Atmosphère y del firmware. |
| Al abrir el icono: **error 2347-0003** | No se encuentra `/switch/sm64coopdx/sm64coopdx.nro` (ni el instalador en `/switch/sm64coopdx-installer/`). Vuelve a instalar el juego. Si solo falta el juego, el icono abre el instalador. |
| El icono sigue mostrando un nombre o imagen antiguos | Reinicia la consola (el menú HOME guarda una caché). |

Un fallo a mitad de instalación es seguro: cada archivo se escribe como `.tmp` y solo
sustituye al anterior después de verificarse. Basta con repetir la instalación.

## El juego

**Pantalla "No ROM found" al arrancar**
No hay una ROM válida en `/switch/sm64coopdx/user/`. Ejecuta el instalador o copia ahí
tu ROM USA en formato `.z64`.

**Aviso "Applet mode: memory is limited"**
Has abierto el Homebrew Menu desde el Álbum. Así el sistema solo concede unos 400 MB.
Abre el Homebrew Menu **manteniendo R mientras lanzas cualquier juego**. Muchos mods y
partidas con muchos jugadores lo necesitan.

**El juego se cierra al cargar o al activar mods**
Casi siempre es falta de memoria: usa el modo título (ver arriba) y desactiva los mods
grandes. Si ocurre en modo título, envía `log.txt`.

**No puedo conectar con otra consola o con un PC**
* Las dos partes deben tener **la misma versión** de sm64coopdx (aparece en el menú principal).
* Conexión directa: el anfitrión debe compartir su IP local (en la misma red) o pública
  (por Internet, con el puerto UDP 7777 redirigido en el router).
* Comprueba que la Switch tiene conexión (Configuración del sistema → Internet).
* El modo avión o una red con aislamiento de clientes (Wi-Fi de invitados) bloquea la
  conexión local.
* La Switch solo usa IPv4. Para unirte a una Switch desde un PC, o a un PC desde la
  Switch, escribe la dirección IPv4 (por ejemplo `192.168.1.20`), no una IPv6.
* Versiones 0.1.x del port: el juego en línea no funcionaba en la Switch (ni conexión
  directa ni CoopNet). Actualiza con el instalador.
* Si sigue fallando, envía `/switch/sm64coopdx/user/log.txt`: los errores de red se
  escriben ahí siempre (líneas `[ERROR]` de `socket.c`, `coopnet.c`, `client.cpp`, y
  avisos de libjuice como `WARN`). Indica también el modo (CoopNet o conexión directa),
  si alojabas o te unías y si el otro jugador estaba en PC o en Switch.

**Me desconecto al escribir en el chat**
Mientras el teclado del sistema está abierto, el juego se detiene. Si tardas mucho en
escribir, el anfitrión puede expulsarte por inactividad. Escribe mensajes cortos.

**Un mando no responde**
Pulsa cualquier botón en él: el último mando que pulsa un botón pasa a controlar el
juego. Si sigue sin responder, revisa *Options → Controls* (puede que *Disable Gamepads*
esté activado).

**El rendimiento baja**
* Desactiva *Options → Display → Anti-aliasing* (cuesta memoria y ancho de banda de la GPU,
  sobre todo a 1080p en el dock).
* Si la tasa varía mucho, ajusta *Framerate Mode* / *Frame Limit* a 30 en *Options → Display*.
* Los mods con muchos objetos o los niveles personalizados pesados exigen más a la CPU.
* Anota el nivel, el número de jugadores y los mods activos, y adjunta `log.txt`.

**Pantalla negra al conectar o desconectar el dock**
Avísanos con `log.txt`: el juego debería adaptarse a 720p (portátil) y 1080p (televisor)
sin reiniciar.

**Error 2-0000 al arrancar: "Could not create the game window: Could not create GLES window surface"**
Pasaba en la 0.2.0 y anteriores si se había activado *Options → Display →
Anti-aliasing*: la Switch no admite ventanas con antialiasing y el juego se cerraba en
cada arranque. Actualiza a la 0.2.1 o posterior: el antialiasing se hace de otra forma y
el ajuste guardado se respeta (máximo 4x). Si no puedes actualizar, abre
`/switch/sm64coopdx/user/sm64config.txt` y cambia la línea `msaa` a `msaa 0` (o borra el
archivo, ver abajo). Si el error sigue con la 0.2.1, envía `log.txt`.

**Con antialiasing a 2x la imagen sale comprimida o descolocada**
Pasa en el emulador Ryujinx; en la consola no se ha comprobado. Usa 4x o desactívalo
(*Options → Display → Anti-aliasing*, y reinicia el juego) y avísanos con `log.txt`.

**"Se ha cerrado el programa a causa de un error" al unirte a una sala con mods**
Pasaba en la 0.2.1 y la 0.2.2 al unirse a una sala (CoopNet o IP) con algún mod que no
tuvieras ya descargado: el juego se cerraba al terminar la descarga, en la pantalla
"Uniéndose", y volvía a pasar en cada intento. Actualiza a la 0.2.3 o posterior.

**Los mods no tienen su propia música o sonidos**
Hasta la 0.2.3 el audio que cargan los mods (por ejemplo, la música de Arena en los mapas
Spire, Rainbow y City) no sonaba en la Switch. Actualiza a la 0.2.4 o posterior. Si
sigue sin sonar, envía `log.txt`: las líneas que empiezan por `mod audio:` dicen si el
motor de audio de los mods arrancó.

**"Se ha cerrado el programa a causa de un error" mientras juegas**
Es un fallo dentro del juego. Envía:
1. Qué estabas haciendo justo antes (menú, nivel, partida en línea, al salir, …).
2. `/switch/sm64coopdx/user/log.txt`. Desde la 0.2.2 incluye un bloque `=== CRASH ===`
   con el punto exacto del fallo. Copia el archivo antes de volver a abrir el juego:
   cada arranque lo sobrescribe.
3. Con la 0.2.1 o anteriores, el archivo más reciente de `/atmosphere/crash_reports/`
   (también sirve con la 0.2.2, pero aporta menos).

**"Se ha cerrado el programa a causa de un error" al arrancar el juego**
Si en `/switch/sm64coopdx/user/` hay un `baserom.us.z64` de 0 bytes, lo dejó la versión
0.1.0 anterior a la corrección. Actualiza el juego; la versión corregida lo sustituye
automáticamente (también puedes borrarlo a mano). Si el error sigue, envía `log.txt`.

## Restaurar la configuración

Borra `/switch/sm64coopdx/user/sm64config.txt` (se regenera con los valores por defecto).
No toques `sm64_save_file.bin` si quieres conservar tus partidas.
