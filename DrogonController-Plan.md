# Project Plan: All-in-One Dockerized Drogon Game Server Controller

A high-performance, self-hosted game server control panel (modeled directly after **Crafty Controller's** all-in-one architecture) built in **C++20** with **Drogon**. The entire stack—the Drogon web backend, compiled frontend, multi-version Java runtimes, and all spawned Minecraft server processes—runs inside a **single Docker container** with persistent host volume mounts.

---

## 1. All-in-One Single-Container Architecture

Just like Crafty Controller (`registry.gitlab.com/crafty-controller/crafty-4`), everything is self-contained inside one Docker container:

* **Single Container (`drogon-controller`):**
  * **Process 1 (PID 1 / Supervisor):** `tini` or `s6-overlay` runs the Drogon C++ application so zombie child processes (`SIGCHLD`) from Minecraft servers are cleanly reaped and container shutdown signals (`SIGTERM`) gracefully stop all running game servers before exiting.
  * **Drogon Control Plane:** Serves the REST API, WebSocket live console/telemetry streams, background cron scheduler, and compiled SPA frontend on HTTPS (`8443`).
  * **Child Game Server Processes:** Drogon spawns each Minecraft server directly as a child process inside the same container using `posix_spawn` / `fork` + `execve`, connected via non-blocking `stdin`, `stdout`, and `stderr` pipes.
  * **Bundled Multi-Java Runtimes:** The container image ships with Eclipse Temurin **JDK 8, 17, and 21** pre-installed under `/opt/java/`, allowing servers running any Minecraft version (from 1.7.10 to 1.21+) to run side-by-side in the same container.
  * **Dynamic Port Mapping:** Expose the panel port (`8443/tcp`) and a configurable range of game server ports (`25565-25600/tcp`, `19132/udp`) in `docker-compose.yml`.

### Container & Host Volume Layout
Only `/var/lib/drogon-controller` (or `./data:/data` in `docker-compose.yml`) needs to be persisted on the host so container upgrades are completely lossless:

```text
/data/                            # Mounted from host (e.g., ./docker_data:/data)
├── config/
│   └── config.json               # Drogon HTTP/TLS & panel settings
├── db/
│   └── controller.sqlite         # SQLite database (users, servers, schedules, mod hashes)
├── cache/
│   └── jars/                     # Deduplicated base server JARs & installers (by SHA256)
├── servers/
│   └── <server_uuid>/            # Working directory for each Minecraft server
│       ├── server.jar
│       ├── eula.txt
│       ├── server.properties
│       ├── world/
│       ├── mods/
│       └── plugins/
└── backups/
    └── <server_uuid>/            # Compressed .tar.zst or .tar.gz archives
```

### Reference `docker-compose.yml` Deployment
```yaml
services:
  drogon-controller:
    image: drogon-controller:latest
    container_name: drogon-controller
    restart: unless-stopped
    init: true # Enables tini for proper child PID reaping
    ports:
      - "8443:8443"               # Admin Panel Web UI & WebSockets
      - "25565-25600:25565-25600" # Java Edition server ports
      - "19132:19132/udp"         # Bedrock / GeyserMC port
    volumes:
      - ./data:/data              # Persistent servers, backups, DB, and configs
    environment:
      - TZ=Europe/Brussels
```

---

## 2. Database Schema Design (SQLite)

| Table | Key Columns | Purpose |
| :--- | :--- | :--- |
| `users` | `id`, `username`, `password_hash` (Argon2id), `role`, `created_at` | Authentication & role-based access control |
| `servers` | `id` (UUID), `name`, `pid`, `software_type`, `mc_version`, `loader_version`, `java_version` (`8`/`17`/`21`), `min_ram_mb`, `max_ram_mb`, `jvm_args`, `port`, `rcon_port`, `rcon_password`, `auto_start`, `auto_update`, `status` | Server configuration, JVM memory flags (`-Xms`/`-Xmx`), and live PID state |
| `installed_addons` | `id`, `server_id`, `source` (`modrinth`), `addon_type` (`mod`/`plugin`), `project_id`, `version_id`, `filename`, `sha512`, `auto_update` | Tracks installed mods/plugins for updates & dependency resolution |
| `schedules` | `id`, `server_id`, `cron_expr`, `action` (`backup`, `restart`, `update_all`, `command`), `payload`, `enabled`, `last_run` | Cron-scheduled automation tasks |
| `backups` | `id`, `server_id`, `filename`, `size_bytes`, `sha256`, `created_at` | Backup archive tracking & retention policies |

---

## 3. Server Software & `.jar` Downloader Engine

Build a unified `IServerProvider` interface in C++ using `drogon::HttpClient` to fetch version lists, resolve build metadata, verify cryptographic hashes, and prepare runnable server files for every major ecosystem.

### Provider Matrix & Upstream APIs

1. **Vanilla (Mojang Official)**
   * **Manifest:** `https://piston-meta.mojang.com/mc/game/version_manifest_v2.json`
   * **Flow:** Parse `versions[]` (`release` / `snapshot`) $\rightarrow$ fetch `versions[i].url` $\rightarrow$ download `downloads.server.url` $\rightarrow$ verify `downloads.server.sha1`.

2. **Paper, Folia, Velocity, & Waterfall (PaperMC Fill API v2)**
   * **Base URL:** `https://api.papermc.io/v2/projects/{project}` (`paper`, `folia`, `velocity`, `waterfall`)
   * **Flow:**
     1. `GET /v2/projects/{project}` $\rightarrow$ list Minecraft `versions[]`.
     2. `GET /v2/projects/{project}/versions/{version}/builds` $\rightarrow$ select latest build with `channel == "default"`.
     3. Download `/v2/projects/{project}/versions/{version}/builds/{build}/downloads/{filename}` and verify `sha256`.

3. **Purpur**
   * **Base URL:** `https://api.purpurmc.org/v2/purpur`
   * **Flow:** `GET /v2/purpur` $\rightarrow$ `GET /v2/purpur/{version}` (`builds.latest`) $\rightarrow$ download `https://api.purpurmc.org/v2/purpur/{version}/{build}/download` and verify build hash.

4. **Fabric**
   * **Base URL:** `https://meta.fabricmc.net/v2`
   * **Flow:** Query `/v2/versions/game`, `/v2/versions/loader/{game_version}`, and `/v2/versions/installer`, then download the standalone server JAR directly from:
     `https://meta.fabricmc.net/v2/versions/loader/{game_version}/{loader_version}/{installer_version}/server/jar`

5. **Quilt**
   * **Base URL:** `https://meta.quiltmc.org/v3`
   * **Flow:** Query `/v3/versions/game`, `/v3/versions/loader`, and `/v3/versions/installer`, download the Quilt installer JAR, and run `/opt/java/jdk-21/bin/java -jar quilt-installer.jar install server {mc_version} {loader_version} --download-server` inside the server directory.

6. **NeoForge & Minecraft Forge**
   * **Metadata URLs:**
     * **NeoForge:** `https://maven.neoforged.net/api/maven/versions/releases/net/neoforged/neoforge`
     * **Forge:** `https://files.minecraftforge.net/net/minecraftforge/forge/promotions_slim.json`
   * **Flow:**
     1. Download `neoforge-{version}-installer.jar` or `forge-{mc}-{forge}-installer.jar`.
     2. Execute `/opt/java/jdk-21/bin/java -jar installer.jar --installServer` inside `/data/servers/<uuid>/`.
     3. Parse the generated `run.sh` / `@libraries/.../unix_args.txt` arguments so Drogon launches the server process directly without a wrapper shell script.

7. **Spigot / CraftBukkit (Optional BuildTools Worker)**
   * Run `/opt/java/jdk-21/bin/java -jar BuildTools.jar --rev {version}` inside `/data/cache/jars/spigot-build/` and copy `spigot-{version}.jar` to the target server directory.

### Automatic Java Version Selection
* **MC 26.1+:** `/opt/java/jdk-25/bin/java`
* **MC 1.20.5 - 1.21.11:** `/opt/java/jdk-21/bin/java`
* **MC 1.18 – 1.20.4:** `/opt/java/jdk-17/bin/java`
* **MC 1.17:** `/opt/java/jdk-16/bin/java`
* **MC $\le$ 1.16.5:** `/opt/java/jdk-8/bin/java`

---

## 4. In-Container Process Supervisor & Live Telemetry

### Process Lifecycle Manager (`ServerProcessManager` in C++)
Because all servers run inside the same container as Drogon, process control is direct, fast, and requires zero external sockets:
* **Start:**
  1. Write `eula=true` to `eula.txt` (once accepted in UI) and enforce `server-port={port}` in `server.properties`.
  2. Create non-blocking `stdin`, `stdout`, and `stderr` pipes (`pipe2(..., O_CLOEXEC | O_NONBLOCK)`).
  3. Spawn Java via `posix_spawn` (with `cwd = /data/servers/<uuid>`, `-Xms{min_ram}M`, `-Xmx{max_ram}M`, plus Aikar's/Generational ZGC flags).
  4. Attach `stdout` and `stderr` descriptors to Drogon's `trantor::EventLoop` (`trantor::Channel`) for event-driven console reading.
* **Graceful Stop & Container Shutdown Hook:**
  1. Write `stop\n` to the server's `stdin` pipe.
  2. Wait up to 30 seconds for clean exit; escalate to `SIGTERM`, then `SIGKILL` if hung.
  3. Register a Drogon shutdown hook (`app().registerBeginningAdvice` / signal handler) so when `docker stop drogon-controller` runs, **all active Minecraft servers are gracefully saved and stopped** before the container exits.
  4. Handle `SIGCHLD` via `waitpid(-1, &status, WNOHANG)` to detect unexpected crashes and auto-restart if `auto_start` is enabled.

### Real-Time Console & Stats (WebSockets)
* **Console (`/ws/servers/{id}/console`):**
  * Keep a 500-line ring buffer in memory per server so opening the web console shows immediate history.
  * Stream live stdout/stderr lines to subscribed WebSocket clients and forward client commands straight to the server's `stdin` pipe.
* **Metrics (`/ws/servers/{id}/stats`):**
  * Read `/proc/{pid}/stat` and `/proc/{pid}/status` (`VmRSS`) every 2 seconds for per-server CPU % and RAM usage, alongside container/host CPU, RAM, and `/data` disk usage.
  * Ping `127.0.0.1:{port}` via Minecraft Server List Ping (SLP) protocol to display online players, max slots, and latency.

---

## 5. Modrinth API Integration (Mods & Plugins)

Use `drogon::HttpClient` with base URL `https://api.modrinth.com` and a compliant `User-Agent` header (`DrogonController/1.0.0`).

* **Filtered Search (`GET /api/servers/{id}/modrinth/search`):**
  * Automatically apply `facets` matching the server's `software_type` and `mc_version`:
    * Mods (`fabric`, `quilt`, `forge`, `neoforge`): `facets=[["project_type:mod"],["categories:<loader>"],["versions:<mc_version>"]]`
    * Plugins (`paper`, `purpur`, `folia`, `spigot`): `facets=[["project_type:plugin"],["categories:<loader>"],["versions:<mc_version>"]]`
* **Dependency-Aware Install (`POST /api/servers/{id}/modrinth/install`):**
  * Query `GET /v2/project/{project_id}/version?loaders=["<loader>"]&game_versions=["<mc_version>"]`.
  * Recursively resolve `required` dependencies in `version.dependencies[]` and present `optional` dependencies in the UI.
  * Download primary `.jar` files, verify `sha512` hashes with OpenSSL `EVP_Digest`, save to `mods/` or `plugins/`, and record in `installed_addons`.

---

## 6. File Manager & Safe Config Editor

* **Path Traversal Guard:** Canonicalize every user-supplied path with `std::filesystem::weakly_canonical` and verify it remains strictly inside `/data/servers/<uuid>/` before any file operation.
* **Config & Code Editor:** Structured form editor for `server.properties` plus a syntax-highlighted editor for `.yml`, `.toml`, `.json`, and `.cfg` files.
* **Chunked Transfers & Archives:** Stream downloads via `HttpResponse::newFileResponse`, stream multipart uploads in chunks, and compress/extract `.zip` and `.tar.gz` archives via `libarchive`.

---

## 7. Automated Backups & "Update Everything" Pipeline

### Backup & Restore
1. **Flush World:** Send `save-off\n` and `save-all flush\n` to `stdin` if running and wait for `"Saved the game"`.
2. **Archive:** Stream `/data/servers/<uuid>` into `/data/backups/<uuid>/<timestamp>.tar.zst` (`libarchive` + `zstd`) on a background worker thread, excluding `session.lock`.
3. **Resume & Prune:** Send `save-on\n` and enforce retention limits (`max_backups` / `max_age_days`).

### Automated Updates (Servers, Mods/Plugins, & Controller Image)
* **Server + Mods/Plugins ("Update All"):**
  1. Take an automatic pre-update backup.
  2. Check upstream `IServerProvider` for a newer server build and call `POST https://api.modrinth.com/v2/version_files/update` with all tracked `sha512` hashes.
  3. Download and verify all updated `.jar` files into staging.
  4. Gracefully stop the Minecraft server, atomically swap `server.jar` and updated mod/plugin JARs, and restart the server.
* **Controller Container Updates:**
  * Run Watchtower (or `docker compose pull && docker compose up -d`). Because all state resides in `./data:/data` and the container gracefully stops child servers on `SIGTERM`, updating the `drogon-controller` image upgrades the panel and bundled JDKs cleanly without losing any servers or worlds.

---

## 8. Phased Implementation Roadmap

1. **Phase 1 — All-in-One Docker Image & Drogon Auth (Weeks 1–2):** Multi-stage `Dockerfile` (Drogon + `libarchive` + `openssl` + Eclipse Temurin JDK 8, 17, 21 + `tini`), `docker-compose.yml`, JWT auth, and SQLite setup.
2. **Phase 2 — Child Process Supervisor & Live Console (Weeks 3–4):** `posix_spawn`, non-blocking `trantor::Channel` stdout/stderr pipes, WebSocket console/stats, `/proc/{pid}` metrics, and graceful shutdown hooks.
3. **Phase 3 — Multi-Loader `.jar` Downloader (Weeks 5–6):** `IServerProvider` implementations for Vanilla, Paper/Folia/Velocity, Purpur, Fabric, Quilt, and Forge/NeoForge.
4. **Phase 4 — File Manager & Modrinth Store (Weeks 7–8):** Safe filesystem APIs, archive extraction, Modrinth search, recursive dependency installer, and SHA-512 verification.
5. **Phase 5 — Backups, Cron Scheduler & Batch Auto-Updater (Weeks 9–10):** `save-all flush` + `zstd` backups, cron engine, "Update All" orchestrator, and web frontend.