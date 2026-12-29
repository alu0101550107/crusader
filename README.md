<p align="center">
  <img src="mk1/crusader_icon.png" alt="Crusader" width="120">
</p>

# Crusader

Gestor de contraseñas para Android, Linux y Windows, escrito en C++/Qt 6. La bóveda es un único archivo cifrado que vive en el almacenamiento privado de la app.

> **En desarrollo.** La app funciona sin conexión. Si quieres, sincroniza tus dispositivos a través de un [servidor propio](mk1/server/README.md) que solo recibe la bóveda ya cifrada.

## Capturas

Todos los datos son inventados.

<p align="center">
  <img src="docs/capturas/pc-detalle.png" alt="En el PC: lista de cuentas y detalle de una" width="90%">
</p>
<p align="center">
  <img src="docs/capturas/movil-entrar.png" alt="En el móvil: desbloqueo" width="22%">
  <img src="docs/capturas/movil-lista.png" alt="En el móvil: lista de cuentas" width="22%">
  <img src="docs/capturas/movil-detalle.png" alt="En el móvil: detalle de una cuenta" width="22%">
  <img src="docs/capturas/movil-nueva.png" alt="En el móvil: cuenta nueva con contraseña generada" width="22%">
</p>
<p align="center">
  <img src="docs/capturas/pc-sincronizar.png" alt="En el PC: sincronización y dispositivos conectados" width="90%">
</p>

## Descargar

En [Releases](https://github.com/alu0101550107/crusader/releases) está la última versión para cada sistema:

- **Android 9 o posterior (arm64):** el `.apk`. Hay que permitir la instalación desde esa fuente. Para actualizar, instálalo encima: **desinstalar la app borra la bóveda**.
- **Windows y Linux:** ver [En el PC](#en-el-pc).

## Funciones

- Guardar, editar, buscar y borrar cuentas.
- Generador de contraseñas.
- Sincronización entre dispositivos, también si se editan sin conexión.
- Desbloqueo con huella (Android).
- Cambio de contraseña maestra, también con varios dispositivos.
- Interfaz propia para PC, con la lista y el detalle a la vista.
- Colores personalizables.

## Seguridad

**Cifrado**

- **ChaCha20-Poly1305** (AEAD) para cifrar la bóveda completa. La cabecera del archivo también va autenticada.
- **Argon2id** (256 MiB) para derivar la clave a partir de la contraseña maestra. Los parámetros se guardan en cada archivo, así endurecerlos no rompe las bóvedas ya creadas.
- CSPRNG de **libsodium** para sales, nonces, ids y el generador de contraseñas.

**En el dispositivo**

- La contraseña maestra debe tener al menos 8 caracteres. Las bóvedas creadas antes con una más corta se siguen abriendo.
- La contraseña maestra no se guarda en disco. Solo si activas la huella se guarda una copia, cifrada con una clave del Android Keystore que exige tu huella.
- Bloqueo automático tras 5 minutos sin uso o 1 minuto en segundo plano.
- Las contraseñas copiadas se borran del portapapeles a los 30 segundos. Si Android congela la app en segundo plano, el borrado se retrasa hasta que vuelva a ejecutarse. El historial propio de algunos teclados, como Gboard, es aparte y la app no puede borrarlo: conviene desactivarlo.
- Capturas de pantalla bloqueadas en Android. En PC no se bloquean.
- Guardado atómico: si falla a medias, se conserva la versión anterior.

**Al sincronizar**

- La bóveda sale del dispositivo ya cifrada. El servidor nunca recibe la contraseña maestra ni la clave.
- TLS 1.3, y la app solo habla con el servidor cuyo certificado coincide con la huella de la invitación.
- Cada dispositivo tiene su propio acceso, guardado en su almacenamiento privado, y se puede revocar desde otro.

**Al cambiar la contraseña maestra** (*Ajustes → Cambiar contraseña maestra*)

- La bóveda se vuelve a cifrar entera, y tus otros dispositivos piden la nueva al sincronizar.
- Las copias hechas antes se siguen abriendo con la antigua. Las del servidor se pueden borrar desde *Sincronización → Borrar versiones anteriores*.

**Si olvidas la contraseña maestra, los datos no se pueden recuperar.** La app tampoco entra en las copias de seguridad de Android: desinstalarla borra la bóveda de ese dispositivo.

## Formato de la bóveda

El formato actual es el 2. Las bóvedas de formato 1 (versión 0.1) se convierten solas al desbloquearlas, y después la versión 0.1 ya no puede abrirlas.

Cada entrada conserva sus 10 versiones anteriores, y las borradas dejan una marca sin contenido. Con eso, `VaultMerge` puede fusionar dos copias modificadas por separado: gana el cambio más reciente, y una edición que pierde frente a otra queda en el historial.

## Estado

- [x] Bloqueo automático, portapapeles y guardado seguro
- [x] Formato 2 y fusión de bóvedas
- [x] [Servidor](mk1/server/README.md): solo almacena bóvedas ya cifradas, sin acceso a la contraseña maestra, con una cuenta independiente por persona
- [x] Sincronización en la app
- [x] Interfaz de escritorio, con versiones para Linux y Windows
- [x] Cambiar la contraseña maestra
- [ ] Exportar e importar
- [ ] Ver el historial de una entrada
- [ ] Opciones del generador
- [ ] Autorrelleno de Android, para no depender del portapapeles

## Estructura

```
mk1/
  core/     Cripto, formato de archivo y fusión. Sin Qt: se compila y prueba solo
  app/      Interfaz Qt Quick/QML (VaultController expone core/ a QML)
  server/   Servidor de sincronización (Boost.Asio + SQLite) y su Docker
  protocol/ Mensajes entre la app y el servidor
  third_party/
    libsodium-android/   libsodium precompilado para Android arm64-v8a
    nlohmann_json/       JSON for Modern C++ (header-only)
```

## Sincronizar

1. Quien lleva el servidor crea una [invitación](mk1/server/README.md#dar-acceso-a-alguien).
2. En la app: *Ajustes → Sincronizar dispositivos*, o *Tengo una invitación* al estrenarla.
3. Para añadir otro dispositivo tuyo: *Sincronización → Añadir dispositivo*, y pega el texto en el otro antes de 10 minutos.

Se sincroniza al desbloquear, tras cada cambio, al volver a la app y cada minuto mientras está abierta.

## En el PC

- **Linux:** `Crusader-<versión>-x86_64.AppImage`. Dale permiso de ejecución y ábrelo. Necesita glibc 2.35 o posterior (Ubuntu 22.04, Debian 13, Fedora 36...).
- **Windows 10 (1809) o posterior:** `Crusader-<versión>-windows-x64.exe`. Se instala solo para tu usuario, sin permisos de administrador. No está firmado, así que Windows puede avisar de que el editor es desconocido.

GitHub Actions genera además los paquetes de cada cambio (*Actions → Escritorio → Artifacts*).

| Atajo | Acción |
|---|---|
| `Ctrl+F` | Buscar |
| `Ctrl+N` | Cuenta nueva |
| `Ctrl+L` | Bloquear |
| `Esc` | Volver |

La bóveda está en `~/.local/share/Crusader/crusader` en Linux y en `%APPDATA%\Crusader\crusader` en Windows. Desinstalar la app no la borra.

## Compilar

Todos los comandos se ejecutan desde `mk1/`.

**Núcleo** (requiere libsodium):

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

**App de escritorio** (requiere además Qt 6.10 o posterior):

```bash
cmake -S . -B build -DCRUSADER_BUILD_APP=ON
cmake --build build
./build/app/crusader_app
```

Con `CRUSADER_MOBILE_UI=1` se abre con la interfaz del móvil. Los paquetes salen de `app/linux/package.sh` y `app/windows/package.ps1`; todos los pasos están en [desktop.yml](.github/workflows/desktop.yml).

**Android** (requiere Qt para Android, Android SDK/NDK y JDK 17; ver `build_mobile.sh`):

```bash
./build_mobile.sh              # compila y genera el APK
./build_mobile.sh --install    # + lo instala en un dispositivo conectado por adb
```
