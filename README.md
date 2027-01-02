# DrogonController

A lightweight, self-hosted Minecraft server control panel built in **C++20** with the **[Drogon](https://github.com/drogonframework/drogon)** web framework. Inspired by Crafty Controller, designed for speed, low overhead, and custom features.

> For the full roadmap and architecture notes, see [DrogonController-Plan.md](DrogonController-Plan.md).

---

## Features

- **User Authentication**
  - Session-based login, registration, logout, and password management (web pages).
  - Protected routes via `AuthFilter` and `AdminFilter`.
- **Multi-Software Server Provisioning**
  - Supports **Vanilla**, **Paper**, **Folia**, **Velocity**, **Waterfall**, **Purpur**, **Fabric**, **Quilt**, **Forge**, and **NeoForge**.
  - Fetches available versions directly from upstream APIs (Mojang, PaperMC Fill v3, Purpur, Fabric Meta, Quilt Meta, Forge, NeoForge).
  - Downloads server JARs with caching, atomic `.part` → rename writes, and SHA-1 / SHA-256 / MD5 verification.
- **Server Lifecycle & Console**
  - Start, stop, restart, edit settings, and delete servers from the dashboard.
  - Live log viewing and command execution from the browser console tab.
  - Multi-JDK Docker runtime (**Temurin 8, 17, 21, and 25**) for older and modern Minecraft versions.
- **Modrinth Integration**
  - Browse **popular mods and plugins** automatically filtered to each server's loader and Minecraft version.
  - Search Modrinth projects with icons, authors, download counts, and descriptions.
  - One-click install into `plugins/` (Paper, Purpur, Folia, Velocity, Waterfall) or `mods/` (Fabric, Quilt, Forge, NeoForge) with caching and SHA-1 verification.
- **SQLite Persistence**
  - Automatic schema initialization and lightweight migrations via Drogon's ORM.

---

## Tech Stack

| Layer | Technology |
| :--- | :--- |
| Language | C++20 |
| Web Framework | Drogon (with CSP server-side views) |
| Database | SQLite3 |
| Crypto / Hashing | OpenSSL (`EVP`) |
| JSON | JsonCpp |
| Build System | CMake + Ninja |
| Runtime | Docker (Ubuntu 24.04 + Adoptium Temurin JDKs 8/17/21/25) |

---

## Quick Start (Docker — Recommended)

### PowerShell helper script
```powershell
.\docker-run.ps1
```
This builds the `drogoncontroller` image, recreates the container with a persistent `/data` volume, exposes ports `8080` (panel) and `25565` (Minecraft), and opens `http://localhost:8080`.

### Manual Docker commands
```bash
docker build -t drogoncontroller .
docker run -d --name drogoncontroller \
  -p 8080:8080 \
  -p 25565:25565 \
  -v drogoncontroller-data:/data \
  drogoncontroller
```

View container logs:
```bash
docker logs -f drogoncontroller
```

---

## Project Structure

```text
DrogonController/
├── controllers/     # HTTP controllers (DrogonController, AuthController)
├── db/              # SQLite schema, queries, and response/view helpers
├── filters/         # AuthFilter and AdminFilter middleware
├── minecraft/       # Server process management, downloader, and lifecycle
├── static/public/   # Stylesheets, favicon, and public assets
├── test/            # Drogon unit tests (parsers, hash verification)
├── utils/           # ServerFetcher (upstream JARs + Modrinth API) & VersionCatalog
├── views/           # Drogon CSP HTML templates
├── config.json      # Drogon listener, SQLite, static root, and session config
├── Dockerfile       # Multi-stage builder + multi-JDK runtime image
├── docker-run.ps1   # Convenience build & run script for Windows
└── main.cc          # Entry point and startup version catalog fetch
```

---

## Routes Overview

### Web Pages
| Route | Method | Description |
| :--- | :--- | :--- |
| `/` | `GET` | Home page |

| `/auth/login` | `GET`, `POST` | Sign in |
| `/auth/register` | `GET`, `POST` | Create an account |
| `/auth/logout` | `POST` | Sign out |
| `/auth/account` | `GET` | Account overview |
| `/auth/account/password` | `POST` | Change password |

| `/dashboard` | `GET` | Server list dashboard |
| `/dashboard/create_server` | `GET`, `POST` | Create & provision a new server |
| `/dashboard/server/{uuid}` | `GET` | Server overview page |

| `/dashboard/server/{uuid}/start` | `POST` | Start server |
| `/dashboard/server/{uuid}/stop` | `POST` | Stop server |
| `/dashboard/server/{uuid}/restart` | `POST` | Restart server |

| `/dashboard/server/{uuid}/console` | `GET` | Live console page |
| `/dashboard/server/{uuid}/logs` | `GET` | Fetch server logs |
| `/dashboard/server/{uuid}/command` | `POST` | Send a console command |

| `/dashboard/server/{uuid}/settings` | `GET` | Server settings page |
| `/dashboard/server/{uuid}/update_settings` | `POST` | Update server settings |
| `/dashboard/server/{uuid}/delete` | `POST` | Delete server |

| `/dashboard/server/{uuid}/modrinth` | `GET` | Browse popular Modrinth projects |
| `/dashboard/server/{uuid}/modrinth/search` | `POST` | Search Modrinth projects |
| `/dashboard/server/{uuid}/modrinth/install` | `POST` | Download & install a Modrinth JAR |


---

## Configuration

Panel settings live in [config.json](config.json):

- **HTTP listener:** `0.0.0.0:8080` (`https: false`)
- **Database:** SQLite (`shop.db` locally; rewritten to `/data/shop.db` inside the Docker image)
- **Data directory:** Controlled by the `DATA_DIR` environment variable (`/data` in Docker)
- **Sessions:** Enabled with cookie key `SID` and `SameSite=Lax`

---

## Building & Testing Locally

The full server executable currently targets **Linux** (POSIX process handling in `minecraft/Downloader.cc`), so Docker is the easiest way to build and run it on Windows.

Unit tests for `ServerFetcher` (supported software, upstream JSON parsers, and SHA-1 / SHA-256 / MD5 hash verification) can be built and run directly with CMake:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target DrogonController_test
ctest --test-dir build --output-on-failure
```

---

## License

See [LICENSE.txt](LICENSE.txt).
