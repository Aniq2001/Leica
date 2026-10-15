# Prints the key report lines of each test run, before and after, side by side.
param( [string[]] $Names, [int] $Width = 230 )
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$keys = '^\s*(Scanned from|Found|Storeys|Floors|Columns|Tree test|Buildings from):|^Split into levels|^\s{2}\S.*: level 1 |^\s{2}\(|^Not done|^ERROR|error:|^TIME|^\s*Building \d+: [\d,]+ m'
function Pick( $file )
{
	if ( -not ( Test-Path $file ) ) { return @( "(no run)" ) }
	$lines = Get-Content $file -Encoding UTF8
	$out = @( $lines | Where-Object { $_ -match $keys } | ForEach-Object { $t = $_.Trim(); $t.Substring( 0, [Math]::Min( $Width, $t.Length ) ) } )
	if ( -not ( $lines -match '^END REPORT' ) ) { $out += "!! no END REPORT (crashed or stopped?)" }
	$err = $file -replace '\.txt$', '.err.txt'
	if ( ( Test-Path $err ) -and ( Get-Item $err ).Length -gt 0 ) { $out += "!! stderr: " + ( ( Get-Content $err -TotalCount 3 ) -join ' | ' ) }
	return $out
}
foreach ( $n in $Names )
{
	foreach ( $op in "outlines", "split" )
	{
		"=================== $n - $op"
		foreach ( $tag in "before", "after" )
		{
			"  --- $tag"
			Pick ( Join-Path $root "results\$tag\$n`__$op.txt" ) | Select-Object -First 14 | ForEach-Object { "    $_" }
		}
	}
}
