$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..')
python -m pip install -r ai_server\requirements.txt
python ai_server\training\train_all.py
python -m pytest ai_server\tests -q
Write-Host 'AI Server setup, training, and tests completed.'

