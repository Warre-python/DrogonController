$ErrorActionPreference = "Stop"

Set-Location -Path $PSScriptRoot

Write-Host "==> Building Docker image 'drogoncontroller'..." -ForegroundColor Cyan
docker build -t drogoncontroller .
if ($LASTEXITCODE -ne 0) {
    Write-Host "`nDocker build failed (exit code $LASTEXITCODE)." -ForegroundColor Red
    exit $LASTEXITCODE
}

Write-Host "==> Restarting container 'drogoncontroller'..." -ForegroundColor Cyan
$existing = docker ps -a -q --filter "name=^/drogoncontroller$"
if ($existing) {
    docker rm -f drogoncontroller | Out-Null
}

docker run -d --name drogoncontroller -p 8080:8080 -p 25565:25565 -v drogoncontroller-data:/data drogoncontroller
if ($LASTEXITCODE -ne 0) {
    Write-Host "`nFailed to start Docker container (exit code $LASTEXITCODE)." -ForegroundColor Red
    exit $LASTEXITCODE
}

Write-Host "==> Waiting for http://localhost:8080 ..." -ForegroundColor Cyan
Start-Sleep -Seconds 2
Start-Process "http://localhost:8080"

Write-Host "`nDone! Container is running at http://localhost:8080 (Minecraft port: 25565)." -ForegroundColor Green
Write-Host "Use 'docker logs -f drogoncontroller' to view logs."
