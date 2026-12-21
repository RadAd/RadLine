<#
.SYNOPSIS
Shows the command history of a cmd process running RadLine.

.DESCRIPTION
RadLine serves each cmd's history on the named pipe \\.\pipe\radline.<pid>.
This script sends the "hist" request and writes the lines it gets back, oldest first.

With no -Id it uses the cmd this PowerShell was started from: the nearest parent process
that runs RadLine. If there is none it fails rather than guess.

.PARAMETER Id
The process id of the cmd to read the history of.

.PARAMETER List
List the cmd processes that serve a RadLine pipe, and stop.

.PARAMETER TimeoutMs
How long to wait for the pipe to be free (RadLine serves one client at a time).

.EXAMPLE
.\RadLineHistory.ps1
.\RadLineHistory.ps1 -Id 1234
.\RadLineHistory.ps1 -List
#>
[CmdletBinding()]
param(
    [int] $Id,
    [switch] $List,
    [int] $TimeoutMs = 2000
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Get-RadLinePipeIds {
    [System.IO.Directory]::GetFiles('\\.\pipe\') |
        ForEach-Object { [System.IO.Path]::GetFileName($_) } |
        Where-Object { $_ -match '^radline\.(\d+)$' } |
        ForEach-Object { [int] $Matches[1] }
}

function Get-ParentProcessId([int] $ProcessId) {
    $p = Get-CimInstance Win32_Process -Filter "ProcessId = $ProcessId" -ErrorAction SilentlyContinue
    if ($p) { [int] $p.ParentProcessId }
}

function Read-RadLineHistory([int] $ProcessId, [int] $Timeout) {
    $pipe = New-Object System.IO.Pipes.NamedPipeClientStream('.', "radline.$ProcessId", [System.IO.Pipes.PipeDirection]::InOut)
    try {
        $pipe.Connect($Timeout)

        # RadLine is built for Unicode: the request and the reply are UTF-16LE, with no BOM and no terminating null
        $request = [System.Text.Encoding]::Unicode.GetBytes("hist`n")
        $pipe.Write($request, 0, $request.Length)
        $pipe.Flush()

        # The reply ends when RadLine disconnects the pipe
        $reader = New-Object System.IO.StreamReader($pipe, [System.Text.Encoding]::Unicode, $false)
        $text = ''
        try {
            $text = $reader.ReadToEnd()
        } catch [System.IO.IOException] {
            # A broken pipe is how some reads see the disconnect
        }
        $text -split "`n" | Where-Object { $_ -ne '' }
    } finally {
        $pipe.Dispose()
    }
}

$ids = @(Get-RadLinePipeIds)

if ($List) {
    foreach ($pipeId in $ids) {
        $proc = Get-Process -Id $pipeId -ErrorAction SilentlyContinue
        [pscustomobject] @{
            Id   = $pipeId
            Name = if ($proc) { $proc.ProcessName } else { '' }
            Title = if ($proc) { $proc.MainWindowTitle } else { '' }
        }
    }
    return
}

if (-not $PSBoundParameters.ContainsKey('Id')) {
    # The nearest ancestor with a RadLine pipe: the parent, or further up through nested shells (cmd > powershell > pwsh)
    $seen = @{}
    $ancestor = Get-ParentProcessId $PID
    while ($ancestor -and -not $seen.ContainsKey($ancestor) -and $ids -notcontains $ancestor) {
        $seen[$ancestor] = $true
        $ancestor = Get-ParentProcessId $ancestor
    }
    if ($ancestor -and $ids -contains $ancestor) {
        $Id = $ancestor
    } else {
        throw 'Not started from a cmd running RadLine: choose one with -Id, or see them with -List.'
    }
}

try {
    Read-RadLineHistory $Id $TimeoutMs
} catch [System.TimeoutException] {
    throw "Timed out connecting to \\.\pipe\radline.$Id`: no such pipe, or another client is using it."
}
