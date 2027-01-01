' Launch a PowerShell script in tools/ with no console window.
' Usage: wscript.exe //B //NoLogo tools\run_hidden.vbs <script-name-in-tools> [args...]
Option Explicit
Dim sh, dir, script, i, cmd
Set sh = CreateObject("WScript.Shell")
If WScript.Arguments.Count < 1 Then WScript.Quit 0
dir = Left(WScript.ScriptFullName, InStrRev(WScript.ScriptFullName, "\"))
script = WScript.Arguments(0)
cmd = "powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File """ & dir & script & """"
For i = 1 To WScript.Arguments.Count - 1
    cmd = cmd & " """ & WScript.Arguments(i) & """"
Next
sh.Run cmd, 0, False