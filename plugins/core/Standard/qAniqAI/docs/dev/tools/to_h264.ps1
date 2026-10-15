# Re-encodes an MP4 to H.264 (plays in browsers, phones, chat apps) with Windows' own Media Foundation transcoder.
# to_h264.ps1 <input.mp4> <output.mp4> [bitrate bit/s, default 3000000]
param([string]$In, [string]$Out, [int]$Bitrate = 3000000)
Add-Type -AssemblyName System.Runtime.WindowsRuntime
$null = [Windows.Storage.StorageFile, Windows.Storage, ContentType = WindowsRuntime]
$null = [Windows.Media.Transcoding.MediaTranscoder, Windows.Media.Transcoding, ContentType = WindowsRuntime]
$null = [Windows.Media.MediaProperties.MediaEncodingProfile, Windows.Media.MediaProperties, ContentType = WindowsRuntime]
$asTask = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object { $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' } | Select-Object -First 1
$asTaskP = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object { $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncActionWithProgress`1' } | Select-Object -First 1
function Await($op, [Type]$t) { $task = $asTask.MakeGenericMethod($t).Invoke($null, @($op)); $task.Wait(-1) | Out-Null; $task.Result }
$src = Await ([Windows.Storage.StorageFile]::GetFileFromPathAsync($In)) ([Windows.Storage.StorageFile])
$dirPath = [IO.Path]::GetDirectoryName($Out); $name = [IO.Path]::GetFileName($Out)
$dir = Await ([Windows.Storage.StorageFolder]::GetFolderFromPathAsync($dirPath)) ([Windows.Storage.StorageFolder])
$dst = Await ($dir.CreateFileAsync($name, [Windows.Storage.CreationCollisionOption]::ReplaceExisting)) ([Windows.Storage.StorageFile])
$profile = [Windows.Media.MediaProperties.MediaEncodingProfile]::CreateMp4([Windows.Media.MediaProperties.VideoEncodingQuality]::HD720p)
# the source's own size and frame rate, the bit rate asked for; no sound track (the source has none)
$props = Await ([Windows.Media.MediaProperties.MediaEncodingProfile]::CreateFromFileAsync($src)) ([Windows.Media.MediaProperties.MediaEncodingProfile])
$profile.Video.Width = $props.Video.Width; $profile.Video.Height = $props.Video.Height
$profile.Video.FrameRate.Numerator = $props.Video.FrameRate.Numerator; $profile.Video.FrameRate.Denominator = $props.Video.FrameRate.Denominator
$profile.Video.Bitrate = $Bitrate
$profile.Audio = $null
$tc = New-Object Windows.Media.Transcoding.MediaTranscoder
$prep = Await ($tc.PrepareFileTranscodeAsync($src, $dst, $profile)) ([Windows.Media.Transcoding.PrepareTranscodeResult])
if (-not $prep.CanTranscode) { "cannot transcode: $($prep.FailureReason)"; exit 1 }
$task = $asTaskP.MakeGenericMethod([double]).Invoke($null, @($prep.TranscodeAsync())); $task.Wait(-1) | Out-Null
"done: {0:N1} MB" -f ((Get-Item $Out).Length / 1MB)
