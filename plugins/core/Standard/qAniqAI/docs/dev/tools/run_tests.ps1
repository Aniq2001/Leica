# Runs the qAniqAI harness on scans, one action per run, saving each report.
# run_tests.ps1 -Tag before -ExeDir <folder with QANIQAI_HARNESS.exe + QANIQAI_PLUGIN.dll> -Scans a.bin,b.las -Ops outlines,split
param(
	[string]   $Tag,
	[string]   $ExeDir,
	[string[]] $Scans,
	[string[]] $Ops = @( "outlines", "split" ),
	[int]      $TimeoutMinutes = 25
)
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$out  = Join-Path $root "results\$Tag"
New-Item -ItemType Directory -Force $out | Out-Null
# nothing of the installed program (C:\CloudCompare) is loaded (18 Nov 2026): ExeDir must hold the harness's own copies of
# CloudCompare's libraries and laszip3.dll, and the file plugins in ExeDir\io; the harness starts in ExeDir (the folder a
# program starts in is searched for DLLs before the PATH), with a PATH of ExeDir, Qt and Windows only
$ExeDir = ( Resolve-Path $ExeDir ).Path
$io     = Join-Path $ExeDir "io"
if ( -not ( Test-Path $io ) ) { throw "No io folder (the file plugins) in $ExeDir - refused: the installed program's are not used" }
$env:PATH           = "$ExeDir;C:\Qt\6.11.2\msvc2022_64\bin;$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\Wbem"
$env:QT_PLUGIN_PATH = "C:\Qt\6.11.2\msvc2022_64\plugins"
$env:QT_QPA_PLATFORM = "offscreen"
$env:QT_QPA_FONTDIR  = "$env:SystemRoot\Fonts"
if ( -not $env:LCM_HARNESS_REQUEST_FILE ) { $env:LCM_HARNESS_REQUEST_FILE = Join-Path $out "requests\request.*.json" }
$exe = Join-Path $ExeDir "QANIQAI_HARNESS.exe"
foreach ( $scan in $Scans )
{
	$name = [IO.Path]::GetFileNameWithoutExtension( $scan )
	foreach ( $op in $Ops )
	{
		$json = Join-Path $root "tests\$op.json"
		$log  = Join-Path $out "$name`__$op.txt"
		$err  = Join-Path $out "$name`__$op.err.txt"
		$harnessArgs = @( "--dll", "`"$( Join-Path $ExeDir 'QANIQAI_PLUGIN.dll' )`"", "--io", "`"$io`"", "--open", "`"$scan`"", "--run", "`"@$json`"", "--tree" )
		$t = [Diagnostics.Stopwatch]::StartNew()
		$p = Start-Process -FilePath $exe -ArgumentList $harnessArgs -WorkingDirectory $ExeDir -RedirectStandardOutput $log -RedirectStandardError $err -NoNewWindow -PassThru
		$null = $p.Handle # keeps the process handle, so ExitCode is known after it ends
		if ( -not $p.WaitForExit( $TimeoutMinutes * 60000 ) ) { $p.Kill(); $code = "TIMEOUT" } else { $code = $p.ExitCode }
		$line = "{0}`t{1}`t{2}`texit {3}`t{4:N0} s" -f ( Get-Date -Format "HH:mm:ss" ), $name, $op, $code, $t.Elapsed.TotalSeconds
		Add-Content -Path ( Join-Path $out "summary.txt" ) -Value $line
		$line
	}
}
"done"
