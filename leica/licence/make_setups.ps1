# Makes both Leica Cloud Mapper setups (4 Nov 2026):
#   USER edition      - needs the ROCKEY4ND licence dongle, closes at once when it is unplugged, no Tripo in the AI
#                       build_user -> C:\CloudCompare\UserEdition\CloudCompare -> LeicaCloudMapper-<version>-User-Setup.exe
#   DEVELOPER edition - no dongle, everything (Tripo too); the developer's own, never given to anyone
#                       build -> C:\CloudCompare\CloudCompare -> LeicaCloudMapper-<version>-Developer-Setup.exe
# Both editions are 2.17 since 27 Nov 2026 (the user edition was 2.14 until then): the program shows the version of its
# edition (LCM_VERSION in LcmLicence.cmake), and each setup's name comes from MyAppVersion in its .iss in C:\Leica Installer
# (the user one is read from there below).
# Both land in C:\installer-output. The user setup of the same version that is there is kept first, as
# "LeicaCloudMapper-<version>-User-Setup (<the day it was made>).exe": the new one has its name and would replace it.
# Close Leica Cloud Mapper first (the install replaces its files).
#   powershell -ExecutionPolicy Bypass -File C:\cc-git\Leica\leica\licence\make_setups.ps1 [-SkipBuild]
# The first time, build_user is made with:
#   cmake -S . -B build_user -G "Visual Studio 17 2022" -A x64 -C leica/licence/user-edition.cmake
param( [switch]$SkipBuild )
$ErrorActionPreference = 'Stop'
$src   = 'C:\cc-git\Leica'
$dev   = 'C:\CloudCompare\CloudCompare'
$user  = 'C:\CloudCompare\UserEdition\CloudCompare'
$iscc  = 'C:\Program Files\Inno Setup 7\ISCC.exe'
$setup = 'C:\Leica Installer'

if ( Get-Process LeicaCloudMapper -ErrorAction SilentlyContinue ) { throw 'Leica Cloud Mapper is open - close it first.' }

function Run( $exe, [string[]]$arguments ) {
	& $exe @arguments
	if ( $LASTEXITCODE -ne 0 ) { throw "$exe $($arguments -join ' ') failed ($LASTEXITCODE)" }
}

if ( -not $SkipBuild ) {
	foreach ( $tree in 'build', 'build_user' ) {
		Write-Host "== building $tree"
		Run cmake @( '--build', "$src\$tree", '--config', 'Release', '--parallel' )
		Run cmake @( '--install', "$src\$tree", '--config', 'Release' )
	}
}

# Leica's own AI rules in Python (ai\leica_ai_script.py: the build makes the AI's instructions from it), a copy for reading
# beside the developer edition's exe (Aniq, 21 Nov 2026) - never in the user edition: it holds the developer-only Tripo text
New-Item -ItemType Directory -Force "$dev\ai" | Out-Null
Copy-Item "$src\plugins\core\Standard\qAniqAI\ai\leica_ai_script.py" "$dev\ai\leica_ai_script.py" -Force
if ( Test-Path "$user\ai" ) { throw "the user edition has an ai folder: the AI rules with the Tripo text must not ship in it" }

# the install must be the build (a copy came out cut short once, 23 Oct)
$pairs = @(
	@( "$src\build\qCC\Release\LeicaCloudMapper.exe", "$dev\LeicaCloudMapper.exe" ),
	@( "$src\build\plugins\core\Standard\qAniqAI\Release\QANIQAI_PLUGIN.dll", "$dev\plugins\QANIQAI_PLUGIN.dll" ),
	@( "$src\build\libs\qCC_glWindow\Release\QCC_GL_LIB.dll", "$dev\QCC_GL_LIB.dll" ), # (the 3D view's look: white since 5 Nov)
	@( "$src\build_user\libs\qCC_glWindow\Release\QCC_GL_LIB.dll", "$user\QCC_GL_LIB.dll" ),
	# (DXF lines of AutoCAD colour 7 drawn in the view's colour, not white on the white view: 6 Nov)
	@( "$src\build\libs\qCC_io\Release\QCC_IO_LIB.dll", "$dev\QCC_IO_LIB.dll" ),
	@( "$src\build\libs\qCC_db\Release\QCC_DB_LIB.dll", "$dev\QCC_DB_LIB.dll" ),
	@( "$src\build_user\libs\qCC_io\Release\QCC_IO_LIB.dll", "$user\QCC_IO_LIB.dll" ),
	@( "$src\build_user\libs\qCC_db\Release\QCC_DB_LIB.dll", "$user\QCC_DB_LIB.dll" ),
	@( "$src\build_user\qCC\Release\LeicaCloudMapper.exe", "$user\LeicaCloudMapper.exe" ),
	@( "$src\build_user\plugins\core\Standard\qAniqAI\Release\QANIQAI_PLUGIN.dll", "$user\plugins\QANIQAI_PLUGIN.dll" ),
	@( "$src\build_user\plugins\core\Standard\qDsmToDtm\Release\QDSMTODTM_PLUGIN.dll", "$user\plugins\QDSMTODTM_PLUGIN.dll" ),
	@( "$src\leica\licence\Rockey4ND_X64.dll", "$user\Rockey4ND_X64.dll" ) )
foreach ( $p in $pairs ) {
	if ( ( Get-FileHash $p[0] ).Hash -ne ( Get-FileHash $p[1] ).Hash ) { throw "$($p[1]) is not the build's $($p[0])" }
}

# the user edition: one program only, and no Tripo in its AI
$exes = Get-ChildItem $user -Recurse -Filter *.exe | Where-Object { $_.Name -ne 'LeicaCloudMapper.exe' -or $_.DirectoryName -ne $user }
if ( $exes ) { throw "programs other than LeicaCloudMapper.exe in the user edition: $($exes.FullName -join ', ')" }
foreach ( $dll in "$user\plugins\QANIQAI_PLUGIN.dll", "$user\plugins\QDSMTODTM_PLUGIN.dll" ) {
	foreach ( $word in 'tripo', 'Credits and tokens' ) {
		if ( Select-String -Path $dll -Pattern $word -SimpleMatch -Quiet ) { throw "$dll still has '$word' in it" }
		if ( Select-String -Path $dll -Pattern $word -SimpleMatch -Quiet -Encoding Unicode ) { throw "$dll still has '$word' in it" }
	}
}

# the user setup made before is never lost: the new one gets the same name (same version), so the one that is there is
# copied first to "LeicaCloudMapper-<version>-User-Setup (<the day it was made>).exe" - unless a dated copy with the very
# same bytes is there already. The version: MyAppVersion in the user .iss
$userVer  = ( Select-String -Path "$setup\LeicaCloudMapper-User.iss" -Pattern '^#define\s+MyAppVersion\s+"([^"]+)"' ).Matches[0].Groups[1].Value
if ( -not $userVer ) { throw "no MyAppVersion in $setup\LeicaCloudMapper-User.iss" }
$out      = 'C:\installer-output'
$previous = "$out\LeicaCloudMapper-$userVer-User-Setup.exe"
if ( Test-Path -LiteralPath $previous ) {
	$old   = Get-Item -LiteralPath $previous
	$hash  = ( Get-FileHash -LiteralPath $previous ).Hash
	$dated = Get-ChildItem -Path $out -Filter "LeicaCloudMapper-$userVer-User-Setup (*).exe" |
		Where-Object { $_.Length -eq $old.Length -and ( Get-FileHash -LiteralPath $_.FullName ).Hash -eq $hash }
	if ( -not $dated ) {
		$english = [Globalization.CultureInfo]::InvariantCulture
		$copy    = "$out\LeicaCloudMapper-$userVer-User-Setup ($( $old.LastWriteTime.ToString( 'd MMM yyyy', $english ) )).exe"
		# (another setup of the same day is kept under that name already: the time added, nothing written over)
		if ( Test-Path -LiteralPath $copy ) { $copy = "$out\LeicaCloudMapper-$userVer-User-Setup ($( $old.LastWriteTime.ToString( 'd MMM yyyy HH.mm.ss', $english ) )).exe" }
		if ( Test-Path -LiteralPath $copy ) { throw "$copy is there already and is not $previous - the previous user setup was not copied, nothing made" }
		Copy-Item -LiteralPath $previous -Destination $copy
		if ( ( Get-FileHash -LiteralPath $copy ).Hash -ne $hash ) { throw "$copy is not a whole copy of $previous" }
		Write-Host "== the previous user setup is kept as $copy"
	}
}

Write-Host '== setups'
Run $iscc @( "$setup\LeicaCloudMapper-User.iss" )
Run $iscc @( "$setup\LeicaCloudMapper-Developer.iss" )
# every setup there (the dated copies of earlier user setups too)
Get-ChildItem "$out\LeicaCloudMapper-*-Setup*.exe" | Sort-Object LastWriteTime | Format-Table Name, Length, LastWriteTime
