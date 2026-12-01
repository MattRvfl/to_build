@echo off
setlocal DisableDelayedExpansion

set "RACINE_RECHERCHE=%~dp0."
set "NOM_DOSSIER="
set /p "NOM_DOSSIER=Nom du dossier a trouver : "
if not defined NOM_DOSSIER exit /b 1

powershell -NoProfile -Command ^
  "$racine = (Get-Item -LiteralPath $env:RACINE_RECHERCHE).FullName.TrimEnd([char]92);" ^
  "$dossiers = @(Get-ChildItem -LiteralPath $env:RACINE_RECHERCHE -Directory -Recurse -Force -ErrorAction SilentlyContinue | Where-Object { $_.Name -eq $env:NOM_DOSSIER });" ^
  "if ($dossiers.Count) { $dossiers | ForEach-Object { '.\' + $_.FullName.Substring($racine.Length + 1) } } else { Write-Host 'Aucun dossier trouve.' }"

pause