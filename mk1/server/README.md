# Servidor de Crusader

Guarda la bóveda de cada persona para sincronizarla entre sus dispositivos. Pensado para un grupo pequeño: un proceso, un hilo y una base de datos SQLite.

## Qué ve el servidor

La bóveda llega ya cifrada desde el dispositivo. El servidor **no** conoce la contraseña maestra, la clave ni el contenido. Sí ve los nombres de cuenta y de dispositivo, las fechas de uso y el tamaño de cada bóveda.

- La conexión usa TLS 1.3 con un certificado propio. La invitación incluye su huella, así que ni la primera conexión se puede suplantar.
- No hay contraseñas de cuenta. Cada dispositivo tiene su token, que se puede revocar por separado.
- De los códigos y los tokens solo se guarda el hash.
- Cada cuenta solo accede a su bóveda.

## Instalar

Hace falta Docker con Compose, y Tailscale en la máquina donde corre Docker.

```bash
git clone https://github.com/alu0101550107/crusader.git
cd crusader/mk1/server
cp .env.example .env       # y rellenarlo
docker compose up -d --build
docker compose logs
```

El puerto se publica solo en la IP de Tailscale. Si tras reiniciar la máquina el contenedor no arranca porque esa IP aún no existe, permite a Docker usarla antes de tiempo:

```bash
echo 'net.ipv4.ip_nonlocal_bind=1' | sudo tee /etc/sysctl.d/99-tailscale-docker.conf
sudo sysctl --system
```

En Proxmox, una máquina virtual es lo más sencillo. Un contenedor LXC también vale, con `nesting` activado y acceso a `/dev/net/tun` para Tailscale.

## Dar acceso a alguien

1. Comparte con esa persona la máquina desde el panel de Tailscale (*Share*). Así solo ve esa máquina, no el resto de tu red.
2. Crea su invitación y envíasela por un medio privado. Dura 48 horas y sirve una vez:

```bash
docker compose exec crusader crusader_server invite ana
```

Cada persona necesita un nombre de cuenta distinto. **Repetir `invite` con un nombre que ya existe da acceso a esa misma cuenta**: sirve para quien haya perdido todos sus dispositivos.

## Administrar

```bash
docker compose exec crusader crusader_server users
docker compose exec crusader crusader_server devices ana
docker compose exec crusader crusader_server revoke ana 3
docker compose exec crusader crusader_server versions ana
```

Revocar un dispositivo le impide sincronizar, pero no borra la copia que ya tenga.

Se conservan las últimas 50 versiones de cada bóveda. Para recuperar una:

```bash
docker compose exec crusader crusader_server export ana 12 /data/ana.vault
docker compose cp crusader:/data/ana.vault .
docker compose exec crusader rm /data/ana.vault
```

El archivo sigue cifrado: es un `crusader.vault` normal, que se abre con la contraseña maestra que tuviera entonces.

Cada persona puede borrar desde la app las versiones anteriores a la actual, por ejemplo tras cambiar su contraseña maestra. Las copias de seguridad que hayas hecho de la máquina no cambian.

## Copias de seguridad

Todo está en el volumen `data`: la base de datos y el certificado (`cert.pem` y `key.pem`). **Si se pierde el certificado hay que volver a invitar a todos los dispositivos.** Una copia de la máquina entera desde Proxmox lo incluye todo.

## Actualizar

```bash
git pull
docker compose up -d --build
```

## Desarrollo

Requiere Boost 1.84, OpenSSL 3 y SQLite 3.37, o posteriores.

```bash
cmake -S . -B build && cmake --build build
ctest --test-dir build --output-on-failure
CRUSADER_PUBLIC_HOST=localhost ./build/crusader_server invite prueba
./build/crusader_server serve
```

Los mensajes están documentados en [`Protocol.hpp`](../protocol/include/crusader/protocol/Protocol.hpp).
