# Recording helpers: rec.ps1 front | overlay | start | stop | closepanel | restore
param([string]$What)
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
Add-Type @"
using System; using System.Runtime.InteropServices;
public class RecW { [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c); [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h); [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra); [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow(); [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  public delegate bool EnumProc(IntPtr h, IntPtr p); [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc f, IntPtr p); [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  public static System.Collections.Generic.List<IntPtr> Windows(uint[] pids) { var o = new System.Collections.Generic.List<IntPtr>(); EnumWindows((h, p) => { uint pid; GetWindowThreadProcessId(h, out pid); if (Array.IndexOf(pids, pid) >= 0 && IsWindowVisible(h)) o.Add(h); return true; }, IntPtr.Zero); return o; } }
"@
$root = [System.Windows.Automation.AutomationElement]::RootElement
# (every Snipping Tool process: the overlay and the recording toolbar can be another process than the main window's - 21 Oct
# 2026 "no overlay" while recording)
function SnipWindows { $all = @(); foreach ($p in @(Get-Process SnippingTool -ErrorAction SilentlyContinue)) { $cond = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ProcessIdProperty, $p.Id); $all += @($root.FindAll([System.Windows.Automation.TreeScope]::Children, $cond)) }; return $all }
function Find($win, $id) { $win.FindFirst([System.Windows.Automation.TreeScope]::Descendants, (New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::AutomationIdProperty, $id))) }
function Invoke($el) { $el.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke() }
switch ($What) {
	"front" {
		# every window of the Claude app minimised, not only its main one: it can have two (a 535 x 727 one stayed over Leica's
		# right third for most of Test 31's first take)
		$cpids = @(Get-Process | Where-Object { $_.ProcessName -match '^claude$' } | ForEach-Object { [uint32]$_.Id })
		foreach ($h in [RecW]::Windows($cpids)) { [RecW]::ShowWindow($h, 6) | Out-Null }
		$h = (Get-Process LeicaCloudMapper).MainWindowHandle
		for ($i = 0; $i -lt 3; $i++) { [RecW]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero); [RecW]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero); [RecW]::ShowWindow($h, 3) | Out-Null; [RecW]::SetForegroundWindow($h) | Out-Null; Start-Sleep -Milliseconds 500; $fg = [RecW]::GetForegroundWindow(); $fpid = 0; [RecW]::GetWindowThreadProcessId($fg, [ref]$fpid) | Out-Null; if ($fpid -eq (Get-Process LeicaCloudMapper).Id) { "Leica in front"; break } }
	}
	"overlay" {
		$w = SnipWindows | Where-Object { $_.Current.Name -eq 'Snipping Tool' } | Select-Object -First 1
		if (-not $w) { "no Snipping Tool window"; exit 1 }
		$t = Find $w 'CaptureModeToggleSwitch'; if ($t -and $t.Current.Name -notlike '*recording*') { $t.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern).Toggle(); Start-Sleep -Milliseconds 800 }
		Invoke (Find $w 'NewCaptureButton'); Start-Sleep -Seconds 3
		$o = SnipWindows | Where-Object { $_.Current.Name -eq 'Snipping Tool Overlay' } | Select-Object -First 1
		"overlay: " + [bool]$o + ", start button: " + [bool]($o -and (Find $o 'StartButton'))
	}
	"start" {
		$o = SnipWindows | Where-Object { $_.Current.Name -eq 'Snipping Tool Overlay' } | Select-Object -First 1
		if (-not $o) { "no overlay"; exit 1 }
		$sb = Find $o 'StartButton'; if (-not $sb) { "no start button (select the area first)"; exit 1 }
		$sa = Find $o 'SystemAudioToggleButton'; if ($sa -and $sa.Current.Name -like '*unmuted*') { Invoke $sa; Start-Sleep -Milliseconds 300 }
		Invoke $sb; Start-Sleep -Seconds 4
		$tb = SnipWindows | Where-Object { $_.Current.Name -eq 'Recording toolbar' } | Select-Object -First 1
		$m = if ($tb) { Find $tb 'MicrophoneToggleButton' } else { $null }; if ($m -and $m.Current.Name -notlike 'Microphone muted*') { Invoke $m }
		"recording " + (Get-Date -Format "HH:mm:ss")
	}
	"stop" {
		$tb = SnipWindows | Where-Object { $_.Current.Name -eq 'Recording toolbar' } | Select-Object -First 1
		Invoke (Find $tb 'StopButton'); "stopped " + (Get-Date -Format "HH:mm:ss"); Start-Sleep -Seconds 8
		(Get-ChildItem "C:\Users\User\Videos\Screen Recordings" | Sort-Object LastWriteTime -Descending | Select-Object -First 1).FullName
	}
	"closepanel" {
		$p = Get-Process LeicaCloudMapper; $found = $false
		foreach ($w in $root.FindAll([System.Windows.Automation.TreeScope]::Children, (New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ProcessIdProperty, $p.Id)))) {
			$cands = @($w) + @($w.FindAll([System.Windows.Automation.TreeScope]::Descendants, (New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ControlTypeProperty, [System.Windows.Automation.ControlType]::Window))))
			foreach ($d in $cands) { if ($d.Current.Name -eq 'Gemini AI Assistant') { $d.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close(); $found = $true } }
		}
		"panel closed: $found " + (Get-Date -Format "HH:mm:ss")
	}
	"ask" {
		# types the request into the AI panel and presses Send, without the mouse or keyboard (the user may be using them)
		$p = Get-Process LeicaCloudMapper; $panel = $null
		foreach ($w in $root.FindAll([System.Windows.Automation.TreeScope]::Children, (New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ProcessIdProperty, $p.Id)))) {
			$cands = @($w) + @($w.FindAll([System.Windows.Automation.TreeScope]::Descendants, (New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ControlTypeProperty, [System.Windows.Automation.ControlType]::Window))))
			foreach ($d in $cands) { if ($d.Current.Name -eq 'Gemini AI Assistant') { $panel = $d } }
			if (-not $panel) { $btn = $w.FindFirst([System.Windows.Automation.TreeScope]::Descendants, (New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::NameProperty, 'Gemini AI Assistant'))); if ($btn) { Invoke $btn; Start-Sleep -Seconds 2 } }
		}
		if (-not $panel) { foreach ($w in $root.FindAll([System.Windows.Automation.TreeScope]::Children, (New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ProcessIdProperty, $p.Id)))) { $cands = @($w) + @($w.FindAll([System.Windows.Automation.TreeScope]::Descendants, (New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ControlTypeProperty, [System.Windows.Automation.ControlType]::Window)))); foreach ($d in $cands) { if ($d.Current.Name -eq 'Gemini AI Assistant') { $panel = $d } } } }
		if (-not $panel) { "no AI panel"; exit 1 }
		$edit = $panel.FindFirst([System.Windows.Automation.TreeScope]::Descendants, (New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ControlTypeProperty, [System.Windows.Automation.ControlType]::Edit)))
		$edit.GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern).SetValue($args[0])
		Start-Sleep -Milliseconds 800
		$send = $panel.FindFirst([System.Windows.Automation.TreeScope]::Descendants, (New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::NameProperty, 'Send')))
		Invoke $send
		"asked: " + $args[0] + " " + (Get-Date -Format "HH:mm:ss")
	}
	"restore" {
		Get-Process | Where-Object { $_.ProcessName -match '^claude$' -and $_.MainWindowHandle -ne 0 } | ForEach-Object { [RecW]::ShowWindow($_.MainWindowHandle, 9) | Out-Null; "restored Claude" }
	}
}
