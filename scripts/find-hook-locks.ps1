# Lists processes that currently have MenuToolsHook*.dll loaded.

$matches = @()

foreach ($proc in Get-Process) {
    try {
        $mods = $proc.Modules | Where-Object { $_.ModuleName -like "MenuToolsHook*" }
        foreach ($mod in $mods) {
            $matches += [PSCustomObject]@{
                ProcessName = $proc.ProcessName
                Id          = $proc.Id
                Module      = $mod.ModuleName
                Path        = $mod.FileName
            }
        }
    }
    catch {
        # Ignore access denied / exited processes
    }
}

if ($matches.Count -eq 0) {
    Write-Host "No accessible processes currently have MenuToolsHook*.dll loaded."
}
else {
    $matches | Sort-Object ProcessName, Id | Format-Table -AutoSize
}
