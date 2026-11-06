# Makes both Leica Cloud Mapper setups (4 Nov 2026):
#   USER edition      - needs the ROCKEY4ND licence dongle, closes at once when it is unplugged, no Tripo in the AI
#                       build_user -> C:\CloudCompare\UserEdition\CloudCompare -> LeicaCloudMapper-2.14-User-Setup.exe
#   DEVELOPER edition - no dongle, everything (Tripo too); the developer's own, never given to anyone
#                       build -> C:\CloudCompare\CloudCompare -> LeicaCloudMapper-2.14-Developer-Setup.exe
# Both land in C:\installer-output. Close Leica Cloud Mapper first (the install replaces its files).
#   powershell -ExecutionPolicy Bypass -File C:\cc-git\CloudCompare\leica\licence\make_setups.ps1 [-SkipBuild]
# The first time, build_user is made with:
#   cmake -S . -B build_user -G "Visual Studio 17 2022" -A x64 -C leica/licence/user-edition.cmake
param( [switch]$SkipBuild )
$ErrorActionPreference = 'Stop'
$src   = 'C:\cc-git\CloudCompare'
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

Write-Host '== setups'
Run $iscc @( "$setup\LeicaCloudMapper-User.iss" )
Run $iscc @( "$setup\LeicaCloudMapper-Developer.iss" )
Get-ChildItem 'C:\installer-output\LeicaCloudMapper-2.14-*-Setup.exe' | Format-Table Name, Length, LastWriteTime
