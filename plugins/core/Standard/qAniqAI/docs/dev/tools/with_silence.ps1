# Makes an H.264 MP4 with a silent AAC sound track (Windows' MediaComposition): a video with no sound track at all is
# shown as a looping GIF by chat apps (Telegram, the Claude app); with a silent track it is a normal, muted video.
# with_silence.ps1 <input.mp4> <silence.wav (as long as the video or longer)> <output.mp4> [bitrate bit/s]
param([string]$In, [string]$Wav, [string]$Out, [int]$Bitrate = 2400000)
Add-Type -AssemblyName System.Runtime.WindowsRuntime
$null = [Windows.Storage.StorageFile, Windows.Storage, ContentType = WindowsRuntime]
$null = [Windows.Media.Editing.MediaComposition, Windows.Media.Editing, ContentType = WindowsRuntime]
$null = [Windows.Media.MediaProperties.MediaEncodingProfile, Windows.Media.MediaProperties, ContentType = WindowsRuntime]
$methods = [System.WindowsRuntimeSystemExtensions].GetMethods()
$asTask  = $methods | Where-Object { $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' } | Select-Object -First 1
$asTaskP = $methods | Where-Object { $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperationWithProgress`2' } | Select-Object -First 1
function Await($op, [Type]$t) { $task = $asTask.MakeGenericMethod($t).Invoke($null, @($op)); $task.Wait(-1) | Out-Null; $task.Result }
$src = Await ([Windows.Storage.StorageFile]::GetFileFromPathAsync($In)) ([Windows.Storage.StorageFile])
$wavFile = Await ([Windows.Storage.StorageFile]::GetFileFromPathAsync($Wav)) ([Windows.Storage.StorageFile])
$dir = Await ([Windows.Storage.StorageFolder]::GetFolderFromPathAsync([IO.Path]::GetDirectoryName($Out))) ([Windows.Storage.StorageFolder])
$dst = Await ($dir.CreateFileAsync([IO.Path]::GetFileName($Out), [Windows.Storage.CreationCollisionOption]::ReplaceExisting)) ([Windows.Storage.StorageFile])
$clip  = Await ([Windows.Media.Editing.MediaClip]::CreateFromFileAsync($src)) ([Windows.Media.Editing.MediaClip])
$track = Await ([Windows.Media.Editing.BackgroundAudioTrack]::CreateFromFileAsync($wavFile)) ([Windows.Media.Editing.BackgroundAudioTrack])
$track.TrimTimeFromEnd = [TimeSpan]::Zero
$comp = New-Object Windows.Media.Editing.MediaComposition
[System.Collections.Generic.ICollection[Windows.Media.Editing.MediaClip]].GetMethod('Add').Invoke($comp.Clips, @($clip)) | Out-Null
[System.Collections.Generic.ICollection[Windows.Media.Editing.BackgroundAudioTrack]].GetMethod('Add').Invoke($comp.BackgroundAudioTracks, @($track)) | Out-Null
if ($comp.Duration.TotalSeconds -le 0) { "empty composition"; exit 1 }
$props = Await ([Windows.Media.MediaProperties.MediaEncodingProfile]::CreateFromFileAsync($src)) ([Windows.Media.MediaProperties.MediaEncodingProfile])
$profile = [Windows.Media.MediaProperties.MediaEncodingProfile]::CreateMp4([Windows.Media.MediaProperties.VideoEncodingQuality]::HD720p)
$profile.Video.Width = $props.Video.Width; $profile.Video.Height = $props.Video.Height
$profile.Video.FrameRate.Numerator = $props.Video.FrameRate.Numerator; $profile.Video.FrameRate.Denominator = $props.Video.FrameRate.Denominator
$profile.Video.Bitrate = $Bitrate
$profile.Audio.Bitrate = 96000
$op = $comp.RenderToFileAsync($dst, [Windows.Media.Editing.MediaTrimmingPreference]::Precise, $profile)
$task = $asTaskP.MakeGenericMethod([Windows.Media.Transcoding.TranscodeFailureReason], [double]).Invoke($null, @($op)); $task.Wait(-1) | Out-Null
"result: {0}, {1:N1} MB" -f $task.Result, ((Get-Item $Out).Length / 1MB)

