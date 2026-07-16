$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..')
python ai_server\training\train_all.py
python -m pytest ai_server\tests -q

