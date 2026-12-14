[CmdletBinding()]
param(
    [switch]$Portable,
    [switch]$NoDialog
)

$ErrorActionPreference = 'Stop'
$launchEnglish = $false
$launchSettingsPath = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'WardogsFireControl\settings.ini'
try {
    if (Test-Path -LiteralPath $launchSettingsPath -PathType Leaf) {
        $launchEnglish = [IO.File]::ReadAllText($launchSettingsPath) -match '(?im)^ui_language=en\s*$'
    }
    $launchDirectory = if ($Portable) { $PSScriptRoot } else {
        $localLocation = Join-Path $PSScriptRoot 'App.location.txt'
        if (Test-Path -LiteralPath $localLocation -PathType Leaf) {
            $configuredDirectory = [IO.File]::ReadAllText($localLocation).Trim()
            if ($configuredDirectory -notmatch '^(?:[A-Za-z]:[\\/]|\\\\[^\\/]+[\\/][^\\/]+(?:[\\/]|$))' -or
                    $configuredDirectory.Contains("`n") -or $configuredDirectory.Contains("`r")) {
                if ($launchEnglish) { throw 'App.location.txt must contain one absolute application directory.' }
                throw 'App.location.txt должен содержать один абсолютный путь к папке программы.'
            }
            $configuredDirectory
        } else {
            Join-Path $PSScriptRoot 'App'
        }
    }
    $launchDirectory = [IO.Path]::GetFullPath($launchDirectory)
    $executable = Join-Path $launchDirectory 'WarDogsDistanceCalculator.exe'
    $required = @(
        'WarDogsDistanceCalculator.exe', 'Qt6Core.dll', 'Qt6Gui.dll',
        'Qt6Widgets.dll', 'onnxruntime.dll', 'platforms\qwindows.dll',
        'models\PP-OCRv6_rec_small.onnx', 'msvcp140.dll', 'msvcp140_1.dll',
        'msvcp140_2.dll', 'vcruntime140.dll', 'vcruntime140_1.dll'
    )
    # The source checkout may still have an accepted 2.7.x App installed.
    # Require updater dependencies only for executables that use them.
    if (Test-Path -LiteralPath $executable -PathType Leaf) {
        $launchVersionInfo = [Diagnostics.FileVersionInfo]::GetVersionInfo($executable)
        if ($launchVersionInfo.FileMajorPart -gt 2 -or
                ($launchVersionInfo.FileMajorPart -eq 2 -and $launchVersionInfo.FileMinorPart -ge 8)) {
            $required += @('Qt6Network.dll', 'tls\qschannelbackend.dll', 'Update.ps1')
        }
    }
    # A complete portable install starts without a component download.
    # The EXE, launcher, manifest and updater are the local recovery base.
    $missing = @($required | Where-Object {
        -not (Test-Path -LiteralPath (Join-Path $launchDirectory $_) -PathType Leaf)
    })
    if ($Portable -and $missing.Count -and $missing -notcontains 'WarDogsDistanceCalculator.exe' -and
            $missing -notcontains 'Update.ps1' -and $launchVersionInfo.FileMajorPart -ge 3) {
        $manifestPath = Join-Path $launchDirectory 'package-manifest.json'
        $helperPath = Join-Path $launchDirectory 'Update.ps1'
        if ((Test-Path -LiteralPath $manifestPath -PathType Leaf) -and
                (Get-Item -LiteralPath $manifestPath).Length -le 5MB) {
            $manifest = [IO.File]::ReadAllText($manifestPath) | ConvertFrom-Json
            $helperEntry = @($manifest.files | Where-Object { $_.path -ceq 'Update.ps1' })
            if ($helperEntry.Count -ne 1 -or $helperEntry[0].sha256 -ine (Get-FileHash -LiteralPath $helperPath -Algorithm SHA256).Hash) {
                if ($launchEnglish) { throw 'The recovery helper failed verification. Extract the complete release again.' }
                throw 'Файл восстановления не прошёл проверку. Распакуйте полный архив программы заново.'
            }
            $notice = $null
            try {
                if (-not $NoDialog) {
                    Add-Type -AssemblyName System.Windows.Forms
                    $notice = [Windows.Forms.Form]::new()
                    $notice.Text = 'WARDOGS Fire Control'
                    $notice.StartPosition = 'CenterScreen'
                    $notice.FormBorderStyle = 'FixedDialog'
                    $notice.MaximizeBox = $false
                    $notice.MinimizeBox = $false
                    $notice.ClientSize = [Drawing.Size]::new(445, 96)
                    $message = [Windows.Forms.Label]::new()
                    $message.SetBounds(18, 14, 410, 42)
                    $message.Text = if ($launchEnglish) {
                        "Downloading and verifying missing components from GitHub…`r`nClose this window to cancel."
                    } else {
                        "Загружаем и проверяем недостающие компоненты с GitHub…`r`nЧтобы отменить загрузку, закройте окно."
                    }
                    $bar = [Windows.Forms.ProgressBar]::new()
                    $bar.SetBounds(18, 61, 409, 15)
                    $bar.Style = 'Marquee'
                    $notice.Controls.AddRange(@($message, $bar))
                    $notice.Show()
                    $notice.Refresh()
                }
                & {
                    . $helperPath
                    Restore-WardogsComponents $launchDirectory $launchVersionInfo.FileVersion $missing $notice
                }
            } catch {
                if ($notice -and -not $notice.Visible) { exit 0 }
                if ($launchEnglish) { throw "Component recovery failed. Check your connection or extract the full release.`n$($_.Exception.Message)" }
                throw "Не удалось восстановить компоненты. Проверьте соединение или распакуйте полный архив.`n$($_.Exception.Message)"
            } finally {
                if ($notice) { $notice.Dispose() }
            }
        }
    }
    foreach ($relative in $required) {
        if (-not (Test-Path -LiteralPath (Join-Path $launchDirectory $relative) -PathType Leaf)) {
            if ($launchEnglish) {
                throw "The portable package is missing or incomplete: $relative. Build it with .\Build.ps1 -Package or extract the complete ZIP."
            }
            throw "Переносимый пакет отсутствует или неполон: $relative. Соберите проект командой .\Build.ps1 -Package либо распакуйте готовый ZIP целиком."
        }
    }
    Start-Process -FilePath $executable -WorkingDirectory $launchDirectory `
        -WindowStyle Hidden | Out-Null
} catch {
    $launchFailureTitle = if ($launchEnglish) { 'Could not start WARDOGS Fire Control.' } else { 'Не удалось запустить WARDOGS Fire Control.' }
    $message = $launchFailureTitle + "`n`n" + $_.Exception.Message
    if ($NoDialog) {
        Write-Error -Message $message -ErrorAction Continue
    } else {
        Add-Type -AssemblyName PresentationFramework
        [Windows.MessageBox]::Show($message, 'WARDOGS Fire Control', 'OK', 'Error') | Out-Null
    }
    exit 1
}
