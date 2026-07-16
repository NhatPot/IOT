$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..')
python -m uvicorn ai_server.app.main:app --host 0.0.0.0 --port 8000

