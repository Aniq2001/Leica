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
$env:PATH           = "C:\CloudCompare\CloudCompare;C:\Qt\6.11.2\msvc2022_64\bin;" + $env:PATH
$env:QT_PLUGIN_PATH = "C:\Qt\6.11.2\msvc2022_64\plugins"
$exe = Join-Path $ExeDir "QANIQAI_HARNESS.exe"
foreach ( $scan in $Scans )
{
	$name = [IO.Path]::GetFileNameWithoutExtension( $scan )
	foreach ( $op in $Ops )
	{
		$json = Join-Path $root "tests\$op.json"
		$log  = Join-Path $out "$name`__$op.txt"
		$err  = Join-Path $out "$name`__$op.err.txt"
		$harnessArgs = @( "--io", '"C:\CloudCompare\CloudCompare\plugins"', "--open", "`"$scan`"", "--run", "`"@$json`"", "--tree" )
		$t = [Diagnostics.Stopwatch]::StartNew()
		$p = Start-Process -FilePath $exe -ArgumentList $harnessArgs -RedirectStandardOutput $log -RedirectStandardError $err -NoNewWindow -PassThru
		$null = $p.Handle # keeps the process handle, so ExitCode is known after it ends
		if ( -not $p.WaitForExit( $TimeoutMinutes * 60000 ) ) { $p.Kill(); $code = "TIMEOUT" } else { $code = $p.ExitCode }
		$line = "{0}`t{1}`t{2}`texit {3}`t{4:N0} s" -f ( Get-Date -Format "HH:mm:ss" ), $name, $op, $code, $t.Elapsed.TotalSeconds
		Add-Content -Path ( Join-Path $out "summary.txt" ) -Value $line
		$line
	}
}
"done"
